// English only (patch 0014): a clock whose stored settings hold lang=uk (set before patch 0012 removed the page control) must decode,
// apply the way src/device.cpp applyLang() does, and render English -- never blanks, never an out-of-range table read (run under ASan).
#include <unity.h>
#include <string>
#include <vector>
#include "i18n.h"
#include "scene.h"
#include "scenetitles.h"
#include "settings.h"

void setUp() { setLang(Lang::En); }
void tearDown() { setLang(Lang::En); }

static void applyLang(const std::string &code) {  // as src/device.cpp
    Lang l = Lang::En;
    parseLang(code, l);
    setLang(l);
}

void test_stored_uk_decodes_and_renders_english() {
    std::vector<std::string> en, titles;
    for (int i = 0; i < T_COUNT; i++) en.push_back(tr(Txt(i)));
    for (int i = 0; i < sceneCount(); i++) titles.push_back(sceneTitle(sceneAt(i).name));

    Settings s;
    s.token = "abcdefghijklmnopqrstuvwxyz012345";
    s.lang = "uk";
    std::vector<uint8_t> b = encodeSettingsRec(1, s);
    Settings back;
    uint32_t seq;
    TEST_ASSERT_TRUE(decodeSettingsRec(b.data(), b.size(), seq, back));
    TEST_ASSERT_EQUAL_STRING("uk", back.lang.c_str());   // the record still decodes
    applyLang(back.lang);
    Lang l;
    TEST_ASSERT_TRUE(parseLang("uk", l));
    setLang(Lang::Uk);

    TEST_ASSERT_EQUAL(int(Lang::En), int(lang()));
    TEST_ASSERT_EQUAL_STRING("en", langCode(lang()));
    for (int i = 0; i < T_COUNT; i++) {
        std::string t = tr(Txt(i));
        TEST_ASSERT_FALSE_MESSAGE(t.empty(), "blank text");
        for (char c : t) TEST_ASSERT_TRUE_MESSAGE((unsigned char)c != 0xD0 && (unsigned char)c != 0xD1, "Cyrillic text");  // English may hold a degree sign or a dot
        TEST_ASSERT_EQUAL_STRING(en[i].c_str(), t.c_str());
    }
    TEST_ASSERT_EQUAL_STRING("THU 26 NOV", dateShort(4, 26, 11).c_str());
    for (int i = 0; i < sceneCount(); i++) {
        TEST_ASSERT_FALSE_MESSAGE(titles[i].empty(), sceneAt(i).name);
        TEST_ASSERT_EQUAL_STRING(titles[i].c_str(), sceneTitle(sceneAt(i).name).c_str());
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_stored_uk_decodes_and_renders_english);
    return UNITY_END();
}
