// Slideshow policy (port/slide/slide_policy.cpp): when a run starts and stops, stock photo_config.json, playlist order and filtering.
#include <unity.h>
#include <string.h>
#include <initializer_list>
#include <string>
#include "slide_policy.h"

void setUp() {}
void tearDown() {}

static SlideIn in(uint32_t now, bool eligible = true, uint32_t ev = 0, bool on = true, uint32_t idle = 600000) {
    return SlideIn{now, on, idle, eligible, ev};
}

void test_starts_only_after_the_idle_delay() {
    SlideState s;
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(0)));
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(599999)));
    TEST_ASSERT_FALSE(s.active);
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(s, in(600000)));
    TEST_ASSERT_TRUE(s.active);
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(600010)));   // one START per run
}

void test_an_event_restarts_the_idle_timer_and_interrupts_a_run() {
    SlideState s;
    slideDecide(s, in(0));
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(500000, true, 7)));        // event at 500 s: counts from there
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(1099999, true, 7)));
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(s, in(1100000, true, 7)));
    TEST_ASSERT_EQUAL(SLIDE_STOP, slideDecide(s, in(1105000, true, 8)));       // an event during a run: stop at once
    TEST_ASSERT_FALSE(s.active);
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(1105001, true, 8)));
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(1700000, true, 8)));       // 10 min from the event, not yet (1105000 + 600000)
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(s, in(1705000, true, 8)));
}

void test_not_eligible_or_switched_off_blocks_and_interrupts() {
    SlideState s;
    for (uint32_t t = 0; t < 700000; t += 1000) TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(t, false)));   // working screen, night, say...
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(700000)));          // quiet from here
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(s, in(1300000)));
    TEST_ASSERT_EQUAL(SLIDE_STOP, slideDecide(s, in(1301000, false)));  // say message / permission screen / night arrives
    SlideState o;
    slideDecide(o, in(0));
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(o, in(600000, true, 0, false)));   // switched off: never
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(o, in(1300000, true, 0, false)));
    SlideState p;
    slideDecide(p, in(0));
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(p, in(600000)));
    TEST_ASSERT_EQUAL(SLIDE_STOP, slideDecide(p, in(601000, true, 0, false)));   // switched off during a run
}

void test_finished_run_waits_another_idle_delay_and_repeats() {
    SlideState s;
    slideDecide(s, in(0));
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(s, in(600000)));
    slideFinished(s, 660000);
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(1259999)));
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(s, in(1260000)));
}

void test_idle_delay_setting_and_millis_wrap() {
    SlideState s;
    slideDecide(s, in(0, true, 0, true, 5000));
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(s, in(4999, true, 0, true, 5000)));
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(s, in(5000, true, 0, true, 5000)));
    SlideState w;                                  // millis() wraps at 2^32 (49.7 days): no early or missed start
    uint32_t t0 = 0xFFFFFFFFu - 100000;
    slideDecide(w, in(t0, false));                 // a disturbance just before the wrap starts the timer there
    TEST_ASSERT_EQUAL(SLIDE_NONE, slideDecide(w, in(t0 + 599999)));
    TEST_ASSERT_EQUAL(SLIDE_START, slideDecide(w, in(t0 + 600000)));                // 500 s past the wrap
}

void test_config_parse_like_the_stock_file() {
    SlideCfg c;
    const char *j = "{\"girl.jpg\":false,\"like.gif\":true,\"spaceman.gif\":true}";
    slideCfgParse(c, j, strlen(j));
    TEST_ASSERT_FALSE(c.bad);
    TEST_ASSERT_EQUAL(3, (int)c.n);
    TEST_ASSERT_FALSE(slideEnabled(c, "girl.jpg"));
    TEST_ASSERT_TRUE(slideEnabled(c, "like.gif"));
    TEST_ASSERT_TRUE(slideEnabled(c, "spaceman.gif"));
    TEST_ASSERT_TRUE(slideEnabled(c, "image.jpg"));            // not in the file: enabled
    slideCfgParse(c, nullptr, 0);                              // no file: everything plays
    TEST_ASSERT_FALSE(c.bad);
    TEST_ASSERT_TRUE(slideEnabled(c, "girl.jpg"));
}

void test_config_parse_failures_fail_closed() {
    SlideCfg c;
    for (const char *j : {"", "{", "{\"a.jpg\":", "[1,2]", "\"x\"", "{\"a.jpg\":false", "\x01\x02\xff"}) {
        slideCfgParse(c, j, strlen(j));
        TEST_ASSERT_TRUE_MESSAGE(c.bad, j);
        TEST_ASSERT_FALSE(slideEnabled(c, "a.jpg"));           // nothing plays on a corrupt config
    }
}

