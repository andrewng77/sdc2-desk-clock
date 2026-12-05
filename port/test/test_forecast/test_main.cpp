// Host tests for the 5-day forecast: aggregation (FcAgg), label, the info-line items it adds, and fmt2 (the "%.2f" replacement).
#include <unity.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <string>
#include "config.h"
#include "fmt2.h"
#include "fonts.h"
#include "forecast.h"
#include "i18n.h"
#include "info.h"

static void tz(const char *z) { setenv("TZ", z, 1); tzset(); }
static const char *SGT = "SGT-8";                    // UTC+8, no DST
static const char *NYC = "EST5EDT,M3.2.0,M11.1.0";   // UTC-5 / -4 with DST
static const char *IST = "IST-5:30";                 // UTC+5:30

void setUp() { setLang(Lang::En); tz(SGT); }
void tearDown() { tz(SGT); }

static uint32_t utc(int y, int mo, int d, int h, int mi = 0) {
    struct tm t{};
    t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi;
    return uint32_t(timegm(&t));
}
static std::string label(const FcDay &d) { std::string w = fcWord(d); return fcLabel(d) + (w.empty() ? "" : " " + w); }  // as one line

// 3-hourly steps from `first`, n of them; every one with the same values
static void feed(FcAgg &a, uint32_t first, int n, int lo, int hi, int id) { for (int i = 0; i < n; i++) a.add(first + 10800u * i, lo, hi, id); }

void test_condition_classes_and_severity_order() {
    TEST_ASSERT_EQUAL(int(FcCls::Storm), int(fcClass(200)));
    TEST_ASSERT_EQUAL(int(FcCls::Storm), int(fcClass(232)));
    TEST_ASSERT_EQUAL(int(FcCls::Drizzle), int(fcClass(300)));
    TEST_ASSERT_EQUAL(int(FcCls::Rain), int(fcClass(502)));
    TEST_ASSERT_EQUAL(int(FcCls::Rain), int(fcClass(531)));
    TEST_ASSERT_EQUAL(int(FcCls::Snow), int(fcClass(601)));
    TEST_ASSERT_EQUAL(int(FcCls::Clouds), int(fcClass(741)));  // mist / fog rank as clouds
    TEST_ASSERT_EQUAL(int(FcCls::Clear), int(fcClass(800)));
    TEST_ASSERT_EQUAL(int(FcCls::Clouds), int(fcClass(801)));
    TEST_ASSERT_EQUAL(int(FcCls::Clouds), int(fcClass(804)));
    TEST_ASSERT_EQUAL(int(FcCls::None), int(fcClass(0)));
    TEST_ASSERT_EQUAL(int(FcCls::None), int(fcClass(-5)));
    TEST_ASSERT_EQUAL(int(FcCls::None), int(fcClass(999)));
    // thunder > snow > rain > drizzle > clouds > clear: whichever order the steps come in, the worst class wins
    const int ids[] = {800, 803, 301, 501, 601, 211};  // least ... most severe
    for (int worse = 1; worse < 6; worse++)
        for (int better = 0; better < worse; better++)
            for (int order = 0; order < 2; order++) {
                FcAgg a(utc(2026, 12, 5, 0));
                int first = order ? ids[worse] : ids[better], second = order ? ids[better] : ids[worse];
                a.add(utc(2026, 12, 5, 6), 250, 300, first);
                a.add(utc(2026, 12, 5, 9), 250, 300, second);
                FcDay d[FC_DAYS];
                TEST_ASSERT_EQUAL(1, a.finish(d));
                TEST_ASSERT_EQUAL_MESSAGE(ids[worse], d[0].id, "the more severe step stands for the day");
                TEST_ASSERT_EQUAL(int(fcClass(ids[worse])), int(d[0].cls));
            }
}

void test_min_max_over_the_day_and_label() {
    FcAgg a(utc(2026, 12, 4, 20));  // Fri 04:00 SGT on Dec 5 -> today is Sat Dec 5
    uint32_t t = utc(2026, 12, 5, 0);  // 08:00 SGT
    a.add(t, 262, 281, 500);
    a.add(t + 10800, 270, 312, 500);
    a.add(t + 21600, 255, 300, 804);
    FcDay d[FC_DAYS];
    TEST_ASSERT_EQUAL(1, a.finish(d));
    TEST_ASSERT_EQUAL(312, d[0].hi);
    TEST_ASSERT_EQUAL(255, d[0].lo);
    TEST_ASSERT_EQUAL(6, d[0].wday);  // Saturday
    TEST_ASSERT_EQUAL_STRING("Sat 31\xC2\xB0/26\xC2\xB0 rain", label(d[0]).c_str());  // 31.2 -> 31, 25.5 -> 26 (half away from zero)
}

