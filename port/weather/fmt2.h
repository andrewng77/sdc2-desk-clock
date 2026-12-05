// "%.2f" without float printf (newlib nano has none): the value rounded to 2 decimals, half away from zero, done on the
// double's bits with 64-bit integers. Rounds like the decimal text the number came from: ArduinoJson hands over a number
// of float precision (-0.005 arrives as -0.0049999999), where printf would say "-0.00"; so a value within 2^-21 (relative)
// below a half counts as the half. No negative zero: -0.004 gives "0.00".
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Writes at most n bytes incl. the NUL; returns false (and writes "0.00") for NaN, infinity or |v| >= 1e9.
inline bool fmt2(char *out, size_t n, double v) {
    uint64_t bits;
    memcpy(&bits, &v, sizeof bits);
    bool neg = bits >> 63;
    int e = int((bits >> 52) & 0x7FF);
    uint64_t m = bits & ((uint64_t(1) << 52) - 1), q = 0;  // q = |v| * 100 rounded
    bool ok = e != 0x7FF;
    if (ok && e) {  // normal number: |v| = m * 2^sh with the hidden bit in m (zero and subnormals stay 0.00)
        m |= uint64_t(1) << 52;
        int sh = e - 1075;
        if (sh >= 0) {
            ok = sh <= 8 && (m << sh) < uint64_t(1000000000);  // a whole number below 1e9
            if (ok) q = (m << sh) * 100;
        } else if (-sh < 62) {
            uint64_t p = m * 100;  // < 2^60: exact
            p += p >> 21;
            q = (p + (uint64_t(1) << (-sh - 1))) >> -sh;
        }
    }
    if (!ok || q >= uint64_t(100000000000)) { snprintf(out, n, "0.00"); return false; }
    uint32_t whole = uint32_t(q / 100), frac = uint32_t(q % 100);
    snprintf(out, n, "%s%u.%02u", neg && q ? "-" : "", unsigned(whole), unsigned(frac));
    return true;
}
