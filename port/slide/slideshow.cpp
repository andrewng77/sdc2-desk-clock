#include "slideshow.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <TFT_eSPI.h>
#include "device.h"
#include "fetch.h"
#include "net.h"
#include "screens.h"
#include "slide_fs.h"

extern TFT_eSPI tft;

// Everything here is plain data (no constructors): a run's memory (playlist, GIF state, JPEG pool) is heap that lives only
// while the run does.
enum : uint8_t { ST_OFF, ST_NEXT, ST_HOLD, ST_GIF };
static struct {
    SlideState pol;
    bool on;
    bool inited;
    uint32_t idleMs;
    uint8_t stage;
    SlideFs *fs;
    SlideGif *gif;
    int idx, fails;
    uint32_t runT0, itemT0, nextAt;
    bool lastFrame;
    char item[SLIDE_NAME_MAX];
} st = {};   // constant-initialised: no static constructor (the .init_array set stays as it was)

static void blit(int x, int y, int w, int h, const uint16_t *px) { tft.pushRect(x, y, w, h, px); }
static void fill(int x, int y, int w, int h, uint16_t c) { tft.fillRect(x, y, w, h, c); }
static bool due(uint32_t now, uint32_t at) { return int32_t(now - at) >= 0; }

static void init() {
    st.inited = true;
    st.on = true;
    st.idleMs = SLIDE_IDLE_MS;
}

static void endItem() {
    slideGifClose(st.gif);
    st.gif = nullptr;
    if (st.fs) slfsCloseItem(st.fs);
    st.item[0] = 0;
}

static void stopAll() {
    endItem();
    slfsClose(st.fs);
    st.fs = nullptr;
    st.stage = ST_OFF;
}

bool slideshowActive() { return st.stage != ST_OFF; }

bool slideshowSet(int on, uint32_t idleSec) {
    if (!st.inited) init();
    if (idleSec && (idleSec < 5 || idleSec > 86400)) return false;
    if (on >= 0) st.on = on != 0;
    if (idleSec) st.idleMs = idleSec * 1000u;
    return true;
}

String slideshowJson() {
    if (!st.inited) init();
    char b[96];
    snprintf(b, sizeof b, "{\"on\":%s,\"idle\":%u,\"active\":%s,\"item\":\"%s\"}", st.on ? "true" : "false", unsigned(st.idleMs / 1000),
             st.stage != ST_OFF ? "true" : "false", st.item);
    return b;
}

// Starts item i of the playlist. false: skipped (unsupported, corrupt, no memory): the caller moves on.
static bool beginItem(uint32_t now) {
    int i = st.idx++ % slfsCount(st.fs);
    SlideSrc src;
    SlideKind k = slfsKind(st.fs, i);
    if (!slfsOpenItem(st.fs, i, &src)) return false;
    uint32_t freeNow = ESP.getFreeHeap(), maxBlock = ESP.getMaxFreeBlockSize();
    if (k == SLIDE_JPEG) {
        if (!slideHeapOk(freeNow, maxBlock, SLIDE_JPEG_POOL, SLIDE_HEAP_FLOOR)) return false;
        void *pool = malloc(SLIDE_JPEG_POOL);
        if (!pool) return false;
        bool ok = slideJpegShow(src, pool, SLIDE_JPEG_POOL, blit);
        free(pool);
        if (!ok) return false;
        st.fails = 0;
        st.stage = ST_HOLD;
        st.nextAt = now + SLIDE_JPEG_MS;
    } else {
        if (!slideHeapOk(freeNow, maxBlock, uint32_t(slideGifBytes()), SLIDE_HEAP_FLOOR)) return false;
        st.gif = slideGifOpen(src, blit, fill);
        if (!st.gif) return false;
        tft.fillScreen(TFT_BLACK);
        st.stage = ST_GIF;
        st.lastFrame = false;
        st.itemT0 = st.nextAt = now;
    }
    strcpy(st.item, slfsName(st.fs, i));
    return true;
}

static bool finishRun(uint32_t now) {
    stopAll();
    slideFinished(st.pol, now);
    screensRedraw();
    return false;
}

bool slideshowTick(const Model &m, uint32_t now, const LocalTime &lt) {
    if (!st.inited) init();
    View v = m.view(now, lt);
    Info &in = infoState();
    bool eligible = lt.synced && v.screen == Screen::Clock && !v.night && !devicePairShowing(now) && !netSetupMode() &&
                    !in.messageOn(now) && !isAlert(in.alert(now));
    SlideIn si{now, st.on, st.idleMs, eligible, m.lastEventMs()};
    SlideAct a = slideDecide(st.pol, si);
    if (a == SLIDE_STOP) { stopAll(); screensRedraw(); return false; }
    if (a == SLIDE_START) {
        st.fs = slfsOpen();
        if (!st.fs) { slideFinished(st.pol, now); return false; }   // no photos: quiet, tried again after the next idle delay
        st.idx = st.fails = 0;
        st.runT0 = now;
        st.stage = ST_NEXT;
    }
    if (st.stage == ST_OFF) return false;

    if (st.stage == ST_NEXT) {
        if (!slideMoreItems(now - st.runT0)) return finishRun(now);
        if (!beginItem(now)) {
            endItem();
            if (++st.fails >= slfsCount(st.fs)) return finishRun(now);   // a whole pass without a single picture
        }
    } else if (st.stage == ST_HOLD) {
        if (due(now, st.nextAt)) { endItem(); st.stage = ST_NEXT; }
    } else if (st.stage == ST_GIF) {
        if (due(now, st.itemT0 + SLIDE_GIF_MAX_MS)) { endItem(); st.stage = ST_NEXT; }
        else if (due(now, st.nextAt)) {
            if (st.lastFrame) { endItem(); st.stage = ST_NEXT; }
            else {
                int last = 0, d = slideGifStep(st.gif, &last);
                if (d < 0) {   // not a plain GIF (or corrupt): on to the next one; a whole pass of those ends the run
                    endItem();
                    st.stage = ST_NEXT;
                    if (++st.fails >= slfsCount(st.fs)) return finishRun(now);
                } else {
                    st.fails = 0;
                    if (d == 0) { st.lastFrame = true; st.nextAt = now + uint32_t(last); }   // the last frame stays up its own delay
                    else st.nextAt = now + uint32_t(d);
                }
            }
        }
    }
    return true;
}
