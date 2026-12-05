#include "slide_dec.h"
#include <new>
#include <string.h>
#include "tjpgd.h"
#include "AnimatedGIF.h"

// ---------------- JPEG ----------------
struct JpegCtx { const SlideSrc *src; uint32_t pos; SlideBlit blit; };

static size_t jin(JDEC *jd, uint8_t *buf, size_t n) {
    JpegCtx *c = static_cast<JpegCtx *>(jd->device);
    uint32_t left = c->src->size > c->pos ? c->src->size - c->pos : 0;
    if (n > left) n = left;
    if (!buf) { c->pos += uint32_t(n); return n; }   // skip forward (APP0, EXIF, comments)
    int r = n ? c->src->read(c->src->ctx, c->pos, buf, uint32_t(n)) : 0;
    if (r < 0) return 0;
    c->pos += uint32_t(r);
    return size_t(r);
}

static int jout(JDEC *jd, void *bitmap, JRECT *r) {
    if (r->right >= SLIDE_PX || r->bottom >= SLIDE_PX || r->right < r->left || r->bottom < r->top) return 0;
    static_cast<JpegCtx *>(jd->device)->blit(r->left, r->top, r->right - r->left + 1, r->bottom - r->top + 1, static_cast<const uint16_t *>(bitmap));
    return 1;
}

bool slideJpegShow(const SlideSrc &src, void *pool, size_t poolSize, SlideBlit blit) {
    JpegCtx c{&src, 0, blit};
    JDEC jd;
    if (jd_prepare(&jd, jin, pool, poolSize, &c) != JDR_OK) return false;
    if (jd.width != SLIDE_PX || jd.height != SLIDE_PX) return false;
    return jd_decomp(&jd, jout, 0) == JDR_OK;
}

// ---------------- GIF ----------------
// AnimatedGIF in RAW mode hands over the indexed rows of each frame rectangle; the canvas is the screen itself. A frame that
// disposes to background (2) is cleared to black before the next one is drawn; "restore previous" (3) needs a canvas copy
// the clock does not have, so such a file is skipped.
struct SlideGif {
    AnimatedGIF g;
    SlideSrc src;
    SlideBlit blit;
    SlideFill fill;
    bool bad;
    uint8_t prevDisp;
    int px, py, pw, ph;      // rectangle of the previous frame
    uint16_t line[SLIDE_PX];
};

size_t slideGifBytes() { return sizeof(SlideGif); }

// the "file name" handed to open() is the state itself: the callback gets it back and returns it as the handle
static void *gopen(const char *name, int32_t *size) {
    SlideGif *s = const_cast<SlideGif *>(reinterpret_cast<const SlideGif *>(name));
    *size = int32_t(s->src.size);
    return s;
}
static void gclose(void *) {}
static int32_t gread(GIFFILE *f, uint8_t *b, int32_t n) {
    SlideGif *s = static_cast<SlideGif *>(f->fHandle);
    if (n < 0 || f->iPos < 0 || f->iPos >= f->iSize) return 0;
    if (n > f->iSize - f->iPos) n = f->iSize - f->iPos;
    int r = s->src.read(s->src.ctx, uint32_t(f->iPos), b, uint32_t(n));
    if (r <= 0) return 0;
    f->iPos += r;
    return r;
}
static int32_t gseek(GIFFILE *f, int32_t pos) {
    if (pos < 0) pos = 0;
    if (pos > f->iSize) pos = f->iSize;
    f->iPos = pos;
    return pos;
}

static void gdraw(GIFDRAW *d) {
    SlideGif *s = static_cast<SlideGif *>(d->pUser);
    if (s->bad) return;
    int w = d->iWidth, x0 = d->iX, y = d->iY + d->y;
    if (d->ucDisposalMethod == 3 || w < 1 || x0 < 0 || x0 + w > SLIDE_PX || d->iY < 0 || d->iY + d->iHeight > SLIDE_PX || y < 0 || y >= SLIDE_PX) {
        s->bad = true;
        return;
    }
    if (d->y == 0) {   // first row of a frame: dispose of the previous one
        if (s->prevDisp == 2 && s->pw > 0) s->fill(s->px, s->py, s->pw, s->ph, 0);
        s->prevDisp = d->ucDisposalMethod;
        s->px = x0; s->py = d->iY; s->pw = w; s->ph = d->iHeight;
    }
    bool tr = d->ucHasTransparency;
    for (int i = 0; i < w;) {
        if (tr && d->pPixels[i] == d->ucTransparent) { i++; continue; }
        int j = i;
        while (j < w && !(tr && d->pPixels[j] == d->ucTransparent)) { s->line[j - i] = d->pPalette[d->pPixels[j]]; j++; }
        s->blit(x0 + i, y, j - i, 1, s->line);
        i = j;
    }
}

SlideGif *slideGifOpen(const SlideSrc &src, SlideBlit blit, SlideFill fill) {
    SlideGif *s = new (std::nothrow) SlideGif;
    if (!s) return nullptr;
    s->src = src; s->blit = blit; s->fill = fill; s->bad = false; s->prevDisp = 0; s->pw = s->ph = 0;
    s->g.begin(GIF_PALETTE_RGB565_LE);
    if (!s->g.open(reinterpret_cast<const char *>(s), gopen, gclose, gread, gseek, gdraw) || s->g.getCanvasWidth() != SLIDE_PX ||
        s->g.getCanvasHeight() != SLIDE_PX) {
        s->g.close();
        delete s;
        return nullptr;
    }
    s->g.setDrawType(GIF_DRAW_RAW);
    return s;
}

int slideGifStep(SlideGif *s, int *lastDelayMs) {
    int d = 0;
    int more = s->g.playFrame(false, &d, s);
    if (s->bad || s->g.getLastError() != GIF_SUCCESS) return -1;
    if (d < 20) d = d <= 0 ? 100 : 20;   // 0 / tiny delays: browsers use 100 ms
    if (d < 20) d = 20;
    if (!more) { *lastDelayMs = d; return 0; }
    return d;
}

void slideGifClose(SlideGif *s) {
    if (!s) return;
    s->g.close();
    delete s;
}
