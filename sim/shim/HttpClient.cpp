// HTTPClient / WiFiClient over BSD sockets (lwIP on the ESP-IDF build, POSIX in the simulator). See ESP8266HTTPClient.h.
// Every wait is bounded (setTimeout() per step, 4 s for the whole request) and feeds the task watchdog (yield()): the firmware task panics after 15 s without it, and three
// panics in a row send the clock back to its stock firmware.
#include "ESP8266HTTPClient.h"
#include <errno.h>
#include <fcntl.h>
#include <new>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#ifdef DESKCLOCK_IDF
#include "lwip/dns.h"
#include "lwip/tcpip.h"
#else
#include <netdb.h>
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

// the whole request (DNS, connect, headers, body) is capped by HTTPClient::total_ (4 s; setTotalTimeout); one wait is HTTPClient::setTimeout (default 5 s)
static const size_t HEADER_MAX = 2048, STRING_MAX = 8192, STREAM_MAX = 32768;

struct WiFiClient::Conn {
    int fd = -1;
    uint16_t step = 5000;    // longest single wait (connect, DNS, data), from setTimeout()
    uint8_t buf[256];
    uint16_t pos = 0, len = 0;
    uint32_t deadline = 0;   // millis() when the whole request is over
    uint32_t got = 0;        // body bytes handed out
    int32_t left = -1;       // Content-Length bytes still to come (-1: unknown, the body ends when the server closes)
    uint32_t chunk = 0;      // chunked: bytes left in the current chunk
    bool chunked = false, crlf = false, eof = false, failed = false;
    ~Conn() { if (fd >= 0) close(fd); }
};

static int32_t remaining(uint32_t deadline) { return int32_t(deadline - millis()); }

// Waits for the fd (write: connect / send, else read) for at most step ms, never past the deadline, in 1 s slices that feed
// the watchdog. 1 ready, 0 timed out, -1 error.
static int waitFd(int fd, bool write, uint32_t deadline, uint32_t step) {
    uint32_t until = millis() + step;
    if (remaining(until) > remaining(deadline)) until = deadline;
    for (;;) {
        yield();
        int32_t ms = remaining(until);
        if (ms <= 0) return 0;
        timeval tv{ms > 1000 ? 1 : ms / 1000, (ms > 1000 ? 0 : ms % 1000) * 1000};
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        int r = select(fd + 1, write ? nullptr : &fds, write ? &fds : nullptr, nullptr, &tv);
        if (r > 0) return 1;
        if (r < 0 && errno != EINTR) return -1;
    }
}

#ifdef DESKCLOCK_IDF
// lwIP's blocking getaddrinfo() can wait 20 s or more (retries over up to 3 servers): longer than the watchdog. So the query
// is started in the tcpip thread (no core locking in this build) and polled from here.
static char dnsName[64];
static volatile uint32_t dnsGen, dnsAddr;
static volatile int dnsState;  // 0 pending, 1 answered, 2 failed
static void dnsFound(const char *, const ip_addr_t *ip, void *arg) {
    if (uint32_t(uintptr_t(arg)) != dnsGen) return;  // an answer to a query we gave up on
    if (ip) { dnsAddr = ip_addr_get_ip4_u32(ip); dnsState = 1; }
    else dnsState = 2;
}
static void dnsStart(void *arg) {
    ip_addr_t a;
    err_t e = dns_gethostbyname_addrtype(dnsName, &a, dnsFound, arg, LWIP_DNS_ADDRTYPE_IPV4);
    if (e == ERR_OK) { dnsAddr = ip_addr_get_ip4_u32(&a); dnsState = 1; }
    else if (e != ERR_INPROGRESS) dnsState = 2;
}
static bool resolve(const char *host, uint32_t *addr, uint32_t deadline, uint32_t step) {
    strlcpy(dnsName, host, sizeof dnsName);
    dnsState = 0;
    uint32_t gen = ++dnsGen;
    if (tcpip_callback(dnsStart, (void *)uintptr_t(gen)) != ERR_OK) return false;
    uint32_t until = millis() + step;
    if (remaining(until) > remaining(deadline)) until = deadline;
    while (dnsState == 0 && remaining(until) > 0) delay(20);  // delay() feeds the watchdog
    if (dnsState != 1) { ++dnsGen; return false; }
    *addr = dnsAddr;
    return true;
}
#else
// Simulator only: SIM_HTTP_REDIRECT=host:port sends api.openweathermap.org to a local fixture server; with it set every other
// host is refused, so a test run cannot reach anything real. Without it requests go out as written.
static bool resolve(const char *host, uint32_t *addr, uint32_t, uint32_t) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) return false;
    *addr = reinterpret_cast<sockaddr_in *>(res->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(res);
    return true;
}
#endif

