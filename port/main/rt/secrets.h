// Upstream's config.h includes "secrets.h" when it exists and then uses WIFI_SSID / WIFI_PASS as plain C strings
// (WIFI_SSID[0], String compares, WiFi.begin, ternaries: no sizeof, no literal concatenation). This one, found first on
// the include path, makes them the credentials main.c read at boot from the stock firmware's saved Wi-Fi, so upstream sees a
// "built-in network" and never enters its setup mode. No credential is compiled in. A developer's gitignored main/secrets.h
// still contributes its other defines (CLOCK_IP, ...) but not its Wi-Fi pair, which main.c only uses as a fallback.
#pragma once
#if __has_include("../secrets.h")
#ifdef DC_RELEASE
#error "a release build must not see main/secrets.h (it holds Wi-Fi credentials): delete it or build without -DDC_RELEASE"
#endif
#include "../secrets.h"
#endif
#undef WIFI_SSID
#undef WIFI_PASS
#ifdef __cplusplus
extern "C" {
#endif
extern char dc_wifi_ssid[33], dc_wifi_pass[65];
#ifdef __cplusplus
}
#endif
#define WIFI_SSID ((const char *)dc_wifi_ssid)
#define WIFI_PASS ((const char *)dc_wifi_pass)
