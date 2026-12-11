#include "ESP8266WebServer.h"
#include "ESP8266mDNS.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

MDNSResponder MDNS;
ESP8266WiFiClass WiFi;

// SIM_OFFLINE=1 / SIM_SETUP_AP=1 (sim only): the clock has no IP / the rescue AP is up. Read once, lazily (see millis()).
static bool simSetupAp() {
    static const bool on = [] { const char *e = getenv("SIM_SETUP_AP"); return e && *e == '1'; }();
    return on;
}
static bool simOffline() {
    static const bool on = [] { const char *e = getenv("SIM_OFFLINE"); return e && *e == '1'; }();
    return on || simSetupAp();   // a clock with an IP is not in setup
}
wl_status_t ESP8266WiFiClass::status() { return simOffline() ? WL_DISCONNECTED : WL_CONNECTED; }
bool dcSetupApUp() { return simSetupAp(); }
// a fixed code in the simulator: screenshots must be reproducible, and nothing here authorises anything
const char *dcSetupCode() { return simSetupAp() ? "k7q2mx" : ""; }
// SIM_JOIN_FAIL=<0..4> (sim only): pretend the last join failed that way, so each message can be screenshot.
int dcJoinFail() {
    static const int v = [] { const char *e = getenv("SIM_JOIN_FAIL"); return e ? atoi(e) : 0; }();
    return v;
}
int32_t ESP8266WiFiClass::RSSI() { return -52; }
IPAddress ESP8266WiFiClass::localIP() { return IPAddress(127, 0, 0, 1); }
void configTime(const char *, const char *, const char *) {}  // the PC clock is already right

static const size_t MAX_REQUEST = 256 * 1024;

static std::string urlDecode(const std::string &s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '+') o += ' ';
        else if (s[i] == '%' && i + 2 < s.size() + 0 && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += char(strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else o += s[i];
    }
    return o;
}

ESP8266WebServer::ESP8266WebServer(int) {
    const char *p = getenv("SIM_PORT");  // the clock's port 80 is not available to a user process
    port_ = p ? atoi(p) : 8080;
}

ESP8266WebServer::~ESP8266WebServer() { if (lfd_ >= 0) close(lfd_); }

void ESP8266WebServer::begin() {
    lfd_ = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    int one = 1;
    setsockopt(lfd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port_);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // never reachable from the LAN
    if (bind(lfd_, (sockaddr *)&a, sizeof a) < 0 || listen(lfd_, 8) < 0) {
        perror("clock API listen");
        exit(1);
    }
    printf("[sim] clock API on http://127.0.0.1:%d\n", port_);
    fflush(stdout);
}

void ESP8266WebServer::on(const String &uri, HTTPMethod method, THandlerFunction fn) {
    routes_.push_back(Route{uri.c_str(), method, fn});
}

std::string ESP8266WebServer::lower(const char *s) {
    std::string o = s;
    for (char &c : o) c = char(tolower((unsigned char)c));
    return o;
}

String ESP8266WebServer::header(const char *name) {
    auto it = headers_.find(lower(name));
    return it == headers_.end() ? String() : String(it->second.c_str());
}
String ESP8266WebServer::arg(const String &name) {
    auto it = args_.find(name.c_str());
    return it == args_.end() ? String() : String(it->second.c_str());
}
bool ESP8266WebServer::hasArg(const String &name) { return args_.count(name.c_str()) != 0; }

void ESP8266WebServer::parseArgs(const std::string &q) {
    size_t i = 0;
    while (i <= q.size()) {
        size_t amp = q.find('&', i);
        if (amp == std::string::npos) amp = q.size();
        std::string kv = q.substr(i, amp - i);
        if (!kv.empty()) {
            size_t eq = kv.find('=');
            args_[urlDecode(kv.substr(0, eq))] = eq == std::string::npos ? "" : urlDecode(kv.substr(eq + 1));
        }
        i = amp + 1;
    }
}

static bool writeAll(int fd, const char *p, size_t n) {
    while (n) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
        if (w <= 0) return false;
        p += w;
        n -= size_t(w);
    }
    return true;
}

void ESP8266WebServer::send(int code, const char *contentType, const String &body) {
    const char *reason = code == 200 ? "OK" : code == 302 ? "Found" : code == 400 ? "Bad Request" : code == 401 ? "Unauthorized"
                       : code == 403 ? "Forbidden" : code == 404 ? "Not Found" : code == 409 ? "Conflict" : code == 410 ? "Gone"
                       : code == 423 ? "Locked" : code == 501 ? "Not Implemented" : "Error";
    std::string h = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\nContent-Type: " + contentType +
                    "\r\nContent-Length: " + std::to_string(body.length()) + "\r\nConnection: close\r\n" + extra_ + "\r\n";
    writeAll(fd_, h.data(), h.size());
    writeAll(fd_, body.c_str(), body.length());
    extra_.clear();
    sent_ = true;
}

