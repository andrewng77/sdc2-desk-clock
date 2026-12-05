// Singapore public holidays that get a scene. The moving ones (Chinese New Year, both Hari Rayas, Vesak, Deepavali) come from
// the generated table sg_table.h (holidays/gen_table.py, built from holidays/sg/*.csv, official data.gov.sg list): a year that
// is not in the data simply has none. The fixed ones (Labour Day 1 May, National Day 9 Aug) are computed for every year.
// Good Friday, Christmas and New Year get no scene here (the Santa hat season is upstream's).
// Dates are LOCAL dates (the clock's timezone, Singapore +08): callers pass SceneCtx year/month/day.
#pragma once
#include <stdint.h>
#include "sg_table.h"

enum class SgHol : uint8_t { Cny, Puasa, Haji, Vesak, Deepavali, National, Labour };  // first five = ids in the table

inline bool sgHoliday(SgHol h, int year, int month, int day) {
    if (year <= 0) return false;
    if (h == SgHol::Labour) return month == 5 && day == 1;
    if (h == SgHol::National) return month == 8 && day == 9;
    uint32_t key = uint32_t(year) << 12 | uint32_t(month) << 8 | uint32_t(day) << 3 | uint32_t(h);
    for (int i = 0; i < SG_MOVING_N; i++)
        if (SG_MOVING[i] == key) return true;
    return false;
}
