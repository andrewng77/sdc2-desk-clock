// Host tests for the 12 / 24 h clock mode (patch 0011): the hour mapping, every non-face string, the widths of the lines it touches,
// and the setting's storage logic (dc_h12_load / dc_h12_save on a fake NVS).
#include <unity.h>
#include <stdio.h>
#include <map>
#include <string>
#include "clock12.h"
#include "config.h"
#include "dc_pure.h"
#include "fonts.h"
#include "i18n.h"
#include "info.h"

void setUp() { setLang(Lang::En); clock12Saver = nullptr; clock12Set(true); }
void tearDown() { setLang(Lang::En); clock12Saver = nullptr; clock12Set(false); }

// width of a string in the port's 4-bit font (VLW4: u16 N at 1, 9-byte records from 8: u16 unicode, w, h, advance...)
static int advance(const uint8_t *f, const std::string &s) {
    int n = f[1] | f[2] << 8, w = 0;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        int k = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        unsigned cp = k == 1 ? c : k == 2 ? (c & 0x1F) : k == 3 ? (c & 0x0F) : (c & 7);
        for (int j = 1; j < k; j++) cp = (cp << 6) | (s[i + j] & 0x3F);
        i += k;
        bool found = false;
        for (int q = 0; q < n; q++) {
            const uint8_t *r = f + 8 + 9 * q;
            if (unsigned(r[0] | r[1] << 8) == cp) { w += r[4]; found = true; break; }
        }
        TEST_ASSERT_TRUE_MESSAGE(found, ("glyph missing: " + s).c_str());   // the port's English subset: a missing glyph draws as a box
    }
    return w;
}