void test_rounding_and_negative_temperatures() {
    TEST_ASSERT_EQUAL(27, fcRound(265));
    TEST_ASSERT_EQUAL(26, fcRound(264));
    TEST_ASSERT_EQUAL(-1, fcRound(-5));
    TEST_ASSERT_EQUAL(0, fcRound(-4));  // never "-0"
    TEST_ASSERT_EQUAL(0, fcRound(4));
    TEST_ASSERT_EQUAL(-27, fcRound(-265));
    TEST_ASSERT_EQUAL(-3, fcRound(-26));
    FcAgg a(utc(2026, 1, 9, 0));
    feed(a, utc(2026, 1, 9, 3), 1, -83, -29, 601);
    feed(a, utc(2026, 1, 9, 6), 1, -83, -29, 601);
    FcDay d[FC_DAYS];
    TEST_ASSERT_EQUAL(1, a.finish(d));
    TEST_ASSERT_EQUAL_STRING("Fri -3\xC2\xB0/-8\xC2\xB0 snow", label(d[0]).c_str());
    FcAgg b(utc(2026, 1, 9, 0));
    feed(b, utc(2026, 1, 9, 3), 2, -4, 4, 800);
    TEST_ASSERT_EQUAL(1, b.finish(d));
    TEST_ASSERT_EQUAL_STRING("Fri 0\xC2\xB0/0\xC2\xB0 clear", label(d[0]).c_str());
}

void test_condition_words() {
    struct { int id; const char *word; } w[] = {{800, "clear"}, {802, "cloudy"}, {300, "drizzle"}, {500, "rain"}, {600, "snow"}, {211, "storm"}};
    for (auto &x : w) {
        FcDay d;
        d.wday = 1; d.hi = 200; d.lo = 100; d.cls = fcClass(x.id); d.id = uint16_t(x.id);
        TEST_ASSERT_EQUAL_STRING((std::string("Mon 20\xC2\xB0/10\xC2\xB0 ") + x.word).c_str(), label(d).c_str());
    }
    FcDay n;  // no usable condition id: no word
    n.wday = 0; n.hi = 200; n.lo = 100;
    TEST_ASSERT_EQUAL_STRING("Sun 20\xC2\xB0/10\xC2\xB0", label(n).c_str());
}

void test_local_day_boundaries_follow_the_clock_time_zone() {
    // 15:30 UTC = 23:30 SGT (Dec 5), 16:30 UTC = 00:30 SGT (Dec 6)
    FcAgg a(utc(2026, 12, 5, 12));
    a.add(utc(2026, 12, 5, 15, 30), 250, 260, 800);
    a.add(utc(2026, 12, 5, 16, 30), 240, 270, 500);
    a.add(utc(2026, 12, 5, 18, 30), 230, 280, 500);
    FcDay d[FC_DAYS];
    // today (Sat) has only the 23:30 step left -> skipped; Sunday has two
    TEST_ASSERT_EQUAL(1, a.finish(d));
    TEST_ASSERT_EQUAL(0, d[0].wday);
    TEST_ASSERT_EQUAL(230, d[0].lo);
    TEST_ASSERT_EQUAL(280, d[0].hi);
    // the same instants in New York (UTC-5): all three are Dec 5 afternoon, one day
    tz(NYC);
    FcAgg b(utc(2026, 12, 5, 12));
    b.add(utc(2026, 12, 5, 15, 30), 250, 260, 800);
    b.add(utc(2026, 12, 5, 16, 30), 240, 270, 500);
    b.add(utc(2026, 12, 5, 18, 30), 230, 280, 500);
    TEST_ASSERT_EQUAL(1, b.finish(d));
    TEST_ASSERT_EQUAL(6, d[0].wday);
    // India UTC+5:30: midnight is 18:30 UTC
    tz(IST);
    FcAgg c(utc(2026, 12, 5, 6));
    c.add(utc(2026, 12, 5, 12), 250, 260, 800);       // 17:30 IST Sat
    c.add(utc(2026, 12, 5, 15), 250, 260, 800);       // 20:30 IST Sat
    c.add(utc(2026, 12, 5, 18, 29), 100, 110, 800);   // 23:59 IST Sat
    c.add(utc(2026, 12, 5, 18, 30), 100, 400, 500);   // 00:00 IST Sun
    c.add(utc(2026, 12, 5, 21, 30), 100, 400, 500);   // 03:00 IST Sun
    TEST_ASSERT_EQUAL(2, c.finish(d));
    TEST_ASSERT_EQUAL(6, d[0].wday);
    TEST_ASSERT_EQUAL(100, d[0].lo);
    TEST_ASSERT_EQUAL(260, d[0].hi);
    TEST_ASSERT_EQUAL(0, d[1].wday);
    TEST_ASSERT_EQUAL(400, d[1].hi);
}

