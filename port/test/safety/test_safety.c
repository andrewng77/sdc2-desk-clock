// Native unit tests for port/main/safety_core.c (pure C99). Plain assert harness: every CHECK failure is counted and printed,
// exit status is nonzero if any failed. PINNED QUIRK comments mark current behaviour that looks odd but is kept on purpose.
#include <stdio.h>
#include <string.h>
#include "safety_core.h"

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define EQ(a, b) do { g_checks++; long long _a = (long long)(a), _b = (long long)(b); \
    if (_a != _b) { g_fail++; printf("FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)

static sc_rst_t rec(uint32_t n) { sc_rst_t r; sc_rst_make(&r, n); return r; }

// ---------------- crash record ----------------
static void test_rst_valid(void)
{
    sc_rst_t r = rec(0);
    EQ(r.magic, 0xDC50A11Eu); EQ(r.count, 0); EQ(r.check, 0xFFFFFFFFu);
    CHECK(sc_rst_valid(&r));
    r = rec(2); EQ(r.check, ~2u); CHECK(sc_rst_valid(&r));
    r = rec(0xFFFFFFFFu); CHECK(sc_rst_valid(&r));
    // each field alone broken
    r = rec(1); r.magic ^= 1; CHECK(!sc_rst_valid(&r));
    r = rec(1); r.magic = 0; CHECK(!sc_rst_valid(&r));
    r = rec(1); r.check = 1; CHECK(!sc_rst_valid(&r));            // check == count (not inverse)
    r = rec(1); r.check ^= 0x80000000u; CHECK(!sc_rst_valid(&r));
    r = rec(1); r.count = 2; CHECK(!sc_rst_valid(&r));            // count altered, check stale
    // garbage
    memset(&r, 0, sizeof r); CHECK(!sc_rst_valid(&r));            // zeroed RAM
    memset(&r, 0xFF, sizeof r); CHECK(!sc_rst_valid(&r));         // all ones: check == ~count is false (0xFFFFFFFF != 0)
    r.magic = SC_RST_MAGIC; r.count = 0xFFFFFFFFu; r.check = 0; CHECK(sc_rst_valid(&r));   // magic ok + consistent
    memset(&r, 0xA5, sizeof r); CHECK(!sc_rst_valid(&r));
}

static void crash_case(const sc_rst_t *r, sc_reset_class_t cls, uint32_t want_store, bool want_revert, int line)
{
    sc_crash_t c = sc_crash_boot(r, cls);
    g_checks++;
    if (c.store_count != want_store || c.revert != want_revert) {
        g_fail++;
        printf("FAIL %s:%d: crash_boot cls=%d count=%u -> store=%u revert=%d (want %u/%d)\n", __FILE__, line, (int)cls,
               (unsigned)r->count, (unsigned)c.store_count, c.revert, (unsigned)want_store, want_revert);
    }
}
#define CRASH(r, cls, s, rv) crash_case(&(r), cls, s, rv, __LINE__)

static void test_crash_boot(void)
{
    sc_rst_t r;
    // power-on always resets to 0 (valid record of any count)
    for (uint32_t n = 0; n <= 5; n++) { r = rec(n); CRASH(r, SC_RESET_POWERON, 0, false); }
    // other resets: +1, revert at SC_RESET_LIMIT (3); boundaries 2/3/4 are the interesting ones
    r = rec(0); CRASH(r, SC_RESET_OTHER, 1, false);
    r = rec(1); CRASH(r, SC_RESET_OTHER, 2, false);
    r = rec(2); CRASH(r, SC_RESET_OTHER, 0, true);    // 3rd crash in a row -> revert, stored count zeroed
    r = rec(3); CRASH(r, SC_RESET_OTHER, 0, true);    // (unreachable normally) 4
    r = rec(4); CRASH(r, SC_RESET_OTHER, 0, true);
    // counter value itself at the limit-1/limit/limit+1 as the *new* count
    EQ(SC_RESET_LIMIT, 3);
    // invalid record: power-on -> 0; other -> 1 (never revert on first sight)
    sc_rst_t bad[4];
    memset(&bad[0], 0, sizeof bad[0]);
    memset(&bad[1], 0xFF, sizeof bad[1]);
    bad[2] = rec(2); bad[2].magic ^= 0x100;           // would revert if it were trusted
    bad[3] = rec(2); bad[3].check = 7;                // ditto
    for (int i = 0; i < 4; i++) {
        CRASH(bad[i], SC_RESET_POWERON, 0, false);
        CRASH(bad[i], SC_RESET_OTHER, 1, false);
    }
    bad[0].magic = SC_RST_MAGIC; bad[0].count = 5; bad[0].check = 5;   // magic ok, check not inverse
    CRASH(bad[0], SC_RESET_OTHER, 1, false);
    // PINNED QUIRK: a forged-valid record with count 0xFFFFFFFF wraps to 0 and does NOT revert
    r = rec(0xFFFFFFFFu); CRASH(r, SC_RESET_OTHER, 0, false);
    r = rec(0xFFFFFFFEu); CRASH(r, SC_RESET_OTHER, 0, true);   // 0xFFFFFFFF >= 3
}

// full chain through make/boot, as main.c does: rst_store(store_count); revert -> restart with count 0
static void test_crash_sequence(void)
{
    sc_rst_t r; memset(&r, 0xFF, sizeof r);            // power loss: garbage .noinit
    sc_crash_t c = sc_crash_boot(&r, SC_RESET_POWERON); sc_rst_make(&r, c.store_count);
    EQ(r.count, 0); CHECK(!c.revert);
    c = sc_crash_boot(&r, SC_RESET_OTHER); sc_rst_make(&r, c.store_count); EQ(r.count, 1); CHECK(!c.revert);
    c = sc_crash_boot(&r, SC_RESET_OTHER); sc_rst_make(&r, c.store_count); EQ(r.count, 2); CHECK(!c.revert);
    c = sc_crash_boot(&r, SC_RESET_OTHER); sc_rst_make(&r, c.store_count); EQ(r.count, 0); CHECK(c.revert);
    // after the revert the stored record is valid and zero: the next non-power-on boot is crash #1
    CHECK(sc_rst_valid(&r));
    c = sc_crash_boot(&r, SC_RESET_OTHER); EQ(c.store_count, 1); CHECK(!c.revert);
    // a power-on in between clears the chain
    r = rec(2); c = sc_crash_boot(&r, SC_RESET_POWERON); sc_rst_make(&r, c.store_count);
    c = sc_crash_boot(&r, SC_RESET_OTHER); EQ(c.store_count, 1); CHECK(!c.revert);
}

// ---------------- unplug hatch ----------------
static void test_pwr(void)
{
    // active only for power-on with NVS
    CHECK(sc_pwr_hatch_active(SC_RESET_POWERON, true));
    CHECK(!sc_pwr_hatch_active(SC_RESET_POWERON, false));
    CHECK(!sc_pwr_hatch_active(SC_RESET_OTHER, true));
    CHECK(!sc_pwr_hatch_active(SC_RESET_OTHER, false));
    // next: +1 up to the limit, then back to 1 (stored >= limit never reverts by itself)
    EQ(SC_PWR_LIMIT, 3);
    EQ(sc_pwr_next(0), 1); EQ(sc_pwr_next(1), 2);
    EQ(sc_pwr_next(2), 3);                      // 2/3/4 boundary: stored 2 -> 3 = the revert boot
    EQ(sc_pwr_next(3), 1);                      // PINNED QUIRK: stored 3 (revert write failed earlier) restarts at 1
    EQ(sc_pwr_next(4), 1); EQ(sc_pwr_next(5), 1); EQ(sc_pwr_next(255), 1);
    // after the write
    sc_pwr_t p;
    p = sc_pwr_after_write(1, true); CHECK(p.pending); CHECK(!p.revert); EQ(p.shown, 1);
    p = sc_pwr_after_write(2, true); CHECK(p.pending); CHECK(!p.revert); EQ(p.shown, 2);
    p = sc_pwr_after_write(3, true); CHECK(p.pending); CHECK(p.revert); EQ(p.shown, 3);
    p = sc_pwr_after_write(4, true); CHECK(p.pending); CHECK(p.revert); EQ(p.shown, 4);
    // PINNED QUIRK: a failed write fails OPEN, even for the last power-up: no revert, no pending clear, nothing shown
    p = sc_pwr_after_write(3, false); CHECK(!p.pending); CHECK(!p.revert); EQ(p.shown, 0);
    p = sc_pwr_after_write(1, false); CHECK(!p.pending); CHECK(!p.revert); EQ(p.shown, 0);
}

// Model of the NVS counter + tick clear: n boots in a row, each unplugged after `life_s` seconds of uptime.
static bool hatch_run(int boots, uint32_t life_s, uint8_t *nvs, bool nvs_ok, bool write_ok)
{
    for (int i = 0; i < boots; i++) {
        if (!sc_pwr_hatch_active(SC_RESET_POWERON, nvs_ok)) return false;
        uint8_t v = sc_pwr_next(*nvs);
        if (write_ok) *nvs = v;
        sc_pwr_t p = sc_pwr_after_write(v, write_ok);
        if (p.revert) { *nvs = 0; return true; }
        sc_state_t s; sc_state_init(&s, false);
        s.pwr_pending = p.pending;
        for (uint32_t up = 1; up <= life_s; up++) {
            sc_tick_in_t in = { up, false, false, true };
            if (sc_tick(&s, &in).clear_pwr_boots) *nvs = 0;
        }
    }
    return false;
}

static void test_pwr_hatch_model(void)
{
    uint8_t nvs;
    nvs = 0; CHECK(!hatch_run(2, 5, &nvs, true, true)); EQ(nvs, 2);      // 2 quick unplugs: not yet
    nvs = 0; CHECK(hatch_run(3, 5, &nvs, true, true));  EQ(nvs, 0);      // 3rd: revert, counter zeroed
    nvs = 0; CHECK(hatch_run(4, 5, &nvs, true, true));  EQ(nvs, 0);
    nvs = 0; CHECK(hatch_run(3, 9, &nvs, true, true));                   // 9 s: not cleared -> still counts
    nvs = 0; CHECK(!hatch_run(3, 10, &nvs, true, true)); EQ(nvs, 0);     // 10 s: cleared every time -> never reverts
    nvs = 0; CHECK(!hatch_run(3, 11, &nvs, true, true)); EQ(nvs, 0);
    nvs = 0; CHECK(!hatch_run(50, 10, &nvs, true, true));
    nvs = 0; CHECK(!hatch_run(10, 5, &nvs, false, true)); EQ(nvs, 0);    // NVS unavailable: hatch fails open, no counting
    nvs = 0; CHECK(!hatch_run(10, 5, &nvs, true, false)); EQ(nvs, 0);    // NVS write fails: ditto
    nvs = 3; CHECK(!hatch_run(1, 5, &nvs, true, true)); EQ(nvs, 1);      // stored 3 -> 1, not revert
    nvs = 5; CHECK(!hatch_run(1, 5, &nvs, true, true)); EQ(nvs, 1);
}

// ---------------- trial ----------------
static void test_trial(void)
{
    uint8_t a[SC_SHA_LEN], b[SC_SHA_LEN];
    for (int i = 0; i < SC_SHA_LEN; i++) a[i] = b[i] = (uint8_t)(i * 7 + 1);
    EQ(SC_SHA_LEN, 32);
    CHECK(sc_kept_matches(true, true, 32, a, b));
    CHECK(!sc_kept_matches(false, true, 32, a, b));    // no NVS
    CHECK(!sc_kept_matches(true, false, 32, a, b));    // key missing / read error
    CHECK(!sc_kept_matches(true, true, 31, a, b));     // wrong stored length
    CHECK(!sc_kept_matches(true, true, 33, a, b));
    CHECK(!sc_kept_matches(true, true, 0, a, b));
    CHECK(!sc_kept_matches(false, false, 0, a, b));
    for (int i = 0; i < SC_SHA_LEN; i++) {             // a different SHA at any byte (first and last included)
        b[i] ^= 0x01; CHECK(!sc_kept_matches(true, true, 32, a, b)); b[i] ^= 0x01;
    }
    CHECK(sc_kept_matches(true, true, 32, a, b));
    // the timer runs exactly when not kept
    CHECK(sc_arm_trial(false)); CHECK(!sc_arm_trial(true));
    EQ(SC_TRIAL_US, 600000000LL);
}

// ---------------- tick ----------------
static sc_tick_out_t T(sc_state_t *s, uint32_t up, bool ip, bool http, bool nvs)
{
    sc_tick_in_t in = { up, ip, http, nvs };
    return sc_tick(s, &in);
}
static bool any(sc_tick_out_t o) { return o.start_ap || o.stop_ap || o.clear_pwr_boots || o.clear_crash_counter || o.write_kept; }

static void test_state_init(void)
{
    sc_state_t s; memset(&s, 0xFF, sizeof s);
    sc_state_init(&s, false);
    CHECK(!s.kept); CHECK(!s.ap_started); CHECK(!s.ap_up); CHECK(!s.pwr_pending); CHECK(!s.crash_cleared); EQ(s.tries, 0); EQ(s.noip_s, 0); EQ(s.ip_s, 0);
    memset(&s, 0xFF, sizeof s);
    sc_state_init(&s, true);
    CHECK(s.kept); CHECK(!s.ap_started); CHECK(!s.ap_up); CHECK(!s.pwr_pending); CHECK(!s.crash_cleared); EQ(s.tries, 0); EQ(s.noip_s, 0); EQ(s.ip_s, 0);
}

static void test_ap(void)
{
    for (int kept = 0; kept < 2; kept++) {             // trial and kept builds alike
        sc_state_t s; sc_state_init(&s, kept);
        for (uint32_t i = 1; i <= 59; i++) { CHECK(!T(&s, i, false, false, true).start_ap); }
        EQ(s.noip_s, 59);
        CHECK(!s.ap_started); CHECK(!s.ap_up);
        sc_tick_out_t o = T(&s, 60, false, false, true);
        CHECK(o.start_ap); CHECK(!o.stop_ap); CHECK(s.ap_started); CHECK(s.ap_up);
        EQ(SC_AP_AFTER_S, 60);
        for (uint32_t i = 61; i <= 200; i++) CHECK(!T(&s, i, false, false, true).start_ap);   // once per outage
    }
    // an IP at tick 59 restarts the count; the AP then needs 60 further no-IP ticks
    sc_state_t s; sc_state_init(&s, false);
    for (uint32_t i = 1; i <= 59; i++) T(&s, i, false, false, true);
    CHECK(!T(&s, 60, true, false, true).start_ap); EQ(s.noip_s, 0);
    for (uint32_t i = 61; i <= 119; i++) CHECK(!T(&s, i, false, false, true).start_ap);
    CHECK(T(&s, 120, false, false, true).start_ap);
    // an IP afterwards does not take the AP down at once (only 60 ticks in a row do), ap_started is never cleared
    { sc_tick_out_t o1 = T(&s, 121, true, true, true); CHECK(!o1.start_ap); CHECK(!o1.stop_ap); } CHECK(s.ap_started); CHECK(s.ap_up); EQ(s.ip_s, 1);
    // counter already past 60 with the AP down cannot start it (exact-equality rule): PINNED
    sc_state_t q; sc_state_init(&q, false); q.noip_s = 60;
    CHECK(!T(&q, 5, false, false, true).start_ap); CHECK(!q.ap_started);
    // AP already up when the counter reaches 60: no second start, flags stay
    sc_state_t r; sc_state_init(&r, false); r.ap_started = r.ap_up = true; r.noip_s = 59;
    CHECK(!T(&r, 5, false, false, true).start_ap); EQ(r.noip_s, 60); CHECK(r.ap_started); CHECK(r.ap_up);
    // the AP depends neither on nvs nor on http
    sc_state_t n; sc_state_init(&n, false);
    for (uint32_t i = 1; i < 60; i++) T(&n, i, false, true, false);
    CHECK(T(&n, 60, false, true, false).start_ap);
}

// The AP goes away once the STA has held an IP for SC_AP_OFF_S ticks in a row; a later outage brings it back.
static void test_ap_off(void)
{
    EQ(SC_AP_OFF_S, 60);
    sc_state_t s; sc_state_init(&s, true);
    for (uint32_t i = 1; i <= 60; i++) T(&s, i, false, false, true);
    CHECK(s.ap_up);
    for (uint32_t i = 61; i <= 119; i++) { CHECK(!T(&s, i, true, true, true).stop_ap); CHECK(s.ap_up); }
    EQ(s.ip_s, 59);
    sc_tick_out_t o = T(&s, 120, true, true, true);
    CHECK(o.stop_ap); CHECK(!o.start_ap); CHECK(!s.ap_up); CHECK(s.ap_started);
    for (uint32_t i = 121; i <= 300; i++) CHECK(!T(&s, i, true, true, true).stop_ap);   // once
    // a dropout inside the 60 s starts the count over
    sc_state_t d; sc_state_init(&d, true);
    for (uint32_t i = 1; i <= 60; i++) T(&d, i, false, false, true);
    for (uint32_t i = 61; i <= 100; i++) T(&d, i, true, true, true);
    CHECK(!T(&d, 101, false, true, true).stop_ap); EQ(d.ip_s, 0);
    for (uint32_t i = 102; i <= 160; i++) CHECK(!T(&d, i, true, true, true).stop_ap);
    CHECK(T(&d, 161, true, true, true).stop_ap);
    // after a stop, 60 more ticks without IP bring the AP back
    for (uint32_t i = 162; i <= 220; i++) CHECK(!T(&d, i, false, true, true).start_ap);
    CHECK(T(&d, 221, false, true, true).start_ap); CHECK(d.ap_up);
    // no AP up: an IP never stops anything and ip_s stays 0
    sc_state_t n; sc_state_init(&n, true);
    for (uint32_t i = 1; i <= 100; i++) CHECK(!any(T(&n, i, true, true, true)));
    EQ(n.ip_s, 0);
}

static void test_pwr_clear(void)
{
    sc_state_t s; sc_state_init(&s, false); s.pwr_pending = true;
    EQ(SC_PWR_CLEAR_S, 10);
    CHECK(!T(&s, 9, true, false, true).clear_pwr_boots); CHECK(s.pwr_pending);
    CHECK(T(&s, 10, true, false, true).clear_pwr_boots);  CHECK(!s.pwr_pending);
    CHECK(!T(&s, 11, true, false, true).clear_pwr_boots);               // once only
    sc_state_t t; sc_state_init(&t, false); t.pwr_pending = true;
    CHECK(T(&t, 11, true, false, true).clear_pwr_boots);                // 11 clears too (late first tick)
    sc_state_t u; sc_state_init(&u, false);                              // not pending (non-power-on boot): never
    CHECK(!T(&u, 10, true, false, true).clear_pwr_boots); CHECK(!T(&u, 1000, true, false, true).clear_pwr_boots);
    // nvs_ok is not an input of the clear (pending is only set when NVS worked at boot)
    sc_state_t v; sc_state_init(&v, false); v.pwr_pending = true;
    CHECK(T(&v, 10, false, false, false).clear_pwr_boots);
}

static void test_crash_clear(void)
{
    EQ(SC_CRASH_CLEAR_S, 600);
    sc_state_t s; sc_state_init(&s, true);
    CHECK(!T(&s, 599, true, true, true).clear_crash_counter); CHECK(!s.crash_cleared);
    CHECK(T(&s, 600, true, true, true).clear_crash_counter);  CHECK(s.crash_cleared);
    CHECK(!T(&s, 601, true, true, true).clear_crash_counter);           // once per boot
    sc_state_t t; sc_state_init(&t, true);
    CHECK(T(&t, 601, true, true, true).clear_crash_counter);            // first tick seen at 601
    sc_state_t u; sc_state_init(&u, false);                              // a build on trial never clears
    CHECK(!T(&u, 600, false, false, true).clear_crash_counter); CHECK(!T(&u, 5000, false, false, false).clear_crash_counter);
    CHECK(!u.crash_cleared);
    // independent of ip/http/nvs when kept
    sc_state_t v; sc_state_init(&v, true);
    CHECK(T(&v, 600, false, false, false).clear_crash_counter);
    // PINNED: a trial build that becomes kept exactly at 600 clears the counter one tick later, not in the same tick
    sc_state_t w; sc_state_init(&w, false); w.tries = 0;
    sc_tick_out_t o = T(&w, 600, true, true, true);
    CHECK(o.write_kept); CHECK(!o.clear_crash_counter);
    sc_kept_write_done(&w, true);
    CHECK(T(&w, 601, true, true, true).clear_crash_counter);
}

static void test_kept(void)
{
    EQ(SC_STABLE_S, 60); EQ(SC_KEPT_TRIES, 3);
    // every combination of the five conditions: write only when all hold
    for (int m = 0; m < 32; m++) {
        bool nvs = m & 1, ip = m & 2, http = m & 4, up60 = m & 8, kept = m & 16;
        sc_state_t s; sc_state_init(&s, kept);
        sc_tick_out_t o = T(&s, up60 ? 60 : 59, ip, http, nvs);
        bool want = nvs && ip && http && up60 && !kept;
        EQ(o.write_kept, want);
        EQ(s.tries, want ? 1 : 0);
    }
    // uptime boundary 59/60/61 explicitly
    sc_state_t s; sc_state_init(&s, false);
    CHECK(!T(&s, 59, true, true, true).write_kept); EQ(s.tries, 0);
    CHECK(T(&s, 60, true, true, true).write_kept);
    sc_state_t t; sc_state_init(&t, false);
    CHECK(T(&t, 61, true, true, true).write_kept);
    // write failure: retried on consecutive ticks, exactly SC_KEPT_TRIES times, then never again this boot
    sc_state_t f; sc_state_init(&f, false);
    for (uint32_t up = 60; up < 63; up++) {
        CHECK(T(&f, up, true, true, true).write_kept);
        sc_kept_write_done(&f, false);
        CHECK(!f.kept);
    }
    EQ(f.tries, 3);
    for (uint32_t up = 63; up < 700; up += 37) CHECK(!any(T(&f, up, true, true, true)) || f.crash_cleared);
    CHECK(!T(&f, 800, true, true, true).write_kept);
    // success on the 2nd try (tries == 1 before) and on the 3rd (tries == 2 before) both work; then no more writes
    sc_state_t g; sc_state_init(&g, false);
    CHECK(T(&g, 60, true, true, true).write_kept); sc_kept_write_done(&g, false);
    CHECK(T(&g, 61, true, true, true).write_kept); sc_kept_write_done(&g, true);
    CHECK(g.kept); EQ(g.tries, 2);
    CHECK(!T(&g, 62, true, true, true).write_kept);
    sc_state_t h; sc_state_init(&h, false);
    CHECK(T(&h, 60, true, true, true).write_kept); sc_kept_write_done(&h, false);
    CHECK(T(&h, 61, true, true, true).write_kept); sc_kept_write_done(&h, false);
    CHECK(T(&h, 62, true, true, true).write_kept); sc_kept_write_done(&h, true);
    CHECK(h.kept);
    // losing the IP or the http flag after a failed first try pauses the retries (they are not spaced, just conditional)
    sc_state_t i; sc_state_init(&i, false);
    CHECK(T(&i, 60, true, true, true).write_kept); sc_kept_write_done(&i, false);
    CHECK(!T(&i, 61, false, true, true).write_kept);
    CHECK(T(&i, 62, true, true, true).write_kept);
    // write_done(true) on an already-kept state keeps it kept
    sc_state_t k; sc_state_init(&k, true); sc_kept_write_done(&k, true); CHECK(k.kept);
    sc_state_t k2; sc_state_init(&k2, true); sc_kept_write_done(&k2, false); CHECK(k2.kept);   // failure never un-keeps
}

static void test_tick_independence(void)
{
    // all four outputs can fire in one tick without disturbing each other
    sc_state_t s; sc_state_init(&s, true); s.pwr_pending = true; s.noip_s = 59;
    sc_tick_out_t o = T(&s, 600, false, false, true);
    CHECK(o.start_ap); CHECK(!o.stop_ap); CHECK(o.clear_pwr_boots); CHECK(o.clear_crash_counter); CHECK(!o.write_kept);
    sc_state_t t; sc_state_init(&t, false); t.pwr_pending = true; t.noip_s = 59;
    // trial build with ip => noip resets, so no AP, but clear + kept-write fire together at 60
    o = T(&t, 60, true, true, true);
    CHECK(!o.start_ap); CHECK(o.clear_pwr_boots); CHECK(!o.clear_crash_counter); CHECK(o.write_kept);
    // idle tick: nothing
    sc_state_t u; sc_state_init(&u, false);
    CHECK(!any(T(&u, 1, true, false, true)));
}

// A healthy trial build end to end: IP at 5 s, first firmware-served request at 10 s, kept at 60 s, crash counter cleared at 600 s.
static void test_timeline(void)
{
    sc_state_t s; sc_state_init(&s, false);
    int writes = 0, aps = 0, clears = 0;
    for (uint32_t up = 1; up <= 700; up++) {
        sc_tick_out_t o = T(&s, up, up >= 5, up >= 10, true);
        if (o.start_ap) aps++;
        if (o.clear_crash_counter) { clears++; EQ(up, 600); }
        if (o.write_kept) { writes++; EQ(up, 60); sc_kept_write_done(&s, true); }
    }
    EQ(writes, 1); EQ(aps, 0); EQ(clears, 1);
    CHECK(s.kept);
}

// ---------------- /safety rules ----------------
static void test_token(void)
{
    for (int m = 0; m < 8; m++) {
        bool ready = m & 1, tok = m & 2, ap = m & 4;
        sc_verdict_t rv = !ready ? SC_NOT_READY : tok ? SC_ALLOW : SC_DENY_TOKEN;
        EQ(sc_revert_verdict(ready, tok), rv);
        EQ(sc_flash_verdict(ap, ready, tok), ap ? SC_DENY_AP : rv);
    }
    // spot rows spelled out: no token loaded -> 503 whatever is sent; a loaded token is always required; AP kills /flash
    EQ(sc_revert_verdict(false, false), SC_NOT_READY);
    EQ(sc_revert_verdict(false, true), SC_NOT_READY);
    EQ(sc_revert_verdict(true, false), SC_DENY_TOKEN);
    EQ(sc_revert_verdict(true, true), SC_ALLOW);
    EQ(sc_flash_verdict(true, true, true), SC_DENY_AP);
    EQ(sc_flash_verdict(true, false, false), SC_DENY_AP);
    EQ(sc_flash_verdict(false, false, true), SC_NOT_READY);
    EQ(sc_flash_verdict(false, true, false), SC_DENY_TOKEN);
    EQ(sc_flash_verdict(false, true, true), SC_ALLOW);
}

static void test_ap_allows(void)
{
    for (int ap_up = 0; ap_up < 2; ap_up++)
        for (int from_ap = 0; from_ap < 2; from_ap++)
            for (int rt = SC_ROUTE_OTHER; rt <= SC_ROUTE_SETUP; rt++) {
                bool want = !(ap_up && from_ap) || rt != SC_ROUTE_OTHER;
                EQ(sc_ap_allows(ap_up, from_ap, (sc_route_t)rt), want);
            }
    CHECK(!sc_ap_allows(true, true, SC_ROUTE_OTHER));    // upstream /status and everything else: 403 on the AP side
    CHECK(sc_ap_allows(true, true, SC_ROUTE_STATUS));
    CHECK(sc_ap_allows(true, true, SC_ROUTE_REVERT));
    CHECK(sc_ap_allows(true, true, SC_ROUTE_SETUP));     // the setup page: the only way a clock with no network gets one
    CHECK(sc_ap_allows(true, false, SC_ROUTE_SETUP));
    CHECK(sc_ap_allows(false, true, SC_ROUTE_SETUP));
    CHECK(sc_ap_allows(false, false, SC_ROUTE_SETUP));
    CHECK(sc_ap_allows(true, false, SC_ROUTE_OTHER));    // a LAN client while the AP is up is not restricted
    CHECK(sc_ap_allows(false, true, SC_ROUTE_OTHER));    // no AP up: nobody is an AP client
}

int main(void)
{
    test_rst_valid();
    test_crash_boot();
    test_crash_sequence();
    test_pwr();
    test_pwr_hatch_model();
    test_trial();
    test_state_init();
    test_ap();
    test_ap_off();
    test_pwr_clear();
    test_crash_clear();
    test_kept();
    test_tick_independence();
    test_timeline();
    test_token();
    test_ap_allows();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
