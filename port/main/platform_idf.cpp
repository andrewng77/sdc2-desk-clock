// ESP-IDF backend of sim/shim/Arduino.cpp: time, random, heap, reset info, RTC memory (the C2 has none: a .noinit
// array), SNTP, and the raw-flash store the firmware's rawstore/store.cpp expects, emulated on NVS (see below).
#include "Arduino.h"
#include <time.h>
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_sntp.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "dc_pure.h"
#include "main_api.h"
#include "clock12.h"
#include "device.h"   // tokenBackupLoad / tokenBackupSave (patch 0022)
#include "device.h"   // tokenBackupLoad / tokenBackupSave (patch 0022)

HardwareSerial Serial;
EspClass ESP;

uint32_t micros() { return uint32_t(esp_timer_get_time()); }
uint32_t millis() { return uint32_t(esp_timer_get_time() / 1000); }
// The firmware task is watched by the task WDT (port_main.cpp); a legitimately long wait feeds it every second, so only a
// task that is stuck elsewhere (a semaphore, a queue, a loop) trips it.
void yield() { esp_task_wdt_reset(); }
void delay(uint32_t ms) {
    do {
        esp_task_wdt_reset();
        uint32_t n = ms > 1000 ? 1000 : ms;
        vTaskDelay(pdMS_TO_TICKS(n));
        ms -= n;
    } while (ms);
}

uint32_t EspClass::random() { return esp_random(); }
uint32_t EspClass::getFreeHeap() { return uint32_t(esp_get_free_heap_size()); }
uint32_t EspClass::getMaxFreeBlockSize() { return uint32_t(heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT)); }
uint32_t EspClass::getChipId() {
    uint8_t m[6] = {0};
    esp_efuse_mac_get_default(m);
    return uint32_t(m[3]) << 16 | uint32_t(m[4]) << 8 | m[5];   // like the ESP8266: last 3 bytes of the MAC
}
void EspClass::restart() { esp_restart(); }

// ---- reset info (the firmware's crash-loop guard reads ESP8266-style reason codes) ----
static rst_info resetInfo;
rst_info *EspClass::getResetInfoPtr() {
    resetInfo.reason = dc_rst_code(int(esp_reset_reason()));
    return &resetInfo;
}
String EspClass::getResetReason() {
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "Power on";
    case ESP_RST_BROWNOUT: return "Brownout";
    case ESP_RST_WDT: return "Hardware Watchdog";
    case ESP_RST_PANIC: return "Exception";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: return "Software Watchdog";
    case ESP_RST_SW: return "Software/System restart";
    case ESP_RST_DEEPSLEEP: return "Deep-Sleep Wake";
    case ESP_RST_EXT: return "External System";
    default: return "Unknown";
    }
}

// ---- RTC user memory: 192 words in plain .noinit DRAM. Survives panic / watchdog / software resets, not power loss
// (after power loss it holds garbage; every user checks its own magic number). ----
static const size_t RTC_WORDS = 192;
static __NOINIT_ATTR uint32_t rtcMem[RTC_WORDS];
bool EspClass::rtcUserMemoryRead(uint32_t slot, uint32_t *data, size_t size) {
    if (slot + (size + 3) / 4 > RTC_WORDS) return false;
    memcpy(data, rtcMem + slot, size);
    return true;
}
bool EspClass::rtcUserMemoryWrite(uint32_t slot, uint32_t *data, size_t size) {
    if (slot + (size + 3) / 4 > RTC_WORDS) return false;
    memcpy(rtcMem + slot, data, size);
    return true;
}

// ---- time: SNTP + the timezone from the settings (upstream calls this on every (re)connect) ----
// POSIX TZ with quoted names ("<+08>-8", what the host sends) is rewritten for newlib; too long or malformed input is passed through unchanged.
// (dc_tz_rewrite: dc_pure.cpp, host-tested)
// Upstream calls setenv("TZ", ...) directly (net.cpp, api.cpp); the linker wraps setenv so every TZ goes through the rewrite.
extern "C" int __real_setenv(const char *name, const char *value, int overwrite);
extern "C" int __wrap_setenv(const char *name, const char *value, int overwrite) {
    char z[64];
    if (name && value && !strcmp(name, "TZ") && dc_tz_rewrite(value, z, sizeof z)) value = z;
    return __real_setenv(name, value, overwrite);
}

void configTime(const char *tz, const char *server1, const char *) {
    if (tz) { setenv("TZ", tz, 1); tzset(); }
    static char host[40];
    strlcpy(host, server1 && *server1 ? server1 : "pool.ntp.org", sizeof host);
    if (esp_sntp_enabled()) esp_sntp_stop();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, host);
    esp_sntp_init();
}

