// Host tests for port/main/dc_pure.cpp: the TZ rewrite, parse_num (developer builds), the Host/Origin guard, the AP-side address
// test and route classifier, the reset-reason table, and the NVS sector emulation against a fake NVS layer.
#include <unity.h>
#include <map>
#include <string>
#include <vector>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "dc_pure.h"

void setUp() {}
void tearDown() {}

#define IP(a, b, c, d) (uint32_t(a) << 24 | (b) << 16 | (c) << 8 | (d))

// ---- tz ----
static std::string tz(const char *in, size_t n = 64, bool *ok = nullptr) {
    std::vector<char> o(n + 8, 'x');   // canary behind the buffer's n bytes
    bool r = dc_tz_rewrite(in, o.data(), n);
    if (ok) *ok = r;
    for (size_t i = n; i < o.size(); i++) TEST_ASSERT_EQUAL_CHAR('x', o[i]);
    return r ? std::string(o.data()) : std::string("FAIL");
}
void test_tz_rewrite() {
    TEST_ASSERT_EQUAL_STRING("LCL-8", tz("<+08>-8").c_str());
    TEST_ASSERT_EQUAL_STRING("LCL3LDT,M3.5.0,M10.5.0/3", tz("<-03>3<-02>,M3.5.0,M10.5.0/3").c_str());
    TEST_ASSERT_EQUAL_STRING("LCL3LDT2LDT", tz("<a>3<b>2<c>").c_str());   // the third and later quoted names are LDT as well
    TEST_ASSERT_EQUAL_STRING("EET-2EEST,M3.5.0/3,M10.5.0/4", tz("EET-2EEST,M3.5.0/3,M10.5.0/4").c_str());   // upstream default: unchanged
    TEST_ASSERT_EQUAL_STRING("", tz("").c_str());
    TEST_ASSERT_EQUAL_STRING("FAIL", tz("<+08-8").c_str());   // no '>'
}
void test_tz_rewrite_bounds() {
    bool ok;
    TEST_ASSERT_EQUAL_STRING("abcd", tz("abcd", 5, &ok).c_str()); TEST_ASSERT_TRUE(ok);   // exactly fits with the NUL
    tz("abcde", 5, &ok); TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_EQUAL_STRING("LCL", tz("<+08>", 4, &ok).c_str()); TEST_ASSERT_TRUE(ok);
    tz("<+08>", 3, &ok); TEST_ASSERT_FALSE(ok);
    tz("<+08>x", 4, &ok); TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_EQUAL_STRING("", tz("", 1, &ok).c_str()); TEST_ASSERT_TRUE(ok);
    char c;
    TEST_ASSERT_FALSE(dc_tz_rewrite("", &c, 0));
}

// ---- parse_num ----
void test_parse_num() {
    uint32_t v = 7;
    TEST_ASSERT_TRUE(dc_parse_num("0", &v)); TEST_ASSERT_EQUAL_UINT32(0, v);
    TEST_ASSERT_TRUE(dc_parse_num("1234", &v)); TEST_ASSERT_EQUAL_UINT32(1234, v);
    TEST_ASSERT_TRUE(dc_parse_num("4294967295", &v)); TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, v);
    TEST_ASSERT_TRUE(dc_parse_num("0x1F", &v)); TEST_ASSERT_EQUAL_UINT32(0x1F, v);
    TEST_ASSERT_TRUE(dc_parse_num("0Xabcdef", &v)); TEST_ASSERT_EQUAL_UINT32(0xABCDEF, v);
    TEST_ASSERT_TRUE(dc_parse_num("0xFFFFFFFF", &v)); TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, v);
    TEST_ASSERT_TRUE(dc_parse_num("010", &v)); TEST_ASSERT_EQUAL_UINT32(10, v);   // not octal
    v = 99;
    const char *bad[] = {"", "0x", "-1", "+1", " 1", "1 ", "12a", "0x1g", "4294967296", "0x100000000", "99999999999999999999", "0x", "1.5", "a"};
    for (const char *b : bad) { TEST_ASSERT_FALSE_MESSAGE(dc_parse_num(b, &v), b); TEST_ASSERT_EQUAL_UINT32(99, v); }
}

