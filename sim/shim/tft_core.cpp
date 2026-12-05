// Drawing on top of the four backend primitives (see TFT_eSPI.h). Behaviour follows TFT_eSPI 2.5.43 (Bodmer,
// BSD/MIT-style licence): the circle / round-rect / smooth-shape edge maths, wedge-line coverage, alpha blend and
// the .vlw smooth-font layout (datums, baselines, glyph advance, background fill) were adapted from that source
// so pixels match the real library; the code is reorganised around setWindow/pushBlock.
// Licence of the adapted parts: TFT_eSPI's license.txt (V2.5.43), copied to port/third_party/licenses/TFT_eSPI-license.txt:
// Copyright (c) 2023 Bodmer (FreeBSD licence); the circle/round-rect helpers descend from Adafruit_GFX, Copyright (c) 2012
// Adafruit Industries (BSD licence). Both require their notice in source and binary redistributions.
#include "TFT_eSPI.h"
#include <math.h>

static inline uint16_t fastBlend(uint8_t alpha, uint32_t fgc, uint32_t bgc) {
    uint32_t rxb = bgc & 0xF81F;  // 5-bit red and blue
    rxb += ((fgc & 0xF81F) - rxb) * (alpha >> 2) >> 6;
    uint32_t xgx = bgc & 0x07E0;  // 6-bit green
    xgx += ((fgc & 0x07E0) - xgx) * alpha >> 8;
    return (rxb & 0xF81F) | (xgx & 0x07E0);
}

uint16_t TFT_eSPI::alphaPix(uint8_t alpha, uint16_t fg, uint16_t bg) { return fastBlend(alpha, fg, bg); }

// Fractional part (8 bits) of the square root of num: the edge coverage of smooth shapes.
static uint8_t sqrt_fraction(uint32_t num) {
    if (num > 0x40000000) return 0;
    uint32_t bsh = 0x00004000, fpr = 0, osh = 0;
    while (num > bsh) { bsh <<= 2; osh++; }
    do {
        uint32_t bod = bsh + fpr;
        if (num >= bod) { num -= bod; fpr = bsh + bod; }
        num <<= 1;
    } while (bsh >>= 1);
    return uint8_t(fpr >> osh);
}

// ---------------- rectangles and pixels ----------------

void TFT_eSPI::fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > width()) w = width() - x;
    if (y + h > height()) h = height() - y;
    if (w < 1 || h < 1) return;
    setWindow(x, y, x + w - 1, y + h - 1);
    pushBlock(uint16_t(color), uint32_t(w) * uint32_t(h));
}

// Clipped like fillRect. Fully inside: one window, one push (the pixels are contiguous); partly outside: a window per visible row.
void TFT_eSPI::pushRect(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *px) {
    if (!px || w < 1 || h < 1 || x >= width() || y >= height() || x + w <= 0 || y + h <= 0) return;
    if (x >= 0 && y >= 0 && x + w <= width() && y + h <= height()) {
        setWindow(x, y, x + w - 1, y + h - 1);
        pushPixels(px, uint32_t(w) * uint32_t(h));
        return;
    }
    int32_t x0 = x < 0 ? 0 : x, x1 = x + w > width() ? width() : x + w;
    for (int32_t r = 0; r < h; r++) {
        if (y + r < 0) continue;
        if (y + r >= height()) break;
        setWindow(x0, y + r, x1 - 1, y + r);
        pushPixels(px + size_t(r) * size_t(w) + size_t(x0 - x), uint32_t(x1 - x0));
    }
}

void TFT_eSPI::drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color) { fillRect(x, y, w, 1, color); }
void TFT_eSPI::drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color) { fillRect(x, y, 1, h, color); }
void TFT_eSPI::drawPixel(int32_t x, int32_t y, uint32_t color) { fillRect(x, y, 1, 1, color); }

uint16_t TFT_eSPI::drawPixel(int32_t x, int32_t y, uint32_t color, uint8_t alpha, uint32_t bg_color) {
    if (bg_color == 0x00FFFFFF) bg_color = readPixel(x, y);
    uint16_t c = fastBlend(alpha, color, bg_color);
    drawPixel(x, y, c);
    return c;
}

