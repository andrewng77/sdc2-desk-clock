// The firmware's own developer hook (config.h includes secrets.h when present): a built-in network so the
// clock never enters Wi-Fi setup mode. No token / IP here: pairing works exactly as on a release build.
#pragma once
#define WIFI_SSID "sim-lan"
#define WIFI_PASS ""
