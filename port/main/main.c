// DeskClock: the safety net of stages 0/1 wrapped around the upstream clock firmware (port_main.cpp starts it last).
//
// Order in app_main, nothing past a step runs before it is armed: crash counter (3 crash resets in a row -> stock),
// NVS (any error -> run without persistence, never erase), unplug counter (power up 3 times within 10 s each -> stock),
// per-image trial timer, 1 Hz tick, Wi-Fi from the stock firmware's saved config, then the firmware.
//
// This image replaces the stock firmware only on probation: a build whose ELF SHA is not the one stored in NVS key
// "kept_sha" is on trial and falls back to stock (app0/app1, whichever we are not) 10 minutes after every boot. It becomes
// "kept" (kept_sha written, timer stopped) once it has an STA IP, has had a request answered by the firmware with a 2xx (not /safety) and has run 60 s. A kept
// build never times out; its escapes are the crash counter (always on), the unplug counter and POST /safety/revert.
// Otadata is UNDEFINED on this clock, so the bootloader never rolls back by itself and the stock bootloader can only be
// steered by esp_ota_set_boot_partition: a crash before the counter below runs is a brick.
// newlib "nano" printf: no 64-bit, size_t or float formats anywhere in this file.
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_attr.h"
#include "esp_system.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_flash.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if defined(DC_RELEASE) && defined(DC_DEV_BUILD)
#error "a release build must not be a developer build (DC_DEV_BUILD / main/secrets.h)"
#endif
#ifdef DC_DEV_SECRETS   // CMake: a gitignored main/secrets.h exists (developer builds only; release has none)
#include "secrets.h"   // WIFI_SSID, WIFI_PASS: fallback when the stock firmware's saved Wi-Fi is unusable
#endif
#include "main_api.h"
#include "safety_core.h"   // the decisions (pure C, unit-tested natively in port/test/safety); this file does the I/O

#define VER            "0.7"
#ifdef DC_DEV_BUILD
#define FLASH_SIZE     (4u * 1024 * 1024)
#endif
// RESET_LIMIT, CRASH_CLEAR_S, STABLE_S, AP_AFTER_S, PWR_LIMIT, PWR_CLEAR_S, TRIAL_US: SC_* in safety_core.h

// ESP32-C2 has no RTC memory, so RTC_NOINIT_ATTR expands to nothing there (the variable would be reinitialised every
// boot). Plain .noinit DRAM keeps its value across panic/WDT/software resets and is lost on power loss, which is the intent.
static __NOINIT_ATTR sc_rst_t s_rst;

static volatile bool s_got_ip, s_http_seen, s_nvs_ok, s_paired;
static int s_wifi_err;   // first esp_err_t of the Wi-Fi bring-up (init / handlers / mode / config / start); 0 = Wi-Fi is up; shown in /safety/status
static sc_state_t s_sc;   // kept / ap_started (fallback AP was enabled; never cleared) / pwr_pending / tick counters
static int64_t s_deadline_us;
static esp_timer_handle_t s_timer, s_retry, s_tick;
static nvs_handle_t s_nh;
static uint32_t s_backoff_ms = 5000, s_pwr;
static esp_reset_reason_t s_reason;
static uint8_t s_sha[32];

bool dc_nvs_ok(void) { return s_nvs_ok; }
bool dc_sta_ip(void) { return s_got_ip; }
bool dc_paired(void) { return s_paired; }
void dc_http_seen(void) { s_http_seen = true; }
bool dc_ap_up(void) { return s_sc.ap_up; }

int dc_rssi(void)
{
    wifi_ap_record_t ap;
    return esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

uint32_t dc_ip(void)
{
    esp_netif_ip_info_t ii;
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    return sta && esp_netif_get_ip_info(sta, &ii) == ESP_OK ? ii.ip.addr : 0;
}

void dc_set_paired(void)
{
    if (s_paired) return;
    s_paired = true;
    if (s_nvs_ok && nvs_set_u8(s_nh, "paired", 1) == ESP_OK) nvs_commit(s_nh);
}

static void rst_store(uint32_t n)
{
    sc_rst_make(&s_rst, n);
}

static const esp_partition_t *other_slot(void)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *a = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    const esp_partition_t *b = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    return (run == a) ? b : a;
}