// ---- Host / Origin ----
static const uint32_t STA = IP(192, 168, 1, 50), AP = IP(192, 168, 4, 1);
void test_host_guard() {
    // what the real host program sends: Go's net/http, Host = the URL's host (bare IP, mDNS name, or the IP with an explicit :80)
    TEST_ASSERT_TRUE(dc_host_ok("192.168.1.50", STA, 0));
    TEST_ASSERT_TRUE(dc_host_ok("192.168.1.50:80", STA, 0));
    TEST_ASSERT_TRUE(dc_host_ok("claude-clock.local", STA, 0));
    TEST_ASSERT_TRUE(dc_host_ok("claude-clock", STA, 0));
    TEST_ASSERT_TRUE(dc_host_ok("deskclock", STA, 0));
    TEST_ASSERT_TRUE(dc_host_ok("Claude-Clock.LOCAL:80", STA, 0));
    TEST_ASSERT_TRUE(dc_host_ok(nullptr, STA, 0));             // no Host header (HTTP/1.0 tools): browsers always send one
    TEST_ASSERT_TRUE(dc_host_ok("192.168.4.1", STA, AP));      // the rescue AP's own address, while it is up
    TEST_ASSERT_FALSE(dc_host_ok("192.168.4.1", STA, 0));
    // rebinding / foreign
    const char *bad[] = {"evil.example", "evil.example:80", "192.168.1.49", "192.168.1.500", "192.168.1.50:8080", "192.168.1.50:",
                         "192.168.1.50.evil.example", "claude-clock.local.evil.example", "claude-clock:81", "", ":80", "192.168.001.50",
                         "0.0.0.0", "localhost", "127.0.0.1", "[::1]", "claude-clock.local:80:80"};
    for (const char *b : bad) TEST_ASSERT_FALSE_MESSAGE(dc_host_ok(b, STA, AP), b);
    TEST_ASSERT_FALSE(dc_host_ok("0.0.0.0", 0, 0));            // no IP yet: the unset address never matches
    TEST_ASSERT_FALSE(dc_host_ok("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", STA, AP));   // longer than any accepted value
    TEST_ASSERT_TRUE(dc_host_ok("1.2.3.4", IP(1, 2, 3, 4), 0));  // octet formatting, not a fixed address
    TEST_ASSERT_TRUE(dc_host_ok("255.254.253.252", IP(255, 254, 253, 252), 0));
}
void test_origin_guard() {
    TEST_ASSERT_TRUE(dc_origin_ok(nullptr, STA, 0));           // the host program, curl: no Origin
    TEST_ASSERT_TRUE(dc_origin_ok("http://192.168.1.50", STA, 0));   // the clock's own web page by IP
    TEST_ASSERT_TRUE(dc_origin_ok("http://192.168.1.50:80", STA, 0));
    TEST_ASSERT_TRUE(dc_origin_ok("HTTP://claude-clock.local", STA, 0));
    TEST_ASSERT_TRUE(dc_origin_ok("http://claude-clock", STA, 0));
    TEST_ASSERT_TRUE(dc_origin_ok("http://192.168.4.1", STA, AP));
    const char *bad[] = {"null", "", "https://192.168.1.50", "http://evil.example", "http://192.168.1.50.evil.example",
                         "http://192.168.1.49", "http://192.168.1.50:8080", "http://", "192.168.1.50", "file://", "ftp://192.168.1.50",
                         "http://192.168.1.50/", "http://192.168.1.50@evil.example", "http://evil.example@192.168.1.50"};
    for (const char *b : bad) TEST_ASSERT_FALSE_MESSAGE(dc_origin_ok(b, STA, 0), b);
    TEST_ASSERT_FALSE(dc_origin_ok("http://192.168.4.1", STA, 0));
}

// The verdict is method-independent (web_idf.cpp passes GET through it too): what the Go host program, curl and the clock's own
// settings page send is accepted, a rebound foreign name is not.
void test_request_guard_covers_reads() {
    TEST_ASSERT_TRUE(dc_req_ok("192.168.1.50", nullptr, STA, 0));                  // claude-clock host program: Host = bare IP, no Origin
    TEST_ASSERT_TRUE(dc_req_ok("192.168.1.50", "http://192.168.1.50", STA, 0));   // the clock's own settings page by IP
    TEST_ASSERT_TRUE(dc_req_ok("claude-clock.local", "http://claude-clock.local", STA, 0));
    TEST_ASSERT_TRUE(dc_req_ok(nullptr, nullptr, STA, 0));                          // HTTP/1.0 tool without Host
    TEST_ASSERT_FALSE(dc_req_ok("evil.example", nullptr, STA, 0));                  // DNS rebinding: GET /status under a foreign name
    TEST_ASSERT_FALSE(dc_req_ok("evil.example:80", nullptr, STA, 0));
    TEST_ASSERT_FALSE(dc_req_ok("192.168.1.50", "http://evil.example", STA, 0));   // cross-site fetch to the right IP
    TEST_ASSERT_FALSE(dc_req_ok("evil.example", "http://192.168.1.50", STA, 0));
}

// ---- token compare ----
void test_ct_equal() {
    const char *t = "0123456789abcdef0123456789abcdef";
    TEST_ASSERT_TRUE(dc_ct_equal(t, "0123456789abcdef0123456789abcdef", 48));
    TEST_ASSERT_FALSE(dc_ct_equal(t, "0123456789abcdef0123456789abcdee", 48));   // last char
    TEST_ASSERT_FALSE(dc_ct_equal(t, "1123456789abcdef0123456789abcdef", 48));   // first char
    TEST_ASSERT_FALSE(dc_ct_equal(t, "0123456789abcdef0123456789abcde", 48));    // prefix
    TEST_ASSERT_FALSE(dc_ct_equal("0123456789abcdef0123456789abcde", t, 48));
    TEST_ASSERT_FALSE(dc_ct_equal(t, "", 48));
    TEST_ASSERT_TRUE(dc_ct_equal("", "", 48));
    TEST_ASSERT_FALSE(dc_ct_equal("a", "b", 48));
    // no NUL within cap: not a string of that size, never equal; nothing past cap bytes is read (ASan's stack redzones)
    char p[4] = {'a', 'a', 'a', 'a'}, q[4] = {'a', 'a', 'a', 'a'}, x[5] = {'a', 'a', 'a', 'a', 0}, y[5] = {'a', 'a', 'a', 'a', 0};
    TEST_ASSERT_FALSE(dc_ct_equal(p, q, 4));
    TEST_ASSERT_TRUE(dc_ct_equal(x, y, 5));
    TEST_ASSERT_FALSE(dc_ct_equal(x, y, 4));
    TEST_ASSERT_FALSE(dc_ct_equal("a", "a", 0));
}