void TFT_eSPI::drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    drawFastHLine(x, y, w, color);
    drawFastHLine(x, y + h - 1, w, color);
    drawFastVLine(x, y + 1, h - 2, color);
    drawFastVLine(x + w - 1, y + 1, h - 2, color);
}

// ---------------- circles (hard edge) ----------------

void TFT_eSPI::drawCircle(int32_t x0, int32_t y0, int32_t r, uint32_t color) {
    if (r <= 0) return;
    int32_t f = 1 - r, ddF_y = -2 * r, ddF_x = 1, xs = -1, xe = 0, len = 0;
    bool first = true;
    do {
        while (f < 0) { ++xe; f += (ddF_x += 2); }
        f += (ddF_y += 2);
        if (xe - xs > 1) {
            if (first) {
                len = 2 * (xe - xs) - 1;
                drawFastHLine(x0 - xe, y0 + r, len, color);
                drawFastHLine(x0 - xe, y0 - r, len, color);
                drawFastVLine(x0 + r, y0 - xe, len, color);
                drawFastVLine(x0 - r, y0 - xe, len, color);
                first = false;
            } else {
                len = xe - xs++;
                drawFastHLine(x0 - xe, y0 + r, len, color);
                drawFastHLine(x0 - xe, y0 - r, len, color);
                drawFastHLine(x0 + xs, y0 - r, len, color);
                drawFastHLine(x0 + xs, y0 + r, len, color);
                drawFastVLine(x0 + r, y0 + xs, len, color);
                drawFastVLine(x0 + r, y0 - xe, len, color);
                drawFastVLine(x0 - r, y0 - xe, len, color);
                drawFastVLine(x0 - r, y0 + xs, len, color);
            }
        } else {
            ++xs;
            drawPixel(x0 - xe, y0 + r, color);
            drawPixel(x0 - xe, y0 - r, color);
            drawPixel(x0 + xs, y0 - r, color);
            drawPixel(x0 + xs, y0 + r, color);
            drawPixel(x0 + r, y0 + xs, color);
            drawPixel(x0 + r, y0 - xe, color);
            drawPixel(x0 - r, y0 - xe, color);
            drawPixel(x0 - r, y0 + xs, color);
        }
        xs = xe;
    } while (xe < --r);
}

void TFT_eSPI::fillCircle(int32_t x0, int32_t y0, int32_t r, uint32_t color) {
    int32_t x = 0, dx = 1, dy = r + r, p = -(r >> 1);
    drawFastHLine(x0 - r, y0, dy + 1, color);
    while (x < r) {
        if (p >= 0) {
            drawFastHLine(x0 - x, y0 + r, dx, color);
            drawFastHLine(x0 - x, y0 - r, dx, color);
            dy -= 2;
            p -= dy;
            r--;
        }
        dx += 2;
        p += dx;
        x++;
        drawFastHLine(x0 - r, y0 + x, dy + 1, color);
        drawFastHLine(x0 - r, y0 - x, dy + 1, color);
    }
}

void TFT_eSPI::fillCircleHelper(int32_t x0, int32_t y0, int32_t r, uint8_t corner, int32_t delta, uint32_t color) {
    int32_t f = 1 - r, ddF_x = 1, ddF_y = -r - r, y = 0;
    delta++;
    while (y < r) {
        if (f >= 0) {
            if (corner & 0x1) drawFastHLine(x0 - y, y0 + r, y + y + delta, color);
            if (corner & 0x2) drawFastHLine(x0 - y, y0 - r, y + y + delta, color);
            r--;
            ddF_y += 2;
            f += ddF_y;
        }
        y++;
        ddF_x += 2;
        f += ddF_x;
        if (corner & 0x1) drawFastHLine(x0 - r, y0 + y, r + r + delta, color);
        if (corner & 0x2) drawFastHLine(x0 - r, y0 - y, r + r + delta, color);
    }
}

void TFT_eSPI::fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color) {
    fillRect(x, y + r, w, h - r - r, color);
    fillCircleHelper(x + r, y + h - r - 1, r, 1, w - r - r - 1, color);
    fillCircleHelper(x + r, y + r, r, 2, w - r - r - 1, color);
}

// ---------------- anti-aliased shapes ----------------