// Pending-verify: the stock bootloader aborts us and boots the other slot, so no write.
// Otherwise point otadata at the other slot. Always restart, even if that fails.
static void revert_and_restart(void)
{
    rst_store(0);   // whatever follows (stock, or a reinstalled build) starts with a clean crash counter
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) != ESP_OK ||
        st != ESP_OTA_IMG_PENDING_VERIFY) {
        const esp_partition_t *o = other_slot();
        if (o) esp_ota_set_boot_partition(o);
    }
    esp_restart();
}

static void timer_cb(void *arg)
{
    revert_and_restart();
}

static void restart_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(500));
    revert_and_restart();
    vTaskDelete(NULL);
}

// ---- HTTP (/safety/*, answered by httpd's own task, see web_idf.cpp) ----

static void clean(char *dst, const char *src, size_t n)
{
    size_t i = 0;
    for (; i + 1 < n && src[i]; i++) {
        dst[i] = (src[i] < 0x20 || src[i] > 0x7e || src[i] == '"' || src[i] == '\\') ? '_' : src[i];
    }
    dst[i] = 0;
}

static const char *state_str(esp_ota_img_states_t s)
{
    switch (s) {
    case ESP_OTA_IMG_NEW: return "new";
    case ESP_OTA_IMG_PENDING_VERIFY: return "pending_verify";
    case ESP_OTA_IMG_VALID: return "valid";
    case ESP_OTA_IMG_INVALID: return "invalid";
    case ESP_OTA_IMG_ABORTED: return "aborted";
    default: return "undefined";
    }
}

static const char *reason_str(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_EXT: return "ext";
    case ESP_RST_SW: return "sw";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "int_wdt";
    case ESP_RST_TASK_WDT: return "task_wdt";
    case ESP_RST_WDT: return "wdt";
    case ESP_RST_DEEPSLEEP: return "deepsleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    default: return "unknown";
    }
}

static int64_t ms_left(void)
{
    if (s_sc.kept) return 0;
    int64_t l = (s_deadline_us - esp_timer_get_time()) / 1000;
    return l < 0 ? 0 : l;
}

