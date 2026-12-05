// DeskClock stage 1: stage 0 plus an ST7789 test pattern (screen task starts last).
// Stage 0 notes follow. Probe firmware. Writes nothing to flash except otadata (OTA calls).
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
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/ledc.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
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

// Screen state (see the Screen section)
enum { LCD_OFF, LCD_OK, LCD_ERR };
enum { SC_MODE, SC_MIRSWAP };
typedef struct { uint8_t kind; int8_t a, b; } scr_req_t;   // MIRSWAP: a = mirror bits (b0 x, b1 y) or -1, b = swap or -1

static volatile int s_lcd_state = LCD_OFF;
static volatile int s_lcd_err;
static volatile bool s_inv = true, s_mx, s_my, s_swap;
static volatile uint32_t s_lcd_heap;   // free heap after first frame
static QueueHandle_t s_scq;            // NULL until the screen task is started
static SemaphoreHandle_t s_dma_done;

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
    return httpd_resp_sendstr(req, "DESKCLOCK-S1 " VER);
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

    // newlib "nano" printf (CONFIG_LIBC_NEWLIB_NANO_FORMAT) has no 64-bit formats (ll length modifier): it shifts every
    // later argument and a %s then reads garbage (crashed the device on 2026-12-04). Use 32-bit only.
    char lcd[16] = "off";
    if (s_lcd_state == LCD_OK) strcpy(lcd, "ok");
    else if (s_lcd_state == LCD_ERR) snprintf(lcd, sizeof lcd, "err:%d", s_lcd_err);

    char buf[800];
    snprintf(buf, sizeof buf,
        "{\"running\":\"%s\",\"running_state\":\"%s\",\"other\":\"%s\",\"other_valid\":%s,"
        "\"other_project\":\"%s\",\"other_version\":\"%s\","
        "\"reset_reason\":\"%s\",\"rtc_reset_count\":%u,\"uptime_s\":%lu,"
        "\"free_heap\":%u,\"min_free_heap\":%u,\"wifi_mode\":\"%s\",\"sta_ip\":\"%s\",\"rssi\":%d,"
        "\"timer_ms_left\":%lu,\"lcd\":\"%s\",\"lcd_heap\":%u,\"invert\":%s,\"mirror_x\":%s,\"mirror_y\":%s,\"swap\":%s}",
        run ? run->label : "", state_str(st), o ? o->label : "", ov ? "true" : "false",
        pn, pv, reason_str(s_reason), (unsigned)s_rst.count, (unsigned long)(esp_timer_get_time() / 1000000),
        (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(), wms, ip, rssi,
        (unsigned long)ms_left(), lcd, (unsigned)s_lcd_heap, s_inv ? "true" : "false", s_mx ? "true" : "false",
        s_my ? "true" : "false", s_swap ? "true" : "false");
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


// ---- Screen (ST7789 240x240, own low-priority task; every esp_lcd/LEDC error is caught, none aborts) ----

#define LCD_W      240
#define LCD_H      240
#define LCD_STRIP  16                 // rows per DMA strip: 240*16*2 = 7680 bytes
#define PIN_SCLK   1
#define PIN_MOSI   2
#define PIN_DC     0
#define PIN_RST    3
#define PIN_BL     5                  // active LOW
#define BL_DUTY    154                // of 256, ~60%, inverted output

static void lcd_fail(esp_err_t e)
{
    if (s_lcd_state != LCD_ERR) {
        s_lcd_err = (int)e;
        s_lcd_state = LCD_ERR;
    }
}

static bool IRAM_ATTR color_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *ev, void *ctx)
{
    BaseType_t w = pdFALSE;
    xSemaphoreGiveFromISR(s_dma_done, &w);
    return w == pdTRUE;
}

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
    return (uint16_t)((v << 8) | (v >> 8));   // panel takes big-endian pixels
}