void test_dst_day_is_one_day() {
    tz(NYC);  // 2026-03-08 02:00 EST -> 03:00 EDT: a 23-hour day
    FcAgg a(utc(2026, 3, 8, 3));  // Sun 22:00 EST on Mar 7: today is Sat Mar 7
    for (int i = 0; i < 40; i++) a.add(utc(2026, 3, 8, 3) + 10800u * i, 100, 150, 800);
    FcDay d[FC_DAYS];
    int n = a.finish(d);
    TEST_ASSERT_EQUAL(5, n);
    for (int i = 1; i < n; i++) TEST_ASSERT_EQUAL(d[i - 1].day + 1, d[i].day);
    TEST_ASSERT_EQUAL(0, d[0].wday);  // Sat Mar 7 has one step left (22:00 EST): skipped; Sunday Mar 8, the 23-hour day, is first
}

void test_today_only_with_two_or_more_steps_left() {
    uint32_t now = utc(2026, 12, 5, 4);  // 12:00 SGT Sat
    for (int left = 0; left <= 4; left++) {
        FcAgg a(now);
        // steps still to come today: 15:00, 18:00, 21:00, (24:00 is tomorrow) -> `left` of them (max 3), then tomorrow's
        for (int i = 0; i < left && i < 3; i++) a.add(utc(2026, 12, 5, 7) + 10800u * i, 250, 300, 500);
        feed(a, utc(2026, 12, 5, 16), 8, 240, 310, 803);  // 00:00 .. 21:00 SGT on Sunday
        FcDay d[FC_DAYS];
        int n = a.finish(d);
        bool todayIn = left >= 2;
        TEST_ASSERT_EQUAL(todayIn ? 2 : 1, n);
        TEST_ASSERT_EQUAL(todayIn ? 6 : 0, d[0].wday);
    }
}

void test_forty_steps_make_five_days() {
    // now = 09:05 SGT, the first step 12:00 SGT: today has 4 steps -> included; 40 steps = Sat (4) + Sun..Wed (8 each) + Thu (4)
    uint32_t now = utc(2026, 12, 5, 1, 5), first = utc(2026, 12, 5, 4);
    FcAgg a(now);
    feed(a, first, 40, 250, 300, 800);
    FcDay d[FC_DAYS];
    TEST_ASSERT_EQUAL(FC_DAYS, a.finish(d));
    TEST_ASSERT_EQUAL(6, d[0].wday);
    TEST_ASSERT_EQUAL(3, d[4].wday);  // Wed: the Thursday remainder is left out
    // now = 23:05 SGT, first step 00:00 SGT tomorrow (8 per day): today has no step -> Sun..Thu
    FcAgg b(utc(2026, 12, 5, 15, 5));
    feed(b, utc(2026, 12, 5, 16), 40, 250, 300, 800);
    TEST_ASSERT_EQUAL(FC_DAYS, b.finish(d));
    TEST_ASSERT_EQUAL(0, d[0].wday);
    TEST_ASSERT_EQUAL(4, d[4].wday);
    // now = 20:30 SGT, 1 step left today (21:00) -> skipped, the days after it: Sun..Thu (Thu is partial but present)
    FcAgg c(utc(2026, 12, 5, 12, 30));
    feed(c, utc(2026, 12, 5, 13), 40, 250, 300, 800);
    TEST_ASSERT_EQUAL(FC_DAYS, c.finish(d));
    TEST_ASSERT_EQUAL(0, d[0].wday);
    TEST_ASSERT_EQUAL(4, d[4].wday);
}

