// Festive-period decorations on top of the idle season scenery (patch 0010): lanterns + mandarin oranges before/after Chinese New Year,
// pelita + ketupat around Hari Raya Puasa, flags in August, diyas around Deepavali. Christmas / New Year stay upstream's hat season.
// Windows come from the generated SG table (sg_table.h): a year that is not in it has no moving-festival overlay. Dates are LOCAL.
#pragma once
#include <stdint.h>

struct Canvas;

enum class Fest : uint8_t { None, Cny, Puasa, National, Deepavali };

// Which overlay (at most one: the festival whose day is nearest) belongs to this local date.
Fest festiveFor(int year, int month, int day);
// The same over a given table (sg_table.h format; the tests use it for the overlap rule).
Fest festiveIn(const uint32_t *tab, int n, int year, int month, int day);
// screens.cpp tells us today's local date before the stage is drawn; seasonLayer() then calls festiveLayer().
void festiveSetDate(int year, int month, int day);
void festiveLayer(Canvas &c, uint32_t t, bool moving);