static esp_err_t status_get(httpd_req_t *req)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *o = other_slot();
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    if (esp_ota_get_state_partition(run, &st) != ESP_OK) st = ESP_OTA_IMG_UNDEFINED;

    esp_app_desc_t d;
    bool ov = o && esp_ota_get_partition_description(o, &d) == ESP_OK;
    char pn[33] = "", pv[33] = "";
    if (ov) {
        clean(pn, d.project_name, sizeof pn);
        clean(pv, d.version, sizeof pv);
    }

    wifi_mode_t wm = WIFI_MODE_NULL;
    esp_wifi_get_mode(&wm);
    const char *wms = wm == WIFI_MODE_STA ? "sta" : wm == WIFI_MODE_APSTA ? "apsta" : wm == WIFI_MODE_AP ? "ap" : "off";

    char ip[16] = "";
    esp_netif_ip_info_t ii;
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (sta && esp_netif_get_ip_info(sta, &ii) == ESP_OK && ii.ip.addr) {
        snprintf(ip, sizeof ip, IPSTR, IP2STR(&ii.ip));
    }
    wifi_ap_record_t ap;
    int rssi = (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) ? ap.rssi : 0;

    // newlib "nano" printf (CONFIG_LIBC_NEWLIB_NANO_FORMAT) has no 64-bit formats (ll length modifier): it shifts every
    // later argument and a %s then reads garbage (crashed the device on 2026-12-04). Use 32-bit only.
    char buf[1000];
    if (dc_from_ap(req)) {   // a client of the open rescue AP learns only what it needs to revert: no network, project or heap data
        snprintf(buf, sizeof buf,
            "{\"ver\":\"%s\",\"running\":\"%s\",\"running_state\":\"%s\",\"other\":\"%s\",\"other_valid\":%s,"
            "\"kept\":%s,\"timer_ms_left\":%lu}",
            VER, run ? run->label : "", state_str(st), o ? o->label : "", ov ? "true" : "false",
            s_sc.kept ? "true" : "false", (unsigned long)ms_left());
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, buf);
    }
    snprintf(buf, sizeof buf,
        "{\"ver\":\"%s\",\"sha\":\"%02x%02x%02x%02x\",\"running\":\"%s\",\"running_state\":\"%s\",\"other\":\"%s\",\"other_valid\":%s,"
        "\"other_project\":\"%s\",\"other_version\":\"%s\","
        "\"reset_reason\":\"%s\",\"rtc_reset_count\":%u,\"uptime_s\":%lu,"
        "\"free_heap\":%u,\"min_free_heap\":%u,\"wifi_mode\":\"%s\",\"sta_ip\":\"%s\",\"rssi\":%d,"
        "\"kept\":%s,\"timer_ms_left\":%lu,\"nvs\":%s,\"paired\":%s,\"pwr_boots\":%u,\"http_seen\":%s,\"fw_stack_free_min\":%u,\"wifi_err\":%d}",
        VER, s_sha[0], s_sha[1], s_sha[2], s_sha[3],
        run ? run->label : "", state_str(st), o ? o->label : "", ov ? "true" : "false",
        pn, pv, reason_str(s_reason), (unsigned)s_rst.count, (unsigned long)(esp_timer_get_time() / 1000000),
        (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(), wms, ip, rssi,
        s_sc.kept ? "true" : "false", (unsigned long)ms_left(), s_nvs_ok ? "true" : "false", s_paired ? "true" : "false",
        (unsigned)s_pwr, s_http_seen ? "true" : "false", (unsigned)dc_fw_stack_free_min(), s_wifi_err);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, buf);
}

// The device token (made on first boot, handed to the host at pairing) is always required; 503 until the firmware has loaded it.
// A clock nobody holds the token for is rescued by the unplug hatch.
static esp_err_t verdict_err(httpd_req_t *req, sc_verdict_t v)
{
    if (v == SC_NOT_READY) {   // httpd_err_code_t has no 503
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "starting");
    }
    if (v == SC_DENY_AP) return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "disabled");
    return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "token");
}

static esp_err_t revert_post(httpd_req_t *req)
{
    bool rdy = dc_token_ready();
    sc_verdict_t v = sc_revert_verdict(rdy, rdy && dc_token_ok(req));
    if (v != SC_ALLOW) return verdict_err(req, v);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"reverting\":true}");
    if (xTaskCreate(restart_task, "rv", 4096, NULL, 5, NULL) != pdPASS) {
        revert_and_restart();   // no task to do it later (out of heap): the reply is out, so revert right here; never say "reverting" without doing it
    }
    return ESP_OK;
}

#ifdef DC_DEV_BUILD   // developer builds only: a release image has no way to read the flash (it holds the Wi-Fi password)
// lwIP accepts packets for any netif address on any interface, so the arrival side cannot
// be trusted: once the open fallback AP has ever been up, /flash is off.
static esp_err_t flash_get(httpd_req_t *req)
{
    char q[64], a[16], b[16];
    uint32_t off, len;
    bool rdy = dc_token_ready();
    sc_verdict_t v = sc_flash_verdict(s_sc.ap_started, rdy, rdy && dc_token_ok(req));
    if (v != SC_ALLOW) return verdict_err(req, v);
    if (httpd_req_get_url_query_str(req, q, sizeof q) != ESP_OK ||
        httpd_query_key_value(q, "off", a, sizeof a) != ESP_OK ||
        httpd_query_key_value(q, "len", b, sizeof b) != ESP_OK ||
        !dc_parse_num(a, &off) || !dc_parse_num(b, &len) ||
        len > 65536 || off > FLASH_SIZE || len > FLASH_SIZE - off) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad off/len");
    }
    httpd_resp_set_type(req, "application/octet-stream");
    uint8_t chunk[512];
    while (len) {
        size_t n = len < sizeof chunk ? len : sizeof chunk;
        if (esp_flash_read(NULL, chunk, off, n) != ESP_OK) {
            return ESP_FAIL;   // closes the socket; never send_chunk(NULL, -1) (= strlen)
        }
        if (httpd_resp_send_chunk(req, (const char *)chunk, n) != ESP_OK) return ESP_FAIL;
        off += n;
        len -= n;
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}
#endif

