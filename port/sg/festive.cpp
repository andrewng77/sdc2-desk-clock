// Festive overlays on the idle season scenery (see festive.h). Stage coordinates like season.cpp (screen px, visible x 43..195),
// colours are the clock stage's fixed palette: HATR red, A amber (gold/orange flame), BODY clay, LID dark brown, F green, HATW cream.
#include "festive.h"
#include "scene.h"
#include "sg_holidays.h"

namespace {
int gY, gM, gD;

int32_t dayNum(int y, int m, int d) {  // days since a fixed origin, monotonic across month / year ends
    if (m < 3) { y--; m += 12; }
    return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d;
}
int32_t absd(int32_t v) { return v < 0 ? -v : v; }

struct Win { Fest f; int before, after; };  // by SgHol id: Cny (day 1 .. Chap Goh Mei), Puasa, Haji, Vesak (none), Deepavali
const Win WIN[] = {{Fest::Cny, 7, 14}, {Fest::Puasa, 7, 14}, {Fest::None, 0, 0}, {Fest::None, 0, 0}, {Fest::Deepavali, 7, 3}};

int32_t keyDay(uint32_t k) { return dayNum(int(k >> 12), int(k >> 8 & 15), int(k >> 3 & 31)); }
}  // namespace

Fest festiveFor(int year, int month, int day) { return festiveIn(SG_MOVING, SG_MOVING_N, year, month, day); }

Fest festiveIn(const uint32_t *tab, int n, int year, int month, int day) {
    if (year <= 0) return Fest::None;
    int32_t today = dayNum(year, month, day), best = 1 << 20;
    Fest f = Fest::None;
    for (int i = 0; i < n; i++) {
        uint32_t k = tab[i];
        const Win &w = WIN[k & 7];
        int32_t h = keyDay(k), d = today - h;
        bool day2 = false;  // CNY has two days in the table; the window counts from the first
        for (int j = 0; j < n; j++)
            if ((tab[j] & 7) == (k & 7) && keyDay(tab[j]) == h - 1) day2 = true;
        if (w.f != Fest::None && !day2 && d >= -w.before && d <= w.after && absd(d) < best) { best = absd(d); f = w.f; }
    }
    if (month == 8 && absd(day - 9) < best) f = Fest::National;
    return f;
}

void festiveSetDate(int y, int m, int d) { gY = y; gM = m; gD = d; }

namespace {
void lantern(Canvas &c, int x, int sw) {  // red paper lantern, gold caps and tassel, hung from a cord at the top of the stage
    R(c, x + 6, 80, 1, 4, S_LID);
    R(c, x + sw, 84, 14, 12, S_HATR, 5);
    R(c, x + 6 + sw, 85, 2, 10, S_BODY);
    R(c, x + 3 + sw, 83, 8, 2, S_A);
    R(c, x + 3 + sw, 95, 8, 2, S_A);
    R(c, x + 6 + sw, 97, 2, 6, S_A);
}
void orange(Canvas &c, int x, int y) {
    R(c, x, y, 9, 9, S_A, 4);
    R(c, x + 2, y + 2, 2, 2, S_HATW);
    R(c, x + 3, y - 2, 4, 2, S_F, 1);
}
void flame(Canvas &c, int x, int y, int h) {  // x = centre, y = top of the bowl
    R(c, x - 1, y - h, 3, h, S_A, 1);
    R(c, x, y - h + 2, 1, h - 3, S_HATW);
}
void pelita(Canvas &c, int x, int y, int h) {
    R(c, x - 5, y, 11, 4, S_BODY, 2);
    R(c, x - 3, y - 1, 7, 2, S_LID);
    flame(c, x, y - 1, h);
}
void diya(Canvas &c, int x, int y, int h) {
    R(c, x - 6, y, 13, 5, S_A, 3);
    R(c, x - 4, y - 1, 9, 2, S_BODY);
    flame(c, x, y - 1, h);
}
void ketupat(Canvas &c, int x, int sw) {
    static const char *const K[] = {"..g..", ".gdg.", "gdgdg", ".gdg.", "..g.."};
    R(c, x + 4, 80, 1, 5, S_LID);
    for (int r = 0; r < 5; r++)
        for (int k = 0; k < 5; k++)
            if (K[r][k] != '.') R(c, x + 2 * k + sw, 85 + 2 * r, 2, 2, K[r][k] == 'g' ? S_F : S_LID);
    R(c, x + 4 + sw, 95, 2, 5, S_A);
}
// National Day bunting: red and cream pennants on a sagging string across the top (stops short of upstream's summer sun at x 180).
// Deliberately NOT the flag: the National Symbols Act forbids a distorted flag, and a pixel flag can not keep its ratio / canton.
void bunting(Canvas &c, bool moving, uint32_t t) {
    for (int i = 0; i < 12; i++) {
        int x = 46 + 11 * i, y = 82 + i * (11 - i) / 5;
        R(c, x - 1, y, 11, 1, S_INK);
        x += moving && ((t / 4 + i) % 4 == 0);
        for (int r = 0; r < 4; r++) R(c, x + r, y + 1 + 2 * r, 9 - 2 * r, 2, i % 2 ? S_HATW : S_HATR);
    }
}
}  // namespace

void festiveLayer(Canvas &c, uint32_t t, bool moving) {
    bool m = moving;
    int sw = m ? int(t / 6 % 2) : 0;
    switch (festiveFor(gY, gM, gD)) {
    case Fest::Cny:
        lantern(c, 46, sw);
        lantern(c, 180, m ? 1 - sw : 0);
        orange(c, 77, 138);
        orange(c, 158, 140);
        break;
    case Fest::Puasa:
        ketupat(c, 49, sw);
        for (int i = 0; i < 4; i++) pelita(c, i < 2 ? 62 + i * 16 : 164 + (i - 2) * 16, 142, m ? 5 + int((t + i * 3) % 4 == 0 ? 0 : (t + i) % 3) : 6);
        break;
    case Fest::National:
        bunting(c, m, t);
        break;
    case Fest::Deepavali:
        for (int i = 0; i < 3; i++) diya(c, 58 + i * 18 + (i == 2) * 72, 138, m ? 6 + int((t + i * 2) % 5 == 0 ? 0 : (t + i) % 3 * 2) : 8);
        for (int i = 0; i < 4; i++)  // a few lights twinkling (small plus shapes)
            if (!m || ((t / 4 + i) % 3)) {
                int x = 52 + i * 46 - (i > 1) * 14, y = 90 + (i * 7) % 16;
                R(c, x - 1, y, 3, 1, S_A);
                R(c, x, y - 1, 1, 3, S_A);
            }
        break;
    case Fest::None: break;
    }
}
