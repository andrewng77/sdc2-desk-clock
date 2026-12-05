// Read-only LittleFS on the stock "spiffs" partition: the photo list and one open file at a time. Nothing here can write: lfs
// is compiled LFS_READONLY (no program/erase/format/remove code exists in the image) and its block device refuses both anyway.
#pragma once
#include "slide_dec.h"
#include "slide_policy.h"

struct SlideFs;    // one heap block (~1.3 KB) for the length of a run: lfs state, caches, the playlist
// Mounts, reads /photo_config.json and lists /photo. nullptr: no partition, no (v2) LittleFS, no photo to show.
SlideFs *slfsOpen(void);
void slfsClose(SlideFs *f);
int slfsCount(const SlideFs *f);
const char *slfsName(const SlideFs *f, int i);
SlideKind slfsKind(const SlideFs *f, int i);
// Opens /photo/<item i> (one at a time; opening another closes the last). false: cannot be opened or empty.
bool slfsOpenItem(SlideFs *f, int i, SlideSrc *out);
void slfsCloseItem(SlideFs *f);
// Test hook: how many program/erase/sync calls the block device refused (always 0 in a correct run).
int slfsWriteAttempts(void);
// Test hook: the same device used directly (they refuse).
int slfsDevProg(const void *cfg, uint32_t block, uint32_t off, const void *buf, uint32_t n);
int slfsDevErase(const void *cfg, uint32_t block);
