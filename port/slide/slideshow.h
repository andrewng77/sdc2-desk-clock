// Idle photo/GIF slideshow of the clock face (stage 2c). Hooks (port/patches/0008): main.cpp loop() calls slideshowTick before
// screensUpdate, fetchTick waits while a run is on, screensRedraw repaints the normal screen afterwards, /api/slideshow.
#pragma once
#include <Arduino.h>
#include "model.h"

// Every loop. true: a run owns the screen this loop (the caller must not draw). A run starts after the clock face has been quiet
// for the idle delay, plays the enabled photos of the stock firmware read-only, and ends by itself after about a minute or at once
// on any Claude event / say message / alert / pairing / night / the face changing.
bool slideshowTick(const Model &m, uint32_t now, const LocalTime &lt);
bool slideshowActive();
// on: 0 off, 1 on, -1 keep; idleSec: 0 keep, else 5..86400. false: invalid. RAM only: a reboot goes back to on / 10 min.
bool slideshowSet(int on, uint32_t idleSec);
String slideshowJson();