void TFT_eSPI::fillSmoothCircle(int32_t x, int32_t y, int32_t r, uint32_t color, uint32_t bg_color) {
    if (r <= 0) return;
    drawFastHLine(x - r, y, 2 * r + 1, color);
    int32_t xs = 1, cx = 0, r1 = r * r;
    r++;
    int32_t r2 = r * r;
    for (int32_t cy = r - 1; cy > 0; cy--) {
        int32_t dy2 = (r - cy) * (r - cy);
        for (cx = xs; cx < r; cx++) {
            int32_t hyp2 = (r - cx) * (r - cx) + dy2;
            if (hyp2 <= r1) break;
            if (hyp2 >= r2) continue;
            uint8_t alpha = uint8_t(~sqrt_fraction(uint32_t(hyp2)));
            if (alpha > 246) break;
            xs = cx;
            if (alpha < 9) continue;
            if (bg_color == 0x00FFFFFF) {  // background differs per quadrant: read each
                drawPixel(x + cx - r, y + cy - r, color, alpha, bg_color);
                drawPixel(x - cx + r, y + cy - r, color, alpha, bg_color);
                drawPixel(x - cx + r, y - cy + r, color, alpha, bg_color);
                drawPixel(x + cx - r, y - cy + r, color, alpha, bg_color);
            } else {
                uint16_t pcol = drawPixel(x + cx - r, y + cy - r, color, alpha, bg_color);
                drawPixel(x - cx + r, y + cy - r, pcol);
                drawPixel(x - cx + r, y - cy + r, pcol);
                drawPixel(x + cx - r, y - cy + r, pcol);
            }
        }
        drawFastHLine(x + cx - r, y + cy - r, 2 * (r - cx) + 1, color);
        drawFastHLine(x + cx - r, y - cy + r, 2 * (r - cx) + 1, color);
    }
}

void TFT_eSPI::fillSmoothRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color, uint32_t bg_color) {
    int32_t xs = 0, cx = 0;
    if (r < 0) r = 0;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    y += r;
    h -= 2 * r;
    fillRect(x, y, w, h, color);
    h--;
    x += r;
    w -= 2 * r + 1;
    int32_t r1 = r * r;
    r++;
    int32_t r2 = r * r;
    for (int32_t cy = r - 1; cy > 0; cy--) {
        int32_t dy2 = (r - cy) * (r - cy);
        for (cx = xs; cx < r; cx++) {
            int32_t hyp2 = (r - cx) * (r - cx) + dy2;
            if (hyp2 <= r1) break;
            if (hyp2 >= r2) continue;
            uint8_t alpha = uint8_t(~sqrt_fraction(uint32_t(hyp2)));
            if (alpha > 246) break;
            xs = cx;
            if (alpha < 9) continue;
            drawPixel(x + cx - r, y + cy - r, color, alpha, bg_color);
            drawPixel(x - cx + r + w, y + cy - r, color, alpha, bg_color);
            drawPixel(x - cx + r + w, y - cy + r + h, color, alpha, bg_color);
            drawPixel(x + cx - r, y - cy + r + h, color, alpha, bg_color);
        }
        drawFastHLine(x + cx - r, y + cy - r, 2 * (r - cx) + 1 + w, color);
        drawFastHLine(x + cx - r, y - cy + r + h, 2 * (r - cx) + 1 + w, color);
    }
}

void TFT_eSPI::drawSmoothCircle(int32_t x, int32_t y, int32_t r, uint32_t fg_color, uint32_t bg_color) {
    drawSmoothRoundRect(x - r, y - r, r, r - 1, 0, 0, fg_color, bg_color);  // a 3 px thick ring, all four quadrants
}

