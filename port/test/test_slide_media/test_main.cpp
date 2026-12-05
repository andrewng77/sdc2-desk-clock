// Slideshow media (port/slide/slide_fs.cpp, slide_dec.cpp + the vendored lfs / tjpgd / AnimatedGIF, built as on the clock: lfs
// LFS_READONLY): a LittleFS image of generated test pictures (port/test/slide_fixtures/make.sh, mklfs without READONLY), the
// read-only block device, decoders on good, unsupported, truncated and corrupted files (ASan + UBSan abort on any report).
#include <unity.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <string>
#include <vector>
#include "slide_fs.h"
#include "TFT_eSPI.h"
const uint16_t *sim_framebuffer();

// ---- the partition backend of the test: a memory copy of the image, reads only (the same 4 functions as the clock's) ----
static std::vector<uint8_t> img;
bool slidePartOpen(void) { return !img.empty(); }
uint32_t slidePartSize(void) { return uint32_t(img.size()); }
bool slidePartRead(uint32_t off, void *buf, uint32_t n) {
    if (off > img.size() || n > img.size() - off) return false;
    memcpy(buf, img.data() + off, n);
    return true;
}
// what the clock's Arduino shim provides to the sources under test
uint32_t millis() { return 0; }
void delay(uint32_t) {}   // AnimatedGIF waits in playFrame(sync=true) only; the slideshow never asks

static std::string fix;
static std::vector<uint8_t> slurp(const std::string &p) {
    std::vector<uint8_t> v;
    FILE *f = fopen(p.c_str(), "rb");
    if (!f) return v;
    uint8_t b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n);
    fclose(f);
    return v;
}
static uint32_t sum(const std::vector<uint8_t> &v) { uint32_t h = 2166136261u; for (uint8_t c : v) h = (h ^ c) * 16777619u; return h; }

// ---- a 240x240 shadow screen with a sink that insists on in-bounds rectangles ----
static uint16_t shadow[240 * 240];
static bool touched[240 * 240];
static int blits, outOfBounds;
static void clearShadow() { memset(shadow, 0, sizeof shadow); memset(touched, 0, sizeof touched); blits = outOfBounds = 0; }
static void blit(int x, int y, int w, int h, const uint16_t *px) {
    blits++;
    if (x < 0 || y < 0 || w < 1 || h < 1 || x + w > 240 || y + h > 240) { outOfBounds++; return; }
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) { shadow[(y + j) * 240 + x + i] = px[j * w + i]; touched[(y + j) * 240 + x + i] = true; }
}
static void fillBlack(int x, int y, int w, int h, uint16_t c) {
    blits++;
    if (x < 0 || y < 0 || w < 1 || h < 1 || x + w > 240 || y + h > 240) { outOfBounds++; return; }
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) { shadow[(y + j) * 240 + x + i] = c; touched[(y + j) * 240 + x + i] = true; }
}
static int covered() { int n = 0; for (bool t : touched) n += t; return n; }

// ---- sources: a file of the image through the read-only fs, or a memory buffer (fuzz) ----
struct MemSrc { const std::vector<uint8_t> *d; };
static int memRead(void *ctx, uint32_t off, void *buf, uint32_t n) {
    const std::vector<uint8_t> &d = *static_cast<MemSrc *>(ctx)->d;
    if (off >= d.size()) return 0;
    if (n > d.size() - off) n = uint32_t(d.size() - off);
    memcpy(buf, d.data() + off, n);
    return int(n);
}
static bool jpeg(const SlideSrc &s) {
    void *pool = malloc(SLIDE_JPEG_POOL);   // exactly the device's pool, so ASan sees any overrun
    bool ok = slideJpegShow(s, pool, SLIDE_JPEG_POOL, blit);
    free(pool);
    return ok;
}
// plays a GIF to its end (or 400 frames); returns frames drawn, -1 when it could not open, -2 when a step failed
static int gif(const SlideSrc &s, int maxFrames = 400) {
    SlideGif *g = slideGifOpen(s, blit, fillBlack);
    if (!g) return -1;
    int frames = 0, last = 0;
    for (; frames < maxFrames; frames++) {
        int d = slideGifStep(g, &last);
        if (d < 0) { slideGifClose(g); return -2; }
        if (d == 0) { frames++; break; }
        TEST_ASSERT_TRUE(d >= 20);
    }
    slideGifClose(g);
    return frames;
}
static int idxOf(SlideFs *f, const char *name) {
    for (int i = 0; i < slfsCount(f); i++) if (!strcmp(slfsName(f, i), name)) return i;
    return -1;
}

