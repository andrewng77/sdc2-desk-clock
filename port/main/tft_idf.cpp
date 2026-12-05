// ESP-IDF display backend: the four TFT_eSPI primitives (sim/shim/TFT_eSPI.h) on esp_lcd, plus the panel bring-up the
// firmware's panel.cpp drives through init / writecommand / writedata, and the LEDC backlight (analogWrite).
// ST7789 on SPI2: SCLK 1, MOSI 2, DC 0, RST 3, no CS, backlight GPIO 5 (active LOW). No framebuffer: readPixel returns 0
// (every anti-aliased call in the firmware passes an explicit background colour). Pixels go out in DMA strips from one
// small buffer, one transfer at a time (the strip + semaphore approach of stage 1). Nothing here runs before init(), and
// every esp_lcd / LEDC error is caught: a dead panel leaves the clock running blind.
#include "TFT_eSPI.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define PIN_SCLK 1
#define PIN_MOSI 2
#define PIN_DC   0
#define PIN_RST  3
#define PIN_BL   5
#define STRIP_PX 2048   // pixels per DMA transfer: 4 KB

static esp_lcd_panel_io_handle_t io;
static SemaphoreHandle_t done;
static uint16_t *strip;
static bool ready, dead, lit, blOn;
static int duty = 255;               // analogWrite value for the backlight pin: 255 = pin high = off
static bool winPending;
static int cx0 = -1, cx1 = -1, cy0 = -1, cy1 = -1;      // CASET / RASET last sent
static int wx0, wx1, wy0, wy1;

static bool IRAM_ATTR trans_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *) {
    BaseType_t w = pdFALSE;
    xSemaphoreGiveFromISR(done, &w);
    return w == pdTRUE;
}

static void fail() { dead = true; }

// Backlight on LEDC, started with the first pixels (after the panel was initialised) so no garbage frame shows.
static void backlight() {
    if (!blOn) {
        ledc_timer_config_t lt = {};
        lt.speed_mode = LEDC_LOW_SPEED_MODE;
        lt.duty_resolution = LEDC_TIMER_8_BIT;
        lt.timer_num = LEDC_TIMER_0;
        lt.freq_hz = 5000;
        lt.clk_cfg = LEDC_AUTO_CLK;
        ledc_channel_config_t lc = {};
        lc.gpio_num = PIN_BL;
        lc.speed_mode = LEDC_LOW_SPEED_MODE;
        lc.channel = LEDC_CHANNEL_0;
        lc.intr_type = LEDC_INTR_DISABLE;
        lc.timer_sel = LEDC_TIMER_0;
        lc.duty = 255;
        if (ledc_timer_config(&lt) != ESP_OK || ledc_channel_config(&lc) != ESP_OK) return;
        blOn = true;
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, uint32_t(duty));
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

// panel.cpp: setBrightness(pct) -> analogWrite(5, 255 - pct * 255 / 100); the pin is active low, so the value goes to LEDC as is.
void analogWrite(uint8_t, int value) {
    duty = value < 0 ? 0 : value > 255 ? 255 : value;
    if (lit) backlight();
}

void TFT_eSPI::init(uint8_t) {
    if (ready || dead) return;
    gpio_config_t g = {};
    g.pin_bit_mask = (1ULL << PIN_BL) | (1ULL << PIN_RST);
    g.mode = GPIO_MODE_OUTPUT;
    if (gpio_config(&g) != ESP_OK) return fail();
    gpio_set_level(gpio_num_t(PIN_BL), 1);   // backlight off until the first pixels
    done = xSemaphoreCreateBinary();
    strip = static_cast<uint16_t *>(heap_caps_malloc(STRIP_PX * sizeof(uint16_t), MALLOC_CAP_DMA));
    if (!done || !strip) return fail();
    spi_bus_config_t bc = {};
    bc.mosi_io_num = PIN_MOSI;
    bc.miso_io_num = -1;
    bc.sclk_io_num = PIN_SCLK;
    bc.quadwp_io_num = -1;
    bc.quadhd_io_num = -1;
    bc.max_transfer_sz = STRIP_PX * int(sizeof(uint16_t));
    if (spi_bus_initialize(SPI2_HOST, &bc, SPI_DMA_CH_AUTO) != ESP_OK) return fail();
    esp_lcd_panel_io_spi_config_t ic = {};
    ic.cs_gpio_num = -1;
    ic.dc_gpio_num = PIN_DC;
    ic.spi_mode = 3;
    ic.pclk_hz = 40 * 1000 * 1000;
    ic.trans_queue_depth = 1;
    ic.on_color_trans_done = trans_done;
    ic.lcd_cmd_bits = 8;
    ic.lcd_param_bits = 8;
    if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &ic, &io) != ESP_OK) return fail();
    gpio_set_level(gpio_num_t(PIN_RST), 0);   // hardware reset; panel.cpp then sends SWRESET and its own settings
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(gpio_num_t(PIN_RST), 1);
    vTaskDelay(pdMS_TO_TICKS(120));
    ready = true;
}