// Called from the firmware task (port_main.cpp), not from main.c's 1 Hz tick: that tick is the safety net's heartbeat
// (sc_tick, the rescue AP, the crash counter, the kept write) and must not wait on lwIP. Driven by elapsed time rather
// than by a call count, because the firmware loop runs far faster than once a second.
// CONFIG_LWIP_SNTP_MAX_SERVERS is 1 and frozen with sdkconfig.defaults, so there is only one slot: that is why this
// rotates the slot instead of configuring several servers. What it covers: DNS that fails or is hijacked for ONE name,
// and one provider being unreachable or wrong. Without it, a clock with no computer sits on the boot screen for good --
// no time, no weather, no scenes.
// What it does NOT cover: a network that blocks outbound UDP/123. All three names are NTP on that port, so rotating
// between them cannot help; that would need a time source which is not NTP, e.g. the Date header of an HTTP response.
// No hard-coded IP: it could rot.
void dc_ntp_tick(void) {
    static const char *const names[] = {"pool.ntp.org", "time.google.com", "time.cloudflare.com"};
    static uint32_t last_ms, idx;
    static bool started;
    uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (!started) { started = true; last_ms = ms; return; }
    if (ms - last_ms < 120000) return;          // cheap check first: the clock-reading below is not free
    last_ms = ms;
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    if (t.tm_year >= 120) return;               // same test as upstream's LocalTime.synced (src/main.cpp)
    idx = (idx + 1) % 3;
    if (esp_sntp_enabled()) esp_sntp_stop();
    esp_sntp_setservername(0, names[idx]);
    esp_sntp_init();
}

// ---- the raw flash store, on NVS --------------------------------------------------------------------------------------
// store.cpp keeps two A/B record pairs in 4 KB flash sectors of the stock data area: settings at 0x3F6000/0x3F7000 and
// (unused here, the setup portal is gone) a Wi-Fi record at 0x3F8000/0x3F9000. This build never touches the stock raw
// flash: ESP.flashRead/Write/EraseSector act on blobs in NVS namespace "deskclock" (the logic, with its caps, is DcStore in
// dc_pure.cpp; the I/O table below is all that is device specific).
static nvs_handle_t h;
static bool hOpen;
static DcStore store;   // fw task only

static bool io_get(void *, const char *k, void *buf, size_t *n) { return nvs_get_blob(h, k, buf, n) == ESP_OK; }
static bool io_set(void *, const char *k, const void *buf, size_t n) { return nvs_set_blob(h, k, buf, n) == ESP_OK; }
static bool io_erase(void *, const char *k) { esp_err_t e = nvs_erase_key(h, k); return e == ESP_OK || e == ESP_ERR_NVS_NOT_FOUND; }
static bool io_commit(void *) { return nvs_commit(h) == ESP_OK; }
static const DcStoreIo io = {io_get, io_set, io_erase, io_commit};

static bool store_open() {
    if (hOpen) return true;
    if (!dc_nvs_ok() || nvs_open("deskclock", NVS_READWRITE, &h) != ESP_OK) return false;
    store.begin(&io, nullptr);
    hOpen = true;
    return true;
}

bool EspClass::flashRead(uint32_t addr, uint32_t *dst, size_t size) { return store_open() && store.read(addr, dst, size); }
bool EspClass::flashEraseSector(uint32_t sector) { return store_open() && store.eraseSector(sector); }
bool EspClass::flashWrite(uint32_t addr, const uint32_t *src, size_t size) { return store_open() && store.write(addr, src, size); }

// ---- the device token's second copy: NVS blob "token" (dc_token_load / dc_token_save, dc_pure.cpp, host-tested) ----
// Hooks for patch 0022's deviceBegin(), which runs in the fw task before web_idf.cpp sets tokenReady. Nothing here is reachable
// from /safety/*, and with NVS unavailable both hooks do nothing: the clock then behaves as before.
static bool token_load(char *out, size_t n) {
    char b[65];
    if (n < sizeof b || !store_open() || !dc_token_load(&io, nullptr, b)) return false;
    memcpy(out, b, sizeof b);
    return true;
}
static void token_save(const char *t) { if (store_open()) dc_token_save(&io, nullptr, t); }

// ---- 12 / 24 h display mode: NVS u8 "h12" in our own namespace (dc_h12_load / dc_h12_save, dc_pure.cpp, host-tested) ----
static bool u8_get(void *, const char *k, uint8_t *v) {
    nvs_handle_t x;
    if (!dc_nvs_ok() || nvs_open("deskclock", NVS_READONLY, &x) != ESP_OK) return false;
    bool ok = nvs_get_u8(x, k, v) == ESP_OK;
    nvs_close(x);
    return ok;
}
static bool u8_set(void *, const char *k, uint8_t v) {
    nvs_handle_t x;
    if (!dc_nvs_ok() || nvs_open("deskclock", NVS_READWRITE, &x) != ESP_OK) return false;
    bool ok = nvs_set_u8(x, k, v) == ESP_OK && nvs_commit(x) == ESP_OK;
    nvs_close(x);
    return ok;
}
static const DcU8Io u8io = {u8_get, u8_set};
static void h12_save(bool on) { dc_h12_save(&u8io, nullptr, on); }   // written only when the mode changed (clock12Set)

// fw task, before upstream's setup(): the stored mode (12 h when absent or NVS is unavailable), then changes are stored
void dc_token_begin() {
    tokenBackupLoad = token_load;
    tokenBackupSave = token_save;
}

void dc_clock12_begin() {
    clock12Set(dc_h12_load(&u8io, nullptr));
    clock12Saver = h12_save;
}

// the setup state: the rescue AP is up and the station has no IP (the AP lingers 60 s after the IP returns: not setup then)
bool dcSetupApUp() { return dc_ap_up() && !dc_sta_ip(); }
const char *dcSetupCode() { return dc_setup_code(); }
int dcJoinFail() { return (int)dc_join_fail(); }
