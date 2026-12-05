// HTTP server over POSIX sockets, API-compatible with the subset of ESP8266WebServer the firmware uses.
// Single thread: handleClient() accepts at most one connection, reads one request, answers, closes (no keep-alive).
// The ESP-IDF build keeps this header and reimplements it in web_idf.cpp on esp_http_server.
#pragma once
#include <map>
#include <vector>
#include "ESP8266WiFi.h"

enum HTTPMethod { HTTP_ANY, HTTP_GET, HTTP_POST, HTTP_PUT, HTTP_DELETE, HTTP_OPTIONS, HTTP_HEAD };

class ESP8266WebServer {
  public:
    typedef std::function<void(void)> THandlerFunction;
    explicit ESP8266WebServer(int port = 80);
    ~ESP8266WebServer();
    void begin();
    void handleClient();
    void on(const String &uri, HTTPMethod method, THandlerFunction fn);
    void onNotFound(THandlerFunction fn) { notFound_ = fn; }
    void collectHeaders(const char *name) { collect_.push_back(lower(name)); }
    String header(const char *name);
    String arg(const String &name);   // query / form args; "plain" = raw body of a non-form POST
    bool hasArg(const String &name);
    void sendHeader(const String &name, const String &value) { extra_ += (name + ": " + value + "\r\n").c_str(); }
    void send(int code, const char *contentType, const String &body);
    void send_P(int code, const char *contentType, const char *body);  // body stays in flash (no copy on the device)
    WiFiClient &client() { return client_; }

  private:
    struct Route { std::string uri; HTTPMethod method; THandlerFunction fn; };
    static std::string lower(const char *s);
    void parseArgs(const std::string &q);
    void serve(int fd);
    int port_, lfd_ = -1, fd_ = -1;
    std::vector<Route> routes_;
    THandlerFunction notFound_;
    std::vector<std::string> collect_;
    std::map<std::string, std::string> args_, headers_;
    std::string extra_;
    bool sent_ = false;
    WiFiClient client_;
    void *httpd_ = nullptr, *req_ = nullptr;  // backend-private (ESP-IDF: server handle, request being answered)
  public:
    int onHttpd(void *req);                   // backend-private (ESP-IDF: the wildcard handler's body)
};
