// Festive overlay windows (port/sg/festive.cpp): first / last day of each window, the days around, month and year ends, the real
// 2026 / 2027 dates from the generated table, unknown years, August, the overlap rule, the +08 local-date semantics, and that
// nothing moves unless asked to.
#include <unity.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vector>
#include "festive.h"
#include "scene.h"

void setUp() {}
void tearDown() {}

static Fest F(int y, int m, int d) { return festiveFor(y, m, d); }
static void win(Fest f, int y1, int m1, int d1, int y2, int m2, int d2) {  // inclusive window, and the day before / after it
    struct tm a = {};
    a.tm_year = y1 - 1900; a.tm_mon = m1 - 1; a.tm_mday = d1; a.tm_hour = 12;
    time_t t = timegm(&a), e;
    struct tm b = {};
    b.tm_year = y2 - 1900; b.tm_mon = m2 - 1; b.tm_mday = d2; b.tm_hour = 12;
    e = timegm(&b);
    for (time_t x = t - 86400; x <= e + 86400; x += 86400) {
        struct tm r;
        gmtime_r(&x, &r);
        bool in = x >= t && x <= e;
        TEST_ASSERT_EQUAL_MESSAGE(int(in ? f : Fest::None), int(F(r.tm_year + 1900, r.tm_mon + 1, r.tm_mday)), "window edge");
    }
}