void TFT_eSPI::drawSmoothRoundRect(int32_t x, int32_t y, int32_t r, int32_t ir, int32_t w, int32_t h, uint32_t fg, uint32_t bg) {
    if (r < ir) std::swap(r, ir);
    if (r <= 0 || ir < 0) return;
    w -= 2 * r;
    h -= 2 * r;
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    x += r;
    y += r;
    uint16_t t = uint16_t(r - ir + 1);
    int32_t xs = 0, cx = 0, r2 = r * r;
    r++;
    int32_t r1 = r * r, r3 = ir * ir;
    ir--;
    int32_t r4 = ir * ir;
    uint8_t alpha = 0;
    for (int32_t cy = r - 1; cy > 0; cy--) {
        int32_t len = 0, lxst = 0, rxst = 0, dy2 = (r - cy) * (r - cy);
        while ((r - xs) * (r - xs) + dy2 >= r1) xs++;
        for (cx = xs; cx < r; cx++) {
            int32_t hyp = (r - cx) * (r - cx) + dy2;
            if (hyp > r2) alpha = uint8_t(~sqrt_fraction(uint32_t(hyp)));  // outer AA zone
            else if (hyp >= r3) { rxst = cx; len++; continue; }            // solid arc
            else {
                if (hyp <= r4) break;
                alpha = sqrt_fraction(uint32_t(hyp));                       // inner AA zone
            }
            if (alpha < 16) continue;
            if (bg == 0x00FFFFFF) {
                drawPixel(x + cx - r, y - cy + r + h, fg, alpha, bg);
                drawPixel(x + cx - r, y + cy - r, fg, alpha, bg);
                drawPixel(x - cx + r + w, y + cy - r, fg, alpha, bg);
                drawPixel(x - cx + r + w, y - cy + r + h, fg, alpha, bg);
            } else {
                uint16_t pcol = fastBlend(alpha, fg, bg);
                drawPixel(x + cx - r, y - cy + r + h, pcol);
                drawPixel(x + cx - r, y + cy - r, pcol);
                drawPixel(x - cx + r + w, y + cy - r, pcol);
                drawPixel(x - cx + r + w, y - cy + r + h, pcol);
            }
        }
        lxst = rxst - len + 1;
        drawFastHLine(x + lxst - r, y - cy + r + h, len, fg);
        drawFastHLine(x + lxst - r, y + cy - r, len, fg);
        drawFastHLine(x - rxst + r + w, y + cy - r, len, fg);
        drawFastHLine(x - rxst + r + w, y - cy + r + h, len, fg);
    }
    fillRect(x, y + r - t + h, w + 1, t, fg);
    fillRect(x - r + 1, y, t, h + 1, fg);
    fillRect(x, y - r + 1, w + 1, t, fg);
    fillRect(x + r - t + w, y, t, h + 1, fg);
}

void TFT_eSPI::drawWideLine(float ax, float ay, float bx, float by, float wd, uint32_t fg, uint32_t bg) {
    drawWedgeLine(ax, ay, bx, by, wd / 2.0f, wd / 2.0f, fg, bg);
}

// Coverage of every pixel in the bounding box from its distance to the (tapered) line, rounded ends.
void TFT_eSPI::drawWedgeLine(float ax, float ay, float bx, float by, float ar, float br, uint32_t fg, uint32_t bg) {
    const float lo = 1.0f / 32.0f, hi = 1.0f - lo;
    if (ar < 0.0f || br < 0.0f) return;
    if (fabsf(ax - bx) < 0.01f && fabsf(ay - by) < 0.01f) bx += 0.01f;
    int32_t x0 = int32_t(floorf(fminf(ax - ar, bx - br))), x1 = int32_t(ceilf(fmaxf(ax + ar, bx + br)));
    int32_t y0 = int32_t(floorf(fminf(ay - ar, by - br))), y1 = int32_t(ceilf(fmaxf(ay + ar, by + br)));
    x0 = std::max<int32_t>(x0, 0);
    y0 = std::max<int32_t>(y0, 0);
    x1 = std::min<int32_t>(x1, width() - 1);
    y1 = std::min<int32_t>(y1, height() - 1);
    float rdt = ar - br;
    ar += 0.5f;
    float bax = bx - ax, bay = by - ay;
    for (int32_t yp = y0; yp <= y1; yp++)
        for (int32_t xp = x0; xp <= x1; xp++) {
            float xpax = xp - ax, ypay = yp - ay;
            float h = fmaxf(fminf((xpax * bax + ypay * bay) / (bax * bax + bay * bay), 1.0f), 0.0f);
            float dx = xpax - bax * h, dy = ypay - bay * h;
            float alpha = ar - (sqrtf(dx * dx + dy * dy) + h * rdt);
            if (alpha <= lo) continue;
            if (alpha > hi) drawPixel(xp, yp, fg);
            else drawPixel(xp, yp, fg, uint8_t(alpha * 255.0f), bg);
        }
}

// ---------------- smooth fonts (VLW4, see fonts_en.h) ----------------
// A font is read in place: header (8 bytes), sorted glyph table (9 bytes each), 4-bit alpha bitmaps. loadFont()
// only picks up the header numbers, so calling it for every text() costs nothing and allocates nothing.

