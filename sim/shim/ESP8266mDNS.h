#pragma once
#include "ESP8266WiFi.h"
struct MDNSResponder {
    bool begin(const char *) { return true; }
    void addService(const char *, const char *, uint16_t) {}
    void update() {}
};
extern MDNSResponder MDNS;
