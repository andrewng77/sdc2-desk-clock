// Singapore public-holiday scenes (our own pack, appended between upstream's boards C and the work boards; see port/sg/README.md).
// Same conventions as scenes_a/c: SCREEN px, mascot rests at (85, 96) with 5 px cells, colours are palette slots
// 0..6 fixed (BG black, BODY clay, EYE, LID, HATR red, HATW cream, INK cream), 7..e = the scene's own colours (f is reserved).
// The card caption is `caption` (line 1) and `date` (line 2, smaller): the long greetings do not fit one 142 px line.
#include <math.h>
#include "scene.h"
#include "scenes_internal.h"
#include "sg_holidays.h"

namespace {
const int X0 = 85, Y0 = 96;

MascotAt M(Canvas &c, const SpriteFrame &f, int x, int y, bool hatOk = true) {
    frame(c, f, x, y, 5, S_BODY);
    return MascotAt{x, y, hatOk};
}
bool alt(uint32_t p) { return (p >> 1) % 2; }
SpriteFrame const &blink(uint32_t t) { return ((t + 3) % 21) < 2 ? SPR_BLINK : SPR_IDLE; }
void plus(Canvas &c, int x, int y, uint8_t s) {  // small twinkle
    R(c, x - 2, y, 5, 1, s);
    R(c, x, y - 2, 1, 5, s);
}

// ---- Chinese New Year ----
const char PACKET[] PROGMEM = "yyyyyyy" "rrrrrrr" "rrryrrr" "rryyyrr" "rrryrrr" "rrrrrrr" "rrrrrrr" "rrrrrrr";
MascotAt cny(Canvas &c, uint32_t p, uint32_t) {  // 7 red 8 gold 9 orange a leaf b dark orange
    for (int i = 0; i < 5; i++)
        if (((p + i * 4) % 12) < 7) plus(c, 60 + i * 30, 86 + (i * 17) % 22, S_8);
    // mandarin oranges: two below, one on top, leaves and a sprig
    const int O[3][2] = {{46, 128}, {66, 128}, {56, 112}};
    for (auto &o : O) {
        R(c, o[0], o[1], 18, 18, S_9, 9);
        R(c, o[0] + 4, o[1] + 3, 5, 3, S_8, 1);  // glint
        R(c, o[0] + 8, o[1] - 2, 3, 3, S_A);     // stalk
    }
    R(c, 60, 108, 7, 3, S_A, 2);
    R(c, 52, 109, 5, 3, S_A, 2);
    // red packets falling on the right
    for (int i = 0; i < 2; i++) {
        float y = 82 + float((p * 2 + i * 22) % 64);
        art(c, PACKET, 7, 168 + i * 15 + 2 * sinf((p + i * 5) / 4.0f), y, 2, "r7y8");
    }
    return M(c, alt(p) ? SPR_ARM_A : SPR_ARM_B, X0 + 7, Y0 + hop(p % 24, 1, 12, 7));
}

// ---- Hari Raya Puasa ----
const char CRESCENT[] PROGMEM = "...xxxx...." "..xxx......" ".xxx......." ".xxx......." "xxx........" "xxx........" "xxx........"
                                "xxx........" ".xxx......." ".xxx......." "..xxx......" "...xxxx....";
const char KETUPAT[] PROGMEM = "....g...." "...glg..." "..glglg.." ".glglglg." "glglglglg" ".glglglg." "..glglg.." "...glg..." "....g....";
// a clay oil lamp (pelita) with a flickering flame, bowl width 14
void pelita(Canvas &c, int x, int y, uint32_t p, int i, uint8_t bowl, uint8_t flame, uint8_t core) {
    R(c, x - 7, y, 14, 4, bowl, 2);
    R(c, x - 5, y - 1, 10, 2, bowl);
    int h = 5 + ((p + i * 3) % 4 == 0 ? 0 : (p + i) % 3);
    R(c, x - 2, y - 1 - h, 4, h, flame, 2);
    R(c, x - 1, y - h + 1, 2, h - 2, core);
}
MascotAt puasa(Canvas &c, uint32_t p, uint32_t t) {  // 7 green 8 light green 9 flame a flame core b clay c gold
    art(c, CRESCENT, 11, 46, 84, 2, "xc");
    plus(c, 78, 94, S_C);
    plus(c, 36, 120, S_C);
    int sw = int(lroundf(3 * sinf(p / 6.0f)));
    R(c, 173 + sw / 2, 80, 1, 14, S_C);
    art(c, KETUPAT, 9, 160 + sw, 94, 3, "g7l8");
    R(c, 172 + sw, 121, 3, 9, S_C);
    for (int i = 0; i < 6; i++)
        if (i != 3 && i != 2) pelita(c, 52 + i * 28, 145, p, i, S_B, S_9, S_A);  // the middle two would stand under the mascot's feet
    return M(c, blink(t), X0, Y0 - (p % 30 < 3 ? 2 : 0));
}

// ---- Hari Raya Haji ----
MascotAt haji(Canvas &c, uint32_t p, uint32_t t) {  // 7 crescent 8 flame 9 flame core a clay b star
    art(c, CRESCENT, 11, 156, 88, 4, "x7");
    uint8_t sc = (p % 8) < 5 ? S_B : S_7;
    R(c, 176, 106, 3, 11, sc);
    R(c, 172, 110, 11, 3, sc);
    R(c, 174, 108, 7, 7, sc);
    for (int i = 0; i < 6; i++)
        if (((p + i * 5) % 14) < 8) plus(c, 40 + i * 24, 84 + (i * 11) % 18, S_B);
    for (int i = 0; i < 3; i++) pelita(c, 46 + i * 20, 145, p, i, S_A, S_8, S_9);
    return M(c, blink(t), X0 - 6, Y0);
}

// ---- Vesak Day ----
const char LANTERN[] PROGMEM = "..sss.." ".xxxxx." "xxxlxxx" "xxxlxxx" "xxxlxxx" "xxxlxxx" ".xxxxx." "..sss.." "..t.t..";
const char LOTUS[] PROGMEM = "......p......" ".....pLp....." "..p..pLp..p.." "..pp.pLp.pp.." "...ppLLLpp..." ".pppppLppppp." "..pppppppppp.";
void lantern(Canvas &c, uint32_t p, int x, int hang, int i, const char *map) {
    int sw = int(lroundf(2 * sinf((p + i * 7) / 6.0f)));
    R(c, x + 10, 80, 1, hang, S_INK);
    art(c, LANTERN, 7, x + sw, 80 + hang, 3, map);
}
MascotAt vesak(Canvas &c, uint32_t p, uint32_t t) {  // 7 pink 8 pale pink 9 leaf a yellow b orange c blue d water
    lantern(c, p, 46, 4, 0, "s6xalb6t6");
    lantern(c, p, 152, 0, 1, "s6xbl5t6");
    lantern(c, p, 172, 14, 2, "s6xcl5t6");
    for (int i = 0; i < 5; i++) R(c, 46 + i * 36 + (p / 4 % 2) * 4, 144, 18, 1, S_D);
    R(c, 46, 133, 36, 8, S_9, 4);
    R(c, 160, 135, 28, 6, S_9, 3);
    art(c, LOTUS, 13, 51, 114, 3, "p7L8");
    art(c, LOTUS, 13, 164, 122, 2, "p7L8");
    return M(c, blink(t), X0 - 6, Y0 + (p % 40 < 20 ? 0 : 1));
}

// ---- National Day ----
// Flag cells of 2 px, 27 x 18 = exactly 2:3 (National Symbols Act 2022, First Schedule): red above white in equal halves; the canton (top-left quarter,
// cells 0..13 x 0..8) holds a white crescent opening to the right and five stars in a circle beside it. Nothing else is drawn on the fields.
bool flagWhite(int k, int r) {
    if (r >= 9) return true;
    float dy = r + 0.5f - 4.5f, ax = k + 0.5f - 4.0f, bx = k + 0.5f - 5.5f;
    if (ax * ax + dy * dy <= 3.6f * 3.6f && bx * bx + dy * dy > 3.0f * 3.0f) return true;
    for (int i = 0; i < 5; i++) {
        float a = (-90 + 72 * i) * 3.14159265f / 180;
        if (k == int(10.6f + 2.3f * cosf(a)) && r == int(4.5f + 2.3f * sinf(a))) return true;
    }
    return false;
}
MascotAt national(Canvas &c, uint32_t p, uint32_t) {  // 7 red 8 gold 9 pole a pink
    const int FX = 138, FY = 98;
    static const int CX[3] = {62, 106, 170}, CY[3] = {104, 90, 88}, OFF[3] = {0, 7, 14};
    for (int b = 0; b < 3; b++) {  // fireworks behind everything
        uint32_t q = (p + OFF[b]) % 21;
        if (q > 14) continue;
        float r = 2 + q * 1.1f;
        for (int k = 0; k < 10; k++)
            R(c, CX[b] + r * cosf(k * 0.6283f) - 1, CY[b] + r * sinf(k * 0.6283f) - 1, q > 10 ? 2 : 3, q > 10 ? 2 : 3, k % 2 ? S_8 : b == 1 ? S_HATW : S_A);
    }
    R(c, FX - 2, FY - 6, 2, 46, S_9);
    R(c, FX - 3, FY - 8, 4, 3, S_8, 1);
    for (int k = 0; k < 27; k++) {
        float dy = 1.5f * sinf(p / 2.0f + k * 0.35f) * (k + 2) / 30.0f;
        int r0 = 0;
        while (r0 < 18) {
            bool w = flagWhite(k, r0);
            int r1 = r0 + 1;
            while (r1 < 18 && flagWhite(k, r1) == w) r1++;
            R(c, FX + k * 2, FY + r0 * 2 + dy, 2, (r1 - r0) * 2, w ? S_HATW : S_7);
            r0 = r1;
        }
    }
    return M(c, alt(p) ? SPR_ARM_A : SPR_ARM_B, 60, Y0 + hop(p % 20, 1, 10, 6));
}

// ---- Deepavali ----
void diya(Canvas &c, int x, int y, uint32_t p, int i) {  // clay lamp, flickering flame; 7 clay 8 flame 9 core
    R(c, x - 9, y, 18, 6, S_B, 3);
    R(c, x - 6, y - 2, 12, 3, S_B, 1);
    R(c, x - 5, y + 1, 10, 1, S_C);
    int h = 8 + ((p + i * 2) % 5 == 0 ? 0 : (p + i) % 3 * 2);
    R(c, x - 3, y - 2 - h, 6, h, S_9, 3);
    R(c, x - 1, y - h, 2, h - 3, S_A, 1);
}
MascotAt deepavali(Canvas &c, uint32_t p, uint32_t t) {  // 7 magenta 8 orange 9 yellow a pale flame core b clay c oil
    // rangoli: concentric diamonds, 11 x 11 cells of 3 px
    for (int dy = -5; dy <= 5; dy++)
        for (int dx = -5; dx <= 5; dx++) {
            int d = abs(dx) + abs(dy);
            if (d > 5 || (d == 5 && (dx + dy) % 2 == 0)) continue;
            static const uint8_t RC[6] = {S_HATW, S_9, S_7, S_8, S_9, S_7};
            R(c, 160 + (dx + 5) * 3, 112 + (dy + 5) * 3, 3, 3, RC[d]);
        }
    for (int i = 0; i < 3; i++) diya(c, 52 + i * 18, 144, p, i);
    return M(c, alt(p) ? SPR_ARM_A : SPR_ARM_B, X0 + 6, Y0 + hop(p % 30, 1, 10, 6));
}

// ---- Labour Day ----
const char CUP[] PROGMEM = "ww." "wwk" "ww.";
const char HARDHAT[] PROGMEM = ".....yyyy....." "...yyyyyyyy..." ".yyyyyyyyyyyy.";
MascotAt labour(Canvas &c, uint32_t p, uint32_t) {  // 7 hard hat 8 steam 9 toolbox a handle/metal b cup
    uint32_t p1 = p % 40;
    bool sip = p1 >= 20 && p1 < 28;
    int cupY = sip ? 104 : 112;
    MascotAt m = M(c, sip ? SPR_EAT_B : SPR_EAT_A, X0, Y0, false);
    art(c, HARDHAT, 14, X0, Y0 - 14, 5, "y7");
    R(c, X0 + 5, Y0 - 5, 60, 4, S_7, 1);  // brim
    art(c, CUP, 3, 152, cupY, 4, "w6k6");
    R(c, 152, cupY, 8, 2, S_B);
    for (int i = 0; i < 3; i++) {
        uint32_t q = (p + i * 5) % 15;
        if (q < 10) R(c, 153 + ((q >> 2) % 2) * 3, cupY - 4 - q * 2, 2, 3, S_8);
    }
    R(c, 40, 126, 34, 16, S_9, 2);  // toolbox with a handle and a latch
    R(c, 50, 120, 14, 3, S_A);
    R(c, 50, 120, 3, 6, S_A);
    R(c, 61, 120, 3, 6, S_A);
    R(c, 40, 132, 34, 2, S_A);
    R(c, 54, 130, 6, 5, S_8);
    return m;
}

bool hCny(const SceneCtx &x) { return x.synced && sgHoliday(SgHol::Cny, x.year, x.month, x.day); }
bool hPuasa(const SceneCtx &x) { return x.synced && sgHoliday(SgHol::Puasa, x.year, x.month, x.day); }
bool hHaji(const SceneCtx &x) { return x.synced && sgHoliday(SgHol::Haji, x.year, x.month, x.day); }
bool hVesak(const SceneCtx &x) { return x.synced && sgHoliday(SgHol::Vesak, x.year, x.month, x.day); }
bool hNational(const SceneCtx &x) { return x.synced && sgHoliday(SgHol::National, x.year, x.month, x.day); }
bool hDeepavali(const SceneCtx &x) { return x.synced && sgHoliday(SgHol::Deepavali, x.year, x.month, x.day); }
bool hLabour(const SceneCtx &x) { return x.synced && sgHoliday(SgHol::Labour, x.year, x.month, x.day); }

const uint16_t K_RED = C565(0xD8261E), K_GOLD = C565(0xF5C518), K_ORG = C565(0xF28C1E), K_LEAF = C565(0x3E8A3A),
               K_PINK = C565(0xF08CB0), K_PALE = C565(0xFBD3E3), K_CLAY = C565(0x9A4A1E), K_FLAME = C565(0xFFB020),
               K_CORE = C565(0xFFE9A0), K_GREEN = C565(0x4C9A4A), K_LGREEN = C565(0x8CCB7A);
}  // namespace