void test_cny_windows_day1_minus7_to_day1_plus14() {
    win(Fest::Cny, 2026, 2, 10, 2026, 3, 3);   // day 1 = 17 Feb 2026 (Chap Goh Mei = 3 Mar)
    win(Fest::Cny, 2027, 1, 30, 2027, 2, 20);  // day 1 = 6 Feb 2027: the window starts in January
}
void test_puasa_windows() {
    win(Fest::Puasa, 2026, 3, 14, 2026, 4, 4);  // 21 Mar 2026
    win(Fest::Puasa, 2027, 3, 3, 2027, 3, 24);  // 10 Mar 2027
}
void test_deepavali_windows() {
    win(Fest::Deepavali, 2026, 11, 1, 2026, 11, 11);  // 8 Nov 2026: crosses no month, ends in Nov
    win(Fest::Deepavali, 2027, 10, 21, 2027, 10, 31);  // 28 Oct 2027
}
void test_national_is_all_of_august_every_year() {
    for (int y : {2025, 2026, 2027, 2028, 2031, 2100}) {
        win(Fest::National, y, 8, 1, y, 8, 31);
        TEST_ASSERT_EQUAL(int(Fest::None), int(F(y, 7, 31)));
        TEST_ASSERT_EQUAL(int(Fest::None), int(F(y, 9, 1)));
    }
}
void test_no_overlay_outside_windows_and_for_christmas() {
    for (int d = 1; d <= 31; d++) TEST_ASSERT_EQUAL(int(Fest::None), int(F(2026, 12, d)));  // Christmas: nothing new
    TEST_ASSERT_EQUAL(int(Fest::None), int(F(2027, 1, 1)));
    TEST_ASSERT_EQUAL(int(Fest::None), int(F(2026, 5, 27)));  // Hari Raya Haji / Vesak get no overlay
    TEST_ASSERT_EQUAL(int(Fest::None), int(F(2026, 5, 31)));
}
void test_unknown_years_have_only_national() {
    for (int y : {2020, 2025, 2028, 2030})
        for (int m = 1; m <= 12; m++)
            for (int d = 1; d <= 31; d++) TEST_ASSERT_EQUAL(int(m == 8 ? Fest::National : Fest::None), int(F(y, m, d)));
    TEST_ASSERT_EQUAL(int(Fest::None), int(F(0, 8, 5)));  // not synced: no date
}
static uint32_t K(int y, int m, int d, int id) { return uint32_t(y) << 12 | uint32_t(m) << 8 | uint32_t(d) << 3 | uint32_t(id); }
void test_overlap_draws_the_nearest_holiday_only() {
    const uint32_t T[] = {K(2030, 2, 1, 0), K(2030, 2, 2, 0), K(2030, 2, 10, 1), K(2030, 8, 20, 1)};  // CNY 1-2 Feb, Puasa 10 Feb / 20 Aug
    TEST_ASSERT_EQUAL(int(Fest::Cny), int(festiveIn(T, 4, 2030, 2, 5)));     // 4 days after CNY, 5 before Puasa
    TEST_ASSERT_EQUAL(int(Fest::Puasa), int(festiveIn(T, 4, 2030, 2, 6)));   // 5 vs 4
    TEST_ASSERT_EQUAL(int(Fest::Cny), int(festiveIn(T, 4, 2030, 2, 1)));
    TEST_ASSERT_EQUAL(int(Fest::National), int(festiveIn(T, 4, 2030, 8, 12)));  // 3 from 9 Aug, 8 before Puasa
    TEST_ASSERT_EQUAL(int(Fest::Puasa), int(festiveIn(T, 4, 2030, 8, 17)));     // 8 from 9 Aug, 3 before Puasa
    TEST_ASSERT_EQUAL(int(Fest::None), int(festiveIn(T, 0, 2030, 2, 5)));       // empty table
}
void test_year_boundary_window() {  // a CNY on 3 Jan would start in the previous December
    const uint32_t T[] = {K(2031, 1, 3, 0), K(2031, 1, 4, 0)};
    TEST_ASSERT_EQUAL(int(Fest::Cny), int(festiveIn(T, 2, 2030, 12, 27)));
    TEST_ASSERT_EQUAL(int(Fest::None), int(festiveIn(T, 2, 2030, 12, 26)));
    TEST_ASSERT_EQUAL(int(Fest::Cny), int(festiveIn(T, 2, 2031, 1, 17)));
    TEST_ASSERT_EQUAL(int(Fest::None), int(festiveIn(T, 2, 2031, 1, 18)));
}
static Fest local(time_t epoch) {
    struct tm t;
    localtime_r(&epoch, &t);
    return F(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}
static time_t utc(int y, int m, int d, int h, int mi, int s) {
    struct tm tm = {};
    tm.tm_year = y - 1900; tm.tm_mon = m - 1; tm.tm_mday = d; tm.tm_hour = h; tm.tm_min = mi; tm.tm_sec = s;
    return timegm(&tm);
}
void test_local_date_semantics() {
    setenv("TZ", "SGT-8", 1);
    tzset();
    TEST_ASSERT_EQUAL(int(Fest::None), int(local(utc(2027, 1, 29, 15, 59, 59))));  // 23:59:59 on 29 Jan +08
    TEST_ASSERT_EQUAL(int(Fest::Cny), int(local(utc(2027, 1, 29, 16, 0, 0))));     // 00:00 on 30 Jan
    TEST_ASSERT_EQUAL(int(Fest::Cny), int(local(utc(2027, 2, 20, 15, 59, 59))));   // 23:59:59 on 20 Feb
    TEST_ASSERT_EQUAL(int(Fest::None), int(local(utc(2027, 2, 20, 16, 0, 0))));    // 00:00 on 21 Feb
    TEST_ASSERT_EQUAL(int(Fest::National), int(local(utc(2026, 7, 31, 16, 0, 0))));
    setenv("TZ", "UTC0", 1);
    tzset();
    TEST_ASSERT_EQUAL(int(Fest::None), int(local(utc(2027, 1, 29, 16, 0, 0))));
}

struct Rec : Canvas {
    std::vector<int> v;
    void rect(int x, int y, int w, int h, uint8_t s, int r) override { v.insert(v.end(), {x, y, w, h, s, r}); }
};
void test_draws_inside_the_visible_stage_and_moves_only_when_asked() {
    struct { int y, m, d; } D[] = {{2027, 2, 10}, {2027, 3, 12}, {2027, 8, 5}, {2027, 10, 25}, {2027, 6, 15}};
    for (auto &x : D) {
        festiveSetDate(x.y, x.m, x.d);
        Rec a, b, still;
        festiveLayer(a, 0, false);
        festiveLayer(b, 7, false);
        TEST_ASSERT_TRUE(a.v == b.v);  // resting: identical at any tick
        bool any = !a.v.empty();
        TEST_ASSERT_EQUAL(x.m != 6, any);
        for (size_t i = 0; i < a.v.size(); i += 6) {
            TEST_ASSERT_TRUE(a.v[i] >= 43 && a.v[i] + a.v[i + 2] <= 195);  // the visible stage x 43..195
            TEST_ASSERT_TRUE(a.v[i + 1] >= 80 && a.v[i + 1] + a.v[i + 3] <= 150);
        }
        bool differs = false;
        for (uint32_t t = 1; t < 40 && !differs; t++) {
            Rec m;
            festiveLayer(m, t, true);
            Rec m0;
            festiveLayer(m0, 0, true);
            differs = m.v != m0.v;
        }
        TEST_ASSERT_EQUAL(any, differs);  // an active overlay animates, nothing else does
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_cny_windows_day1_minus7_to_day1_plus14);
    RUN_TEST(test_puasa_windows);
    RUN_TEST(test_deepavali_windows);
    RUN_TEST(test_national_is_all_of_august_every_year);
    RUN_TEST(test_no_overlay_outside_windows_and_for_christmas);
    RUN_TEST(test_unknown_years_have_only_national);
    RUN_TEST(test_overlap_draws_the_nearest_holiday_only);
    RUN_TEST(test_year_boundary_window);
    RUN_TEST(test_local_date_semantics);
    RUN_TEST(test_draws_inside_the_visible_stage_and_moves_only_when_asked);
    return UNITY_END();
}