esp_err_t dc_safety(httpd_req_t *req)
{
    const char *p = req->uri + strlen("/safety/");
    size_t n = strcspn(p, "?");
    if (n == 6 && !strncmp(p, "status", 6)) {
        return req->method == HTTP_GET ? status_get(req) : httpd_resp_send_err(req, HTTPD_405_METHOD_NOT_ALLOWED, "GET");
    }
    if (n == 6 && !strncmp(p, "revert", 6)) {
        return req->method == HTTP_POST ? revert_post(req) : httpd_resp_send_err(req, HTTPD_405_METHOD_NOT_ALLOWED, "POST");
    }
#ifdef DC_DEV_BUILD
    if (n == 5 && !strncmp(p, "flash", 5)) {
        return req->method == HTTP_GET ? flash_get(req) : httpd_resp_send_err(req, HTTPD_405_METHOD_NOT_ALLOWED, "GET");
    }
#endif
    return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no such safety route");
}

// ---- Wi-Fi (credentials read from the stock firmware's NVS; the firmware's own WiFi.* calls are no-ops, see web_idf.cpp) ----

// Upstream's WIFI_SSID / WIFI_PASS read these (rt/secrets.h). Filled once, before port_start(); the password is never sent.
char dc_wifi_ssid[33], dc_wifi_pass[65];

// Stock keeps its station config in namespace "nvs.net80211": "sta.ssid" is a 36-byte blob (u32 LE length, 32 bytes, zero
// padded) and "sta.pswd" a 65-byte blob (64 bytes + NUL). Opened READONLY: nothing of ours ever writes that namespace.
static bool printable(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) if (p[i] < 0x20 || p[i] == 0x7f) return false;   // bytes >= 0x80 allowed (UTF-8 SSIDs)
    return true;
}

static bool load_stock_wifi(void)
{
    nvs_handle_t h;
    if (nvs_open("nvs.net80211", NVS_READONLY, &h) != ESP_OK) return false;
    uint8_t sb[36], pb[65];
    size_t sl = sizeof sb, pl = sizeof pb;
    bool ok = nvs_get_blob(h, "sta.ssid", sb, &sl) == ESP_OK && sl == sizeof sb &&
              nvs_get_blob(h, "sta.pswd", pb, &pl) == ESP_OK && pl == sizeof pb;
    nvs_close(h);
    if (ok) {
        uint32_t n = sb[0] | (uint32_t)sb[1] << 8 | (uint32_t)sb[2] << 16 | (uint32_t)sb[3] << 24;
        size_t pn = strnlen((const char *)pb, sizeof pb);   // 65 = no NUL
        ok = n >= 1 && n <= 32 && printable(sb + 4, n) && pn <= 64 && (pn == 0 || pn >= 8) && printable(pb, pn);
        if (ok) {
            memcpy(dc_wifi_ssid, sb + 4, n);
            dc_wifi_ssid[n] = 0;
            memcpy(dc_wifi_pass, pb, pn);
            dc_wifi_pass[pn] = 0;
        }
    }
    memset(sb, 0, sizeof sb);
    memset(pb, 0, sizeof pb);
    return ok;
}