const Scene SCENES_SG[] PROGMEM = {
    {"sg-cny", SceneKind::Holiday, true, 60, {K_RED, K_GOLD, K_ORG, K_LEAF}, cny, hCny, "Happy Chinese", "New Year!", 0},
    {"sg-puasa", SceneKind::Holiday, true, 60, {K_GREEN, K_LGREEN, K_FLAME, K_CORE, K_CLAY, K_GOLD}, puasa, hPuasa, "Selamat Hari Raya", "Aidilfitri!", 0},
    {"sg-haji", SceneKind::Holiday, true, 60, {K_GOLD, K_FLAME, K_CORE, K_CLAY, C565(0xFFF2B8)}, haji, hHaji, "Selamat Hari Raya", "Aidiladha!", 0},
    {"sg-vesak", SceneKind::Holiday, true, 60, {K_PINK, K_PALE, K_LEAF, K_GOLD, K_ORG, C565(0x6AA6F8), C565(0x2A4A7A)}, vesak, hVesak, "Happy Vesak Day!", "", 0},
    {"sg-national", SceneKind::Holiday, true, 60, {K_RED, K_GOLD, C565(0xA8A399), C565(0xF08CB0)}, national, hNational, "Happy Birthday,", "Singapore!", 0},
    {"sg-deepavali", SceneKind::Holiday, true, 60, {C565(0xD8308A), K_ORG, K_GOLD, K_CORE, K_CLAY, C565(0x5A3A1A), K_FLAME}, deepavali, hDeepavali, "Happy Deepavali!", "", 0},
    {"sg-labour", SceneKind::Holiday, true, 60, {K_GOLD, C565(0xC8C4BA), K_RED, C565(0x8A8478), C565(0x7A4A2A)}, labour, hLabour, "Happy Labour Day!", "", 0},
};
const int SCENES_SG_N = sizeof(SCENES_SG) / sizeof(SCENES_SG[0]);