static uint16_t pattern_px(int x, int y)
{
    static const uint8_t bar[8][3] = {
        {255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0},
        {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {0, 0, 0},
    };
    if (x < 2 || y < 2 || x >= LCD_W - 2 || y >= LCD_H - 2) return rgb565(255, 255, 255);
    if (x >= 6 && x < 28 && y >= 6 && y < 28) return rgb565(0, 0, 0);   // orientation square
    if (y >= 208) {
        uint8_t g = (uint8_t)((x / 15) * 17);   // 16 grey levels
        return rgb565(g, g, g);
    }
    const uint8_t *c = bar[x / 30];
    return rgb565(c[0], c[1], c[2]);
}

static void draw_mode(esp_lcd_panel_handle_t p, uint16_t *buf, int mode)
{
    static const uint8_t solid[4][3] = { {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255} };
    for (int y0 = 0; y0 < LCD_H; y0 += LCD_STRIP) {
        for (int y = 0; y < LCD_STRIP; y++) {
            for (int x = 0; x < LCD_W; x++) {
                buf[y * LCD_W + x] = mode == 0 ? pattern_px(x, y0 + y)
                                               : rgb565(solid[mode - 1][0], solid[mode - 1][1], solid[mode - 1][2]);
            }
        }
        esp_err_t e = esp_lcd_panel_draw_bitmap(p, 0, y0, LCD_W, y0 + LCD_STRIP, buf);
        if (e != ESP_OK) { lcd_fail(e); return; }
        if (xSemaphoreTake(s_dma_done, pdMS_TO_TICKS(500)) != pdTRUE) { lcd_fail(ESP_ERR_TIMEOUT); return; }
    }
}

static void screen_task(void *arg)
{
    esp_err_t e;
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_handle_t panel = NULL;
    uint16_t *buf = NULL;

    // Backlight pin high = off, before anything else touches the panel.
    const gpio_config_t bl = { .pin_bit_mask = 1ULL << PIN_BL, .mode = GPIO_MODE_OUTPUT };
    if ((e = gpio_config(&bl)) != ESP_OK) goto fail;
    if ((e = gpio_set_level(PIN_BL, 1)) != ESP_OK) goto fail;

    s_dma_done = xSemaphoreCreateBinary();
    buf = heap_caps_malloc(LCD_W * LCD_STRIP * sizeof(uint16_t), MALLOC_CAP_DMA);
    if (!s_dma_done || !buf) { e = ESP_ERR_NO_MEM; goto fail; }

    const spi_bus_config_t bc = {
        .sclk_io_num = PIN_SCLK, .mosi_io_num = PIN_MOSI, .miso_io_num = -1,
        .quadwp_io_num = -1, .quadhd_io_num = -1,
        .max_transfer_sz = LCD_W * LCD_STRIP * sizeof(uint16_t),
    };
    if ((e = spi_bus_initialize(SPI2_HOST, &bc, SPI_DMA_CH_AUTO)) != ESP_OK) goto fail;

    const esp_lcd_panel_io_spi_config_t ic = {
        .dc_gpio_num = PIN_DC, .cs_gpio_num = -1, .pclk_hz = 40 * 1000 * 1000,
        .lcd_cmd_bits = 8, .lcd_param_bits = 8, .spi_mode = 3, .trans_queue_depth = 1,
        .on_color_trans_done = color_done,
    };
    if ((e = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &ic, &io)) != ESP_OK) goto fail;

    const esp_lcd_panel_dev_config_t pc = {
        .reset_gpio_num = PIN_RST, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB, .bits_per_pixel = 16,
    };
    if ((e = esp_lcd_new_panel_st7789(io, &pc, &panel)) != ESP_OK) goto fail;
    if ((e = esp_lcd_panel_reset(panel)) != ESP_OK) goto fail;
    if ((e = esp_lcd_panel_init(panel)) != ESP_OK) goto fail;
    if ((e = esp_lcd_panel_invert_color(panel, s_inv)) != ESP_OK) goto fail;

    draw_mode(panel, buf, 0);
    if (s_lcd_state == LCD_ERR) goto stop;
    if ((e = esp_lcd_panel_disp_on_off(panel, true)) != ESP_OK) goto fail;

    // Backlight on only now: LEDC with inverted output, duty = brightness.
    const ledc_timer_config_t lt = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_8_BIT, .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK,
    };
    if ((e = ledc_timer_config(&lt)) != ESP_OK) goto fail;
    const ledc_channel_config_t lc = {
        .gpio_num = PIN_BL, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE, .timer_sel = LEDC_TIMER_0, .duty = BL_DUTY, .hpoint = 0,
        .flags.output_invert = 1,
    };
    if ((e = ledc_channel_config(&lc)) != ESP_OK) goto fail;

    s_lcd_heap = (uint32_t)esp_get_free_heap_size();
    s_lcd_state = LCD_OK;

    int mode = 0;
    for (;;) {
        scr_req_t r;
        if (xQueueReceive(s_scq, &r, portMAX_DELAY) != pdTRUE || s_lcd_state != LCD_OK) continue;
        if (r.kind == SC_MIRSWAP) {
            bool mx = r.a >= 0 ? (r.a & 1) : s_mx, my = r.a >= 0 ? (r.a & 2) != 0 : s_my;
            bool sw = r.b >= 0 ? r.b != 0 : s_swap;
            if ((e = esp_lcd_panel_swap_xy(panel, sw)) != ESP_OK || (e = esp_lcd_panel_mirror(panel, mx, my)) != ESP_OK) {
                lcd_fail(e);
                continue;
            }
            s_mx = mx; s_my = my; s_swap = sw;
            draw_mode(panel, buf, mode);
        } else if (r.a == 5) {
            bool inv = !s_inv;
            if ((e = esp_lcd_panel_invert_color(panel, inv)) != ESP_OK) { lcd_fail(e); continue; }
            s_inv = inv;
        } else if (r.a >= 0 && r.a <= 4) {
            mode = r.a;
            draw_mode(panel, buf, mode);
        }
    }
