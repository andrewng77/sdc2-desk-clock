// Arduino core on the PC: time, reset info, RTC user memory and the 4 MB flash image (a file in the state dir).
// The flash image has NOR semantics (erase -> 0xFF, write only clears bits) so a store bug shows up here too.
#include "Arduino.h"
#include <errno.h>
#include <fcntl.h>
#include <random>
#include <unistd.h>

HardwareSerial Serial;
EspClass ESP;
int sim_backlight_duty = 0;

const char *sim_state_dir();  // main.cpp: $SIM_STATE or ./state (created on first use)

static timespec t0 = [] { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t; }();

// SIM_DATE=YYYY-MM-DD[THH:MM] (sim only, for screenshots of dated scenery): time() answers as if the clock's LOCAL date/time at start were
// that (default 12:00), then runs on in real time. Interposes libc's time(); the port never has this.
extern "C" time_t time(time_t *out) {
    timespec n;
    clock_gettime(CLOCK_REALTIME, &n);
    static const char *sd = getenv("SIM_DATE");
    static time_t start = n.tv_sec;
    time_t r = n.tv_sec;
    int y, mo, d, h = 12, mi = 0;
    if (sd && sscanf(sd, "%d-%d-%dT%d:%d", &y, &mo, &d, &h, &mi) >= 3) {
        tm t = {};
        t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi; t.tm_isdst = -1;
        r = mktime(&t) + (n.tv_sec - start);  // the zone is the one the clock has set by now (TZ)
    }
    if (out) *out = r;
    return r;
}

uint32_t micros() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint32_t((t.tv_sec - t0.tv_sec) * 1000000ull + (t.tv_nsec - t0.tv_nsec) / 1000);
}
// SIM_UPTIME_MS=<ms> (sim only): millis() starts there, as if the clock had already been running that long, so the
// one-hour "no host" window and the 30-minute bored window can be screenshot in seconds. The port never has this.
uint32_t millis() {
    static const uint32_t upMs = [] { const char *e = getenv("SIM_UPTIME_MS"); return e ? uint32_t(strtoul(e, nullptr, 10)) : 0u; }();
    return upMs + micros() / 1000;
}
void delay(uint32_t ms) { usleep(ms * 1000); }
void yield() {}
void analogWrite(uint8_t, int value) { sim_backlight_duty = value; }

uint32_t EspClass::getFreeHeap() { return 70000; }   // like the C2 build (66 KB measured minimum); the slideshow heap gate reads it
uint32_t EspClass::getMaxFreeBlockSize() { return 60000; }
uint32_t EspClass::getChipId() { return 0x51A1C10C; }

uint32_t EspClass::random() {
    static std::mt19937 rng{std::random_device{}()};
    return rng();
}

// ---- reset info and RTC memory (192 words; survives ESP.restart() but not a fresh start = power loss) ----
static const size_t RTC_WORDS = 192;
static uint32_t rtcMem[RTC_WORDS];
static rst_info resetInfo{REASON_DEFAULT_RST};

static String stateFile(const char *name) { return String(sim_state_dir()) + "/" + name; }

struct RtcInit {
    RtcInit() {
        if (!getenv("SIM_RESTARTED")) return;
        resetInfo.reason = REASON_SOFT_RESTART;
        FILE *f = fopen(stateFile("rtc.bin").c_str(), "rb");
        if (f) { if (fread(rtcMem, sizeof rtcMem, 1, f) != 1) memset(rtcMem, 0, sizeof rtcMem); fclose(f); }
    }
};
static RtcInit *rtcInit;  // after sim_state_dir() is usable: created by flashImage()/first use below

static void rtcBoot() { if (!rtcInit) rtcInit = new RtcInit(); }

rst_info *EspClass::getResetInfoPtr() { rtcBoot(); return &resetInfo; }
String EspClass::getResetReason() { rtcBoot(); return resetInfo.reason == REASON_SOFT_RESTART ? "Software/System restart" : "Power on"; }

bool EspClass::rtcUserMemoryRead(uint32_t slot, uint32_t *data, size_t size) {
    rtcBoot();
    size_t w = (size + 3) / 4;
    if (slot + w > RTC_WORDS) return false;
    memcpy(data, rtcMem + slot, size);
    return true;
}
bool EspClass::rtcUserMemoryWrite(uint32_t slot, uint32_t *data, size_t size) {
    rtcBoot();
    size_t w = (size + 3) / 4;
    if (slot + w > RTC_WORDS) return false;
    memcpy(rtcMem + slot, data, size);
    return true;
}

extern char **sim_argv;
void EspClass::restart() {
    FILE *f = fopen(stateFile("rtc.bin").c_str(), "wb");
    if (f) { fwrite(rtcMem, sizeof rtcMem, 1, f); fclose(f); }
    fflush(stdout);
    setenv("SIM_RESTARTED", "1", 1);
    execv("/proc/self/exe", sim_argv);
    perror("restart");
    exit(1);
}

// ---- flash ----
static const uint32_t FLASH_SIZE = 4u << 20, SECTOR = 4096;
static int flashFd = -1;

static int flashImage() {
    if (flashFd >= 0) return flashFd;
    flashFd = open(stateFile("flash.bin").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (flashFd < 0) { perror("flash.bin"); exit(1); }
    if (lseek(flashFd, 0, SEEK_END) < off_t(FLASH_SIZE)) {  // new image: all erased
        static uint8_t ff[SECTOR];
        memset(ff, 0xFF, sizeof ff);
        for (uint32_t a = 0; a < FLASH_SIZE; a += SECTOR)
            if (pwrite(flashFd, ff, SECTOR, a) != ssize_t(SECTOR)) { perror("flash.bin"); exit(1); }
    }
    return flashFd;
}

bool EspClass::flashRead(uint32_t addr, uint32_t *dst, size_t size) {
    if ((addr | size) & 3 || uint64_t(addr) + size > FLASH_SIZE) return false;
    return pread(flashImage(), dst, size, addr) == ssize_t(size);
}
bool EspClass::flashWrite(uint32_t addr, const uint32_t *src, size_t size) {
    if ((addr | size) & 3 || uint64_t(addr) + size > FLASH_SIZE) return false;
    int fd = flashImage();
    uint8_t cur[256];
    const uint8_t *s = reinterpret_cast<const uint8_t *>(src);
    for (size_t off = 0; off < size; off += sizeof cur) {
        size_t n = std::min(sizeof cur, size - off);
        if (pread(fd, cur, n, addr + off) != ssize_t(n)) return false;
        for (size_t i = 0; i < n; i++) cur[i] &= s[off + i];
        if (pwrite(fd, cur, n, addr + off) != ssize_t(n)) return false;
    }
    return true;
}
bool EspClass::flashEraseSector(uint32_t sector) {
    if (uint64_t(sector + 1) * SECTOR > FLASH_SIZE) return false;
    static uint8_t ff[SECTOR];
    memset(ff, 0xFF, sizeof ff);
    return pwrite(flashImage(), ff, SECTOR, uint64_t(sector) * SECTOR) == ssize_t(SECTOR);
}
