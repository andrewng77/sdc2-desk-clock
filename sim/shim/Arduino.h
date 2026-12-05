// Arduino core subset used by the Claude Clock firmware, for the PC simulator. Backend-neutral part of the
// shim: an ESP-IDF port re-implements Arduino.cpp (time, flash, RTC memory, reset info) and keeps this API.
#pragma once
#include <algorithm>
#include <ctype.h>
#include <functional>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <type_traits>
#include <sys/time.h>
#include <time.h>
#include "pgmspace.h"

// The firmware sets the clock from the computer only while it has no time (never on a PC); never touch the host clock.
// (The ESP-IDF build defines DESKCLOCK_IDF and keeps the real settimeofday.)
#ifndef DESKCLOCK_IDF
inline int sim_settimeofday(const struct timeval *, const struct timezone *) { return 0; }
#define settimeofday(tv, tz) sim_settimeofday(tv, tz)
#endif

using std::max;
using std::min;

#define PI 3.1415926535897932384626433832795
#define DEC 10
#define HEX 16
#define OUTPUT 1

class __FlashStringHelper;

uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
void yield();  // backend: no-op in the sim; feeds the task watchdog on the device
inline void pinMode(uint8_t, uint8_t) {}
void analogWrite(uint8_t pin, int value);  // backlight duty is recorded (sim_backlight_duty)
inline void analogWriteRange(uint32_t) {}
extern int sim_backlight_duty;

class String {
  public:
    String() {}
    String(const char *s) { if (s) s_ = s; }
    String(const String &) = default;
    String(String &&) = default;
    String &operator=(const String &) = default;
    String &operator=(String &&) = default;
    String &operator=(const char *s) { s_ = s ? s : ""; return *this; }
    explicit String(char c) : s_(1, c) {}
    String(unsigned char v, unsigned char base = 10) { setNum(v, base); }
    String(int v, unsigned char base = 10) { setNum(v, base); }
    String(unsigned int v, unsigned char base = 10) { setNum(v, base); }
    String(long v, unsigned char base = 10) { setNum(v, base); }
    String(unsigned long v, unsigned char base = 10) { setNum(v, base); }

    const char *c_str() const { return s_.c_str(); }
    size_t length() const { return s_.size(); }
    bool isEmpty() const { return s_.empty(); }
    char operator[](size_t i) const { return i < s_.size() ? s_[i] : 0; }
    bool concat(const char *s) { if (s) s_ += s; return true; }
    bool concat(const char *s, size_t n) { if (s) s_.append(s, n); return true; }   // n bytes, NULs included (Arduino API)
    bool concat(char c) { s_ += c; return true; }
    bool concat(const String &o) { s_ += o.s_; return true; }
    String &operator+=(const String &o) { s_ += o.s_; return *this; }
    String &operator+=(const char *s) { concat(s); return *this; }
    String &operator+=(char c) { s_ += c; return *this; }
    String &operator+=(int v) { return *this += String(v); }
    String &operator+=(unsigned v) { return *this += String(v); }
    String &operator+=(long v) { return *this += String(v); }
    String &operator+=(unsigned long v) { return *this += String(v); }
    int indexOf(char c) const { size_t p = s_.find(c); return p == std::string::npos ? -1 : int(p); }
    String substring(size_t from) const { return from >= s_.size() ? String() : String(s_.substr(from).c_str()); }
    String substring(size_t from, size_t to) const {
        if (to < from) std::swap(to, from);
        return from >= s_.size() ? String() : String(s_.substr(from, to - from).c_str());
    }
    void trim() {
        size_t b = s_.find_first_not_of(" \t\r\n"), e = s_.find_last_not_of(" \t\r\n");
        s_ = b == std::string::npos ? "" : s_.substr(b, e - b + 1);
    }
    void reserve(size_t n) { s_.reserve(n); }
    bool operator==(const String &o) const { return s_ == o.s_; }
    bool operator!=(const String &o) const { return s_ != o.s_; }
    bool operator==(const char *o) const { return s_ == (o ? o : ""); }
    bool operator!=(const char *o) const { return !(*this == o); }

  private:
    template <typename T> void setNum(T v, unsigned char base) {
        char b[40];
        if (base == 16) snprintf(b, sizeof b, "%lx", (unsigned long)v);
        else if (std::is_signed<T>::value) snprintf(b, sizeof b, "%ld", (long)v);
        else snprintf(b, sizeof b, "%lu", (unsigned long)v);
        s_ = b;
    }
    std::string s_;
};
inline String operator+(String a, const String &b) { a += b; return a; }
inline String operator+(String a, const char *b) { a += b; return a; }
inline String operator+(const char *a, const String &b) { return String(a) + b; }
inline String operator+(String a, char b) { a += b; return a; }
inline String operator+(String a, int b) { a += b; return a; }
inline String operator+(String a, unsigned b) { a += b; return a; }
inline String operator+(String a, long b) { a += b; return a; }
inline String operator+(String a, unsigned long b) { a += b; return a; }

class Print {
  public:
    virtual ~Print() {}
    virtual size_t write(uint8_t) = 0;
    virtual size_t write(const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) write(b[i]); return n; }
};
class Printable {
  public:
    virtual ~Printable() {}
    virtual size_t printTo(Print &) const = 0;
};
class Stream : public Print {  // what ArduinoJson's Stream reader needs
  public:
    virtual size_t readBytes(char *, size_t) { return 0; }
    virtual bool find(const char *) { return false; }
    void setTimeout(uint32_t) {}
};

struct HardwareSerial { void begin(unsigned long) {} };
extern HardwareSerial Serial;

struct rst_info { uint32_t reason; };
enum { REASON_DEFAULT_RST = 0, REASON_SOFT_RESTART = 4 };

class EspClass {
  public:
    void restart();  // re-execs the simulator; RTC memory survives, flash too
    uint32_t getFreeHeap();
    uint32_t getMaxFreeBlockSize();
    uint32_t getChipId();
    uint32_t random();
    String getResetReason();
    rst_info *getResetInfoPtr();
    bool rtcUserMemoryRead(uint32_t slot, uint32_t *data, size_t size);   // slots are 4-byte words
    bool rtcUserMemoryWrite(uint32_t slot, uint32_t *data, size_t size);
    bool flashRead(uint32_t addr, uint32_t *dst, size_t size);
    bool flashWrite(uint32_t addr, const uint32_t *src, size_t size);    // NOR: bits only go 1 -> 0 (not enforced on the device: NVS-backed)
    bool flashEraseSector(uint32_t sector);
};
extern EspClass ESP;