// Connected non-blocking socket, or -1.
static int openSocket(const char *host, uint16_t port, uint32_t deadline, uint32_t step) {
#ifndef DESKCLOCK_IDF
    if (const char *redir = getenv("SIM_HTTP_REDIRECT")) {
        if (strcmp(host, "api.openweathermap.org")) return -1;
        static char h[64];
        const char *colon = strrchr(redir, ':');
        if (!colon || size_t(colon - redir) >= sizeof h) return -1;
        memcpy(h, redir, colon - redir);
        h[colon - redir] = 0;
        host = h;
        port = uint16_t(atoi(colon + 1));
    }
#endif
    uint32_t addr;
    if (!resolve(host, &addr, deadline, step)) return -1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) { close(fd); return -1; }
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = addr;
    if (connect(fd, reinterpret_cast<sockaddr *>(&sa), sizeof sa) < 0) {
        int err = 0;
        socklen_t el = sizeof err;
        if (errno != EINPROGRESS || waitFd(fd, true, deadline, step) != 1 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) < 0 || err) {
            close(fd);
            return -1;
        }
    }
    return fd;
}

static bool sendAll(int fd, const char *p, size_t n, uint32_t deadline, uint32_t step) {
    while (n) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
        if (w > 0) { p += w; n -= size_t(w); continue; }
        if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return false;
        if (waitFd(fd, true, deadline, step) != 1) return false;
    }
    return true;
}

// Next raw byte of the response, -1 at the end (closed), on an error or on a timeout.
static int rawByte(WiFiClient::Conn &c) {
    while (c.pos == c.len) {
        if (c.eof || c.fd < 0) return -1;
        if (waitFd(c.fd, false, c.deadline, c.step) != 1) { c.eof = c.failed = true; return -1; }
        ssize_t r = recv(c.fd, c.buf, sizeof c.buf, 0);
        if (r > 0) { c.pos = 0; c.len = uint16_t(r); }
        else if (r == 0) { c.eof = true; return -1; }
        else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) { c.eof = c.failed = true; return -1; }
    }
    return c.buf[c.pos++];
}

static int hexVal(int ch) { return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1; }

// Next body byte (chunked answers decoded, Content-Length honoured), -1 at the end.
static int bodyByte(WiFiClient::Conn &c) {
    if (c.eof && c.pos == c.len) return -1;
    if (c.got >= STREAM_MAX) { c.eof = c.failed = true; return -1; }
    if (c.chunked) {
        while (c.chunk == 0) {
            int ch;
            if (c.crlf) {  // the CRLF that ends the previous chunk
                while ((ch = rawByte(c)) >= 0 && ch != '\n') {}
                if (ch < 0) { c.failed = true; return -1; }
                c.crlf = false;
            }
            uint32_t size = 0;
            int digits = 0;
            while ((ch = rawByte(c)) >= 0 && ch != '\n') {  // "1a2b[;extension]\r\n"
                if (ch == '\r' || ch == ';' || ch == ' ') { while (ch >= 0 && ch != '\n') ch = rawByte(c); break; }
                int v = hexVal(ch);
                if (v < 0 || ++digits > 7) { c.eof = c.failed = true; return -1; }
                size = size << 4 | uint32_t(v);
            }
            if (ch < 0 || !digits) { c.eof = c.failed = true; return -1; }
            if (size == 0) { c.eof = true; return -1; }  // last chunk; trailers are ignored
            c.chunk = size;
        }
        int b = rawByte(c);
        if (b < 0) { c.failed = true; return -1; }  // cut off inside a chunk
        if (--c.chunk == 0) c.crlf = true;
        c.got++;
        return b;
    }
    if (c.left == 0) { c.eof = true; return -1; }
    int b = rawByte(c);
    if (b < 0) { if (c.left > 0) c.failed = true; return -1; }  // closed early with a known length: cut off
    if (c.left > 0) c.left--;
    c.got++;
    return b;
}

size_t WiFiClient::readBytes(char *buf, size_t n) {
    size_t i = 0;
    if (c_)
        for (; i < n; i++) {
            int b = bodyByte(*c_);
            if (b < 0) break;
            buf[i] = char(b);
        }
    return i;
}

