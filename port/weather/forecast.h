// 5-day forecast for the info line: OpenWeather's 3-hour steps -> one entry per local day (min, max, worst condition).
// Pure logic (no Arduino, no I/O, no floats): shared by the ESP-IDF build, the PC simulator and the host tests.
#pragma once
#include <stdint.h>
#include <string>

constexpr int FC_DAYS = 5;

// Condition class of a day, least to most severe: thunder > snow > rain > drizzle > clouds > clear (None: no usable id).
enum class FcCls : uint8_t { None, Clear, Clouds, Drizzle, Rain, Snow, Storm };

struct FcDay {
    int32_t day = 0;     // local day number (daysFromCivil of the clock's time zone), same as Info::setDay
    int16_t hi = 0, lo = 0;  // tenths of a degree C
    uint8_t wday = 0;    // 0 = Sunday
    FcCls cls = FcCls::None;
    uint16_t id = 0;     // OpenWeather id that stands for the day (most severe class, then the highest id)
};

FcCls fcClass(int owmId);

// Feed the steps in the order they arrive (one add per step), then finish(). Memory is a handful of buckets, never the body.
class FcAgg {
  public:
    explicit FcAgg(uint32_t nowEpoch);  // "today" = the local day of nowEpoch (uses localtime_r, i.e. the TZ env)
    void add(uint32_t dt, int tmin10, int tmax10, int owmId);
    // The next FC_DAYS days, oldest first: today only if at least 2 steps of it remain, earlier days never. Returns the count.
    int finish(FcDay out[FC_DAYS]) const;

  private:
    static constexpr int MAXB = 7;  // 5 days of 3-hour steps span at most 6 local days
    FcDay b_[MAXB];
    uint8_t n_[MAXB] = {};
    int nb_ = 0;
    int32_t today_;
};

int fcRound(int tenths);              // half away from zero: 26.5 -> 27, -0.5 -> -1, -0.3 -> 0 (never "-0")
// English only (the port has the English font subset). One line does not fit "Sat 31°/26° drizzle" on the card, so the
// card gets the label on its first line and the word under it, like the weather card.
std::string fcLabel(const FcDay &d);  // "Sat 31°/26°"
const char *fcWord(const FcDay &d);   // "rain" ("" when the condition is unknown)