void ESP8266WebServer::handleClient() {
    sockaddr_in peer{};
    socklen_t pl = sizeof peer;
    int fd = accept4(lfd_, (sockaddr *)&peer, &pl, SOCK_CLOEXEC);
    if (fd < 0) return;
    timeval tv{2, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    uint32_t a = ntohl(peer.sin_addr.s_addr);
    client_.setPeer(IPAddress(uint8_t(a >> 24), uint8_t(a >> 16), uint8_t(a >> 8), uint8_t(a)));
    serve(fd);
    close(fd);
    fd_ = -1;
}

void ESP8266WebServer::send_P(int code, const char *contentType, const char *body) { send(code, contentType, String(body)); }

void ESP8266WebServer::serve(int fd) {
    fd_ = fd;
    std::string req;
    size_t hdrEnd = std::string::npos, need = 0;
    bool sent100 = false;
    for (;;) {  // read the head, then Content-Length bytes of body
        if (hdrEnd == std::string::npos) {
            hdrEnd = req.find("\r\n\r\n");
            if (hdrEnd != std::string::npos) {
                hdrEnd += 4;
                size_t cl = lower(req.substr(0, hdrEnd).c_str()).find("\r\ncontent-length:");
                need = hdrEnd + (cl == std::string::npos ? 0 : strtoul(req.c_str() + cl + 17, nullptr, 10));
                if (need > MAX_REQUEST) { send(400, "text/plain", "too big"); return; }
            }
        }
        if (hdrEnd != std::string::npos && req.size() >= need) break;
        if (hdrEnd != std::string::npos && !sent100 && lower(req.substr(0, hdrEnd).c_str()).find("expect: 100-continue") != std::string::npos) {
            writeAll(fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);
            sent100 = true;
        }
        pollfd p{fd, POLLIN, 0};
        if (poll(&p, 1, 1500) <= 0) return;  // slow or silent client: drop it, the clock keeps running
        char buf[4096];
        ssize_t n = recv(fd, buf, sizeof buf, 0);
        if (n <= 0) return;
        req.append(buf, size_t(n));
        if (req.size() > MAX_REQUEST) return;
    }
    size_t le = req.find("\r\n");
    std::string line = req.substr(0, le);
    size_t s1 = line.find(' '), s2 = line.find(' ', s1 + 1);
    if (s1 == std::string::npos || s2 == std::string::npos) { send(400, "text/plain", "bad request"); return; }
    std::string m = line.substr(0, s1), target = line.substr(s1 + 1, s2 - s1 - 1);
    HTTPMethod method = m == "GET" ? HTTP_GET : m == "POST" ? HTTP_POST : m == "PUT" ? HTTP_PUT : m == "DELETE" ? HTTP_DELETE
                      : m == "OPTIONS" ? HTTP_OPTIONS : m == "HEAD" ? HTTP_HEAD : HTTP_ANY;
    headers_.clear();
    args_.clear();
    sent_ = false;
    extra_.clear();
    for (size_t p = le + 2; p < hdrEnd - 2;) {  // headers named in collectHeaders() only, like the real server
        size_t e = req.find("\r\n", p), c = req.find(':', p);
        if (e == std::string::npos) break;
        if (c != std::string::npos && c < e) {
            std::string k = lower(req.substr(p, c - p).c_str());
            if (std::find(collect_.begin(), collect_.end(), k) != collect_.end()) {
                size_t v = c + 1;
                while (v < e && req[v] == ' ') v++;
                headers_[k] = req.substr(v, e - v);
            }
        }
        p = e + 2;
    }
    size_t qm = target.find('?');
    std::string uri = urlDecode(target.substr(0, qm));
    if (qm != std::string::npos) parseArgs(target.substr(qm + 1));
    if (method == HTTP_POST || method == HTTP_PUT) {
        std::string body = req.substr(hdrEnd, need - hdrEnd);
        bool form = lower(req.substr(0, hdrEnd).c_str()).find("content-type: application/x-www-form-urlencoded") != std::string::npos;
        if (form) parseArgs(body);
        else args_["plain"] = body;
    }
    for (const Route &r : routes_)
        if (r.uri == uri && (r.method == HTTP_ANY || r.method == method)) { r.fn(); if (!sent_) send(500, "text/plain", "no reply"); return; }
    if (notFound_) notFound_();
    else send(404, "text/plain", "not found");
    if (!sent_) send(404, "text/plain", "not found");
}
