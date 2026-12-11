// Host tests for patch 0013: a clock with no host program stays awake.
//
// Upstream's desk companion sleeps after an hour without an /api/event, and its own test asserts that
// ("test_day_stays_awake_until_an_hour_without_mac"). Upstream's tests are compiled from the pristine tree and cannot be
// patched, so the library keeps that default and the PORT turns the new behaviour on at boot, the same shape as patch 0011's
// 12-hour default. Nothing in the suite exercised the flag in its ON state until this file: the two states are tested here.
#include <unity.h>
#include "model.h"

void setUp() { modelAwakeWithoutHost(false); }      // the library default, which upstream's own tests rely on
void tearDown() { modelAwakeWithoutHost(false); }

static LocalTime day() { return LocalTime{true, 14, 0, 11, 25, 3}; }
static LocalTime evening() { return LocalTime{true, 19, 0, 11, 25, 3}; }
static LocalTime night() { return LocalTime{true, 23, 30, 11, 25, 3}; }

static const uint32_t MIN = 60u * 1000u;

static EventIn session(const char *id) {
    EventIn e{};
    e.session = id;
    e.ev = Ev::SessionStart;
    return e;
}

// ---- the flag OFF: upstream's behaviour, unchanged ----

void test_off_is_upstreams_behaviour() {
    Model m;
    TEST_ASSERT_EQUAL(int(Screen::Clock), int(m.view(1000, day()).screen));
    TEST_ASSERT_EQUAL(int(Screen::Sleep), int(m.view(61 * MIN, day()).screen));   // what upstream's own test asserts
}

// ---- the flag ON, no host has ever spoken: never "away" ----

void test_on_no_host_stays_on_the_clock_face() {
    modelAwakeWithoutHost(true);
    Model m;
    TEST_ASSERT_EQUAL(int(Screen::Clock), int(m.view(1000, day()).screen));
    TEST_ASSERT_EQUAL(int(Screen::Clock), int(m.view(61 * MIN, day()).screen));     // the bug this patch exists to fix
    TEST_ASSERT_EQUAL(int(Screen::Clock), int(m.view(10 * 60 * MIN, day()).screen));
    TEST_ASSERT_FALSE(m.everHadEvent());
}

void test_on_no_host_still_sleeps_at_night() {
    modelAwakeWithoutHost(true);
    Model m;
    TEST_ASSERT_EQUAL(int(Screen::Sleep), int(m.view(61 * MIN, night()).screen));   // night dimming is untouched
}

void test_on_no_host_is_not_away_in_the_evening_either() {
    modelAwakeWithoutHost(true);
    Model m;   // the evening threshold is 30 min, not 60
    TEST_ASSERT_EQUAL(int(Screen::Clock), int(m.view(31 * MIN, evening()).screen));
}

// ---- the flag ON, a host has spoken: the clock follows that computer, exactly as before ----

void test_on_with_a_host_sleeps_when_the_computer_is_quiet() {
    modelAwakeWithoutHost(true);
    Model m;
    m.onEvent(session("a"), 1000);
    TEST_ASSERT_TRUE(m.everHadEvent());
    TEST_ASSERT_EQUAL(int(Screen::Sleep), int(m.view(1000 + 61 * MIN, day()).screen));
}

void test_on_with_a_host_sleeps_sooner_in_the_evening() {
    modelAwakeWithoutHost(true);
    Model m;
    m.onEvent(session("a"), 1000);
    TEST_ASSERT_EQUAL(int(Screen::Sleep), int(m.view(1000 + 31 * MIN, evening()).screen));
}

void test_on_a_later_event_wakes_it_again() {
    modelAwakeWithoutHost(true);
    Model m;
    m.onEvent(session("a"), 1000);
    TEST_ASSERT_EQUAL(int(Screen::Sleep), int(m.view(1000 + 61 * MIN, day()).screen));
    m.onEvent(session("b"), 1000 + 62 * MIN);          // the computer is used again
    TEST_ASSERT_NOT_EQUAL(int(Screen::Sleep), int(m.view(1000 + 62 * MIN, day()).screen));
}

// The flag is a one-way latch in RAM: once a host has ever been seen, this clock follows it until the next power-up.
// That is the owner's decision ("the clock follows the laptop"), recorded here so a change of mind shows up as a test change.
void test_on_everEvent_is_not_cleared_by_silence() {
    modelAwakeWithoutHost(true);
    Model m;
    m.onEvent(session("a"), 1000);
    (void)m.view(1000 + 10 * 60 * MIN, day());
    TEST_ASSERT_TRUE(m.everHadEvent());
    TEST_ASSERT_EQUAL(int(Screen::Sleep), int(m.view(1000 + 10 * 60 * MIN, day()).screen));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_off_is_upstreams_behaviour);
    RUN_TEST(test_on_no_host_stays_on_the_clock_face);
    RUN_TEST(test_on_no_host_still_sleeps_at_night);
    RUN_TEST(test_on_no_host_is_not_away_in_the_evening_either);
    RUN_TEST(test_on_with_a_host_sleeps_when_the_computer_is_quiet);
    RUN_TEST(test_on_with_a_host_sleeps_sooner_in_the_evening);
    RUN_TEST(test_on_a_later_event_wakes_it_again);
    RUN_TEST(test_on_everEvent_is_not_cleared_by_silence);
    return UNITY_END();
}
