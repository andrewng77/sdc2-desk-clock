// Singapore holiday scenes: the generated table (2026/2027), fixed dates, unknown years, the +08 day boundary, multi-day CNY,
// coexistence with the other holiday scenes, and priority (urgent events interrupt; other events and the daily pool do not).
#include <unity.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <set>
#include "i18n.h"
#include "idle.h"
#include "scene.h"
#include "scenetitles.h"
#include "sg_holidays.h"

void setUp() {}
void tearDown() {}

static SceneCtx day(int y, int m, int d, int hour = 12) {
    SceneCtx c;
    c.synced = true; c.year = y; c.month = m; c.day = d; c.hour = hour;
    return c;
}
static const Scene &scene(const char *n) {
    static Scene s;
    int i = sceneIndexByName(n);
    if (i < 0) TEST_FAIL_MESSAGE(n);
    s = sceneAt(i);
    return s;
}
static bool shows(const char *n, const SceneCtx &c) { return scene(n).when(c); }

struct D { int y, m, d; const char *scene; };
static const D OFFICIAL[] = {  // https://www.mom.gov.sg/employment-practices/public-holidays (fetched 2026-12-05)
    {2026, 2, 17, "sg-cny"}, {2026, 2, 18, "sg-cny"}, {2026, 3, 21, "sg-puasa"}, {2026, 5, 1, "sg-labour"},
    {2026, 5, 27, "sg-haji"}, {2026, 5, 31, "sg-vesak"}, {2026, 8, 9, "sg-national"}, {2026, 11, 8, "sg-deepavali"},
    {2027, 2, 6, "sg-cny"}, {2027, 2, 7, "sg-cny"}, {2027, 3, 10, "sg-puasa"}, {2027, 5, 1, "sg-labour"},
    {2027, 5, 17, "sg-haji"}, {2027, 5, 20, "sg-vesak"}, {2027, 8, 9, "sg-national"}, {2027, 10, 28, "sg-deepavali"},
};
static const char *const SG[] = {"sg-cny", "sg-puasa", "sg-haji", "sg-vesak", "sg-national", "sg-deepavali", "sg-labour"};

void test_official_dates_2026_2027_trigger_exactly_their_scene() {
    for (const D &o : OFFICIAL)
        for (const char *n : SG)
            TEST_ASSERT_EQUAL_MESSAGE(strcmp(n, o.scene) == 0, shows(n, day(o.y, o.m, o.d)), n);
}

void test_neighbouring_days_and_other_holidays_show_nothing() {
    for (const D &o : OFFICIAL)
        for (int dd : {-1, 1}) {  // day before / after (never a date of another scene in these two years, except the CNY pair)
            time_t t = 0;
            struct tm tm = {};
            tm.tm_year = o.y - 1900; tm.tm_mon = o.m - 1; tm.tm_mday = o.d + dd; tm.tm_hour = 12;
            t = timegm(&tm);
            struct tm r;
            gmtime_r(&t, &r);
            for (const char *n : SG)
                if (!strcmp(n, o.scene)) {
                    bool cnyPair = !strcmp(n, "sg-cny");
                    if (!cnyPair) TEST_ASSERT_FALSE_MESSAGE(shows(n, day(r.tm_year + 1900, r.tm_mon + 1, r.tm_mday)), n);
                }
        }
    // Good Friday, Christmas, New Year's Day, the observed Mondays: no SG scene
    for (const D &o : {D{2026, 4, 3}, D{2027, 3, 26}, D{2026, 12, 25}, D{2027, 1, 1}, D{2026, 6, 1}, D{2026, 8, 10}, D{2026, 11, 9}})
        for (const char *n : SG) TEST_ASSERT_FALSE_MESSAGE(shows(n, day(o.y, o.m, o.d)), n);
}

void test_fixed_dates_work_in_any_year() {
    for (int y : {2025, 2028, 2031, 2100}) {
        TEST_ASSERT_TRUE(shows("sg-labour", day(y, 5, 1)));
        TEST_ASSERT_TRUE(shows("sg-national", day(y, 8, 9)));
        TEST_ASSERT_FALSE(shows("sg-labour", day(y, 5, 2)));
        TEST_ASSERT_FALSE(shows("sg-national", day(y, 8, 10)));
    }
}

