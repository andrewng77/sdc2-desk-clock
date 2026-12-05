// Host tests for the humidity on the weather card: parseOwm (with / without / out of range), the rendered line 2 (wind line and rain hint), and its width.
#include <unity.h>
#include <stdio.h>
#include <string>
#include "config.h"
#include "fonts.h"
#include "i18n.h"
#include "info.h"

void setUp() { setLang(Lang::En); }
void tearDown() { setLang(Lang::En); }

static std::string owm(const char *main) {
    return std::string("{\"weather\":[{\"id\":803,\"icon\":\"04d\"}],\"main\":{\"temp\":29.6,\"feels_like\":34.1") + main +
           "},\"wind\":{\"speed\":2.57}}";
}
static int hum(const char *main) {
    WeatherNow w;
    TEST_ASSERT_TRUE(parseOwm(owm(main), w));
    return w.humidity;
}

// width of a string in the port's 4-bit font (VLW4: u16 N at 1, 9-byte records from 8: u16 unicode, w, h, advance...)
static int advance(const uint8_t *f, const std::string &s) {
    int n = f[1] | f[2] << 8, w = 0;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        int k = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        unsigned cp = k == 1 ? c : k == 2 ? (c & 0x1F) : k == 3 ? (c & 0x0F) : (c & 7);
        for (int j = 1; j < k; j++) cp = (cp << 6) | (s[i + j] & 0x3F);
        i += k;
        for (int q = 0; q < n; q++) {
            const uint8_t *r = f + 8 + 9 * q;
            if (unsigned(r[0] | r[1] << 8) == cp) { w += r[4]; break; }
        }
    }
    return w;
}

void test_parse_humidity() {
    TEST_ASSERT_EQUAL(78, hum(",\"humidity\":78"));
    TEST_ASSERT_EQUAL(0, hum(",\"humidity\":0"));
    TEST_ASSERT_EQUAL(100, hum(",\"humidity\":100"));
    TEST_ASSERT_EQUAL(51, hum(",\"humidity\":50.5"));  // rounded
}

void test_parse_humidity_unknown() {
    TEST_ASSERT_EQUAL(-1, hum(""));                        // absent
    TEST_ASSERT_EQUAL(-1, hum(",\"humidity\":101"));       // out of range
    TEST_ASSERT_EQUAL(-1, hum(",\"humidity\":-1"));
    TEST_ASSERT_EQUAL(-1, hum(",\"humidity\":null"));      // not a number
    TEST_ASSERT_EQUAL(-1, hum(",\"humidity\":\"wet\""));
    WeatherNow w;                                          // a reused struct does not keep the old value
    TEST_ASSERT_TRUE(parseOwm(owm(",\"humidity\":78"), w));
    TEST_ASSERT_TRUE(parseOwm(owm(""), w));
    TEST_ASSERT_EQUAL(-1, w.humidity);
    TEST_ASSERT_EQUAL(-1, WeatherNow{}.humidity);
}

void test_card_line2() {
    WeatherNow w;
    TEST_ASSERT_TRUE(parseOwm(owm(",\"humidity\":78"), w));
    TEST_ASSERT_EQUAL_STRING("feels +34° · 78%", weatherDetail(w).c_str());
    Info in;
    in.onWeather(w, 1000);
    TEST_ASSERT_EQUAL_STRING("feels +34° · 78%", in.card(1000, 1).line2.c_str());
    TEST_ASSERT_TRUE(parseOwm(owm(""), w));  // unknown: upstream's line, unchanged
    TEST_ASSERT_EQUAL_STRING("feels +34° · 3 m/s", weatherDetail(w).c_str());
}

// the rain / snow / storm hint on line 2 (needs the epoch and a forecast that is still ahead)
static std::string hint(Weather k, const char *hm, int h, int feels = 1) {
    const uint32_t E = 1764000000;
    Info in;
    in.onWeather(WeatherNow{803, feels, 2, feels, false, h}, 0);
    in.onForecast(k, E + 3 * 3600, hm, 0);
    return in.card(0, 1, E).line2;
}

void test_hint_line2() {
    TEST_ASSERT_EQUAL_STRING("78% · rain 8h", hint(Weather::Rain, "08:00", 78).c_str());
    TEST_ASSERT_EQUAL_STRING("78% · snow 18h", hint(Weather::Snow, "18:00", 78).c_str());
    TEST_ASSERT_EQUAL_STRING("100% · storm 23h", hint(Weather::Storm, "23:00", 100).c_str());
    TEST_ASSERT_EQUAL_STRING("0% · rain 0h", hint(Weather::Rain, "00:00", 0).c_str());
    // unknown humidity: upstream's exact strings
    TEST_ASSERT_EQUAL_STRING("feels +1° · rain 18h", hint(Weather::Rain, "18:00", -1).c_str());
    TEST_ASSERT_EQUAL_STRING("feels -25° · snow 8h", hint(Weather::Snow, "08:00", -1, -25).c_str());
    WeatherNow w{803, 3, 2, 1, false};  // no forecast hint: upstream's wind line
    Info in;
    in.onWeather(w, 0);
    TEST_ASSERT_EQUAL_STRING("feels +1° · 2 m/s", in.card(0, 1, 1764000000).line2.c_str());
}

void test_hint_fits_card() {
    int lineW = lay::INFO_W - lay::INFO_TEXT_DX - lay::INFO_PAD_R;
    int worst = 0;
    for (Weather k : {Weather::Rain, Weather::Snow, Weather::Storm})
        for (const char *hm : {"00:00", "08:00", "18:00", "23:00"})
            for (int h : {-1, 0, 8, 78, 100})
                for (int f : {-38, -9, 0, 9, 35}) {
                    std::string s = hint(k, hm, h, f);
                    int a = advance(F_S3, s);
                    if (a > worst) worst = a;
                    TEST_ASSERT_TRUE_MESSAGE(a <= lineW, s.c_str());
                }
    printf("widest hint line: %d of %d px\n", worst, lineW);
}

void test_line2_fits_card() {
    int lineW = lay::INFO_W - lay::INFO_TEXT_DX - lay::INFO_PAD_R;
    TEST_ASSERT_EQUAL(142, lineW);
    for (int f : {-38, -9, 0, 9, 35}) for (int h : {0, 8, 78, 100}) {
        WeatherNow w{800, f, 25, f, false, h};
        std::string s = weatherDetail(w);
        TEST_ASSERT_TRUE_MESSAGE(advance(F_S3, s) <= lineW, s.c_str());
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_humidity);
    RUN_TEST(test_parse_humidity_unknown);
    RUN_TEST(test_card_line2);
    RUN_TEST(test_hint_line2);
    RUN_TEST(test_hint_fits_card);
    RUN_TEST(test_line2_fits_card);
    return UNITY_END();
}
