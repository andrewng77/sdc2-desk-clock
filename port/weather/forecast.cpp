#include "forecast.h"
#include <stdio.h>
#include <time.h>
#include "info.h"  // daysFromCivil

FcCls fcClass(int id) {
    int g = id / 100;
    if (id <= 0) return FcCls::None;
    if (g == 2) return FcCls::Storm;
    if (g == 3) return FcCls::Drizzle;
    if (g == 5) return FcCls::Rain;
    if (g == 6) return FcCls::Snow;
    if (g == 7 || (g == 8 && id > 800 && id < 810)) return FcCls::Clouds;  // 7xx (mist, haze, fog ...) rank as clouds
    return id == 800 ? FcCls::Clear : FcCls::None;
}

static int32_t localDay(uint32_t epoch, int &wday) {
    time_t t = epoch;
    struct tm lt;
    localtime_r(&t, &lt);
    wday = lt.tm_wday;
    return daysFromCivil(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
}

FcAgg::FcAgg(uint32_t nowEpoch) { int w; today_ = localDay(nowEpoch, w); }

void FcAgg::add(uint32_t dt, int tmin10, int tmax10, int owmId) {
    if (tmin10 > tmax10) { int t = tmin10; tmin10 = tmax10; tmax10 = t; }
    if (tmin10 < -1000 || tmax10 > 1000) return;  // nonsense (+-100 C): drop the step
    int w;
    int32_t day = localDay(dt, w);
    int i = 0;
    while (i < nb_ && b_[i].day < day) i++;  // days are kept sorted
    if (i == nb_ || b_[i].day != day) {
        if (nb_ == MAXB) return;
        for (int k = nb_; k > i; k--) { b_[k] = b_[k - 1]; n_[k] = n_[k - 1]; }
        b_[i] = FcDay{};
        b_[i].day = day;
        b_[i].wday = uint8_t(w);
        b_[i].hi = int16_t(tmax10);
        b_[i].lo = int16_t(tmin10);
        n_[i] = 0;
        nb_++;
    }
    FcDay &d = b_[i];
    if (n_[i]) {
        if (tmax10 > d.hi) d.hi = int16_t(tmax10);
        if (tmin10 < d.lo) d.lo = int16_t(tmin10);
    }
    if (n_[i] < 255) n_[i]++;
    FcCls c = fcClass(owmId);
    if (c != FcCls::None && (uint8_t(c) > uint8_t(d.cls) || (c == d.cls && owmId > d.id))) { d.cls = c; d.id = uint16_t(owmId); }
}

int FcAgg::finish(FcDay out[FC_DAYS]) const {
    int n = 0;
    for (int i = 0; i < nb_ && n < FC_DAYS; i++) {
        if (b_[i].day < today_ || (b_[i].day == today_ && n_[i] < 2)) continue;
        out[n++] = b_[i];
    }
    return n;
}

int fcRound(int t) { return t >= 0 ? (t + 5) / 10 : -((-t + 5) / 10); }

std::string fcLabel(const FcDay &d) {
    static const char *const DAY[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    char b[40];
    snprintf(b, sizeof b, "%s %d\xC2\xB0/%d\xC2\xB0", DAY[d.wday % 7], fcRound(d.hi), fcRound(d.lo));
    return b;
}

const char *fcWord(const FcDay &d) {
    static const char *const WORD[] = {"", "clear", "cloudy", "drizzle", "rain", "snow", "storm"};
    return WORD[int(d.cls)];
}