static void wifi_ev(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (dc_wifi_ssid[0]) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_got_ip = false;
        esp_timer_stop(s_retry);
        esp_timer_start_once(s_retry, (uint64_t)s_backoff_ms * 1000);
        if (s_backoff_ms < 60000) s_backoff_ms = s_backoff_ms * 2 > 60000 ? 60000 : s_backoff_ms * 2;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_got_ip = true;
        s_backoff_ms = 5000;
    }
}

static void retry_cb(void *arg)
{
    esp_wifi_connect();
}

static void start_ap(void)
{
    wifi_config_t ac;
    memset(&ac, 0, sizeof ac);
    strcpy((char *)ac.ap.ssid, "DeskClock-Rescue");
    ac.ap.ssid_len = strlen("DeskClock-Rescue");
    ac.ap.authmode = WIFI_AUTH_OPEN;
    ac.ap.max_connection = 4;
    ac.ap.channel = 1;
    esp_wifi_set_mode(WIFI_MODE_APSTA);   // s_sc.ap_up was set by sc_tick before this call
    esp_wifi_set_config(WIFI_IF_AP, &ac);
}

static void stop_ap(void)
{
    esp_wifi_set_mode(WIFI_MODE_STA);     // s_sc.ap_up was cleared by sc_tick before this call; the STA keeps its association
}

// ---- 1 Hz: kept / fallback AP / counters ----

static void tick_cb(void *arg)
{
    sc_tick_in_t in = { (uint32_t)(esp_timer_get_time() / 1000000), s_got_ip, s_http_seen, s_nvs_ok };
    sc_tick_out_t o = sc_tick(&s_sc, &in);
    if (o.start_ap) start_ap();   // trial and kept builds alike
    if (o.stop_ap) stop_ap();     // the STA has held an IP for SC_AP_OFF_S
    if (o.clear_pwr_boots && nvs_set_u8(s_nh, "pwr_boots", 0) == ESP_OK) nvs_commit(s_nh);
    // A kept build that has run cleanly for 10 minutes clears the crash counter, so rare crashes weeks apart don't add
    // up to a revert; a crash loop (restarts within 10 minutes) still reaches SC_RESET_LIMIT and goes back to stock.
    if (o.clear_crash_counter) rst_store(0);
    if (o.write_kept) {
        bool ok = nvs_set_blob(s_nh, "kept_sha", s_sha, sizeof s_sha) == ESP_OK && nvs_commit(s_nh) == ESP_OK;
        sc_kept_write_done(&s_sc, ok);
        if (ok) esp_timer_stop(s_timer);
    }
}

extern void port_start(void);   // starts the upstream setup()/loop() task

