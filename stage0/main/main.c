// DeskClock stage 0: probe firmware. Writes nothing to flash except otadata (OTA calls).
// Never confirms itself: stays PENDING_VERIFY so the stock bootloader rolls back on any restart;
// falls back to stock (app0) 10 minutes after every boot, on 3 crash resets, or on POST /revert.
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
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "lwip/sockets.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "secrets.h"   // WIFI_SSID, WIFI_PASS (never sent in any response)

#define VER            "0.1"
#define KEEP_WINDOW_US (10LL * 60 * 1000000)
#define FLASH_SIZE     (4u * 1024 * 1024)
#define RESET_LIMIT    3

// ESP32-C2 has no RTC memory, so RTC_NOINIT_ATTR expands to nothing there (the
// variable would be reinitialised every boot). Plain .noinit DRAM keeps its value
// across panic/WDT/software resets and is lost on power loss, which is the intent.
static __NOINIT_ATTR struct { uint32_t magic; uint32_t count; uint32_t check; } s_rst;
#define RST_MAGIC 0xDC50A11Eu

static volatile bool s_got_ip;
static int64_t s_deadline_us;
static esp_timer_handle_t s_timer, s_retry;
static volatile bool s_ap_started;   // fallback AP was enabled; never cleared
static uint32_t s_backoff_ms = 5000;
static esp_reset_reason_t s_reason;

static void rst_store(uint32_t n)
{
    s_rst.magic = RST_MAGIC;
    s_rst.count = n;
    s_rst.check = ~n;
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

// ---- HTTP ----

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
    int64_t l = (s_deadline_us - esp_timer_get_time()) / 1000;
    return l < 0 ? 0 : l;
}

static esp_err_t version_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, "DESKCLOCK-S0 " VER);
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
    if (!s_ap_started && sta && esp_netif_get_ip_info(sta, &ii) == ESP_OK && ii.ip.addr) {
        snprintf(ip, sizeof ip, IPSTR, IP2STR(&ii.ip));
    }
    wifi_ap_record_t ap;
    int rssi = (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) ? ap.rssi : 0;

    // newlib "nano" printf (CONFIG_LIBC_NEWLIB_NANO_FORMAT) has no 64-bit formats: %lld shifts every
    // later argument and a %s then reads garbage (crashed the device on 2026-12-04). Use 32-bit only.
    char buf[640];
    snprintf(buf, sizeof buf,
        "{\"running\":\"%s\",\"running_state\":\"%s\",\"other\":\"%s\",\"other_valid\":%s,"
        "\"other_project\":\"%s\",\"other_version\":\"%s\","
        "\"reset_reason\":\"%s\",\"rtc_reset_count\":%u,\"uptime_s\":%lu,"
        "\"free_heap\":%u,\"min_free_heap\":%u,\"wifi_mode\":\"%s\",\"sta_ip\":\"%s\",\"rssi\":%d,"
        "\"timer_ms_left\":%lu}",
        run ? run->label : "", state_str(st), o ? o->label : "", ov ? "true" : "false",
        pn, pv, reason_str(s_reason), (unsigned)s_rst.count, (unsigned long)(esp_timer_get_time() / 1000000),
        (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(), wms, ip, rssi,
        (unsigned long)ms_left());
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t revert_post(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"reverting\":true}");
    xTaskCreate(restart_task, "rv", 4096, NULL, 5, NULL);
    return ESP_OK;
}

// Decimal or 0x hex digits only; no sign, space or octal. False on anything else.
static bool parse_num(const char *s, uint32_t *out)
{
    uint64_t v = 0;
    unsigned base = 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    if (!*s) return false;
    for (; *s; s++) {
        unsigned dgt;
        if (*s >= '0' && *s <= '9') dgt = *s - '0';
        else if (base == 16 && *s >= 'a' && *s <= 'f') dgt = *s - 'a' + 10;
        else if (base == 16 && *s >= 'A' && *s <= 'F') dgt = *s - 'A' + 10;
        else return false;
        v = v * base + dgt;
        if (v > 0xFFFFFFFFull) return false;
    }
    *out = (uint32_t)v;
    return true;
}