// ---- hand-over slot of web_idf.cpp ----
void test_slot_transitions() {
    bool sig;
    TEST_ASSERT_EQUAL(DC_SLOT_RUNNING, dc_slot_claim(DC_SLOT_PENDING));
    for (dc_slot_t s : {DC_SLOT_IDLE, DC_SLOT_RUNNING, DC_SLOT_ABANDONED}) TEST_ASSERT_EQUAL(s, dc_slot_claim(s));
    // normal: the handler returns while httpd waits -> RUNNING stays, httpd is signalled (and sets IDLE itself)
    TEST_ASSERT_EQUAL(DC_SLOT_RUNNING, dc_slot_finish(DC_SLOT_RUNNING, &sig)); TEST_ASSERT_TRUE(sig);
    // httpd gave up: the late handler return frees the slot, nobody is signalled
    TEST_ASSERT_EQUAL(DC_SLOT_IDLE, dc_slot_finish(DC_SLOT_ABANDONED, &sig)); TEST_ASSERT_FALSE(sig);
    // a state that is not ours (a newer request already PENDING/RUNNING) is never forced to IDLE by a stale finish
    TEST_ASSERT_EQUAL(DC_SLOT_PENDING, dc_slot_finish(DC_SLOT_PENDING, &sig)); TEST_ASSERT_FALSE(sig);
    TEST_ASSERT_EQUAL(DC_SLOT_IDLE, dc_slot_finish(DC_SLOT_IDLE, &sig)); TEST_ASSERT_FALSE(sig);
    // httpd's 5 s wait ran out
    TEST_ASSERT_EQUAL(DC_SLOT_IDLE, dc_slot_timeout(DC_SLOT_PENDING, false));
    TEST_ASSERT_EQUAL(DC_SLOT_ABANDONED, dc_slot_timeout(DC_SLOT_RUNNING, false));
    TEST_ASSERT_EQUAL(DC_SLOT_RUNNING, dc_slot_timeout(DC_SLOT_RUNNING, true));     // answered: grace period first
    TEST_ASSERT_EQUAL(DC_SLOT_IDLE, dc_slot_timeout(DC_SLOT_IDLE, false));
    TEST_ASSERT_EQUAL(DC_SLOT_ABANDONED, dc_slot_timeout(DC_SLOT_ABANDONED, false));
    // after the grace: the handler returned -> IDLE; still running -> ABANDONED, NEVER IDLE (the bug this fixes)
    TEST_ASSERT_EQUAL(DC_SLOT_IDLE, dc_slot_grace_over(DC_SLOT_RUNNING, true));
    TEST_ASSERT_EQUAL(DC_SLOT_ABANDONED, dc_slot_grace_over(DC_SLOT_RUNNING, false));
    TEST_ASSERT_EQUAL(DC_SLOT_ABANDONED, dc_slot_grace_over(DC_SLOT_ABANDONED, false));
    // the whole story of the old bug: answered-but-running request times out, a newer request must survive the late finish
    dc_slot_t s = dc_slot_timeout(DC_SLOT_RUNNING, true);
    s = dc_slot_grace_over(s, false);
    TEST_ASSERT_EQUAL(DC_SLOT_ABANDONED, s);
    TEST_ASSERT_EQUAL(DC_SLOT_IDLE, dc_slot_finish(s, &sig));   // only the firmware task's return frees it
    TEST_ASSERT_FALSE(sig);
}

// ---- AP side ----
void test_ap_subnet() {
    TEST_ASSERT_TRUE(dc_in_ap_subnet(IP(192, 168, 4, 0)));
    TEST_ASSERT_TRUE(dc_in_ap_subnet(IP(192, 168, 4, 2)));
    TEST_ASSERT_TRUE(dc_in_ap_subnet(IP(192, 168, 4, 255)));
    TEST_ASSERT_FALSE(dc_in_ap_subnet(IP(192, 168, 3, 255)));
    TEST_ASSERT_FALSE(dc_in_ap_subnet(IP(192, 168, 5, 0)));
    TEST_ASSERT_FALSE(dc_in_ap_subnet(IP(192, 168, 1, 50)));
    TEST_ASSERT_FALSE(dc_in_ap_subnet(IP(10, 168, 4, 2)));
    TEST_ASSERT_FALSE(dc_in_ap_subnet(IP(193, 168, 4, 2)));
    TEST_ASSERT_FALSE(dc_in_ap_subnet(IP(192, 169, 4, 2)));
    TEST_ASSERT_FALSE(dc_in_ap_subnet(0));
    TEST_ASSERT_FALSE(dc_in_ap_subnet(0x0204A8C0u));   // a network-order value mistaken for host order
}
void test_route() {
    TEST_ASSERT_EQUAL(SC_ROUTE_STATUS, dc_route("/safety/status"));
    TEST_ASSERT_EQUAL(SC_ROUTE_STATUS, dc_route("/safety/status?x=1"));
    TEST_ASSERT_EQUAL(SC_ROUTE_REVERT, dc_route("/safety/revert"));
    TEST_ASSERT_EQUAL(SC_ROUTE_REVERT, dc_route("/safety/revert?"));
    for (const char *s : {"/setup", "/setup/", "/setup/save", "/setup?x=1", "/setup/?x=1", "/setup/a/b"}) TEST_ASSERT_EQUAL_MESSAGE(SC_ROUTE_SETUP, dc_route(s), s);
    const char *other[] = {"/setupfoo", "/setu", "/setup2/", "/Setup", "//setup", "/x/setup", "/status", "/", "/safety/flash", "/safety/", "/safety/statusx", "/safety/stat", "/safety/revert/", "/Safety/status",
                           "//safety/status", "/api/event", "", "/safety/status/../x"};
    for (const char *o : other) TEST_ASSERT_EQUAL_MESSAGE(SC_ROUTE_OTHER, dc_route(o), o);
    // the allow-list as web_idf.cpp composes it: an AP client (peer in the subnet) with the AP up reaches only those two routes
    for (const char *p : {"/safety/status", "/safety/revert"}) TEST_ASSERT_TRUE(sc_ap_allows(true, dc_in_ap_subnet(IP(192, 168, 4, 2)), dc_route(p)));
    for (const char *p : {"/status", "/api/pair", "/api/event", "/safety/flash", "/"}) TEST_ASSERT_FALSE_MESSAGE(sc_ap_allows(true, dc_in_ap_subnet(IP(192, 168, 4, 2)), dc_route(p)), p);
    TEST_ASSERT_TRUE(sc_ap_allows(true, dc_in_ap_subnet(STA), dc_route("/status")));
}

