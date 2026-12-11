// Wi-Fi on the PC: the computer's network is always "connected" (the sim is reached over localhost). The ESP-IDF build
// joins the network itself (main.c): everything here that would change the radio is a no-op, only the reads are real.
// WiFiClient is the connection object the web server hands to handlers.
#pragma once
#include <Arduino.h>

class IPAddress {
  public:
    IPAddress() {}
    IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) : o_{a, b, c, d} {}
    IPAddress(uint32_t v) : o_{uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)} {}  // first octet = low byte
    uint8_t operator[](int i) const { return o_[i]; }
    String toString() const { return String(int(o_[0])) + "." + int(o_[1]) + "." + int(o_[2]) + "." + int(o_[3]); }
  private:
    uint8_t o_[4] = {0, 0, 0, 0};
};

// Two uses: the connection object the web server hands to handlers (remoteIP), and the outgoing connection of an HTTPClient
// (HttpClient.cpp: lwIP / POSIX sockets). As a Stream it reads the response body (chunked answers are decoded).
class WiFiClient : public Stream {
  public:
    WiFiClient() {}
    WiFiClient(const WiFiClient &) = delete;
    WiFiClient &operator=(const WiFiClient &) = delete;
    ~WiFiClient() override { stop(); }
    IPAddress remoteIP() const { return ip_; }
    void flush() {}
    size_t write(uint8_t) override { return 0; }
    void setPeer(const IPAddress &ip) { ip_ = ip; }
    size_t readBytes(char *buf, size_t n) override;  // up to n body bytes; short only at the end, a timeout or the request's deadline
    bool find(const char *target) override;          // consumes the body through the first `target`
    void stop();                                     // closes the connection
    struct Conn;                                     // HttpClient.cpp
  private:
    friend class HTTPClient;
    IPAddress ip_;
    Conn *c_ = nullptr;
};

enum wl_status_t { WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1, WL_CONNECTED = 3, WL_CONNECT_FAILED = 4, WL_WRONG_PASSWORD = 6, WL_DISCONNECTED = 7 };
enum WiFiMode_t { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2, WIFI_AP_STA = 3 };
enum WiFiPhyMode_t { WIFI_PHY_MODE_11B = 1, WIFI_PHY_MODE_11G = 2, WIFI_PHY_MODE_11N = 3 };
enum WiFiSleepType_t { WIFI_NONE_SLEEP = 0 };
enum { ENC_TYPE_NONE = 7 };
#define WIFI_SCAN_FAILED (-2)

class ESP8266WiFiClass {
  public:
    wl_status_t status();   // backend: the sim is always connected, the device reports its STA link
    int32_t RSSI();
    int32_t RSSI(uint8_t) { return -60; }
    IPAddress localIP();
    bool mode(WiFiMode_t) { return true; }
    bool persistent(bool) { return true; }
    bool setPhyMode(WiFiPhyMode_t) { return true; }
    bool setSleepMode(WiFiSleepType_t) { return true; }
    void setAutoReconnect(bool) {}
    bool hostname(const char *) { return true; }
    bool config(IPAddress, IPAddress, IPAddress, IPAddress = IPAddress()) { return true; }
    int begin(const char *, const char *) { return WL_CONNECTED; }
    bool disconnect() { return true; }
    int8_t scanNetworks(bool = false) { return 0; }
    int8_t scanComplete() { return 0; }
    void scanDelete() {}
    String SSID(uint8_t) { return String(); }
    int32_t channel(uint8_t) { return 1; }
    uint8_t encryptionType(uint8_t) { return ENC_TYPE_NONE; }
    bool softAP(const char *, const char *, int) { return true; }
    bool softAPConfig(IPAddress, IPAddress, IPAddress) { return true; }
    bool softAPdisconnect(bool) { return true; }
    uint8_t softAPgetStationNum() { return 0; }
};
extern ESP8266WiFiClass WiFi;
// backend, like status(): our rescue AP is up AND the station has no IP, i.e. the clock needs a network given to it.
// Implemented per target (platform_idf.cpp on the device, WebServer.cpp in the sim, where SIM_SETUP_AP=1 says so).
bool dcSetupApUp();
// The 6-character code shown on screen while the setup AP is up; "" when there is none. Same per-target split.
const char *dcSetupCode();
// why the last join failed: 0 none, 1 not found, 2 needs WPA3, 3 password, 4 other. Same per-target split.
int dcJoinFail();
void configTime(const char *tz, const char *server1, const char *server2 = nullptr);  // backend; the PC clock is already right
