// The part of the TFT_eSPI API the firmware uses, written from the library's documented behaviour (see
// tft_core.cpp for attribution). All drawing (rects, circles, smooth shapes, .vlw smooth fonts) is built on four
// backend primitives, so a new display backend only implements those:
//
//     setWindow(x0, y0, x1, y1)        set the RAM write window (inclusive)
//     pushBlock(color, n)              n pixels of one colour into the window, row by row
//     pushPixels(const uint16_t*, n)   n pixels of data into the window
//     readPixel(x, y)                  one pixel back (the simulator has a framebuffer; the device has none and returns 0:
//                                      every anti-aliased call in the firmware passes an explicit background colour)
//
// A push continues where the previous one stopped inside the window. tft_sim.cpp implements them on a 240x240 RGB565
// framebuffer (tft_idf.cpp on esp_lcd); TFT_eSprite implements them on a packed 4-bit palette buffer.
// A backend also supplies init / setRotation / writecommand / writedata (the panel bring-up in panel.cpp).
#pragma once
#include <Arduino.h>

#define TL_DATUM 0
#define TC_DATUM 1
#define TR_DATUM 2
#define ML_DATUM 3
#define MC_DATUM 4
#define MR_DATUM 5
#define BL_DATUM 6
#define BC_DATUM 7
#define BR_DATUM 8
#define L_BASELINE 9
#define C_BASELINE 10
#define R_BASELINE 11

#define TFT_BLACK 0x0000
#define TFT_WHITE 0xFFFF

class TFT_eSprite;

class TFT_eSPI {
    friend class TFT_eSprite;

  public:
    TFT_eSPI(int16_t w = 240, int16_t h = 240) : w_(w), h_(h) {}
    virtual ~TFT_eSPI() {}

    // ---- panel set-up: the simulated panel needs none of it ----
    void init(uint8_t = 0);          // backend: bring the panel up (never from a constructor)
    void setRotation(uint8_t);
    void writecommand(uint8_t);
    void writedata(uint8_t);

    virtual int16_t width() const { return w_; }
    virtual int16_t height() const { return h_; }
    virtual uint16_t readPixel(int32_t x, int32_t y);  // backend primitive; out of range: 0xFFFF

    // ---- shapes ----
    void drawPixel(int32_t x, int32_t y, uint32_t color);
    uint16_t drawPixel(int32_t x, int32_t y, uint32_t color, uint8_t alpha, uint32_t bg_color);  // blended
    void drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color);
    void drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color);
    void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
    void fillScreen(uint32_t color) { fillRect(0, 0, width(), height(), color); }
    // w x h RGB565 pixels (host byte order, row-major, w pixels per row) at (x, y), clipped to the screen: the slideshow's blit
    void pushRect(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *px);
    void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
    void fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color);
    void drawCircle(int32_t x, int32_t y, int32_t r, uint32_t color);
    void fillCircle(int32_t x, int32_t y, int32_t r, uint32_t color);
    // anti-aliased: bg_color 0x00FFFFFF = read the pixel under the edge
    void drawSmoothCircle(int32_t x, int32_t y, int32_t r, uint32_t fg_color, uint32_t bg_color = 0x00FFFFFF);
    void fillSmoothCircle(int32_t x, int32_t y, int32_t r, uint32_t color, uint32_t bg_color = 0x00FFFFFF);
    void fillSmoothRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color, uint32_t bg_color = 0x00FFFFFF);
    void drawWideLine(float ax, float ay, float bx, float by, float wd, uint32_t fg_color, uint32_t bg_color = 0x00FFFFFF);

    // ---- text (VLW4 smooth fonts only, see fonts_en.h; loadFont parses nothing and allocates nothing) ----
    void setTextColor(uint16_t fg, uint16_t bg, bool bgfill = false) { textcolor = fg; textbgcolor = bg; fillbg_ = bgfill; }
    void setTextDatum(uint8_t d) { textdatum = d; }
    void loadFont(const uint8_t *vlw);
    void unloadFont();
    int16_t textWidth(const String &s);
    int16_t drawString(const String &s, int32_t x, int32_t y);

  protected:
    virtual void setWindow(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
    virtual void pushBlock(uint16_t color, uint32_t n);
    virtual void pushPixels(const uint16_t *data, uint32_t n);
    virtual bool pixelsToWindow() const { return true; }  // false: pushPixels is not supported (sprites)

  private:
    struct Glyph { uint16_t unicode; uint8_t h, w, adv; int16_t dY; int8_t dX; uint32_t bitmap; };
    void fillCircleHelper(int32_t x0, int32_t y0, int32_t r, uint8_t corner, int32_t delta, uint32_t color);
    void drawSmoothRoundRect(int32_t x, int32_t y, int32_t r, int32_t ir, int32_t w, int32_t h, uint32_t fg, uint32_t bg);
    void drawWedgeLine(float ax, float ay, float bx, float by, float ar, float br, uint32_t fg, uint32_t bg);
    void drawGlyph(uint16_t code);
    bool findGlyph(uint16_t code, Glyph &g) const;
    uint8_t glyphAlpha(const Glyph &g, int32_t n) const;
    uint16_t decodeUTF8(uint8_t c);
    static uint16_t alphaPix(uint8_t alpha, uint16_t fg, uint16_t bg);

    int16_t w_, h_;
    uint16_t textcolor = 0xFFFF, textbgcolor = 0;
    bool fillbg_ = false;
    uint8_t textdatum = TL_DATUM;
    // loaded smooth font: pointers into the VLW4 array (flash) plus the header numbers
    const uint8_t *font_ = nullptr, *table_ = nullptr, *bitmapBase_ = nullptr;
    int glyphCount_ = 0;
    int ascent_ = 0, descent_ = 0, maxAscent_ = 0, maxDescent_ = 0, yAdvance_ = 0, spaceWidth_ = 0;
    int32_t cursor_x = 0, cursor_y = 0, bg_cursor_x = 0, last_cursor_x = 0;
    uint8_t decoderState = 0;
    uint16_t decoderBuffer = 0;
};