// ---- reset reasons (esp_reset_reason_t values; dc_pure.cpp static_asserts them against the IDF on the device) ----
void test_reset_reason_table() {
    enum { UNKNOWN = 0, POWERON, EXT, SW, PANIC, INT_WDT, TASK_WDT, WDT, DEEPSLEEP, BROWNOUT, SDIO };
    TEST_ASSERT_EQUAL_UINT32(1, dc_rst_code(WDT));
    TEST_ASSERT_EQUAL_UINT32(2, dc_rst_code(PANIC));
    TEST_ASSERT_EQUAL_UINT32(3, dc_rst_code(INT_WDT));
    TEST_ASSERT_EQUAL_UINT32(3, dc_rst_code(TASK_WDT));
    TEST_ASSERT_EQUAL_UINT32(4, dc_rst_code(SW));   // REASON_SOFT_RESTART
    TEST_ASSERT_EQUAL_UINT32(5, dc_rst_code(DEEPSLEEP));
    TEST_ASSERT_EQUAL_UINT32(6, dc_rst_code(EXT));
    for (int r : std::vector<int>{UNKNOWN, POWERON, BROWNOUT, SDIO, 11, 99, -1}) TEST_ASSERT_EQUAL_UINT32(0, dc_rst_code(r));   // REASON_DEFAULT_RST
    TEST_ASSERT_EQUAL(SC_RESET_POWERON, dc_rst_class(POWERON));
    for (int r : std::vector<int>{UNKNOWN, EXT, SW, PANIC, INT_WDT, TASK_WDT, WDT, DEEPSLEEP, BROWNOUT, SDIO, 99}) TEST_ASSERT_EQUAL(SC_RESET_OTHER, dc_rst_class(r));
}

// ---- the NVS sector store, on a fake NVS ----
struct FakeNvs {
    std::map<std::string, std::vector<uint8_t>> kv;
    int commits = 0, sets = 0, erases = 0;
    bool failGet = false, failSet = false, failErase = false, failCommit = false;
};
static bool f_get(void *c, const char *k, void *buf, size_t *n) {
    FakeNvs &f = *static_cast<FakeNvs *>(c);
    auto it = f.kv.find(k);
    if (f.failGet || it == f.kv.end()) return false;
    if (buf) { if (*n < it->second.size()) return false; memcpy(buf, it->second.data(), it->second.size()); }
    *n = it->second.size();
    return true;
}
static bool f_set(void *c, const char *k, const void *buf, size_t n) {
    FakeNvs &f = *static_cast<FakeNvs *>(c);
    if (f.failSet) return false;
    f.kv[k].assign(static_cast<const uint8_t *>(buf), static_cast<const uint8_t *>(buf) + n);
    f.sets++;
    return true;
}
static bool f_erase(void *c, const char *k) { FakeNvs &f = *static_cast<FakeNvs *>(c); if (f.failErase) return false; f.kv.erase(k); f.erases++; return true; }
static bool f_commit(void *c) { FakeNvs &f = *static_cast<FakeNvs *>(c); f.commits++; return !f.failCommit; }
static const DcStoreIo IO = {f_get, f_set, f_erase, f_commit};

static const uint32_t S0 = 0x3F6000, S1 = 0x3F7000, S2 = 0x3F8000, S3 = 0x3F9000;
static bool wr(DcStore &s, uint32_t addr, std::vector<uint8_t> v) { v.resize((v.size() + 3) & ~3u, 0xFF); return s.write(addr, reinterpret_cast<const uint32_t *>(v.data()), v.size()); }
static std::vector<uint8_t> rd(DcStore &s, uint32_t addr, size_t n, bool *ok = nullptr) {
    std::vector<uint32_t> w((n + 3) / 4);
    bool r = s.read(addr, w.data(), n);
    if (ok) *ok = r;
    return std::vector<uint8_t>(reinterpret_cast<uint8_t *>(w.data()), reinterpret_cast<uint8_t *>(w.data()) + n);
}
static std::vector<uint8_t> bytes(size_t n, uint8_t first = 1) { std::vector<uint8_t> v(n); for (size_t i = 0; i < n; i++) v[i] = uint8_t(first + i); if (n && v[n - 1] == 0xFF) v[n - 1] = 0xFE; return v; }

