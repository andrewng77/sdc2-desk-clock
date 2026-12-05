// The stock firmware's "spiffs" flash partition (LittleFS, photos), READ ONLY: the only two things the slideshow may do to it.
// Backends: port/main/slide_part_idf.cpp (esp_partition) and sim/shim/slide_part_sim.cpp (the file $SIM_LFS).
#pragma once
#include <stdint.h>
bool slidePartOpen(void);                                     // false: no such partition / no image: the slideshow is off
uint32_t slidePartSize(void);                                 // bytes
bool slidePartRead(uint32_t off, void *buf, uint32_t n);      // false: out of range or a read error