void test_missing_and_odd_data() {
    FcDay d[FC_DAYS];
    FcAgg none(utc(2026, 12, 5, 0));
    TEST_ASSERT_EQUAL(0, none.finish(d));
    // a single step of tomorrow still counts (only today needs 2)
    FcAgg one(utc(2026, 12, 5, 0));
    one.add(utc(2026, 12, 5, 20), 250, 270, 800);
    TEST_ASSERT_EQUAL(1, one.finish(d));
    // steps of past days are never shown
    FcAgg past(utc(2026, 12, 5, 0));
    feed(past, utc(2026, 12, 3, 0), 8, 250, 300, 800);
    TEST_ASSERT_EQUAL(0, past.finish(d));
    // no id at all: temperatures only, no word, no icon; a later id fills it in
    FcAgg noid(utc(2026, 12, 5, 0));
    noid.add(utc(2026, 12, 5, 6), 250, 300, 0);
    noid.add(utc(2026, 12, 5, 9), 240, 310, 0);
    TEST_ASSERT_EQUAL(1, noid.finish(d));
    TEST_ASSERT_EQUAL(int(FcCls::None), int(d[0].cls));
    noid.add(utc(2026, 12, 5, 12), 240, 310, 800);
    TEST_ASSERT_EQUAL(1, noid.finish(d));
    TEST_ASSERT_EQUAL(int(FcCls::Clear), int(d[0].cls));
    // min > max is swapped; nonsense temperatures are dropped
    FcAgg odd(utc(2026, 12, 5, 0));
    odd.add(utc(2026, 12, 5, 6), 300, 250, 800);
    odd.add(utc(2026, 12, 5, 9), -5000, 5000, 800);
    odd.add(utc(2026, 12, 5, 9), 260, 280, 800);
    TEST_ASSERT_EQUAL(1, odd.finish(d));
    TEST_ASSERT_EQUAL(250, d[0].lo);
    TEST_ASSERT_EQUAL(300, d[0].hi);
    // steps out of order, a duplicate time and far more days than fit: still sorted, bounded
    FcAgg messy(utc(2026, 12, 5, 0));
    messy.add(utc(2026, 12, 7, 6), 200, 210, 800);
    messy.add(utc(2026, 12, 5, 6), 250, 260, 800);
    messy.add(utc(2026, 12, 5, 6), 250, 260, 800);
    messy.add(utc(2026, 12, 6, 6), 220, 230, 800);
    for (int i = 0; i < 20; i++) messy.add(utc(2026, 12, 20 + i, 6), 100, 110, 800);
    int n = messy.finish(d);
    TEST_ASSERT_EQUAL(FC_DAYS, n);
    for (int i = 1; i < n; i++) TEST_ASSERT_TRUE(d[i - 1].day < d[i].day);
    TEST_ASSERT_EQUAL(6, d[0].wday);
}

// ---- the info line ----
static Info::Card at(const Info &in, uint32_t now) { return in.card(now, 12 * 32 + 5, 0); }
static void withDays(Info &in, uint32_t now, int32_t today) {
    FcAgg a(utc(2026, 12, 5, 1));
    feed(a, utc(2026, 12, 5, 4), 40, 250, 300, 500);
    FcDay d[FC_DAYS];
    int n = a.finish(d);
    in.onForecastDays(d, n, now);
    in.setDay(today, 6);
}

void test_card_rotation_weather_first_then_the_days() {
    tz(SGT);
    int32_t today = daysFromCivil(2026, 12, 5);
    Info in;
    in.onWeather(WeatherNow{802, 30, 2, 34, false}, 0);
    withDays(in, 0, today);
    uint32_t t = 0;
    Info::Card c = at(in, t);
    TEST_ASSERT_EQUAL(6, c.items);
    TEST_ASSERT_EQUAL(0, c.index);
    TEST_ASSERT_EQUAL_STRING("+30\xC2\xB0 cloudy", c.line1.c_str());  // the current weather stays first
    const char *want[] = {"Sat 30\xC2\xB0/25\xC2\xB0", "Sun 30\xC2\xB0/25\xC2\xB0", "Mon 30\xC2\xB0/25\xC2\xB0",
                          "Tue 30\xC2\xB0/25\xC2\xB0", "Wed 30\xC2\xB0/25\xC2\xB0"};
    for (int i = 0; i < 5; i++) {
        c = at(in, uint32_t(i + 1) * Info::CARD_STEP_MS);
        TEST_ASSERT_EQUAL(i + 1, c.index);
        TEST_ASSERT_EQUAL_STRING(want[i], c.line1.c_str());
        TEST_ASSERT_EQUAL_STRING("rain", c.line2.c_str());
        TEST_ASSERT_EQUAL(int(InfoIcon::Rain), int(c.icon));
    }
    c = at(in, 6 * Info::CARD_STEP_MS);  // wraps back to the weather
    TEST_ASSERT_EQUAL(0, c.index);
    TEST_ASSERT_EQUAL_STRING("+30\xC2\xB0 cloudy", c.line1.c_str());
}