void test_config_odd_values_and_limits() {
    SlideCfg c;
    const char *j = "{\"a.jpg\":1,\"b.jpg\":\"false\",\"c.jpg\":null,\"d.jpg\":0,\"e.jpg\":false}";
    slideCfgParse(c, j, strlen(j));
    TEST_ASSERT_TRUE(slideEnabled(c, "a.jpg"));                // only a JSON false switches a file off
    TEST_ASSERT_TRUE(slideEnabled(c, "b.jpg"));
    TEST_ASSERT_TRUE(slideEnabled(c, "c.jpg"));
    TEST_ASSERT_TRUE(slideEnabled(c, "d.jpg"));
    TEST_ASSERT_FALSE(slideEnabled(c, "e.jpg"));
    std::string big = "{";                                     // more entries than the table: the rest count as enabled, no overflow
    for (int i = 0; i < 20; i++) big += (i ? "," : "") + std::string("\"f") + std::to_string(i) + ".jpg\":false";
    big += "}";
    slideCfgParse(c, big.c_str(), big.size());
    TEST_ASSERT_EQUAL((int)SLIDE_MAX_ITEMS, (int)c.n);
    TEST_ASSERT_FALSE(slideEnabled(c, "f0.jpg"));
    TEST_ASSERT_TRUE(slideEnabled(c, "f19.jpg"));
    std::string longname = "{\"" + std::string(40, 'x') + ".jpg\":false}";
    slideCfgParse(c, longname.c_str(), longname.size());
    TEST_ASSERT_EQUAL(0, (int)c.n);
}

void test_kinds_by_extension() {
    TEST_ASSERT_EQUAL(SLIDE_JPEG, slideKindOf("a.jpg"));
    TEST_ASSERT_EQUAL(SLIDE_JPEG, slideKindOf("A.JPG"));
    TEST_ASSERT_EQUAL(SLIDE_JPEG, slideKindOf("x.y.jpeg"));
    TEST_ASSERT_EQUAL(SLIDE_GIF, slideKindOf("like.GiF"));
    TEST_ASSERT_EQUAL(SLIDE_NONE_KIND, slideKindOf("note.txt"));
    TEST_ASSERT_EQUAL(SLIDE_NONE_KIND, slideKindOf("jpg"));
    TEST_ASSERT_EQUAL(SLIDE_NONE_KIND, slideKindOf("a."));
    TEST_ASSERT_EQUAL(SLIDE_NONE_KIND, slideKindOf("a.jpgx"));
    TEST_ASSERT_EQUAL(SLIDE_NONE_KIND, slideKindOf(""));
}

void test_playlist_order_and_enabled_filtering() {
    char names[6][SLIDE_NAME_MAX] = {"girl.jpg", "image.jpg", "like.gif", "readme.txt", "spaceman.gif", "thumb.png"};
    SlideCfg c;
    const char *j = "{\"girl.jpg\":false,\"like.gif\":true,\"spaceman.gif\":true}";   // the stock file: image.jpg is missing from it
    slideCfgParse(c, j, strlen(j));
    uint8_t out[SLIDE_MAX_ITEMS];
    size_t n = slidePlaylist(names, 6, c, out, SLIDE_MAX_ITEMS);
    TEST_ASSERT_EQUAL(3, (int)n);                              // directory order kept; girl.jpg off, readme/png not photos
    TEST_ASSERT_EQUAL(1, out[0]);
    TEST_ASSERT_EQUAL(2, out[1]);
    TEST_ASSERT_EQUAL(4, out[2]);
    const char *j2 = "{\"like.gif\":false,\"spaceman.gif\":false,\"image.jpg\":false}";
    slideCfgParse(c, j2, strlen(j2));
    TEST_ASSERT_EQUAL(1, (int)slidePlaylist(names, 6, c, out, SLIDE_MAX_ITEMS));
    TEST_ASSERT_EQUAL(0, out[0]);                              // only girl.jpg left
    slideCfgParse(c, "{bad", 4);
    TEST_ASSERT_EQUAL(0, (int)slidePlaylist(names, 6, c, out, SLIDE_MAX_ITEMS));
    slideCfgParse(c, nullptr, 0);
    TEST_ASSERT_EQUAL(2, (int)slidePlaylist(names, 6, c, out, 2));   // the output cap holds
}

void test_run_length_and_heap_gate() {
    TEST_ASSERT_TRUE(slideMoreItems(0));
    TEST_ASSERT_TRUE(slideMoreItems(59999));
    TEST_ASSERT_FALSE(slideMoreItems(60000));
    TEST_ASSERT_TRUE(slideHeapOk(66000, 40000, 24500, SLIDE_HEAP_FLOOR));     // 41.5 KB left
    TEST_ASSERT_FALSE(slideHeapOk(54000, 40000, 24500, SLIDE_HEAP_FLOOR));    // would leave 29.5 KB
    TEST_ASSERT_TRUE(slideHeapOk(54500, 40000, 24500, SLIDE_HEAP_FLOOR));
    TEST_ASSERT_FALSE(slideHeapOk(66000, 25000, 24500, SLIDE_HEAP_FLOOR));    // fragmented: the block is too small
    TEST_ASSERT_FALSE(slideHeapOk(0, 0, 24500, SLIDE_HEAP_FLOOR));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_starts_only_after_the_idle_delay);
    RUN_TEST(test_an_event_restarts_the_idle_timer_and_interrupts_a_run);
    RUN_TEST(test_not_eligible_or_switched_off_blocks_and_interrupts);
    RUN_TEST(test_finished_run_waits_another_idle_delay_and_repeats);
    RUN_TEST(test_idle_delay_setting_and_millis_wrap);
    RUN_TEST(test_config_parse_like_the_stock_file);
    RUN_TEST(test_config_parse_failures_fail_closed);
    RUN_TEST(test_config_odd_values_and_limits);
    RUN_TEST(test_kinds_by_extension);
    RUN_TEST(test_playlist_order_and_enabled_filtering);
    RUN_TEST(test_run_length_and_heap_gate);
    return UNITY_END();
}