void test_store_roundtrip_and_prefix_trimming() {
    FakeNvs f; DcStore s; s.begin(&IO, &f);
    TEST_ASSERT_TRUE(wr(s, S0, bytes(100)));
    TEST_ASSERT_EQUAL(1, f.kv.count("s3f6"));
    TEST_ASSERT_EQUAL(100, f.kv["s3f6"].size());
    TEST_ASSERT_EQUAL(100, s.used(0));
    TEST_ASSERT_TRUE(f.commits > 0);
    auto got = rd(s, S0, 128);
    for (int i = 0; i < 100; i++) TEST_ASSERT_EQUAL_UINT8(uint8_t(1 + i), got[i]);
    for (int i = 100; i < 128; i++) TEST_ASSERT_EQUAL_UINT8(0xFF, got[i]);   // beyond the stored prefix reads 0xFF
    // trailing 0xFF is trimmed: a 64 B write ending in 0xFF bytes stores only up to the last non-0xFF byte
    std::vector<uint8_t> v(64, 0xFF); v[5] = 0x11; wr(s, S1, v);
    TEST_ASSERT_EQUAL(6, f.kv["s3f7"].size());
    // read across a sector boundary: S0's end then S1's start
    auto x = rd(s, S1 - 4, 12);
    for (int i = 0; i < 4; i++) TEST_ASSERT_EQUAL_UINT8(0xFF, x[i]);
    TEST_ASSERT_EQUAL_UINT8(0xFF, x[4]); TEST_ASSERT_EQUAL_UINT8(0xFF, x[8]);
    TEST_ASSERT_EQUAL_UINT8(0x11, rd(s, S1 + 4, 4)[1]);
    // outside the four sectors reads 0xFF, never touching NVS
    auto o = rd(s, 0x1000, 8); for (uint8_t b : o) TEST_ASSERT_EQUAL_UINT8(0xFF, b);
    // an offset write into the same sector keeps what was there (NOR: bits only clear)
    wr(s, S0 + 8, std::vector<uint8_t>{0x00, 0x00, 0x00, 0x00});
    got = rd(s, S0, 16);
    TEST_ASSERT_EQUAL_UINT8(1, got[0]); TEST_ASSERT_EQUAL_UINT8(0, got[8]); TEST_ASSERT_EQUAL_UINT8(13, got[12]);
    wr(s, S0, std::vector<uint8_t>{0xF0, 0xF0, 0xF0, 0xF0});   // 1 & 0xF0 = 0, 2 & 0xF0 = 0, ...: and-ed with the old bytes
    got = rd(s, S0, 4);
    TEST_ASSERT_EQUAL_UINT8(0x00, got[0]); TEST_ASSERT_EQUAL_UINT8(0x00, got[1]); TEST_ASSERT_EQUAL_UINT8(0x00, got[2]); TEST_ASSERT_EQUAL_UINT8(0x00, got[3]);
}
void test_store_begin_reads_sizes() {
    FakeNvs f; f.kv["s3f8"] = bytes(40); f.kv["s3f9"] = bytes(900);   // 900 > SECTOR_MAX: ignored as garbage
    DcStore s; s.begin(&IO, &f);
    TEST_ASSERT_EQUAL(0, s.used(0)); TEST_ASSERT_EQUAL(40, s.used(2)); TEST_ASSERT_EQUAL(0, s.used(3));
    TEST_ASSERT_EQUAL_UINT8(1, rd(s, S2, 4)[0]);
}
void test_store_erase() {
    FakeNvs f; DcStore s; s.begin(&IO, &f);
    wr(s, S2, bytes(50));
    int c = f.commits;
    TEST_ASSERT_TRUE(s.eraseSector(0x3F8));
    TEST_ASSERT_EQUAL(0, f.kv.count("s3f8")); TEST_ASSERT_EQUAL(0, s.used(2)); TEST_ASSERT_EQUAL(c + 1, f.commits);
    TEST_ASSERT_EQUAL_UINT8(0xFF, rd(s, S2, 4)[0]);
    TEST_ASSERT_TRUE(s.eraseSector(0x3F8));          // already empty
    TEST_ASSERT_FALSE(s.eraseSector(0x3F5));         // only the four sectors
    TEST_ASSERT_FALSE(s.eraseSector(0x3FA));
    TEST_ASSERT_FALSE(s.eraseSector(0));
    f.failErase = true; wr(s, S2, bytes(8)); f.failErase = false;
    f.failErase = true; TEST_ASSERT_FALSE(s.eraseSector(0x3F8)); TEST_ASSERT_EQUAL(8, s.used(2));   // size bookkeeping untouched on failure
    f.failErase = false; f.failCommit = true; TEST_ASSERT_FALSE(s.eraseSector(0x3F8)); TEST_ASSERT_EQUAL(0, s.used(2));
}
void test_store_caps() {
    FakeNvs f; DcStore s; s.begin(&IO, &f);
    TEST_ASSERT_TRUE(wr(s, S0, bytes(800)));         // SECTOR_MAX exactly
    TEST_ASSERT_FALSE(wr(s, S1, bytes(801)));        // one over
    TEST_ASSERT_EQUAL(0, f.kv.count("s3f7"));
    TEST_ASSERT_TRUE(wr(s, S1, bytes(800)));         // 1600 so far
    TEST_ASSERT_TRUE(wr(s, S2, bytes(64)));          // total 1664 = STORE_MAX exactly
    TEST_ASSERT_FALSE(wr(s, S3, bytes(4)));          // one word over the total
    TEST_ASSERT_EQUAL(0, f.kv.count("s3f9"));
    TEST_ASSERT_FALSE(wr(s, S2, bytes(68)));         // growing the same sector past the total counts only the OTHER sectors
    TEST_ASSERT_EQUAL(64, f.kv["s3f8"].size());
    TEST_ASSERT_TRUE(wr(s, S0, bytes(700)));         // shrinking by rewriting a prefix: NOR and-ed, prefix stays 800 (old bytes remain)
    TEST_ASSERT_EQUAL(800, s.used(0));
    // a write can never start before the first or after the last emulated sector, nor leave its sector
    DcStore t; FakeNvs g; t.begin(&IO, &g);
    TEST_ASSERT_FALSE(wr(t, S0 - 4, bytes(4)));
    TEST_ASSERT_FALSE(wr(t, S3 + 0x1000, bytes(4)));
    TEST_ASSERT_FALSE(wr(t, S0 + 0xFFC, bytes(8)));  // crosses the sector end
    TEST_ASSERT_TRUE(wr(t, S0 + 0xFFC, bytes(4)) == false);   // offset 0xFFC + 4 fits the sector but its prefix would be 4096 > SECTOR_MAX
    TEST_ASSERT_FALSE(t.write(S0 + 2, reinterpret_cast<const uint32_t *>("abcd"), 4));   // unaligned
    uint32_t w = 0;
    TEST_ASSERT_FALSE(t.write(S0, &w, 3));
    TEST_ASSERT_EQUAL(0, g.sets);
}
void test_store_read_bounds_and_errors() {
    FakeNvs f; DcStore s; s.begin(&IO, &f);
    uint32_t w[4];
    TEST_ASSERT_FALSE(s.read(S0 + 1, w, 4));         // unaligned address
    TEST_ASSERT_FALSE(s.read(S0, w, 3));             // unaligned size
    TEST_ASSERT_FALSE(s.read(0x3FFFFC, w, 8));       // past 4 MB
    TEST_ASSERT_TRUE(s.read(0x3FFFFC, w, 4));
    wr(s, S0, bytes(20));
    f.failGet = true;
    bool ok; rd(s, S0, 8, &ok); TEST_ASSERT_FALSE(ok);                       // a blob that cannot be read fails the read
    rd(s, S1, 8, &ok); TEST_ASSERT_TRUE(ok);                                 // an empty sector needs no NVS read
    TEST_ASSERT_FALSE(wr(s, S0, bytes(4)));                                  // nor can it be extended
    f.failGet = false;
    f.kv["s3f6"].resize(10);                                                 // the blob changed behind our back: size mismatch
    rd(s, S0, 8, &ok); TEST_ASSERT_FALSE(ok);
}
void test_store_write_failures_leave_sizes_alone() {
    FakeNvs f; DcStore s; s.begin(&IO, &f);
    f.failSet = true; TEST_ASSERT_FALSE(wr(s, S0, bytes(10))); TEST_ASSERT_EQUAL(0, s.used(0)); f.failSet = false;
    TEST_ASSERT_TRUE(wr(s, S0, bytes(10)));
    f.failCommit = true; TEST_ASSERT_FALSE(wr(s, S0, std::vector<uint8_t>{0, 0, 0, 0})); f.failCommit = false;
    // all-0xFF over an empty sector: erase path (no blob stored)
    DcStore t; FakeNvs g; t.begin(&IO, &g);
    TEST_ASSERT_TRUE(wr(t, S1, std::vector<uint8_t>(16, 0xFF)));
    TEST_ASSERT_EQUAL(0, g.sets); TEST_ASSERT_EQUAL(1, g.erases); TEST_ASSERT_EQUAL(0, t.used(1));
    g.failErase = true; TEST_ASSERT_FALSE(wr(t, S1, std::vector<uint8_t>(16, 0xFF)));
}