// lwIP accepts packets for any netif address on any interface, so the arrival side cannot
// be trusted: once the open fallback AP has ever been up, /flash is off (image holds the Wi-Fi password).
static esp_err_t flash_get(httpd_req_t *req)
{
    char q[64], a[16], b[16];
    uint32_t off, len;
    if (s_ap_started) return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "disabled");
    if (httpd_req_get_url_query_str(req, q, sizeof q) != ESP_OK ||
        httpd_query_key_value(q, "off", a, sizeof a) != ESP_OK ||
        httpd_query_key_value(q, "len", b, sizeof b) != ESP_OK ||
        !parse_num(a, &off) || !parse_num(b, &len) ||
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

static void start_http(void)
{
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 4608;
    c.lru_purge_enable = true;
    httpd_handle_t h;
    if (httpd_start(&h, &c) != ESP_OK) return;
    static const httpd_uri_t uris[] = {
        { .uri = "/version", .method = HTTP_GET,  .handler = version_get },
        { .uri = "/status",  .method = HTTP_GET,  .handler = status_get },
        { .uri = "/revert",  .method = HTTP_POST, .handler = revert_post },
        { .uri = "/flash",   .method = HTTP_GET,  .handler = flash_get },
    };
    for (size_t i = 0; i < sizeof uris / sizeof uris[0]; i++) httpd_register_uri_handler(h, &uris[i]);
}

// ---- Wi-Fi ----

static void wifi_ev(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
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

void app_main(void)
{
    s_reason = esp_reset_reason();
    if (s_rst.magic != RST_MAGIC || s_rst.check != ~s_rst.count) {
        rst_store(s_reason == ESP_RST_POWERON ? 0 : 1);
    } else if (s_reason == ESP_RST_POWERON) {
        rst_store(0);
    } else {
        rst_store(s_rst.count + 1);
    }
    if (s_rst.count >= RESET_LIMIT) {
        rst_store(0);
        revert_and_restart();   // does not return
    }

    s_deadline_us = esp_timer_get_time() + KEEP_WINDOW_US;
    const esp_timer_create_args_t ta = { .callback = timer_cb, .name = "fallback" };
    // No timer means no fall-back guarantee, so give up and restart.
    if (esp_timer_create(&ta, &s_timer) != ESP_OK || esp_timer_start_once(s_timer, KEEP_WINDOW_US) != ESP_OK) {
        revert_and_restart();
    }
    const esp_timer_create_args_t ra = { .callback = retry_cb, .name = "wifi_retry" };
    if (esp_timer_create(&ra, &s_retry) != ESP_OK) revert_and_restart();

    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_t *sta = esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(sta, "deskclock-s0");

    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&wc);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_ev, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_ev, NULL);

    wifi_config_t sc = { 0 };
    strlcpy((char *)sc.sta.ssid, WIFI_SSID, sizeof sc.sta.ssid);
    strlcpy((char *)sc.sta.password, WIFI_PASS, sizeof sc.sta.password);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &sc);
    esp_wifi_start();

    start_http();

    for (int i = 0; i < 60 && !s_got_ip; i++) vTaskDelay(pdMS_TO_TICKS(1000));
    if (!s_got_ip) {
        wifi_config_t ac = { 0 };
        strcpy((char *)ac.ap.ssid, "DeskClock-S0");
        ac.ap.ssid_len = strlen("DeskClock-S0");
        ac.ap.authmode = WIFI_AUTH_OPEN;
        ac.ap.max_connection = 4;
        ac.ap.channel = 1;
        s_ap_started = true;
        esp_wifi_set_mode(WIFI_MODE_APSTA);
        esp_wifi_set_config(WIFI_IF_AP, &ac);
    }
}