fail:
    lcd_fail(e);
stop:
    vTaskDelete(NULL);   // backlight stays off (pin high); Wi-Fi, /status and /revert are unaffected
}

static esp_err_t screen_post(httpd_req_t *req)
{
    char q[48], a[8];
    scr_req_t r = { .kind = SC_MODE, .a = -1, .b = -1 };
    uint32_t n;
    bool ok = httpd_req_get_url_query_str(req, q, sizeof q) == ESP_OK;
    if (ok && httpd_query_key_value(q, "mode", a, sizeof a) == ESP_OK) {
        ok = parse_num(a, &n) && n <= 5;
        r.a = (int8_t)n;
    } else if (ok) {
        r.kind = SC_MIRSWAP;
        bool any = false;
        if (httpd_query_key_value(q, "mirror", a, sizeof a) == ESP_OK) {
            ok = parse_num(a, &n) && n <= 3;
            r.a = (int8_t)n;
            any = true;
        }
        if (ok && httpd_query_key_value(q, "swap", a, sizeof a) == ESP_OK) {
            ok = parse_num(a, &n) && n <= 1;
            r.b = (int8_t)n;
            any = true;
        }
        ok = ok && any;
    }
    if (!ok) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "mode=0..5 or mirror=0..3&swap=0|1");
    if (!s_scq || xQueueSend(s_scq, &r, 0) != pdTRUE) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "screen busy");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"queued\":true}");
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
        { .uri = "/screen",  .method = HTTP_POST, .handler = screen_post },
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

    // Screen last: nothing above waits on it. Queue first so /screen can post as soon as the task is up.
    s_scq = xQueueCreate(4, sizeof(scr_req_t));
    if (s_scq && xTaskCreate(screen_task, "screen", 4096, NULL, 2, NULL) != pdPASS) lcd_fail(ESP_ERR_NO_MEM);
}
