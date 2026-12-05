#include "dc_pure.h"
#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "Arduino.h"   // REASON_* codes of the ESP8266 API the firmware expects
#ifdef DESKCLOCK_IDF
#include "esp_system.h"
#endif

// ---- TZ ----
// Each <...> becomes a plain alphabetic name ("LCL", then "LDT" for a DST part). Too long or malformed input fails.
bool dc_tz_rewrite(const char *in, char *out, size_t n) {
    size_t o = 0;
    int k = 0;
    for (const char *s = in; *s; s++) {
        if (*s == '<') {
            const char *e = strchr(s, '>');
            if (!e || o + 3 >= n) return false;
            memcpy(out + o, k++ ? "LDT" : "LCL", 3);
            o += 3;
            s = e;
        } else {
            if (o + 1 >= n) return false;
            out[o++] = *s;
        }
    }
    if (o >= n) return false;
    out[o] = 0;
    return true;
}

#ifdef DC_DEV_BUILD
bool dc_parse_num(const char *s, uint32_t *out) {
    uint64_t v = 0;
    unsigned base = 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    if (!*s) return false;
    for (; *s; s++) {
        unsigned dgt;
        if (*s >= '0' && *s <= '9') dgt = *s - '0';
        else if (base == 16 && *s >= 'a' && *s <= 'f') dgt = *s - 'a' + 10;
        else if (base == 16 && *s >= 'A' && *s <= 'F') dgt = *s - 'A' + 10;
        else return false;
        v = v * base + dgt;
        if (v > 0xFFFFFFFFull) return false;
    }
    *out = (uint32_t)v;
    return true;
}
#endif

// ---- Host / Origin ----
// h: a host (no scheme). Optional ":80" at the end; the rest must be a known name or a dotted quad spelled exactly as the clock's.
static bool host_known(const char *h, uint32_t sta_ip, uint32_t ap_ip) {
    char b[32];
    size_t n = strlen(h);
    if (n >= 3 && !strcmp(h + n - 3, ":80")) n -= 3;
    if (!n || n >= sizeof b) return false;
    for (size_t i = 0; i < n; i++) b[i] = char(tolower((unsigned char)h[i]));
    b[n] = 0;
    if (!strcmp(b, "claude-clock") || !strcmp(b, "claude-clock.local") || !strcmp(b, "deskclock")) return true;
    const uint32_t ips[2] = {sta_ip, ap_ip};
    for (uint32_t ip : ips) {
        char q[16];
        if (!ip) continue;
        snprintf(q, sizeof q, "%u.%u.%u.%u", unsigned(ip >> 24), unsigned(ip >> 16 & 255), unsigned(ip >> 8 & 255), unsigned(ip & 255));
        if (!strcmp(b, q)) return true;
    }
    return false;
}

bool dc_host_ok(const char *host, uint32_t sta_ip, uint32_t ap_ip) { return !host || host_known(host, sta_ip, ap_ip); }

bool dc_origin_ok(const char *origin, uint32_t sta_ip, uint32_t ap_ip) {
    if (!origin) return true;
    if (strncasecmp(origin, "http://", 7)) return false;
    return host_known(origin + 7, sta_ip, ap_ip);
}

bool dc_req_ok(const char *host, const char *origin, uint32_t sta_ip, uint32_t ap_ip) {
    return dc_host_ok(host, sta_ip, ap_ip) && dc_origin_ok(origin, sta_ip, ap_ip);
}

bool dc_ct_equal(const char *a, const char *b, size_t cap) {
    unsigned diff = 0, liveA = 1, liveB = 1;
    for (size_t i = 0; i < cap; i++) {   // a pointer stops at its NUL, so nothing past a string is read; no early exit
        unsigned ca = (unsigned char)*a, cb = (unsigned char)*b;
        diff |= ca ^ cb;
        liveA &= ca != 0;
        liveB &= cb != 0;
        a += liveA;
        b += liveB;
    }
    return diff == 0 && !liveA && !liveB;
}

dc_slot_t dc_slot_claim(dc_slot_t s) { return s == DC_SLOT_PENDING ? DC_SLOT_RUNNING : s; }

dc_slot_t dc_slot_finish(dc_slot_t s, bool *signal_httpd) {
    *signal_httpd = s == DC_SLOT_RUNNING;
    return s == DC_SLOT_ABANDONED ? DC_SLOT_IDLE : s;   // any other state is not ours to touch: never force IDLE
}

dc_slot_t dc_slot_timeout(dc_slot_t s, bool answered) {
    if (s == DC_SLOT_PENDING) return DC_SLOT_IDLE;   // never claimed
    if (s == DC_SLOT_RUNNING && !answered) return DC_SLOT_ABANDONED;
    return s;
}

dc_slot_t dc_slot_grace_over(dc_slot_t s, bool finished) {
    if (finished) return DC_SLOT_IDLE;
    return s == DC_SLOT_RUNNING ? DC_SLOT_ABANDONED : s;
}

bool dc_in_ap_subnet(uint32_t ip) { return (ip & 0xFFFFFF00u) == 0xC0A80400u; }

sc_route_t dc_route(const char *uri) {
    size_t n = strcspn(uri, "?");
    if (n == 14 && !strncmp(uri, "/safety/status", 14)) return SC_ROUTE_STATUS;
    if (n == 14 && !strncmp(uri, "/safety/revert", 14)) return SC_ROUTE_REVERT;
    return SC_ROUTE_OTHER;
}