void test_card_days_sit_before_meetings_and_today() {
    int32_t today = daysFromCivil(2026, 12, 5);
    Info in;
    in.onWeather(WeatherNow{800, 20, 2, 20, false}, 0);
    withDays(in, 0, today);
    for (int i = 0; i < 288; i++) in.onAnswer(12 * 32 + 5);
    Info::Card c = in.card(0, 12 * 32 + 5, 0);
    TEST_ASSERT_EQUAL(7, c.items);  // weather + 5 days + today with Claude
    c = in.card(6 * Info::CARD_STEP_MS, 12 * 32 + 5, 0);
    TEST_ASSERT_EQUAL_STRING("Today", std::string(c.line1.c_str()).substr(0, 5).c_str());
    // no current weather (stale): the days still show, first
    Info only;
    withDays(only, 0, today);
    c = at(only, 0);
    TEST_ASSERT_EQUAL(5, c.items);
    TEST_ASSERT_EQUAL_STRING("Sat 30\xC2\xB0/25\xC2\xB0", c.line1.c_str());
    TEST_ASSERT_EQUAL_STRING("rain", c.line2.c_str());
}

void test_card_days_are_fresh_for_six_hours() {
    int32_t today = daysFromCivil(2026, 12, 5);
    Info in;
    withDays(in, 1000, today);
    TEST_ASSERT_EQUAL(5, at(in, 1000 + Info::FC_DAYS_FRESH_MS - 1).items);
    TEST_ASSERT_EQUAL(0, at(in, 1000 + Info::FC_DAYS_FRESH_MS).items);
    TEST_ASSERT_EQUAL(0, at(in, 1000 + Info::FC_DAYS_FRESH_MS + 5).items);
    withDays(in, 1000, today);  // a new answer starts a new period
    in.forecastDaysOff();       // weather switched off: gone at once
    TEST_ASSERT_EQUAL(0, at(in, 1001).items);
    in.onForecastDays(nullptr, 0, 5000);
    TEST_ASSERT_EQUAL(0, at(in, 5001).items);
}

void test_card_drops_days_that_have_passed() {
    int32_t today = daysFromCivil(2026, 12, 5);
    Info in;
    withDays(in, 0, today);
    TEST_ASSERT_EQUAL(5, at(in, 1000).items);
    in.setDay(today + 1, 0);  // midnight passed: Saturday goes, Sunday is today
    Info::Card c = at(in, 1000);
    TEST_ASSERT_EQUAL(4, c.items);
    TEST_ASSERT_EQUAL_STRING("Sun 30\xC2\xB0/25\xC2\xB0", c.line1.c_str());
    in.setDay(today + 5, 4);  // everything is in the past
    TEST_ASSERT_EQUAL(0, at(in, 1000).items);
    in.setDay(-1, -1);  // time not known: show what there is
    TEST_ASSERT_EQUAL(5, at(in, 1000).items);
}

void test_card_icons_by_condition() {
    struct { int id; InfoIcon icon; } t[] = {{800, InfoIcon::Sun}, {801, InfoIcon::SunCloud}, {802, InfoIcon::SunCloud},
                                            {803, InfoIcon::Cloud}, {804, InfoIcon::Cloud}, {741, InfoIcon::Cloud},
                                            {300, InfoIcon::Rain}, {502, InfoIcon::Rain}, {601, InfoIcon::Snow}, {211, InfoIcon::Storm}};
    for (auto &x : t) {
        Info in;
        FcAgg a(utc(2026, 12, 5, 0));
        feed(a, utc(2026, 12, 5, 6), 3, 250, 300, x.id);
        FcDay d[FC_DAYS];
        in.onForecastDays(d, a.finish(d), 0);
        in.setDay(daysFromCivil(2026, 12, 5), 6);
        TEST_ASSERT_EQUAL_MESSAGE(int(x.icon), int(at(in, 0).icon), std::to_string(x.id).c_str());
    }
    Info in;  // no condition: no icon
    FcAgg a(utc(2026, 12, 5, 0));
    feed(a, utc(2026, 12, 5, 6), 3, 250, 300, 0);
    FcDay d[FC_DAYS];
    in.onForecastDays(d, a.finish(d), 0);
    TEST_ASSERT_EQUAL(int(InfoIcon::None), int(at(in, 0).icon));
}

