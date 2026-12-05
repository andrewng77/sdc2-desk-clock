// What stands in for upstream's Wi-Fi setup portal (src/portal.cpp), its QR code (third_party/QRCode) and the helpers in
// lib/model/wifisetup.cpp, none of which are built: the clock joins the Wi-Fi named in secrets.h (config.h's existing
// hook) and a phone never configures it. Shared by the simulator and the ESP-IDF build.
#include <string>
#include "portal.h"
#include "qrcode.h"
#include "wifisetup.h"

void portalBegin(ESP8266WebServer &) {}      // no /setup pages, no captive redirect
bool portalRedirect() { return false; }
int qrcode_initText(QRCode *, uint8_t *, uint8_t, uint8_t, const char *) { return -1; }

// No Wi-Fi record is ever accepted from flash (rawstore.cpp's decodeRec asks this); secrets.h is the only source.
bool validCreds(const std::string &, const std::string &) { return false; }
std::string wifiQr(const std::string &, const std::string &) { return std::string(); }
std::string apPassword(uint32_t, const char *) { return std::string(); }

// Same rule as upstream wifisetup.cpp (main.cpp's crash-loop guard needs it): copied, because that file is not built.
uint8_t nextCrashCount(uint8_t prev, bool prevValid, int resetReason) {
    bool crash = resetReason == 1 || resetReason == 2 || resetReason == 3;  // hw wdt, exception, soft wdt
    if (!crash) return 0;
    if (!prevValid) return 1;
    return prev < 250 ? prev + 1 : prev;
}