void setUp() { clearShadow(); }
void tearDown() {}

void test_mount_lists_the_enabled_photos_in_directory_order() {
    SlideFs *f = slfsOpen();
    TEST_ASSERT_NOT_NULL(f);
    const char *want[] = {"a_pattern.jpg", "b_spaceman.gif", "c_like.gif", "d_progressive.jpg", "f_unlisted.jpg", "g_wrongsize.jpg", "h_dispose3.gif", "i_small.gif"};
    TEST_ASSERT_EQUAL(8, slfsCount(f));            // e_disabled.jpg is false in photo_config.json; f_unlisted.jpg is not in it: enabled
    for (int i = 0; i < 8; i++) TEST_ASSERT_EQUAL_STRING(want[i], slfsName(f, i));
    TEST_ASSERT_EQUAL(SLIDE_JPEG, slfsKind(f, 0));
    TEST_ASSERT_EQUAL(SLIDE_GIF, slfsKind(f, 1));
    slfsClose(f);
}

void test_the_block_device_refuses_every_write_and_erase() {
    int before = slfsWriteAttempts();
    TEST_ASSERT_NOT_EQUAL(0, slfsDevProg(nullptr, 3, 0, "xxxx", 4));
    TEST_ASSERT_NOT_EQUAL(0, slfsDevErase(nullptr, 3));
    TEST_ASSERT_EQUAL(before + 2, slfsWriteAttempts());
    // a whole run (mount, list, open every file, decode, unmount) attempts no write and leaves the image byte for byte as it was
    uint32_t h0 = sum(img);
    int w0 = slfsWriteAttempts();
    SlideFs *f = slfsOpen();
    TEST_ASSERT_NOT_NULL(f);
    for (int i = 0; i < slfsCount(f); i++) {
        SlideSrc s;
        TEST_ASSERT_TRUE(slfsOpenItem(f, i, &s));
        if (slfsKind(f, i) == SLIDE_JPEG) jpeg(s); else gif(s);
    }
    slfsClose(f);
    TEST_ASSERT_EQUAL(w0, slfsWriteAttempts());
    TEST_ASSERT_EQUAL_UINT32(h0, sum(img));
}

void test_baseline_jpeg_covers_the_screen_with_the_right_colours() {
    SlideFs *f = slfsOpen();
    SlideSrc s;
    TEST_ASSERT_TRUE(slfsOpenItem(f, idxOf(f, "a_pattern.jpg"), &s));
    TEST_ASSERT_TRUE(jpeg(s));
    TEST_ASSERT_EQUAL(0, outOfBounds);
    TEST_ASSERT_EQUAL(240 * 240, covered());
    auto px = [](int x, int y) { return shadow[y * 240 + x]; };
    auto r = [&](int x, int y) { return (px(x, y) >> 11) & 31; };
    auto g = [&](int x, int y) { return (px(x, y) >> 5) & 63; };
    auto b = [&](int x, int y) { return px(x, y) & 31; };
    TEST_ASSERT_TRUE(r(30, 10) > 26 && g(30, 10) < 12 && b(30, 10) < 6);       // red bar, top left
    TEST_ASSERT_TRUE(g(90, 10) > 50 && r(90, 10) < 8 && b(90, 10) < 8);        // green
    TEST_ASSERT_TRUE(b(150, 10) > 26 && r(150, 10) < 6);                       // blue
    TEST_ASSERT_TRUE(r(210, 10) > 26 && g(210, 10) > 50 && b(210, 10) < 8);    // yellow, top right: not mirrored
    TEST_ASSERT_TRUE(r(20, 80) > 28 && g(20, 80) > 58 && b(20, 80) > 28);      // the white triangle at the left
    slfsClose(f);
}

void test_unsupported_pictures_are_skipped_before_anything_is_drawn() {
    SlideFs *f = slfsOpen();
    SlideSrc s;
    TEST_ASSERT_TRUE(slfsOpenItem(f, idxOf(f, "d_progressive.jpg"), &s));
    TEST_ASSERT_FALSE(jpeg(s));
    TEST_ASSERT_EQUAL(0, blits);
    TEST_ASSERT_TRUE(slfsOpenItem(f, idxOf(f, "g_wrongsize.jpg"), &s));
    TEST_ASSERT_FALSE(jpeg(s));
    TEST_ASSERT_EQUAL(0, blits);                                               // 320x240: refused after the header
    TEST_ASSERT_TRUE(slfsOpenItem(f, idxOf(f, "i_small.gif"), &s));
    TEST_ASSERT_EQUAL(-1, gif(s));                                             // 100x100 canvas
    TEST_ASSERT_TRUE(slfsOpenItem(f, idxOf(f, "h_dispose3.gif"), &s));
    TEST_ASSERT_EQUAL(-2, gif(s));                                             // "restore previous" needs a canvas: skipped
    TEST_ASSERT_EQUAL(0, outOfBounds);
    slfsClose(f);
}