// the card's text areas with the port's own (English subset) fonts: line 1 in F_S, line 2 in F_S3
static int advance(const uint8_t *f, const std::string &s) {  // VLW4: u16 count at 1, 9-byte records from 8: u16 unicode, w, h, advance
    int n = f[1] | f[2] << 8, w = 0;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        int len = c < 0x80 ? 1 : 2;  // ASCII and the degree sign
        unsigned cp = len == 1 ? c : ((c & 0x1F) << 6 | (s[i + 1] & 0x3F));
        i += len;
        bool found = false;
        for (int k = 0; k < n && !found; k++)
            if ((f[8 + 9 * k] | f[9 + 9 * k] << 8) == int(cp)) { w += f[12 + 9 * k]; found = true; }
        if (!found) { char m[64]; snprintf(m, sizeof m, "glyph U+%04X missing from the English font subset", cp); TEST_FAIL_MESSAGE(m); }
    }
    return w;
}

void test_forecast_text_fits_the_card() {
    int lineW = lay::INFO_W - lay::INFO_TEXT_DX - lay::INFO_PAD_R;
    const char *days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    for (const char *d : days)  // the widest numbers and every weekday name
        for (int hi : {88, -88, 8, -8, 0})
            for (int lo : {-88, 88, -8, 8, 0}) {
                std::string l1 = std::string(d) + " " + std::to_string(hi) + "\xC2\xB0/" + std::to_string(lo) + "\xC2\xB0";
                TEST_ASSERT_TRUE_MESSAGE(advance(F_S, l1) <= lineW, l1.c_str());
            }
    for (const char *w : {"clear", "cloudy", "drizzle", "rain", "snow", "storm"}) TEST_ASSERT_TRUE_MESSAGE(advance(F_S3, w) <= lineW, w);
    for (int cls = 0; cls <= 6; cls++) {  // and what fcLabel really makes
        FcDay f; f.hi = 305; f.lo = -125; f.wday = 3; f.cls = FcCls(cls);
        TEST_ASSERT_TRUE_MESSAGE(advance(F_S, fcLabel(f)) <= lineW, fcLabel(f).c_str());
    }
}

// ---- fmt2: "%.2f" with integers ----
// oracle: round half away from zero with a 2^-21 relative tolerance, in 80-bit long double (exact for |v| * 100)
static void same(double v) {
    long double x = floorl(fabsl((long double)v) * 100.0L * (1.0L + ldexpl(1.0L, -21)) + 0.5L);
    char want[40], got[40];
    snprintf(want, sizeof want, "%s%.0Lf.%02d", v < 0 && x > 0 ? "-" : "", floorl(x / 100), int(fmodl(x, 100)));
    TEST_ASSERT_TRUE(fmt2(got, sizeof got, v));
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want, got, want);
}

