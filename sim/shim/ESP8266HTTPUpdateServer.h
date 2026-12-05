// OTA is not part of this firmware build: /update answers 501 and points at the stock firmware's updater.
#pragma once
#include "ESP8266WebServer.h"
class ESP8266HTTPUpdateServer {
  public:
    void setup(ESP8266WebServer *server, const char *path, const char *, const char *) {
        server->on(path, HTTP_ANY, [server]() {
            server->send(501, "text/plain", "This clock updates via its stock firmware: POST /safety/revert, then use the stock update page.");
        });
    }
};