void test_gif_disposal_2_frames_play_in_order() {
    SlideFs *f = slfsOpen();
    SlideSrc s;
    TEST_ASSERT_TRUE(slfsOpenItem(f, idxOf(f, "b_spaceman.gif"), &s));
    SlideGif *g = slideGifOpen(s, blit, fillBlack);
    TEST_ASSERT_NOT_NULL(g);
    int last = 0, frames = 0, d;
    for (; frames < 6; frames++) {
        clearShadow();
        d = slideGifStep(g, &last);
        TEST_ASSERT_TRUE(d >= 20 || d == 0);
        TEST_ASSERT_EQUAL(240 * 240, covered());                               // every frame is self-contained and full
        int lo = 999, hi = -1;                                                 // the orange ball on row 120: where red is high
        for (int x = 0; x < 240; x++) if (((shadow[120 * 240 + x] >> 11) & 31) >= 28) { if (x < lo) lo = x; hi = x; }
        if (frames > 0 && frames < 5) TEST_ASSERT_INT_WITHIN(3, 30 + frames * 36, (lo + hi) / 2);   // it moves 36 px a frame, left to right (the first and last are cut by the edges)
        if (d == 0) { frames++; break; }
    }
    TEST_ASSERT_EQUAL(6, frames);
    TEST_ASSERT_EQUAL(300, last);                                              // 30 cs
    slideGifClose(g);
    slfsClose(f);
}

void test_gif_transparent_frames_leave_the_background_alone() {
    SlideFs *f = slfsOpen();
    SlideSrc s;
    TEST_ASSERT_TRUE(slfsOpenItem(f, idxOf(f, "c_like.gif"), &s));
    int n = gif(s);
    TEST_ASSERT_EQUAL(5, n);
    TEST_ASSERT_EQUAL(0, outOfBounds);
    TEST_ASSERT_EQUAL(240 * 240, covered());
    auto r = [&](int x, int y) { return (shadow[y * 240 + x] >> 11) & 31; };
    auto g = [&](int x, int y) { return (shadow[y * 240 + x] >> 5) & 63; };
    TEST_ASSERT_TRUE(r(150, 140) > 26 && g(150, 140) < 12);                    // the grown red circle of the last frame
    TEST_ASSERT_TRUE(r(20, 80) > 28 && g(20, 80) > 58);                        // the white triangle of frame 0 is still there
    TEST_ASSERT_TRUE(g(30, 200) > 0 && r(30, 200) < 4);                        // untouched green gradient (not cleared, not red)
    slfsClose(f);
}

void test_pushrect_clips_to_the_panel() {
    TFT_eSPI t;
    static uint16_t px[300 * 10];
    for (auto &p : px) p = 0x1234;
    t.fillScreen(0);
    t.pushRect(-20, -3, 300, 10, px);                  // off every side: only the part on the panel is drawn, nothing outside
    t.pushRect(230, 235, 40, 40, px);
    t.pushRect(500, 0, 5, 5, px);
    t.pushRect(0, 0, 0, 5, px);
    t.pushRect(0, 0, 5, 5, nullptr);
    const uint16_t *fb = sim_framebuffer();
    TEST_ASSERT_EQUAL_HEX16(0x1234, fb[0]);
    TEST_ASSERT_EQUAL_HEX16(0x1234, fb[6 * 240 + 239]);
    TEST_ASSERT_EQUAL_HEX16(0, fb[7 * 240 + 100]);     // row 7 is past the 7 visible rows (-3..6)
    TEST_ASSERT_EQUAL_HEX16(0x1234, fb[239 * 240 + 239]);
    TEST_ASSERT_EQUAL_HEX16(0, fb[239 * 240 + 229]);
}