void test_unknown_years_have_no_moving_holidays() {
    for (int y : {2020, 2025, 2028, 2030})  // 2020-2025 are in the CSVs but older than the generator's first year
        for (const char *n : {"sg-cny", "sg-puasa", "sg-haji", "sg-vesak", "sg-deepavali"})
            for (int m = 1; m <= 12; m++)
                for (int d = 1; d <= 31; d++) TEST_ASSERT_FALSE_MESSAGE(shows(n, day(y, m, d)), n);
    TEST_ASSERT_FALSE(sgHoliday(SgHol::Cny, 0, 2, 17));
    TEST_ASSERT_FALSE(sgHoliday(SgHol::Labour, 0, 5, 1));
    SceneCtx c = day(2026, 5, 1);
    c.synced = false;
    TEST_ASSERT_FALSE(shows("sg-labour", c));  // clock not synced: no date
}

// The context comes from localtime_r under the device TZ (Singapore +08): the holiday starts at 00:00 local.
static SceneCtx local(time_t epoch) {
    struct tm t;
    localtime_r(&epoch, &t);
    return day(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour);
}
static time_t utc(int y, int m, int d, int h, int mi, int s) {
    struct tm tm = {};
    tm.tm_year = y - 1900; tm.tm_mon = m - 1; tm.tm_mday = d; tm.tm_hour = h; tm.tm_min = mi; tm.tm_sec = s;
    return timegm(&tm);
}
void test_day_boundary_is_singapore_midnight() {
    setenv("TZ", "SGT-8", 1);
    tzset();
    TEST_ASSERT_FALSE(shows("sg-cny", local(utc(2027, 2, 5, 15, 59, 59))));  // 23:59:59 on 5 Feb +08
    TEST_ASSERT_TRUE(shows("sg-cny", local(utc(2027, 2, 5, 16, 0, 0))));     // 00:00 on 6 Feb
    TEST_ASSERT_TRUE(shows("sg-cny", local(utc(2027, 2, 7, 15, 59, 59))));   // 23:59:59 on 7 Feb: second CNY day still on
    TEST_ASSERT_FALSE(shows("sg-cny", local(utc(2027, 2, 7, 16, 0, 0))));    // 00:00 on 8 Feb
    TEST_ASSERT_TRUE(shows("sg-national", local(utc(2026, 8, 8, 16, 0, 0))));
    TEST_ASSERT_FALSE(shows("sg-national", local(utc(2026, 8, 9, 16, 0, 0))));
    setenv("TZ", "UTC0", 1);  // the same instant read in another zone is another day: the clock's TZ decides
    tzset();
    TEST_ASSERT_FALSE(shows("sg-cny", local(utc(2027, 2, 5, 16, 0, 0))));
}

void test_multi_day_cny_both_days() {
    TEST_ASSERT_TRUE(shows("sg-cny", day(2026, 2, 17)));
    TEST_ASSERT_TRUE(shows("sg-cny", day(2026, 2, 18)));
    TEST_ASSERT_FALSE(shows("sg-cny", day(2026, 2, 16)));
    TEST_ASSERT_FALSE(shows("sg-cny", day(2026, 2, 19)));
}

void test_scene_properties() {
    int firstWork = -1, lastSg = -1;
    for (int i = 0; i < sceneCount(); i++) {
        Scene s = sceneAt(i);
        if (s.kind == SceneKind::Work && firstWork < 0) firstWork = i;
        if (!strncmp(s.name, "sg-", 3)) lastSg = i;
    }
    TEST_ASSERT_TRUE(lastSg > 0 && lastSg < 100 && lastSg < firstWork);  // idle scans stop at 100; indices of idle scenes unchanged
    for (const char *n : SG) {
        const Scene &s = scene(n);
        TEST_ASSERT_TRUE(s.kind == SceneKind::Holiday && s.calm && s.caption && *s.caption);
    }
    TEST_ASSERT_EQUAL_STRING("Happy Vesak Day!", scene("sg-vesak").caption);
    TEST_ASSERT_EQUAL_STRING("Happy Labour Day!", scene("sg-labour").caption);
    TEST_ASSERT_EQUAL_STRING("Happy Deepavali!", scene("sg-deepavali").caption);
}

