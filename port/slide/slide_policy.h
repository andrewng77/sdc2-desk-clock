// Idle photo/GIF slideshow, the pure part (no Arduino, no flash, no drawing): when to start and stop, which files play in which
// order, and the stock firmware's photo_config.json. Unit-tested on the host (port/test/test_slide_policy).
#pragma once
#include <stddef.h>
#include <stdint.h>

constexpr uint32_t SLIDE_IDLE_MS = 10u * 60000u;   // default: clock face quiet this long before a slideshow
constexpr uint32_t SLIDE_TOTAL_MS = 60000;         // a run keeps starting items until this has passed
constexpr uint32_t SLIDE_JPEG_MS = 8000;           // each photo
constexpr uint32_t SLIDE_GIF_MAX_MS = 15000;       // each GIF: one loop, at most this
constexpr size_t SLIDE_MAX_ITEMS = 8;             // photos in a playlist
constexpr size_t SLIDE_SCAN_MAX = 16;             // files of /photo looked at (the stock firmware keeps 4)
constexpr size_t SLIDE_NAME_MAX = 32;              // file name incl. the NUL; longer names are skipped

// ---- when ----
struct SlideState {
    uint32_t idleSince = 0;   // the clock face has been quiet since (ms)
    uint32_t lastEvent = 0;   // Model::lastEventMs() last seen
    bool active = false;
};
struct SlideIn {
    uint32_t now;
    bool on;              // setting
    uint32_t idleMs;      // setting
    bool eligible;        // clock face showing by day, nothing pinned/alerting/pairing, no Claude session at work
    uint32_t eventMs;     // Model::lastEventMs()
};
enum SlideAct { SLIDE_NONE, SLIDE_START, SLIDE_STOP };
// Called every loop. START: begin a run (the caller then runs it and calls slideFinished when it is over). STOP: interrupt
// the run in progress (an event, or the face is no longer eligible, or the setting went off). Anything that is not "quiet clock
// face" restarts the idle timer, so a run never starts less than idleMs after the last disturbance.
SlideAct slideDecide(SlideState &s, const SlideIn &in);
inline void slideFinished(SlideState &s, uint32_t now) { s.active = false; s.idleSince = now; }

// ---- which ----
struct SlideCfg {                 // /photo_config.json: {"name":true|false,...}
    char name[SLIDE_MAX_ITEMS][SLIDE_NAME_MAX];
    bool on[SLIDE_MAX_ITEMS];
    size_t n = 0;
    bool bad = false;             // present but unparsable: fail closed (nothing plays)
};
// json == nullptr: no file, every photo plays. Entries beyond SLIDE_MAX_ITEMS or with long names are ignored (= enabled).
void slideCfgParse(SlideCfg &c, const char *json, size_t len);
// A file the config does not mention counts as enabled; only an explicit false switches it off.
bool slideEnabled(const SlideCfg &c, const char *name);
enum SlideKind { SLIDE_NONE_KIND = 0, SLIDE_JPEG, SLIDE_GIF };
SlideKind slideKindOf(const char *name);   // by extension, case-insensitive: .jpg .jpeg .gif
// Keeps the files that are photos and enabled, in the order given (the directory order). out[i] = index into names; returns the count.
size_t slidePlaylist(const char (*names)[SLIDE_NAME_MAX], size_t n, const SlideCfg &c, uint8_t *out, size_t outMax);
// Does a run go on to another item? elapsed since the run began.
inline bool slideMoreItems(uint32_t elapsedMs) { return elapsedMs < SLIDE_TOTAL_MS; }
// Memory gate before the GIF state (or any transient block) is allocated: the largest free block must hold it with some slack
// and the heap must stay above floor afterwards.
inline bool slideHeapOk(uint32_t freeNow, uint32_t maxBlock, uint32_t need, uint32_t floor) {
    return maxBlock >= need + 1024 && freeNow >= need + floor;
}
constexpr uint32_t SLIDE_HEAP_FLOOR = 30000;
