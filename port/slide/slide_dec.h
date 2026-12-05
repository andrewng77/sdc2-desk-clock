// Photo and GIF decoders of the slideshow over a byte source (the read-only LittleFS file on the clock, a memory buffer in the
// fuzz tests). No framebuffer: a JPEG goes out as MCU rectangles, a GIF as rows of the frame (transparent runs skipped). Both
// check the picture is 240x240 and inside the panel before drawing anything, and treat any decoder error as "skip this file".
#pragma once
#include <stdint.h>
#include <stddef.h>

struct SlideSrc {
    int (*read)(void *ctx, uint32_t off, void *buf, uint32_t n);   // bytes read (0..n), < 0 error; never past size
    void *ctx;
    uint32_t size;
};
// Where pixels go: w x h RGB565 (host byte order) at (x, y). The clock passes TFT_eSPI::pushRect (which clips again).
typedef void (*SlideBlit)(int x, int y, int w, int h, const uint16_t *px);
typedef void (*SlideFill)(int x, int y, int w, int h, uint16_t color);   // black behind a disposed GIF frame

constexpr int SLIDE_PX = 240;
constexpr size_t SLIDE_JPEG_POOL = 3200;   // tjpgd work area for a baseline 240x240 4:2:0 file (measured); transient
size_t slideGifBytes();                    // sizeof the AnimatedGIF state (24 KB): the heap gate wants it

// Whole baseline JPEG, blocking (a few hundred ms). false: unsupported (progressive, other size) or corrupt: skip it.
bool slideJpegShow(const SlideSrc &src, void *pool, size_t poolSize, SlideBlit blit);

// GIF, one frame per slideGifStep, so the caller keeps serving requests between frames.
struct SlideGif;
// nullptr: out of memory, or not a plain 240x240 GIF (disposal 3 is found on the first frame, step returns -1).
SlideGif *slideGifOpen(const SlideSrc &src, SlideBlit blit, SlideFill fill);
// Draws the next frame. Returns the delay in ms to wait before the next step (>= 20), or 0 when the animation is over (the last
// frame was drawn: the caller shows it for lastDelayMs), -1 on error (stop at once).
int slideGifStep(SlideGif *g, int *lastDelayMs);
void slideGifClose(SlideGif *g);