static const int VLW4_HDR = 8, VLW4_REC = 9;

void TFT_eSPI::loadFont(const uint8_t *vlw4) {
    if (!vlw4 || pgm_read_byte(vlw4) != 4) return;
    font_ = vlw4;
    glyphCount_ = pgm_read_byte(vlw4 + 1) | pgm_read_byte(vlw4 + 2) << 8;
    ascent_ = pgm_read_byte(vlw4 + 3);
    descent_ = pgm_read_byte(vlw4 + 4);
    maxAscent_ = ascent_;
    maxDescent_ = pgm_read_byte(vlw4 + 5);  // precomputed by the generator with the library's rule over the full font
    yAdvance_ = maxAscent_ + maxDescent_;
    spaceWidth_ = (ascent_ + descent_) * 2 / 7;
    table_ = vlw4 + VLW4_HDR;
    bitmapBase_ = table_ + glyphCount_ * VLW4_REC;
}

void TFT_eSPI::unloadFont() {
    font_ = table_ = bitmapBase_ = nullptr;
    glyphCount_ = 0;
}

bool TFT_eSPI::findGlyph(uint16_t code, Glyph &g) const {
    int lo = 0, hi = glyphCount_ - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const uint8_t *r = table_ + mid * VLW4_REC;
        uint16_t u = uint16_t(pgm_read_byte(r) | pgm_read_byte(r + 1) << 8);
        if (u == code) {
            g.unicode = u;
            g.w = pgm_read_byte(r + 2);
            g.h = pgm_read_byte(r + 3);
            g.adv = pgm_read_byte(r + 4);
            g.dX = int8_t(pgm_read_byte(r + 5));
            g.dY = int8_t(pgm_read_byte(r + 6));
            g.bitmap = pgm_read_byte(r + 7) | uint32_t(pgm_read_byte(r + 8)) << 8;
            return true;
        }
        if (u < code) lo = mid + 1;
        else hi = mid - 1;
    }
    return false;
}

uint8_t TFT_eSPI::glyphAlpha(const Glyph &g, int32_t n) const {
    uint8_t b = pgm_read_byte(bitmapBase_ + g.bitmap + (n >> 1));
    return uint8_t(((n & 1) ? b & 0x0F : b >> 4) * 17);
}

uint16_t TFT_eSPI::decodeUTF8(uint8_t c) {  // stateful, one byte at a time (used for widths)
    if ((c & 0x80) == 0) { decoderState = 0; return c; }
    if (decoderState == 0) {
        if ((c & 0xE0) == 0xC0) { decoderBuffer = uint16_t((c & 0x1F) << 6); decoderState = 1; return 0; }
        if ((c & 0xF0) == 0xE0) { decoderBuffer = uint16_t((c & 0x0F) << 12); decoderState = 2; return 0; }
    } else if (decoderState == 2) {
        decoderBuffer |= uint16_t((c & 0x3F) << 6);
        decoderState--;
        return 0;
    } else {
        decoderBuffer |= uint16_t(c & 0x3F);
        decoderState = 0;
        return decoderBuffer;
    }
    decoderState = 0;
    return c;
}

int16_t TFT_eSPI::textWidth(const String &s) {
    if (!font_) return 0;
    int32_t w = 0;
    const char *str = s.c_str();
    decoderState = 0;
    while (*str) {
        uint16_t u = decodeUTF8(uint8_t(*str++));
        if (!u) continue;
        if (u == 0x20) { w += spaceWidth_; continue; }
        Glyph g;
        if (!findGlyph(u, g)) { w += spaceWidth_ + 1; continue; }
        if (w == 0 && g.dX < 0) w -= g.dX;
        w += *str ? g.adv : g.dX + g.w;  // the last glyph counts its ink, not its advance
    }
    return int16_t(w);
}