bool WiFiClient::find(const char *t) {
    size_t m = strlen(t), idx = 0;
    if (!m) return true;
    if (!c_) return false;
    for (int b; (b = bodyByte(*c_)) >= 0;) {
        while (idx && b != uint8_t(t[idx])) {  // fall back to the longest prefix of t that is also a suffix of what matched
            size_t k = idx - 1;
            while (k && memcmp(t, t + idx - k, k)) k--;
            idx = k;
        }
        if (b == uint8_t(t[idx]) && ++idx == m) return true;
    }
    return false;
}

void WiFiClient::stop() {
    delete c_;
    c_ = nullptr;
}

bool HTTPClient::begin(WiFiClient &client, const String &url) {
    client.stop();
    client_ = &client;
    const char *u = url.c_str();
    for (const char *p = u; *p; p++)
        if (uint8_t(*p) <= ' ' || uint8_t(*p) == 0x7f) return false;  // no spaces or control characters (header injection)
    if (strncmp(u, "http://", 7)) return false;
    const char *h = u + 7, *e = h + strcspn(h, "/:?#");
    if (e == h || e - h > 63) return false;
    host_ = String(std::string(h, e).c_str());
    long port = 80;
    if (*e == ':') {
        char *pe;
        if (e[1] < '0' || e[1] > '9') return false;  // no sign, space or empty port
        port = strtol(e + 1, &pe, 10);
        if (port < 1 || port > 65535 || !strchr("/?#", *pe)) return false;  // "host:80x" is not port 80
        e = pe;
    }
    port_ = uint16_t(port);
    path_ = *e == '/' ? String(e) : String("/") + e;  // "http://host?x" -> "/?x"
    return true;
}

int HTTPClient::GET() {
    if (!client_ || host_.isEmpty()) return -1;
    client_->stop();
    WiFiClient::Conn *c = new (std::nothrow) WiFiClient::Conn;
    if (!c) return -1;
    client_->c_ = c;
    c->deadline = millis() + total_;
    c->step = timeout_;
    c->fd = openSocket(host_.c_str(), port_, c->deadline, c->step);
    if (c->fd < 0) return -1;
    String req = String("GET ") + path_ + " HTTP/1.0\r\nHost: " + host_ + (port_ == 80 ? String() : String(":") + int(port_)) +
                 "\r\nUser-Agent: deskclock\r\nAccept: */*\r\nConnection: close\r\n\r\n";
    if (!sendAll(c->fd, req.c_str(), req.length(), c->deadline, c->step)) return -1;
    // status line and headers; only the code, Transfer-Encoding and Content-Length matter
    int code = -1;
    char line[96];
    for (size_t total = 0, lines = 0;; lines++) {
        size_t n = 0;
        int ch;
        while ((ch = rawByte(*c)) >= 0 && ch != '\n') {
            if (++total > HEADER_MAX) return -1;
            if (n < sizeof line - 1 && ch != '\r') line[n++] = char(ch);
        }
        if (ch < 0) return -1;
        line[n] = 0;
        if (!lines) {  // "HTTP/1.1 200 OK"
            if (strncmp(line, "HTTP/1.", 7) || n < 12) return -1;
            code = atoi(line + 9);
            if (code < 100 || code > 599) return -1;
        } else if (!n) {
            break;  // the blank line: the body follows
        } else if (!strncasecmp(line, "transfer-encoding:", 18) && strcasestr(line + 18, "chunked")) {
            c->chunked = true;
        } else if (!strncasecmp(line, "content-length:", 15)) {
            long v = atol(line + 15);
            if (v >= 0 && v <= 0x7fffffff) c->left = int32_t(v);
        }
    }
    if (c->chunked) c->left = -1;
    return code;
}

String HTTPClient::getString() {
    String out;
    WiFiClient::Conn *c = client_ ? client_->c_ : nullptr;
    if (!c) return out;
    char t[65];
    for (size_t total = 0;;) {
        size_t n = client_->readBytes(t, sizeof t - 1);
        total += n;
        if (total > STRING_MAX) return String();  // too long: truncated, failed
        out.concat(t, n);   // by length: a NUL inside the body must not cut it short
        if (n < sizeof t - 1) break;
    }
    return c->failed ? String() : out;
}

void HTTPClient::end() {
    if (client_) client_->stop();
}
