// Device-side logic of the port with no IDF calls, so port/test/test_pure runs it on the host (ASan/UBSan): the TZ rewrite, the
// Host/Origin guard, the AP-side address test, the reset-reason table and the NVS sector emulation (behind a tiny I/O table).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "safety_core.h"

// POSIX TZ with quoted names ("<+08>-8") -> plain names for newlib. False (out untouched or partial): too long / malformed.
bool dc_tz_rewrite(const char *in, char *out, size_t n);

#ifdef DC_DEV_BUILD
// Decimal or 0x hex digits only; no sign, space or octal; fits 32 bits. False on anything else.
extern "C" bool dc_parse_num(const char *s, uint32_t *out);   // main.c too (main_api.h)
#endif

// CSRF / DNS-rebinding guard. IPs are host-order (0 = none). Host: absent is accepted (browsers always send it), else one of
// the clock's IPs or claude-clock / claude-clock.local / deskclock, any case, optional ":80". Origin: absent is accepted, else
// "http://" + the same kind of host (no other scheme, no "null").
bool dc_host_ok(const char *host, uint32_t sta_ip, uint32_t ap_ip);
bool dc_origin_ok(const char *origin, uint32_t sta_ip, uint32_t ap_ip);

// The guard's verdict on one request, whatever its method (GET included: a rebound DNS name must not read /status either).
bool dc_req_ok(const char *host, const char *origin, uint32_t sta_ip, uint32_t ap_ip);

// Token comparison that takes the same time wherever the strings differ. Both must end within cap bytes (else false); the
// length itself is not secret (the token is a fixed-length hex string).
bool dc_ct_equal(const char *a, const char *b, size_t cap);

// The httpd <-> firmware-task hand-over slot of web_idf.cpp, as pure transitions (the mutex is held around each call there).
//   IDLE -> PENDING (httpd hands a request over) -> RUNNING (firmware claimed it) -> IDLE
// A request httpd gives up on while the firmware handler may still run becomes ABANDONED: the slot is free again only when
// that handler returns (dc_slot_finish), never earlier, so a late finish can not release a newer request.
enum dc_slot_t { DC_SLOT_IDLE, DC_SLOT_PENDING, DC_SLOT_RUNNING, DC_SLOT_ABANDONED };
dc_slot_t dc_slot_claim(dc_slot_t s);                        // firmware task takes a PENDING request
dc_slot_t dc_slot_finish(dc_slot_t s, bool *signal_httpd);   // firmware handler returned: RUNNING stays (httpd is told), ABANDONED -> IDLE
dc_slot_t dc_slot_timeout(dc_slot_t s, bool answered);       // httpd's 5 s wait ran out: PENDING -> IDLE; RUNNING: answered keeps it (grace), else ABANDONED
dc_slot_t dc_slot_grace_over(dc_slot_t s, bool finished);    // after the grace wait: finished (done token taken) -> IDLE, else RUNNING -> ABANDONED

bool dc_in_ap_subnet(uint32_t ip);                 // 192.168.4.0/24, host order
sc_route_t dc_route(const char *uri);              // /safety/status, /safety/revert (query ignored), else OTHER

// esp_reset_reason_t -> the ESP8266-style reason code upstream's crash guard reads, and the safety net's class.
uint32_t dc_rst_code(int esp_reason);
extern "C" sc_reset_class_t dc_rst_class(int esp_reason);   // main.c too (main_api.h)

// ---- the raw flash store emulated on NVS blobs "s<sector hex>" (see platform_idf.cpp) ----
struct DcStoreIo {   // key lookups never see anything but "s3f6".."s3f9"
    bool (*get)(void *ctx, const char *key, void *buf, size_t *n);   // buf == NULL: only the size. false: absent or error
    bool (*set)(void *ctx, const char *key, const void *buf, size_t n);
    bool (*erase)(void *ctx, const char *key);                        // true also when the key was absent
    bool (*commit)(void *ctx);
};

class DcStore {
  public:
    static constexpr uint32_t SEC_SIZE = 0x1000, SEC_FIRST = 0x3F6, SEC_COUNT = 4;
    static constexpr size_t SECTOR_MAX = 800, STORE_MAX = 1664;   // upstream records go up to 768 B: two full-size ones always fit
    void begin(const DcStoreIo *io, void *ctx);               // reads the stored sizes
    bool read(uint32_t addr, uint32_t *dst, size_t size);
    bool eraseSector(uint32_t sector);
    bool write(uint32_t addr, const uint32_t *src, size_t size);
    size_t used(uint32_t i) const { return used_[i]; }

  private:
    const DcStoreIo *io_;   // no initialisers on purpose: a static DcStore stays zero-initialised, so it adds no .init_array entry
    void *ctx_;
    uint16_t used_[SEC_COUNT];
    uint8_t scratch_[SECTOR_MAX];
    bool load(uint32_t sec, size_t &len);
};

// ---- the 12 / 24 h display mode: one u8 "h12" in our own NVS namespace (not upstream's settings record) ----
struct DcU8Io {   // set() writes AND commits
    bool (*get)(void *ctx, const char *key, uint8_t *v);   // false: absent or error
    bool (*set)(void *ctx, const char *key, uint8_t v);
};
bool dc_h12_load(const DcU8Io *io, void *ctx);              // 12 h (true) unless a stored 0 says 24 h; absent, unreadable or any other value: true
bool dc_h12_save(const DcU8Io *io, void *ctx, bool on);

// ---- the device token's second copy: NVS blob "token" in our own namespace, apart from upstream's settings record ----
// Without it a lost record means a new token, a locked-out computer and no /safety/revert. Same I/O table as DcStore (key "token" only).
bool dc_token_valid(const char *t);                                     // 16..64 characters of [A-Za-z0-9] (upstream's validToken)
bool dc_token_load(const DcStoreIo *io, void *ctx, char out[65]);       // false (out[0] = 0): absent, unreadable or not a valid token
bool dc_token_save(const DcStoreIo *io, void *ctx, const char *token);  // writes only when it differs; false: invalid, or the write failed

// ---- Wi-Fi setup page helpers ----
// The 6-character code shown on the screen and quoted back by the setup form. Alphabet: no 0 o 1 l i (read off a 240x240 screen).
// Deterministic in rnd: FNV-1a over its 4 bytes, then one more FNV step per character, taking the high bits.
extern "C" void dc_setup_code_make(uint32_t rnd, char out[7]);   // main.c too (main_api.h)
// Case-insensitive, constant-time compare. False if either is NULL or submitted is not exactly 6 characters.
bool dc_setup_code_ok(const char *expected, const char *submitted);

// One field of an application/x-www-form-urlencoded body, percent-decoded (+ is a space), always NUL-terminated. The key must be a
// whole field name. False with out[0] = 0 if absent, out_sz is 0, the value does not fit (never truncated), or a % is not followed
// by two hex digits (or decodes to NUL). An empty value is true. Reads nothing past the NUL; allocates nothing.
bool dc_form_field(const char *body, const char *key, char *out, size_t out_sz);