// ---- setup code / form field ----
void test_setup_code_make() {
    const char *alpha = "abcdefghjkmnpqrstuvwxyz23456789";
    char a[7], b[7], c[7];
    memset(a, 'x', 7); dc_setup_code_make(0x12345678u, a);
    dc_setup_code_make(0x12345678u, b);
    TEST_ASSERT_EQUAL_STRING(a, b);   // deterministic
    TEST_ASSERT_EQUAL(6, strlen(a));
    const uint32_t seeds[] = {0, 1, 2, 3, 0xFFFFFFFFu, 0x80000000u, 0xDEADBEEFu, 12345};
    std::vector<std::string> seen;
    for (uint32_t r : seeds) {
        dc_setup_code_make(r, c);
        TEST_ASSERT_EQUAL(6, strlen(c));
        for (int i = 0; i < 6; i++) {
            TEST_ASSERT_NOT_NULL(strchr(alpha, c[i]));
            TEST_ASSERT_NULL(strchr("0o1li", c[i]));
        }
        for (auto &s : seen) TEST_ASSERT_TRUE(s != c);   // all different
        seen.push_back(c);
    }
    for (uint32_t r = 0; r < 5000; r++) {   // never an ambiguous or foreign character
        dc_setup_code_make(r * 2654435761u, c);
        for (int i = 0; i < 6; i++) TEST_ASSERT_TRUE(c[i] && strchr(alpha, c[i]) && !strchr("0o1li", c[i]));
    }
}
void test_setup_code_ok() {
    TEST_ASSERT_TRUE(dc_setup_code_ok("abc23x", "abc23x"));
    TEST_ASSERT_TRUE(dc_setup_code_ok("abc23x", "ABC23X"));
    TEST_ASSERT_TRUE(dc_setup_code_ok("abc23x", "aBc23x"));
    TEST_ASSERT_FALSE(dc_setup_code_ok("abc23x", "abc23y"));
    TEST_ASSERT_FALSE(dc_setup_code_ok("abc23x", "bbc23x"));
    TEST_ASSERT_FALSE(dc_setup_code_ok("abc23x", "abc23"));     // 5
    TEST_ASSERT_FALSE(dc_setup_code_ok("abc23x", "abc23xx"));   // 7
    TEST_ASSERT_FALSE(dc_setup_code_ok("abc23x", ""));
    TEST_ASSERT_FALSE(dc_setup_code_ok(nullptr, "abc23x"));
    TEST_ASSERT_FALSE(dc_setup_code_ok("abc23x", nullptr));
    TEST_ASSERT_FALSE(dc_setup_code_ok(nullptr, nullptr));
    TEST_ASSERT_FALSE(dc_setup_code_ok("", "      "));          // a broken expected code never matches
    TEST_ASSERT_FALSE(dc_setup_code_ok("abc23", "abc23x"));     // expected too short
    TEST_ASSERT_FALSE(dc_setup_code_ok("abc23xy", "abc23x"));   // expected too long
    char c[7];
    dc_setup_code_make(99, c);
    TEST_ASSERT_TRUE(dc_setup_code_ok(c, c));
}
static bool ff(const char *body, const char *key, std::string &v, size_t n = 32) {
    std::vector<char> o(n + 8, 'x');   // canary behind the n bytes
    bool r = dc_form_field(body, key, o.data(), n);
    for (size_t i = n; i < o.size(); i++) TEST_ASSERT_EQUAL_CHAR('x', o[i]);
    v = o.data();
    if (!r) TEST_ASSERT_EQUAL_STRING("", o.data());
    return r;
}
void test_form_field() {
    std::string v;
    TEST_ASSERT_TRUE(ff("ssid=home&pass=secret", "ssid", v)); TEST_ASSERT_EQUAL_STRING("home", v.c_str());
    TEST_ASSERT_TRUE(ff("ssid=home&pass=secret", "pass", v)); TEST_ASSERT_EQUAL_STRING("secret", v.c_str());
    // whole-field matching
    TEST_ASSERT_TRUE(ff("passx=1&pass=2", "pass", v)); TEST_ASSERT_EQUAL_STRING("2", v.c_str());
    TEST_ASSERT_FALSE(ff("passx=1", "pass", v));
    TEST_ASSERT_FALSE(ff("x_pass=1", "pass", v));
    TEST_ASSERT_FALSE(ff("a=1&x_pass=1", "pass", v));
    TEST_ASSERT_FALSE(ff("a=pass=1", "pass", v));   // inside a value, not a field
    TEST_ASSERT_FALSE(ff("pass", "pass", v));        // no '='
    // decoding
    TEST_ASSERT_TRUE(ff("p=a%2Fb%2fc%26d%3D", "p", v)); TEST_ASSERT_EQUAL_STRING("a/b/c&d=", v.c_str());
    TEST_ASSERT_TRUE(ff("p=my+net+work&q=1", "p", v)); TEST_ASSERT_EQUAL_STRING("my net work", v.c_str());
    TEST_ASSERT_TRUE(ff("p=%41%7e%7E", "p", v)); TEST_ASSERT_EQUAL_STRING("A~~", v.c_str());
    TEST_ASSERT_TRUE(ff("p=%2B", "p", v)); TEST_ASSERT_EQUAL_STRING("+", v.c_str());
    // empty value, missing key, empty body
    TEST_ASSERT_TRUE(ff("ssid=home&pass=", "pass", v)); TEST_ASSERT_EQUAL_STRING("", v.c_str());
    TEST_ASSERT_TRUE(ff("pass=&ssid=home", "pass", v)); TEST_ASSERT_EQUAL_STRING("", v.c_str());
    TEST_ASSERT_FALSE(ff("ssid=home", "pass", v));
    TEST_ASSERT_FALSE(ff("", "pass", v));
    // fit: n includes the NUL
    TEST_ASSERT_TRUE(ff("p=abcd", "p", v, 5)); TEST_ASSERT_EQUAL_STRING("abcd", v.c_str());
    TEST_ASSERT_FALSE(ff("p=abcde", "p", v, 5));
    TEST_ASSERT_FALSE(ff("p=a%2Fcde", "p", v, 5));   // decoded length counts, not the encoded one
    TEST_ASSERT_TRUE(ff("p=%41%42%43%44", "p", v, 5)); TEST_ASSERT_EQUAL_STRING("ABCD", v.c_str());
    TEST_ASSERT_TRUE(ff("p=", "p", v, 1));
    TEST_ASSERT_FALSE(ff("p=a", "p", v, 1));
    char c = 'x';
    TEST_ASSERT_FALSE(dc_form_field("p=a", "p", &c, 0)); TEST_ASSERT_EQUAL_CHAR('x', c);   // out_sz 0: untouched
    // malformed
    TEST_ASSERT_FALSE(ff("p=abc%", "p", v));
    TEST_ASSERT_FALSE(ff("p=abc%2", "p", v));
    TEST_ASSERT_FALSE(ff("p=%g1", "p", v));
    TEST_ASSERT_FALSE(ff("p=%1g", "p", v));
    TEST_ASSERT_FALSE(ff("p=%&q=1", "p", v));
    TEST_ASSERT_FALSE(ff("p=a%00b", "p", v));   // a NUL would cut the credential short
    TEST_ASSERT_TRUE(ff("p=1&q=%zz", "p", v)); TEST_ASSERT_EQUAL_STRING("1", v.c_str());   // only the asked field is decoded
    // NULLs
    TEST_ASSERT_FALSE(dc_form_field(nullptr, "p", &c, 1)); TEST_ASSERT_EQUAL_CHAR('\0', c);
    TEST_ASSERT_FALSE(dc_form_field("p=1", nullptr, &c, 1));
    TEST_ASSERT_FALSE(dc_form_field("p=1", "p", nullptr, 4));
}

