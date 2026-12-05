// Outgoing HTTP, plain http:// only (every source the firmware reads is plain HTTP: no TLS on the ESP8266 it was written for).
// One implementation (HttpClient.cpp) over BSD sockets: lwIP on the ESP-IDF build, the host's in the simulator. HTTP/1.0 GET,
// no keep-alive; setTimeout() ms (default 5 s, upstream passes 2.5 s) per wait (DNS, connect, data), 4 s for the whole request (DNS, connect,
// headers and body). Not supported (the firmware uses none of it): POST, headers, redirects, https.
#pragma once
#include "ESP8266WiFi.h"

class HTTPClient {
  public:
    bool begin(WiFiClient &client, const String &url);  // parses the URL only; false: not a plain http:// URL
    int GET();                                           // HTTP status, -1 when it did not work out
    String getString();                                  // the body, at most 8 KB: longer (or cut off) -> empty String
    WiFiClient &getStream() { return *client_; }         // the body as a Stream, positioned after the headers
    void setTimeout(uint16_t ms) { timeout_ = ms ? ms : 5000; }   // one wait; the whole request is capped at 4 s (setTotalTimeout) anyway
    void setTotalTimeout(uint32_t ms) { total_ = ms ? ms : 4000; }   // this request only: the whole-request cap (default 4 s; the 5-day forecast stream asks for 8 s)
    void useHTTP10(bool) {}                              // always HTTP/1.0
    void end();

  private:
    WiFiClient *client_ = nullptr;
    String host_, path_;
    uint16_t port_ = 80, timeout_ = 5000;
    uint32_t total_ = 4000;
};