// MADCTL is written by panel.cpp itself right after setRotation(0), so rotation has nothing to add.
void TFT_eSPI::setRotation(uint8_t) {}
void TFT_eSPI::writecommand(uint8_t c) { if (ready && !dead && esp_lcd_panel_io_tx_param(io, c, nullptr, 0) != ESP_OK) fail(); }
void TFT_eSPI::writedata(uint8_t d) { if (ready && !dead && esp_lcd_panel_io_tx_param(io, -1, &d, 1) != ESP_OK) fail(); }

uint16_t TFT_eSPI::readPixel(int32_t, int32_t) { return 0; }

void TFT_eSPI::setWindow(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    wx0 = x0; wy0 = y0; wx1 = x1; wy1 = y1;
    winPending = true;   // CASET / RASET / RAMWR go out with the first pixels
}

// One DMA transfer of the strip buffer; the first one after setWindow carries RAMWR, the rest continue the write.
static void flush_strip(size_t px) {
    if (!ready || dead) return;
    if (winPending) {
        const uint8_t c[4] = { uint8_t(wx0 >> 8), uint8_t(wx0), uint8_t(wx1 >> 8), uint8_t(wx1) };
        const uint8_t r[4] = { uint8_t(wy0 >> 8), uint8_t(wy0), uint8_t(wy1 >> 8), uint8_t(wy1) };
        if ((wx0 != cx0 || wx1 != cx1) && esp_lcd_panel_io_tx_param(io, 0x2A, c, 4) != ESP_OK) return fail();
        if ((wy0 != cy0 || wy1 != cy1) && esp_lcd_panel_io_tx_param(io, 0x2B, r, 4) != ESP_OK) return fail();
        cx0 = wx0; cx1 = wx1; cy0 = wy0; cy1 = wy1;
    }
    if (esp_lcd_panel_io_tx_color(io, winPending ? 0x2C : -1, strip, px * sizeof(uint16_t)) != ESP_OK ||
        xSemaphoreTake(done, pdMS_TO_TICKS(500)) != pdTRUE) return fail();
    winPending = false;
    if (!lit) { lit = true; backlight(); }
}

static inline uint16_t be(uint16_t v) { return uint16_t((v << 8) | (v >> 8)); }   // the panel takes big-endian pixels

void TFT_eSPI::pushBlock(uint16_t color, uint32_t n) {
    if (!ready || dead || !n) return;
    uint16_t v = be(color);
    for (size_t i = 0, m = n < STRIP_PX ? n : STRIP_PX; i < m; i++) strip[i] = v;   // filled once, sent as often as needed
    while (n && !dead) {
        size_t m = n < STRIP_PX ? n : STRIP_PX;
        flush_strip(m);
        n -= uint32_t(m);
    }
}

void TFT_eSPI::pushPixels(const uint16_t *data, uint32_t n) {
    while (n && ready && !dead) {
        size_t m = n < STRIP_PX ? n : STRIP_PX;
        for (size_t i = 0; i < m; i++) strip[i] = be(data[i]);
        flush_strip(m);
        data += m;
        n -= uint32_t(m);
    }
}