// The default zone (patch 0022) is Singapore. SGT-8 passes the rewrite untouched; what the host sends, "<+08>-8", becomes LCL-8: both are UTC+8.
void test_tz_default_survives() {
    TEST_ASSERT_EQUAL_STRING("SGT-8", tz("SGT-8").c_str());
    TEST_ASSERT_EQUAL_STRING("LCL-8", tz("<+08>-8").c_str());
    setenv("TZ", "SGT-8", 1); tzset();
    time_t t = 0; struct tm l; localtime_r(&t, &l);
    TEST_ASSERT_EQUAL(8, l.tm_hour);   // the epoch is 08:00 in Singapore
    TEST_ASSERT_EQUAL(0, l.tm_isdst);
}

// ---- the token's second copy ----
static const char TOK[] = "abcdefghijklmnopqrstuvwxyzABCDEF";   // 32 characters, like makeToken()
void test_token_valid() {
    TEST_ASSERT_TRUE(dc_token_valid(TOK));
    TEST_ASSERT_TRUE(dc_token_valid("0123456789abcdef"));                 // 16: the shortest
    TEST_ASSERT_FALSE(dc_token_valid("0123456789abcde"));                 // 15
    TEST_ASSERT_TRUE(dc_token_valid(std::string(64, 'x').c_str()));
    TEST_ASSERT_FALSE(dc_token_valid(std::string(65, 'x').c_str()));
    TEST_ASSERT_FALSE(dc_token_valid("0123456789abcde!"));
    TEST_ASSERT_FALSE(dc_token_valid("0123456789abcde\xc3"));             // not ASCII
    TEST_ASSERT_FALSE(dc_token_valid(""));
    TEST_ASSERT_FALSE(dc_token_valid(nullptr));
}
void test_token_load() {
    FakeNvs f; char out[65];
    memset(out, 'x', sizeof out);
    TEST_ASSERT_FALSE(dc_token_load(&IO, &f, out));           // nothing stored: out is emptied, the caller mints
    TEST_ASSERT_EQUAL_CHAR(0, out[0]);
    f.kv["token"].assign(TOK, TOK + strlen(TOK));             // stored without a NUL, as dc_token_save does
    TEST_ASSERT_TRUE(dc_token_load(&IO, &f, out));
    TEST_ASSERT_EQUAL_STRING(TOK, out);
    f.failGet = true;                                         // unreadable
    TEST_ASSERT_FALSE(dc_token_load(&IO, &f, out));
    TEST_ASSERT_EQUAL_CHAR(0, out[0]);
    f.failGet = false;
    f.kv["token"].assign(70, 'a');                            // longer than any token: the 64-byte read fails
    TEST_ASSERT_FALSE(dc_token_load(&IO, &f, out));
    f.kv["token"].assign(10, 'a');                            // too short
    TEST_ASSERT_FALSE(dc_token_load(&IO, &f, out));
    f.kv["token"].assign(TOK, TOK + strlen(TOK)); f.kv["token"][3] = ' ';   // bad character
    TEST_ASSERT_FALSE(dc_token_load(&IO, &f, out));
    TEST_ASSERT_EQUAL_CHAR(0, out[0]);
}
void test_token_save() {
    FakeNvs f; char out[65];
    TEST_ASSERT_FALSE(dc_token_save(&IO, &f, "short"));       // never stores garbage
    TEST_ASSERT_FALSE(dc_token_save(&IO, &f, nullptr));
    TEST_ASSERT_EQUAL(0, f.sets);
    TEST_ASSERT_TRUE(dc_token_save(&IO, &f, TOK));
    TEST_ASSERT_EQUAL(1, f.sets); TEST_ASSERT_EQUAL(1, f.commits);
    TEST_ASSERT_TRUE(dc_token_load(&IO, &f, out)); TEST_ASSERT_EQUAL_STRING(TOK, out);
    TEST_ASSERT_TRUE(dc_token_save(&IO, &f, TOK));            // same token every boot: no flash write
    TEST_ASSERT_EQUAL(1, f.sets); TEST_ASSERT_EQUAL(1, f.commits);
    const char *other = "ZYXWVUTSRQPONMLKJIHGFEDCBAzyxwvu";
    TEST_ASSERT_TRUE(dc_token_save(&IO, &f, other));          // a different one replaces it
    TEST_ASSERT_EQUAL(2, f.sets);
    TEST_ASSERT_TRUE(dc_token_load(&IO, &f, out)); TEST_ASSERT_EQUAL_STRING(other, out);
    f.failSet = true;
    TEST_ASSERT_FALSE(dc_token_save(&IO, &f, TOK));
    f.failSet = false; f.failCommit = true;
    TEST_ASSERT_FALSE(dc_token_save(&IO, &f, TOK));
}
// What the paired computer sees across a lost settings record: the same token comes back, and a clock that never had one makes one.
void test_token_survives_lost_record() {
    FakeNvs f; char out[65];
    TEST_ASSERT_TRUE(dc_token_save(&IO, &f, TOK));            // first boot: minted, saved to both
    TEST_ASSERT_TRUE(dc_token_load(&IO, &f, out));            // record lost: deviceBegin() restores from here
    TEST_ASSERT_EQUAL_STRING(TOK, out);
    TEST_ASSERT_TRUE(dc_token_save(&IO, &f, out));            // and writes nothing new
    TEST_ASSERT_EQUAL(1, f.sets);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_tz_rewrite);
    RUN_TEST(test_tz_rewrite_bounds);
    RUN_TEST(test_parse_num);
    RUN_TEST(test_host_guard);
    RUN_TEST(test_origin_guard);
    RUN_TEST(test_request_guard_covers_reads);
    RUN_TEST(test_ct_equal);
    RUN_TEST(test_slot_transitions);
    RUN_TEST(test_ap_subnet);
    RUN_TEST(test_route);
    RUN_TEST(test_reset_reason_table);
    RUN_TEST(test_store_roundtrip_and_prefix_trimming);
    RUN_TEST(test_store_begin_reads_sizes);
    RUN_TEST(test_store_erase);
    RUN_TEST(test_store_caps);
    RUN_TEST(test_store_read_bounds_and_errors);
    RUN_TEST(test_store_write_failures_leave_sizes_alone);
    RUN_TEST(test_setup_code_make);
    RUN_TEST(test_setup_code_ok);
    RUN_TEST(test_form_field);
    RUN_TEST(test_tz_default_survives);
    RUN_TEST(test_token_valid);
    RUN_TEST(test_token_load);
    RUN_TEST(test_token_save);
    RUN_TEST(test_token_survives_lost_record);
    return UNITY_END();
}
