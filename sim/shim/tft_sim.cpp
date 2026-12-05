// Simulator display backend: the four TFT_eSPI primitives on a 240x240 RGB565 framebuffer that the viewer serves.
#include "TFT_eSPI.h"

static uint16_t fb[240 * 240];
static int32_t wx0, wy0, wx1, wy1, cx, cy;  // write window and cursor inside it

const uint16_t *sim_framebuffer() { return fb; }

// The simulated panel needs no bring-up.
void TFT_eSPI::init(uint8_t) {}
void TFT_eSPI::setRotation(uint8_t) {}
void TFT_eSPI::writecommand(uint8_t) {}
void TFT_eSPI::writedata(uint8_t) {}

void TFT_eSPI::setWindow(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    wx0 = x0; wy0 = y0; wx1 = x1; wy1 = y1;
    cx = x0; cy = y0;
}

void TFT_eSPI::pushBlock(uint16_t color, uint32_t n) {
    while (n--) {
        if (cy > wy1) return;
        if (cx >= 0 && cx < 240 && cy >= 0 && cy < 240) fb[cy * 240 + cx] = color;
        if (++cx > wx1) { cx = wx0; cy++; }
    }
}

void TFT_eSPI::pushPixels(const uint16_t *data, uint32_t n) {
    while (n--) {
        if (cy > wy1) return;
        if (cx >= 0 && cx < 240 && cy >= 0 && cy < 240) fb[cy * 240 + cx] = *data;
        data++;
        if (++cx > wx1) { cx = wx0; cy++; }
    }
}

uint16_t TFT_eSPI::readPixel(int32_t x, int32_t y) {
    return x < 0 || y < 0 || x >= 240 || y >= 240 ? 0xFFFF : fb[y * 240 + x];
}