void test_fmt2_known_values() {
    char b[24];
    fmt2(b, sizeof b, -0.005); TEST_ASSERT_EQUAL_STRING("-0.01", b);  // the case that matters: sign and rounding
    fmt2(b, sizeof b, 0.005);  TEST_ASSERT_EQUAL_STRING("0.01", b);
    fmt2(b, sizeof b, double(float(-0.005))); TEST_ASSERT_EQUAL_STRING("-0.01", b);  // what ArduinoJson hands over
    fmt2(b, sizeof b, double(float(0.125)));  TEST_ASSERT_EQUAL_STRING("0.13", b);
    fmt2(b, sizeof b, double(float(1.005)));  TEST_ASSERT_EQUAL_STRING("1.01", b);
    fmt2(b, sizeof b, double(float(-33.865)));TEST_ASSERT_EQUAL_STRING("-33.87", b);
    fmt2(b, sizeof b, -0.004); TEST_ASSERT_EQUAL_STRING("0.00", b);    // no negative zero
    fmt2(b, sizeof b, -0.0);   TEST_ASSERT_EQUAL_STRING("0.00", b);
    fmt2(b, sizeof b, 0.0);    TEST_ASSERT_EQUAL_STRING("0.00", b);
    fmt2(b, sizeof b, 0.0049); TEST_ASSERT_EQUAL_STRING("0.00", b);
    fmt2(b, sizeof b, 1.2899175);   TEST_ASSERT_EQUAL_STRING("1.29", b);
    fmt2(b, sizeof b, 103.8519072); TEST_ASSERT_EQUAL_STRING("103.85", b);
    fmt2(b, sizeof b, -33.8688);    TEST_ASSERT_EQUAL_STRING("-33.87", b);
    fmt2(b, sizeof b, 59.4369);     TEST_ASSERT_EQUAL_STRING("59.44", b);
    fmt2(b, sizeof b, 99.995); TEST_ASSERT_EQUAL_STRING("100.00", b);  // carries into the whole part
    fmt2(b, sizeof b, 99.994); TEST_ASSERT_EQUAL_STRING("99.99", b);
    fmt2(b, sizeof b, 180.0);  TEST_ASSERT_EQUAL_STRING("180.00", b);
    fmt2(b, sizeof b, -180.0); TEST_ASSERT_EQUAL_STRING("-180.00", b);
    fmt2(b, sizeof b, 0.5);    TEST_ASSERT_EQUAL_STRING("0.50", b);
    fmt2(b, sizeof b, 5e-324); TEST_ASSERT_EQUAL_STRING("0.00", b);
    TEST_ASSERT_FALSE(fmt2(b, sizeof b, NAN));  TEST_ASSERT_EQUAL_STRING("0.00", b);
    TEST_ASSERT_FALSE(fmt2(b, sizeof b, INFINITY));
    TEST_ASSERT_FALSE(fmt2(b, sizeof b, 1e12));
    TEST_ASSERT_FALSE(fmt2(b, sizeof b, -1e9));
    char tiny[5];  // always terminated, never overruns
    fmt2(tiny, sizeof tiny, 123.456);
    TEST_ASSERT_EQUAL_STRING("123.", tiny);
}

void test_fmt2_matches_the_oracle() {
    srand(12345);
    for (int k = -60000; k <= 60000; k++) same(k / 1000.0);   // thousandths: every tie, both signs
    for (int k = -2000; k <= 2000; k++) same(k / 1024.0);     // exact binary fractions
    for (int k = -3000; k <= 3000; k++) same(double(float(k / 1000.0)));  // what ArduinoJson hands over
    for (int i = 0; i < 200000; i++) same((rand() / double(RAND_MAX) - 0.5) * 400.0);
    for (int i = 0; i < 20000; i++) same((rand() / double(RAND_MAX) - 0.5) * 1e-3);
    for (int i = 0; i < 20000; i++) {  // every magnitude from 2^-59 up to 1e9
        double v = ldexp(double(rand()), -(rand() % 60));
        if (v < 1e9) same(v * (rand() & 1 ? 1 : -1));
    }
    for (double v : {0.5, 0.495, 0.505, 1e8, 123456789.125, 99999999.995, 4503599627370496.0 / 1e7}) same(v);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_condition_classes_and_severity_order);
    RUN_TEST(test_min_max_over_the_day_and_label);
    RUN_TEST(test_rounding_and_negative_temperatures);
    RUN_TEST(test_condition_words);
    RUN_TEST(test_local_day_boundaries_follow_the_clock_time_zone);
    RUN_TEST(test_dst_day_is_one_day);
    RUN_TEST(test_today_only_with_two_or_more_steps_left);
    RUN_TEST(test_forty_steps_make_five_days);
    RUN_TEST(test_missing_and_odd_data);
    RUN_TEST(test_card_rotation_weather_first_then_the_days);
    RUN_TEST(test_card_days_sit_before_meetings_and_today);
    RUN_TEST(test_card_days_are_fresh_for_six_hours);
    RUN_TEST(test_card_drops_days_that_have_passed);
    RUN_TEST(test_card_icons_by_condition);
    RUN_TEST(test_forecast_text_fits_the_card);
    RUN_TEST(test_fmt2_known_values);
    RUN_TEST(test_fmt2_matches_the_oracle);
    return UNITY_END();
}