void TFT_eSPI::drawGlyph(uint16_t code) {
    uint16_t fg = textcolor, bg = textbgcolor;
    if (last_cursor_x != cursor_x) { bg_cursor_x = cursor_x; last_cursor_x = cursor_x; }
    if (code == 0x20) {
        if (fillbg_) fillRect(bg_cursor_x, cursor_y, (cursor_x + spaceWidth_) - bg_cursor_x, yAdvance_, bg);
        cursor_x += spaceWidth_;
        bg_cursor_x = last_cursor_x = cursor_x;
        return;
    }
    if (code == '\n') { cursor_x = bg_cursor_x = last_cursor_x = 0; cursor_y += yAdvance_; return; }
    Glyph gl;
    if (!findGlyph(code, gl)) {  // not in the font: an empty box, as the library does
        drawRect(cursor_x, cursor_y + maxAscent_ - ascent_, spaceWidth_, ascent_, fg);
        cursor_x += spaceWidth_ + 1;
        bg_cursor_x = last_cursor_x = cursor_x;
        return;
    }
    const Glyph *g = &gl;
    if (cursor_x == 0) cursor_x -= g->dX;
    int32_t cy = cursor_y + maxAscent_ - g->dY, cx = cursor_x + g->dX, bx = 0;
    // Ink goes out as windows of whole rows (fillbg_) or runs of covered pixels, not pixel by pixel; the colours are
    // exactly those of the per-pixel version. Edge-clipped glyphs and sprites use the per-pixel path.
    bool fast = pixelsToWindow() && cx >= 0 && cy >= 0 && cx + g->w <= width() && cy + g->h <= height();
    uint16_t row[256];
    auto px = [&](int32_t n) -> int {  // colour of glyph pixel n, or -1 = leave the screen alone (transparent)
        uint8_t a = glyphAlpha(*g, n);
        if (a == 0xFF) return fg;
        return a ? alphaPix(a, fg, bg) : -1;
    };
    if (fillbg_) {  // background box around the glyph: above, left, right, below
        int32_t fw = (cursor_x + g->adv) - bg_cursor_x, fh;
        if (fw > 0) {
            fh = maxAscent_ - g->dY;
            if (fh > 0) fillRect(bg_cursor_x, cursor_y, fw, fh, bg);
        } else fw = 0;
        if (bg_cursor_x < cx) fillRect(bg_cursor_x, cy, cx - bg_cursor_x, g->h, bg);
        if (bg_cursor_x > cx) bx = bg_cursor_x - cx;
        if (cx + g->w < cursor_x + g->adv) fillRect(cx + g->w, cy, (cursor_x + g->adv) - (cx + g->w), g->h, bg);
        if (fast && bx < g->w && g->h > 0) {
            setWindow(cx + bx, cy, cx + g->w - 1, cy + g->h - 1);
            for (int32_t y = 0; y < g->h; y++) {
                for (int32_t x = bx; x < g->w; x++) {
                    int c = px(x + g->w * y);
                    row[x - bx] = uint16_t(c < 0 ? bg : c);
                }
                pushPixels(row, uint32_t(g->w - bx));
            }
        } else {
            for (int32_t y = 0; y < g->h; y++)
                for (int32_t x = 0; x < g->w; x++) {
                    int c = px(x + g->w * y);
                    if (c >= 0) drawPixel(x + cx, y + cy, uint32_t(c));
                    else if (x >= bx) drawPixel(x + cx, y + cy, bg);
                }
        }
        if (fw > 0) {
            fh = (cursor_y + yAdvance_) - (cy + g->h);
            if (fh > 0) fillRect(bg_cursor_x, cy + g->h, fw, fh, bg);
        }
    } else {  // no box: only the ink, anti-aliased against bg
        for (int32_t y = 0; y < g->h; y++) {
            int32_t x = 0;
            while (x < g->w) {
                int c = px(x + g->w * y);
                if (c < 0) { x++; continue; }
                if (!fast) { drawPixel(x + cx, y + cy, uint32_t(c)); x++; continue; }
                int32_t run = 0;  // a run of covered pixels in this row
                for (; x < g->w && (c = px(x + g->w * y)) >= 0; x++) row[run++] = uint16_t(c);
                setWindow(cx + x - run, cy + y, cx + x - 1, cy + y);
                pushPixels(row, uint32_t(run));
            }
        }
    }
    cursor_x += g->adv;
    bg_cursor_x = last_cursor_x = cursor_x;
}