void app_main(void)
{
    // 1. crash counter first, before anything that could itself crash
    sc_state_init(&s_sc, false);
    s_reason = esp_reset_reason();
    sc_reset_class_t cls = dc_rst_class((int)s_reason);
    sc_crash_t cr = sc_crash_boot(&s_rst, cls);
    rst_store(cr.store_count);
    if (cr.revert) revert_and_restart();   // does not return

    // 2. NVS: any error (NO_FREE_PAGES, NEW_VERSION_FOUND, ...) means no persistence; nothing here ever erases it
    bool nvs_init = nvs_flash_init() == ESP_OK;
    s_nvs_ok = nvs_init && nvs_open("deskclock", NVS_READWRITE, &s_nh) == ESP_OK;
    // Wi-Fi credentials: the stock firmware's saved config; else (developer builds only) secrets.h; else no STA
    if (!(nvs_init && load_stock_wifi())) {
#ifdef DC_DEV_SECRETS
        strlcpy(dc_wifi_ssid, WIFI_SSID, sizeof dc_wifi_ssid);
        strlcpy(dc_wifi_pass, WIFI_PASS, sizeof dc_wifi_pass);
#endif
    }
    if (s_nvs_ok) {
        uint8_t v = 0;
        s_paired = nvs_get_u8(s_nh, "paired", &v) == ESP_OK && v == 1;
        if (sc_pwr_hatch_active(cls, s_nvs_ok)) {   // 3. unplug escape hatch: SC_PWR_LIMIT power-ups, each cut within SC_PWR_CLEAR_S
            v = 0;
            nvs_get_u8(s_nh, "pwr_boots", &v);
            v = sc_pwr_next(v);
            sc_pwr_t pw = sc_pwr_after_write(v, nvs_set_u8(s_nh, "pwr_boots", v) == ESP_OK && nvs_commit(s_nh) == ESP_OK);
            s_pwr = pw.shown;
            s_sc.pwr_pending = pw.pending;
            if (pw.revert) {
                nvs_set_u8(s_nh, "pwr_boots", 0);
                nvs_commit(s_nh);
                revert_and_restart();   // does not return
            }
        }
    }

    // 4. per-image trial: unless this exact ELF was kept before, fall back to stock after 10 minutes
    memcpy(s_sha, esp_app_get_description()->app_elf_sha256, sizeof s_sha);
    uint8_t saved[SC_SHA_LEN];
    size_t sl = sizeof saved;
    bool got = s_nvs_ok && nvs_get_blob(s_nh, "kept_sha", saved, &sl) == ESP_OK;
    s_sc.kept = sc_kept_matches(s_nvs_ok, got, sl, saved, s_sha);
    s_deadline_us = esp_timer_get_time() + SC_TRIAL_US;
    const esp_timer_create_args_t ta = { .callback = timer_cb, .name = "fallback" };
    // No timer means no fall-back guarantee, so give up and restart.
    if (esp_timer_create(&ta, &s_timer) != ESP_OK || (sc_arm_trial(s_sc.kept) && esp_timer_start_once(s_timer, SC_TRIAL_US) != ESP_OK)) {
        revert_and_restart();
    }
    const esp_timer_create_args_t ra = { .callback = retry_cb, .name = "wifi_retry" };
    if (esp_timer_create(&ra, &s_retry) != ESP_OK) revert_and_restart();
    const esp_timer_create_args_t ka = { .callback = tick_cb, .name = "tick" };
    if (esp_timer_create(&ka, &s_tick) != ESP_OK || esp_timer_start_periodic(s_tick, 1000000) != ESP_OK) revert_and_restart();

    // 5. Wi-Fi
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_t *sta = esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(sta, "claude-clock");

    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    // Every step is checked and the first failure is kept in s_wifi_err (/safety/status "wifi_err"). A clock whose Wi-Fi did not
    // start does not spin: the trial timer, armed above, reverts a build that is not kept; a kept one keeps its crash/unplug escapes.
    esp_err_t we = esp_wifi_init(&wc);
    if (we == ESP_OK) we = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (we == ESP_OK) we = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_ev, NULL);
    if (we == ESP_OK) we = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_ev, NULL);

    // no credentials: STA stays unconfigured (never connects) and tick_cb starts the rescue AP after AP_AFTER_S
    wifi_config_t sc;
    memset(&sc, 0, sizeof sc);
    memcpy(sc.sta.ssid, dc_wifi_ssid, strnlen(dc_wifi_ssid, sizeof sc.sta.ssid));   // exactly 32 bytes is legal: no NUL
    memcpy(sc.sta.password, dc_wifi_pass, strnlen(dc_wifi_pass, sizeof sc.sta.password));   // 64 bytes is legal: no NUL
    if (we == ESP_OK) we = esp_wifi_set_mode(WIFI_MODE_STA);
    if (we == ESP_OK && dc_wifi_ssid[0]) we = esp_wifi_set_config(WIFI_IF_STA, &sc);
    memset(&sc, 0, sizeof sc);
    if (we == ESP_OK) we = esp_wifi_start();
    s_wifi_err = (int)we;

    // 6. httpd with /safety/* before the firmware, then the firmware task last: everything above is armed
    dc_httpd_start();
    port_start();
}