void test_hour_mapping() {
    const int want[24] = {12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    for (int h = 0; h < 24; h++) {
        TEST_ASSERT_EQUAL_INT(want[h], hour12(h));
        TEST_ASSERT_EQUAL_STRING(h < 12 ? "AM" : "PM", ampm(h, false));
        TEST_ASSERT_EQUAL_STRING(h < 12 ? "am" : "pm", ampm(h, true));
    }
    TEST_ASSERT_EQUAL_STRING("12:00am", fmtHm(0, 0, 2).c_str());    // midnight
    TEST_ASSERT_EQUAL_STRING("12:30pm", fmtHm(12, 30, 2).c_str());  // noon
}

void test_format() {
    TEST_ASSERT_EQUAL_STRING("2:05", fmtHm(14, 5, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("2:05pm", fmtHm(14, 5, 2).c_str());
    TEST_ASSERT_EQUAL_STRING("11:59pm", fmtHm(23, 59, 2).c_str());
    TEST_ASSERT_EQUAL_STRING("11:59p", fmtHm(23, 59, 1).c_str());   // the top bar's short form
    TEST_ASSERT_EQUAL_STRING("9:07a", fmtHm(9, 7, 1).c_str());
    TEST_ASSERT_EQUAL_STRING("1:00am", fmtHm(1, 0, 2).c_str());
    TEST_ASSERT_EQUAL_STRING("12:00", fmtHm(0, 0, 0).c_str());
    clock12Set(false);   // 24 h: upstream's "%02d:%02d", no suffix ever
    TEST_ASSERT_EQUAL_STRING("14:05", fmtHm(14, 5, 2).c_str());
    TEST_ASSERT_EQUAL_STRING("00:30", fmtHm(0, 30, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("07:00", fmtHm(7, 0, 2).c_str());
}

void test_format_host_string() {   // the meeting start the host program sends ("HH:MM")
    TEST_ASSERT_EQUAL_STRING("2:00pm", fmtHmStr("14:00").c_str());
    TEST_ASSERT_EQUAL_STRING("12:00am", fmtHmStr("00:00").c_str());
    TEST_ASSERT_EQUAL_STRING("9:05am", fmtHmStr("09:05").c_str());
    for (const char *odd : {"", "9:05", "14h", "14:0", "14:005", "14-00"}) TEST_ASSERT_EQUAL_STRING(odd, fmtHmStr(odd).c_str());   // anything else as it came
    clock12Set(false);
    TEST_ASSERT_EQUAL_STRING("14:00", fmtHmStr("14:00").c_str());
}

void test_saver_only_on_change() {
    static int calls, last;
    calls = 0; last = -1;
    clock12Saver = [](bool on) { calls++; last = on; };
    clock12Set(true);  TEST_ASSERT_EQUAL(0, calls);   // already 12 h
    clock12Set(false); TEST_ASSERT_EQUAL(1, calls); TEST_ASSERT_EQUAL(0, last);
    clock12Set(false); TEST_ASSERT_EQUAL(1, calls);
    clock12Set(true);  TEST_ASSERT_EQUAL(2, calls); TEST_ASSERT_EQUAL(1, last);
    TEST_ASSERT_TRUE(clock12());
}

// ---- the other displayed times ----
static std::string hint(Weather k, int h24, int hum, int feels) {
    const uint32_t E = 1764000000;
    Info in;
    char hm[8];
    snprintf(hm, sizeof hm, "%02d:00", h24);
    in.onWeather(WeatherNow{803, feels, 2, feels, false, hum}, 0);
    in.onForecast(k, E + 3 * 3600, hm, 0);
    return in.card(0, 1, E).line2;
}

void test_forecast_hour() {
    TEST_ASSERT_EQUAL_STRING("5pm", forecastHour(17).c_str());
    TEST_ASSERT_EQUAL_STRING("11am", forecastHour(11).c_str());
    TEST_ASSERT_EQUAL_STRING("12pm", forecastHour(12).c_str());
    TEST_ASSERT_EQUAL_STRING("12am", forecastHour(0).c_str());
    TEST_ASSERT_EQUAL_STRING("78% · rain 5pm", hint(Weather::Rain, 17, 78, 1).c_str());
    TEST_ASSERT_EQUAL_STRING("feels +1° · rain 11am", hint(Weather::Rain, 11, -1, 1).c_str());
    TEST_ASSERT_EQUAL_STRING("100% · storm 11pm", hint(Weather::Storm, 23, 100, 1).c_str());
    // "feels" with a 2-digit value and no humidity: one letter ("5p"), the full line is up to 147 px, the card 142
    TEST_ASSERT_EQUAL_STRING("feels +35° · storm 11p", hint(Weather::Storm, 23, -1, 35).c_str());
    TEST_ASSERT_EQUAL_STRING("feels -38° · snow 12a", hint(Weather::Snow, 0, -1, -38).c_str());
    TEST_ASSERT_EQUAL_STRING("feels +10° · rain 5p", hint(Weather::Rain, 17, -1, 10).c_str());
    TEST_ASSERT_EQUAL_STRING("feels +9° · rain 5pm", hint(Weather::Rain, 17, -1, 9).c_str());   // one digit: the full form fits
    clock12Set(false);   // 24 h: the strings of v0.6
    TEST_ASSERT_EQUAL_STRING("17h", forecastHour(17).c_str());
    TEST_ASSERT_EQUAL_STRING("78% · rain 17h", hint(Weather::Rain, 17, 78, 1).c_str());
    clock12Set(true);
    setLang(Lang::Uk);   // Ukrainian: whole hours as before, whatever the mode
    TEST_ASSERT_EQUAL_STRING("17", forecastHour(17).c_str());
}

void test_forecast_hint_fits_card() {   // every hour, every kind, every humidity and feels variant, in both modes
    int lineW = lay::INFO_W - lay::INFO_TEXT_DX - lay::INFO_PAD_R, worst = 0;
    TEST_ASSERT_EQUAL(142, lineW);
    for (bool m12 : {true, false}) {
        clock12Set(m12);
        for (Weather k : {Weather::Rain, Weather::Snow, Weather::Storm})
            for (int h = 0; h < 24; h++)
                for (int hum : {-1, 0, 8, 78, 100})
                    for (int f = -40; f <= 40; f++) {
                        std::string s = hint(k, h, hum, f);
                        int a = advance(F_S3, s);
                        if (m12 && a > worst) worst = a;
                        TEST_ASSERT_TRUE_MESSAGE(a <= lineW, s.c_str());
                    }
    }
    printf("widest 12 h hint line: %d of %d px\n", worst, lineW);
}

void test_meeting_line_and_fit() {
    int lineW = lay::INFO_W - lay::INFO_TEXT_DX - lay::INFO_PAD_R;
    const uint32_t E0 = 1795680000;
    Info in;
    Meeting m{E0 + 3 * 3600, E0 + 4 * 3600, "Planning", "14:00"};
    in.onMeetings(&m, 1);
    TEST_ASSERT_EQUAL_STRING("At 2:00pm", in.card(5000, 100, E0).line1.c_str());
    TEST_ASSERT_EQUAL_STRING("In 40m", in.card(5000, 100, E0 + 3 * 3600 - 40 * 60).line1.c_str());   // a duration stays a duration
    for (int h = 0; h < 24; h++) {
        char hm[8];
        snprintf(hm, sizeof hm, "%02d:59", h);
        Info i2;
        Meeting m2{E0 + 3 * 3600, E0 + 4 * 3600, "", hm};
        i2.onMeetings(&m2, 1);
        std::string s = i2.card(5000, 100, E0).line1;
        TEST_ASSERT_TRUE_MESSAGE(advance(F_S, s) <= lineW, s.c_str());
    }
    clock12Set(false);
    TEST_ASSERT_EQUAL_STRING("At 14:00", in.card(5000, 100, E0).line1.c_str());
}

void test_resets_at_fits() {   // drawLimitReached(): "resets at 11:59pm" in F_S3 on one line, centred in the 184 px column
    for (int h = 0; h < 24; h++)
        for (int m : {0, 59}) {
            std::string s = std::string(tr(T_RESETS_AT)) + fmtHm(h, m, 2);
            TEST_ASSERT_TRUE_MESSAGE(advance(F_S3, s) <= lay::CR - lay::CL, s.c_str());
        }
    TEST_ASSERT_EQUAL_STRING("resets at 5:28pm", (std::string(tr(T_RESETS_AT)) + fmtHm(17, 28, 2)).c_str());
}

void test_top_bar_fits() {   // topBar() on work screens: "2:05p  THU 26 NOV" + up to 6 session dots and "+N" (upstream's worst case)
    int right = 6 * lay::DOT_STEP + 4 + advance(F_TOP, "+9"), room = lay::TOP_R - lay::TOP_L - 6 - right, worst = 0;
    for (int h = 0; h < 24; h++)
        for (int wd = 0; wd < 7; wd++)
            for (int mo = 1; mo <= 12; mo++) {
                std::string s = fmtHm(h, 59, 1) + "  " + dateShort(wd, 28, mo);
                int a = advance(F_TOP, s);
                if (a > worst) worst = a;
                TEST_ASSERT_TRUE_MESSAGE(a <= room, s.c_str());
            }
    printf("widest top-bar left: %d of %d px\n", worst, room);
}

void test_top_bar_with_pill_is_no_wider_than_24h() {   // next to an alert / meeting pill the 12 h time drops its letter (screens.cpp topBar): never wider than 24 h
    int w12 = 0, w24 = 0;
    for (int h = 0; h < 24; h++)
        for (int wd = 0; wd < 7; wd++)
            for (int mo = 1; mo <= 12; mo++) {
                std::string d = "  " + dateShort(wd, 28, mo);
                clock12Set(true);
                int a = advance(F_TOP, fmtHm(h, 59, 0) + d);
                clock12Set(false);
                int b = advance(F_TOP, fmtHm(h, 59, 0) + d);
                if (a > w12) w12 = a;
                if (b > w24) w24 = b;
            }
    printf("top bar next to a pill: 12 h %d, 24 h %d px\n", w12, w24);
    TEST_ASSERT_TRUE(w12 <= w24);
}

// ---- face geometry: every group stays inside the cleared content column [CL, CR) next to the gauge chips ----
void test_face_groups_fit_column() {
    const int col = lay::CR - lay::CL;                 // 184
    const int big = advance(F_BIG, "12:05"), mk = advance(F_LIM, "PM");
    TEST_ASSERT_EQUAL(145, big);
    TEST_ASSERT_EQUAL(16, mk);
    TEST_ASSERT_TRUE_MESSAGE(big + 3 + mk <= col, "classic: time + marker");
    // minimal: hh right of CX-9-half, mm to its right, marker after mm
    int half = advance(F_BIG, ":") / 2 + 2, right = lay::CX - 9 + half + 2 * 29 + 3 + mk;
    TEST_ASSERT_TRUE_MESSAGE(right <= lay::CR - 1 && lay::CX - 9 - half - 2 * 29 >= lay::CL, "minimal");
    // pixel: 150 px grid (last digit ends 6 px early) shifted 9 left, marker 2 px after the grid
    TEST_ASSERT_TRUE_MESSAGE(lay::CX - 75 - 9 >= lay::CL && lay::CX - 75 - 9 + 150 + 2 + mk <= lay::CR, "pixel");
    // segment: digits from CX-82-6, 36+36+14+36 to the last digit, 30 wide; marker 8 px after it
    int segEnd = lay::CX - 82 - 6 + 36 + 36 + 14 + 36 + 36;
    TEST_ASSERT_TRUE_MESSAGE(lay::CX - 82 - 6 >= lay::CL && segEnd + 2 + mk <= lay::CR, "segment");
    // flip: two 72 px cards at CX-48 / CX+28 (centres), marker 5 px after the right card
    TEST_ASSERT_TRUE_MESSAGE(lay::CX - 48 - 36 >= lay::CL && lay::CX + 28 + 36 + 5 + mk <= lay::CR, "flip");
    TEST_ASSERT_TRUE_MESSAGE(2 * advance(F_BIG, "0") <= 72 - 6, "flip: two digits fit a card");
    // terminal: from x 30, the time, a gap, the marker, a gap, a 10 px cursor
    TEST_ASSERT_TRUE_MESSAGE(30 + big + 4 - 1 + mk + 3 + 10 <= lay::CR, "terminal");
    TEST_ASSERT_TRUE_MESSAGE(30 >= lay::CL, "terminal start");
    // sleep screen: the marker line (F_LIM, baseline 115) centred; it is cleared with the screen's time area
    TEST_ASSERT_TRUE(mk <= col);
    // binary: PM dot at x 207, radius 4
    TEST_ASSERT_TRUE_MESSAGE(207 + 4 < lay::CR, "binary dot");
    // binary's small time "12:05" sits between the dot columns 94 and 140 (radius 4)
    TEST_ASSERT_TRUE_MESSAGE(lay::CX - advance(F_S3, "12:05") / 2 > 94 + 4 && lay::CX + advance(F_S3, "12:05") / 2 < 140 - 4 + 2, "binary text");
}

// ---- the setting's storage, on a fake NVS ----
struct FakeU8 {
    std::map<std::string, uint8_t> kv;
    int sets = 0;
    bool failGet = false, failSet = false;
};
static bool u_get(void *c, const char *k, uint8_t *v) {
    FakeU8 &f = *static_cast<FakeU8 *>(c);
    auto it = f.kv.find(k);
    if (f.failGet || it == f.kv.end()) return false;
    *v = it->second;
    return true;
}
static bool u_set(void *c, const char *k, uint8_t v) {
    FakeU8 &f = *static_cast<FakeU8 *>(c);
    if (f.failSet) return false;
    f.kv[k] = v;
    f.sets++;
    return true;
}
static const DcU8Io U8 = {u_get, u_set};

void test_nvs_default_read_write() {
    FakeU8 f;
    TEST_ASSERT_TRUE_MESSAGE(dc_h12_load(&U8, &f), "absent: 12 h");
    f.failGet = true;
    TEST_ASSERT_TRUE_MESSAGE(dc_h12_load(&U8, &f), "NVS unreadable: 12 h");
    f.failGet = false;
    f.kv["h12"] = 0;
    TEST_ASSERT_FALSE(dc_h12_load(&U8, &f));
    f.kv["h12"] = 1;
    TEST_ASSERT_TRUE(dc_h12_load(&U8, &f));
    f.kv["h12"] = 7;
    TEST_ASSERT_TRUE_MESSAGE(dc_h12_load(&U8, &f), "garbage: the default");
    TEST_ASSERT_TRUE(dc_h12_save(&U8, &f, false));
    TEST_ASSERT_EQUAL_UINT8(0, f.kv["h12"]);
    TEST_ASSERT_FALSE(dc_h12_load(&U8, &f));
    TEST_ASSERT_TRUE(dc_h12_save(&U8, &f, true));
    TEST_ASSERT_EQUAL_UINT8(1, f.kv["h12"]);
    TEST_ASSERT_EQUAL(1, f.kv.size());   // our one key, nothing else
    f.failSet = true;
    TEST_ASSERT_FALSE(dc_h12_save(&U8, &f, false));
}

void test_boot_and_change_sequence() {   // what dc_clock12_begin() + the API do, with the saver writing through to the fake NVS
    static FakeU8 f;
    f = FakeU8();
    f.kv["h12"] = 0;
    clock12Saver = nullptr;
    clock12Set(true);
    clock12Set(dc_h12_load(&U8, &f));   // boot: the stored 24 h
    clock12Saver = [](bool on) { dc_h12_save(&U8, &f, on); };
    TEST_ASSERT_FALSE(clock12());
    TEST_ASSERT_EQUAL(0, f.sets);       // loading writes nothing
    clock12Set(false); TEST_ASSERT_EQUAL(0, f.sets);   // unchanged: not written
    clock12Set(true);  TEST_ASSERT_EQUAL(1, f.sets); TEST_ASSERT_EQUAL_UINT8(1, f.kv["h12"]);
    clock12Set(true);  TEST_ASSERT_EQUAL(1, f.sets);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_hour_mapping);
    RUN_TEST(test_format);
    RUN_TEST(test_format_host_string);
    RUN_TEST(test_saver_only_on_change);
    RUN_TEST(test_forecast_hour);
    RUN_TEST(test_forecast_hint_fits_card);
    RUN_TEST(test_meeting_line_and_fit);
    RUN_TEST(test_resets_at_fits);
    RUN_TEST(test_top_bar_fits);
    RUN_TEST(test_top_bar_with_pill_is_no_wider_than_24h);
    RUN_TEST(test_face_groups_fit_column);
    RUN_TEST(test_nvs_default_read_write);
    RUN_TEST(test_boot_and_change_sequence);
    return UNITY_END();
}