// ---- fuzz: a fixed seed, truncated and corrupted copies of every fixture file ----
#ifndef FUZZ_JPEG
#define FUZZ_JPEG 400     // rounds per file (a long soak: -DFUZZ_JPEG=20000 -DFUZZ_GIF=10000 -DSEED=n in the flags file)
#define FUZZ_GIF 300
#endif
#ifndef SEED
#define SEED 12345
#endif
static uint32_t rng = SEED;
static uint32_t rnd() { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

static void fuzzFile(const char *name, bool isGif, int rounds) {
    std::vector<uint8_t> orig = slurp(fix + "/root/photo/" + name);
    TEST_ASSERT_TRUE_MESSAGE(orig.size() > 100, name);
    for (int r = 0; r < rounds; r++) {
        std::vector<uint8_t> d = orig;
        switch (r % 4) {
            case 0: d.resize(rnd() % (d.size() + 1)); break;                                   // truncated anywhere (also to 0)
            case 1: d.resize(rnd() % 700); break;                                              // cut inside the headers
            case 2: for (int k = 0, n = 1 + int(rnd() % 8); k < n && !d.empty(); k++) d[rnd() % d.size()] ^= uint8_t(1u << (rnd() % 8)); break;   // bit flips
            default: for (int k = 0; k < 6 && d.size() > 40; k++) d[rnd() % 40] = uint8_t(rnd()); break;                                   // header bytes
        }
        MemSrc m{&d};
        SlideSrc s{memRead, &m, uint32_t(d.size())};
        clearShadow();
        if (isGif) gif(s, 60); else jpeg(s);
        TEST_ASSERT_EQUAL_MESSAGE(0, outOfBounds, name);
    }
}

void test_decoders_survive_truncated_and_corrupt_files() {
    alarm(900);
    for (const char *n : {"a_pattern.jpg", "f_unlisted.jpg", "d_progressive.jpg", "g_wrongsize.jpg"}) fuzzFile(n, false, FUZZ_JPEG);
    for (const char *n : {"b_spaceman.gif", "c_like.gif", "h_dispose3.gif", "i_small.gif"}) fuzzFile(n, true, FUZZ_GIF);
    alarm(0);
}

void test_the_filesystem_survives_a_corrupted_image() {
    alarm(900);
    std::vector<uint8_t> good = img;
    for (int r = 0; r < 300; r++) {
        img = good;
        for (int k = 0, n = 1 + int(rnd() % 10); k < n; k++) img[rnd() % (96 * 4096)] ^= uint8_t(1u << (rnd() % 8));   // inside the used blocks
        if (r % 10 == 0) img.resize(rnd() % img.size());                                                              // and a short partition
        SlideFs *f = slfsOpen();
        if (!f) continue;
        for (int i = 0; i < slfsCount(f); i++) {
            SlideSrc s;
            if (!slfsOpenItem(f, i, &s)) continue;
            clearShadow();
            if (slfsKind(f, i) == SLIDE_JPEG) jpeg(s); else gif(s, 30);
            TEST_ASSERT_EQUAL(0, outOfBounds);
        }
        slfsClose(f);
    }
    img = good;
    alarm(0);
}

void test_no_partition_or_no_photos_means_off() {
    std::vector<uint8_t> good = img;
    img.clear();
    TEST_ASSERT_NULL(slfsOpen());                                  // no partition
    img.assign(4096 * 10, 0xFF);
    TEST_ASSERT_NULL(slfsOpen());                                  // erased flash: no LittleFS
    img.assign(4096 * 10, 0);
    TEST_ASSERT_NULL(slfsOpen());
    img = good;
    SlideFs *f = slfsOpen();
    TEST_ASSERT_NOT_NULL(f);
    slfsClose(f);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);   // a sanitizer abort must not eat the results so far
    const char *e = getenv("SLIDE_FIX");
    UNITY_BEGIN();
    if (!e) { printf("SLIDE_FIX unset (ImageMagick missing?): slideshow media tests skipped\n"); return UNITY_END(); }
    fix = e;
    img = slurp(fix + "/photos.img");
    TEST_ASSERT_TRUE(img.size() == 0x270000);
    RUN_TEST(test_mount_lists_the_enabled_photos_in_directory_order);
    RUN_TEST(test_the_block_device_refuses_every_write_and_erase);
    RUN_TEST(test_baseline_jpeg_covers_the_screen_with_the_right_colours);
    RUN_TEST(test_unsupported_pictures_are_skipped_before_anything_is_drawn);
    RUN_TEST(test_gif_disposal_2_frames_play_in_order);
    RUN_TEST(test_gif_transparent_frames_leave_the_background_alone);
    RUN_TEST(test_pushrect_clips_to_the_panel);
    RUN_TEST(test_decoders_survive_truncated_and_corrupt_files);
    RUN_TEST(test_the_filesystem_survives_a_corrupted_image);
    RUN_TEST(test_no_partition_or_no_photos_means_off);
    return UNITY_END();
}