int16_t TFT_eSPI::drawString(const String &s, int32_t poX, int32_t poY) {
    if (!font_) return 0;
    int16_t cwidth = textWidth(s);
    int32_t baseline = maxAscent_, cheight = yAdvance_;
    switch (textdatum) {
        case TC_DATUM: poX -= cwidth / 2; break;
        case TR_DATUM: poX -= cwidth; break;
        case ML_DATUM: poY -= cheight / 2; break;
        case MC_DATUM: poX -= cwidth / 2; poY -= cheight / 2; break;
        case MR_DATUM: poX -= cwidth; poY -= cheight / 2; break;
        case BL_DATUM: poY -= cheight; break;
        case BC_DATUM: poX -= cwidth / 2; poY -= cheight; break;
        case BR_DATUM: poX -= cwidth; poY -= cheight; break;
        case L_BASELINE: poY -= baseline; break;
        case C_BASELINE: poX -= cwidth / 2; poY -= baseline; break;
        case R_BASELINE: poX -= cwidth; poY -= baseline; break;
    }
    cursor_x = poX;
    cursor_y = poY;
    const uint8_t *b = reinterpret_cast<const uint8_t *>(s.c_str());
    size_t len = s.length();
    for (size_t n = 0; n < len;) {  // UTF-8 -> code point, 1-3 byte sequences like the library
        uint16_t c = b[n++], rem = uint16_t(len - n + 1);
        if ((c & 0xE0) == 0xC0 && rem > 1) c = uint16_t(((c & 0x1F) << 6) | (b[n++] & 0x3F));
        else if ((c & 0xF0) == 0xE0 && rem > 2) { c = uint16_t(((c & 0x0F) << 12) | ((b[n] & 0x3F) << 6) | (b[n + 1] & 0x3F)); n += 2; }
        drawGlyph(c);
    }
    return cwidth;
}

// ---------------- palette sprite ----------------

void *TFT_eSprite::createSprite(int16_t w, int16_t h) {
    free(idx_);
    sw_ = w;
    sh_ = h;
    idx_ = static_cast<uint8_t *>(calloc((size_t(w) * h + 1) / 2, 1));
    if (!idx_) sw_ = sh_ = 0;
    return idx_;
}

void TFT_eSprite::createPalette(uint16_t *colors, uint8_t n) {
    for (uint8_t i = 0; i < 16; i++) map_[i] = i < n ? colors[i] : 0;
}

void TFT_eSprite::setWindow(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    x0_ = x0; y0_ = y0; x1_ = x1; y1_ = y1;
    cx_ = x0; cy_ = y0;
}

void TFT_eSprite::pushBlock(uint16_t index, uint32_t n) {
    while (n--) {
        if (cy_ > y1_) return;
        if (cx_ >= 0 && cx_ < sw_ && cy_ >= 0 && cy_ < sh_) setIdx(cx_, cy_, uint8_t(index & 0x0F));
        if (++cx_ > x1_) { cx_ = x0_; cy_++; }
    }
}

uint16_t TFT_eSprite::readPixel(int32_t x, int32_t y) {
    if (!idx_ || x < 0 || y < 0 || x >= sw_ || y >= sh_) return 0xFFFF;
    return map_[getIdx(x, y)];
}

bool TFT_eSprite::pushSprite(int32_t tx, int32_t ty, int32_t sx, int32_t sy, int32_t sw, int32_t sh) {
    if (!idx_) return false;
    if (sx < 0) { sw += sx; tx -= sx; sx = 0; }  // crop the source to the sprite, then the destination to the screen
    if (sy < 0) { sh += sy; ty -= sy; sy = 0; }
    if (sx + sw > sw_) sw = sw_ - sx;
    if (sy + sh > sh_) sh = sh_ - sy;
    if (tx < 0) { sx -= tx; sw += tx; tx = 0; }
    if (ty < 0) { sy -= ty; sh += ty; ty = 0; }
    if (tx + sw > tft_->width()) sw = tft_->width() - tx;
    if (ty + sh > tft_->height()) sh = tft_->height() - ty;
    if (sw > 240) sw = 240;  // the screen is 240 wide; keeps the row buffer on the stack
    if (sw < 1 || sh < 1) return false;
    tft_->setWindow(tx, ty, tx + sw - 1, ty + sh - 1);
    uint16_t row[240];
    for (int32_t y = 0; y < sh; y++) {
        for (int32_t x = 0; x < sw; x++) row[x] = map_[getIdx(sx + x, sy + y)];
        tft_->pushPixels(row, uint32_t(sw));
    }
    return true;
}