// 4-bit palette sprite (the firmware's off-screen mascot stage), packed two pixels per byte (even pixel = high
// nibble; 184 x 70 = 6,440 bytes). Colours given to the drawing calls are palette indices; readPixel() returns the
// palette colour; pushSprite() copies to the screen through the palette.
class TFT_eSprite : public TFT_eSPI {
  public:
    explicit TFT_eSprite(TFT_eSPI *tft) : tft_(tft) {}
    ~TFT_eSprite() { free(idx_); }
    TFT_eSprite(const TFT_eSprite &) = delete;
    TFT_eSprite &operator=(const TFT_eSprite &) = delete;
    void setColorDepth(int8_t bits) { bits_ = bits; }
    void *createSprite(int16_t w, int16_t h);
    void createPalette(uint16_t *colors, uint8_t n = 16);
    void fillSprite(uint32_t index) { fillRect(0, 0, width(), height(), index); }
    void pushSprite(int32_t x, int32_t y) { pushSprite(x, y, 0, 0, width(), height()); }
    bool pushSprite(int32_t tx, int32_t ty, int32_t sx, int32_t sy, int32_t sw, int32_t sh);
    int16_t width() const override { return sw_; }
    int16_t height() const override { return sh_; }
    uint16_t readPixel(int32_t x, int32_t y) override;

  protected:
    void setWindow(int32_t x0, int32_t y0, int32_t x1, int32_t y1) override;
    void pushBlock(uint16_t index, uint32_t n) override;
    void pushPixels(const uint16_t *, uint32_t) override {}  // sprites are only ever drawn into by index
    bool pixelsToWindow() const override { return false; }

  private:
    TFT_eSPI *tft_;
    int8_t bits_ = 16;
    int16_t sw_ = 0, sh_ = 0;
    uint8_t *idx_ = nullptr;    // packed 4-bit palette indices, (w*h+1)/2 bytes
    uint8_t getIdx(int32_t x, int32_t y) const { size_t n = size_t(y) * sw_ + x; return (n & 1) ? idx_[n >> 1] & 0x0F : idx_[n >> 1] >> 4; }
    void setIdx(int32_t x, int32_t y, uint8_t v) {
        size_t n = size_t(y) * sw_ + x;
        uint8_t &b = idx_[n >> 1];
        b = (n & 1) ? uint8_t((b & 0xF0) | v) : uint8_t((b & 0x0F) | (v << 4));
    }
    uint16_t map_[16] = {};
    int32_t x0_ = 0, y0_ = 0, x1_ = 0, y1_ = 0, cx_ = 0, cy_ = 0;
};