// Collect the scenes an IdleDirector plays on a day (many seeds).
static std::set<std::string> played(const SceneCtx &c, int seeds, uint32_t ticks = 12000) {
    std::set<std::string> out;
    for (int s = 1; s <= seeds; s++) {
        IdleDirector d(uint32_t(s) * 2654435761u);
        d.setContext(c);
        for (uint32_t t = 0; t < ticks; t++) {
            d.pose(t, int(t / 430) % 60, false);
            if (d.act() == IdleAct::Scene) out.insert(sceneAt(d.sceneIndex()).name);
        }
    }
    return out;
}

void test_holiday_day_plays_only_its_scene() {
    auto p = played(day(2026, 8, 9), 6);  // no other holiday that day
    TEST_ASSERT_EQUAL(1, int(p.size()));
    TEST_ASSERT_TRUE(p.count("sg-national"));
}

void test_two_holidays_on_one_day_both_play_no_crash() {
    // No two fixed holiday scenes share a date in 2026/2027 any more (the Ukrainian ones are gone), but the owner's configured birthday
    // can land on any of them: 2026-11-08 is Deepavali, 2026-10-31 is Halloween. Both are in the holiday pool and alternate.
    const struct { int m, d; const char *scene; } K[] = {{11, 8, "sg-deepavali"}, {10, 31, "halloween"}};
    for (const auto &k : K) {
        SceneCtx c = day(2026, k.m, k.d);
        c.birthMonth = k.m; c.birthDay = k.d;
        TEST_ASSERT_TRUE(shows(k.scene, c) && shows("birthday", c));
        auto p = played(c, 10);
        TEST_ASSERT_EQUAL(2, int(p.size()));
        TEST_ASSERT_TRUE(p.count(k.scene) && p.count("birthday"));
    }
    // without a birthday no pair coincides in 2026/2027 (a third would still be handled: the pool holds 8)
    for (int y : {2026, 2027})
        for (int m = 1; m <= 12; m++)
            for (int d = 1; d <= 31; d++) {
                SceneCtx x = day(y, m, d);
                int n = 0;
                for (int i = 0; i < sceneCount(); i++) {
                    Scene s = sceneAt(i);
                    if (s.kind == SceneKind::Holiday && s.when(x)) n++;
                }
                TEST_ASSERT_TRUE(n <= 2);
            }
}

void test_priority_urgent_work_and_events() {
    SceneCtx c = day(2026, 3, 21);
    c.bored = true;  // a normal event does not replace the holiday
    auto p = played(c, 6);
    TEST_ASSERT_TRUE(p.count("sg-puasa") && !p.count("bored"));
    c.alert = true;  // the air-raid alert is urgent: it may interrupt, as for upstream's holidays
    p = played(c, 6);
    TEST_ASSERT_TRUE(p.count("alert"));
}

void test_titles_exist_for_the_page() {
    setLang(Lang::En);
    TEST_ASSERT_EQUAL_STRING("Chinese New Year", sceneTitle("sg-cny").c_str());
    TEST_ASSERT_EQUAL_STRING("Deepavali", sceneTitle("sg-deepavali").c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_official_dates_2026_2027_trigger_exactly_their_scene);
    RUN_TEST(test_neighbouring_days_and_other_holidays_show_nothing);
    RUN_TEST(test_fixed_dates_work_in_any_year);
    RUN_TEST(test_unknown_years_have_no_moving_holidays);
    RUN_TEST(test_day_boundary_is_singapore_midnight);
    RUN_TEST(test_multi_day_cny_both_days);
    RUN_TEST(test_scene_properties);
    RUN_TEST(test_holiday_day_plays_only_its_scene);
    RUN_TEST(test_two_holidays_on_one_day_both_play_no_crash);
    RUN_TEST(test_priority_urgent_work_and_events);
    RUN_TEST(test_titles_exist_for_the_page);
    return UNITY_END();
}
