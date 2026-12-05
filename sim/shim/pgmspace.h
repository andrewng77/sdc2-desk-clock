// PROGMEM on the PC: flash is ordinary memory.
#pragma once
#include <stdint.h>
#include <string.h>

#define PROGMEM
#define PGM_P const char *
#define PSTR(s) (s)
#define pgm_read_byte(p) (*(const uint8_t *)(p))
#define pgm_read_word(p) (*(const uint16_t *)(p))
#define pgm_read_dword(p) (*(const uint32_t *)(p))
#define pgm_read_ptr(p) (*(const void *const *)(p))
inline size_t strlen_P(const char *s) { return strlen(s); }
inline char *strncpy_P(char *d, const char *s, size_t n) { return strncpy(d, s, n); }
inline void *memcpy_P(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