// ---- reset reasons ----
enum { R_POWERON = 1, R_EXT = 2, R_SW = 3, R_PANIC = 4, R_INT_WDT = 5, R_TASK_WDT = 6, R_WDT = 7, R_DEEPSLEEP = 8 };
#ifdef DESKCLOCK_IDF
static_assert(int(R_POWERON) == int(ESP_RST_POWERON) && int(R_EXT) == int(ESP_RST_EXT) && int(R_SW) == int(ESP_RST_SW) &&
              int(R_PANIC) == int(ESP_RST_PANIC) && int(R_INT_WDT) == int(ESP_RST_INT_WDT) && int(R_TASK_WDT) == int(ESP_RST_TASK_WDT) &&
              int(R_WDT) == int(ESP_RST_WDT) && int(R_DEEPSLEEP) == int(ESP_RST_DEEPSLEEP), "esp_reset_reason_t changed");
#endif

uint32_t dc_rst_code(int r) {
    switch (r) {
    case R_WDT: return 1;                        // hardware watchdog
    case R_PANIC: return 2;                      // exception
    case R_INT_WDT: case R_TASK_WDT: return 3;   // software watchdog
    case R_SW: return REASON_SOFT_RESTART;
    case R_DEEPSLEEP: return 5;
    case R_EXT: return 6;
    default: return REASON_DEFAULT_RST;          // power on, brownout, ...
    }
}

sc_reset_class_t dc_rst_class(int r) { return r == R_POWERON ? SC_RESET_POWERON : SC_RESET_OTHER; }

// ---- NVS-backed raw flash store ----
// One emulated sector = one blob "s<sector number in hex>" holding ONLY the bytes up to the last non-0xFF one; reads fill the
// rest with 0xFF; erase deletes the key. Only the four settings sectors may be written, a blob never exceeds SECTOR_MAX and the
// blobs together never exceed STORE_MAX (a write that would exceed it fails, so the settings simply stay in RAM): that bounds
// what we put into the stock NVS partition.
static void key(uint32_t sec, char *k) { snprintf(k, 8, "s%x", unsigned(sec)); }

void DcStore::begin(const DcStoreIo *io, void *ctx) {
    io_ = io;
    ctx_ = ctx;
    for (uint32_t i = 0; i < SEC_COUNT; i++) {
        char k[8];
        key(SEC_FIRST + i, k);
        size_t n = 0;
        used_[i] = io_->get(ctx_, k, nullptr, &n) && n <= SECTOR_MAX ? uint16_t(n) : 0;
    }
}

// Current prefix of a sector into scratch_; its length in len (0 if never written).
bool DcStore::load(uint32_t sec, size_t &len) {
    char k[8];
    key(sec, k);
    len = used_[sec - SEC_FIRST];
    if (!len) return true;
    size_t n = sizeof scratch_;
    return io_->get(ctx_, k, scratch_, &n) && n == len;
}

bool DcStore::read(uint32_t addr, uint32_t *dst, size_t size) {
    if ((addr | size) & 3 || uint64_t(addr) + size > 0x400000) return false;
    uint8_t *d = reinterpret_cast<uint8_t *>(dst);
    memset(d, 0xFF, size);
    for (uint32_t a = addr; a < addr + size;) {
        uint32_t sec = a / SEC_SIZE, off = a % SEC_SIZE, n = std::min<uint32_t>(SEC_SIZE - off, addr + size - a);
        size_t len = 0;
        if (sec >= SEC_FIRST && sec < SEC_FIRST + SEC_COUNT && used_[sec - SEC_FIRST] && off < used_[sec - SEC_FIRST]) {
            if (!load(sec, len)) return false;
            memcpy(d + (a - addr), scratch_ + off, std::min<size_t>(n, len - off));
        }
        a += n;
    }
    return true;
}

bool DcStore::eraseSector(uint32_t sector) {
    if (sector < SEC_FIRST || sector >= SEC_FIRST + SEC_COUNT) return false;
    char k[8];
    key(sector, k);
    if (!io_->erase(ctx_, k)) return false;
    used_[sector - SEC_FIRST] = 0;
    return io_->commit(ctx_);
}

bool DcStore::write(uint32_t addr, const uint32_t *src, size_t size) {
    uint32_t sec = addr / SEC_SIZE, off = addr % SEC_SIZE;
    if ((addr | size) & 3 || sec < SEC_FIRST || sec >= SEC_FIRST + SEC_COUNT || off + size > SEC_SIZE) return false;
    size_t len = 0;
    if (!load(sec, len)) return false;
    const uint8_t *s = reinterpret_cast<const uint8_t *>(src);
    // NOR semantics like the real flash: a write can only clear bits
    auto at = [&](size_t i) -> uint8_t {
        uint8_t cur = i < len ? scratch_[i] : 0xFF;
        return i >= off && i < off + size ? cur & s[i - off] : cur;
    };
    size_t end = std::max<size_t>(len, off + size), last = 0;   // last = new prefix length: up to the last non-0xFF byte
    for (size_t i = 0; i < end; i++) if (at(i) != 0xFF) last = i + 1;
    size_t total = last;
    for (uint32_t i = 0; i < SEC_COUNT; i++) if (i != sec - SEC_FIRST) total += used_[i];
    if (last > SECTOR_MAX || total > STORE_MAX) return false;
    for (size_t i = 0; i < last; i++) scratch_[i] = at(i);   // in place: at(i) only looks at index i
    char k[8];
    key(sec, k);
    if (!(last ? io_->set(ctx_, k, scratch_, last) : io_->erase(ctx_, k))) return false;
    used_[sec - SEC_FIRST] = uint16_t(last);
    return io_->commit(ctx_);
}

// ---- the 12 / 24 h display mode ----
bool dc_h12_load(const DcU8Io *io, void *ctx) {
    uint8_t v = 0;
    return !io->get(ctx, "h12", &v) || v != 0;
}
bool dc_h12_save(const DcU8Io *io, void *ctx, bool on) { return io->set(ctx, "h12", on ? 1 : 0); }
