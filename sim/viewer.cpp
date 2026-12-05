#include "viewer.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

const uint16_t *sim_framebuffer();  // tft_sim.cpp
static const int W = 240, H = 240;
static int lfd = -1;

static const char PAGE[] =
    "<!doctype html><meta charset=utf-8><title>Claude Clock simulator</title>"
    "<body style='margin:0;background:#222;display:flex;justify-content:center;align-items:center;height:100vh'>"
    "<img id=s width=480 height=480 style='image-rendering:pixelated;border:1px solid #444'>"
    "<script>const s=document.getElementById('s');"
    "function tick(){const i=new Image();i.onload=()=>{s.src=i.src;setTimeout(tick,200)};"
    "i.onerror=()=>setTimeout(tick,1000);i.src='/screen.png?'+Date.now()}tick();</script>";

static void rgb888(std::vector<uint8_t> &out) {  // RGB565 -> RGB, low bits refilled from the high ones
    const uint16_t *fb = sim_framebuffer();
    out.resize(size_t(W) * H * 3);
    for (int i = 0; i < W * H; i++) {
        uint16_t c = fb[i];
        uint8_t r = uint8_t(c >> 11), g = uint8_t((c >> 5) & 63), b = uint8_t(c & 31);
        out[i * 3] = uint8_t(r << 3 | r >> 2);
        out[i * 3 + 1] = uint8_t(g << 2 | g >> 4);
        out[i * 3 + 2] = uint8_t(b << 3 | b >> 2);
    }
}

static void le32(std::string &s, uint32_t v) { for (int i = 0; i < 4; i++) s += char(v >> (8 * i)); }
static void be32(std::string &s, uint32_t v) { for (int i = 3; i >= 0; i--) s += char(v >> (8 * i)); }

static std::string bmp() {  // 24-bit, bottom-up rows
    std::vector<uint8_t> px;
    rgb888(px);
    std::string s = "BM";
    le32(s, 54 + W * H * 3); le32(s, 0); le32(s, 54); le32(s, 40); le32(s, W); le32(s, H);
    s += char(1); s += char(0); s += char(24); s += char(0);
    le32(s, 0); le32(s, W * H * 3); le32(s, 2835); le32(s, 2835); le32(s, 0); le32(s, 0);
    for (int y = H - 1; y >= 0; y--)
        for (int x = 0; x < W; x++) { const uint8_t *p = &px[(size_t(y) * W + x) * 3]; s += char(p[2]); s += char(p[1]); s += char(p[0]); }
    return s;
}

static uint32_t crc(const std::string &d) {
    static uint32_t t[256];
    if (!t[1]) for (uint32_t n = 0; n < 256; n++) { uint32_t c = n; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[n] = c; }
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char ch : d) c = t[(c ^ ch) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static void chunk(std::string &png, const char *type, const std::string &data) {
    be32(png, uint32_t(data.size()));
    std::string td = std::string(type, 4) + data;
    png += td;
    be32(png, crc(td));
}

static std::string png() {  // uncompressed deflate (stored blocks): big but trivially correct
    std::vector<uint8_t> px;
    rgb888(px);
    std::string raw;
    for (int y = 0; y < H; y++) { raw += char(0); raw.append(reinterpret_cast<char *>(&px[size_t(y) * W * 3]), size_t(W) * 3); }
    std::string z = "\x78\x01";
    for (size_t i = 0; i < raw.size(); i += 65535) {
        size_t n = std::min<size_t>(65535, raw.size() - i);
        z += char(i + n >= raw.size() ? 1 : 0);
        z += char(n & 0xFF); z += char(n >> 8); z += char(~n & 0xFF); z += char((~n >> 8) & 0xFF);
        z.append(raw, i, n);
    }
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    be32(z, b << 16 | a);
    std::string ihdr;
    be32(ihdr, W); be32(ihdr, H);
    ihdr += char(8); ihdr += char(2); ihdr += char(0); ihdr += char(0); ihdr += char(0);
    std::string out = "\x89PNG\r\n\x1a\n";
    chunk(out, "IHDR", ihdr);
    chunk(out, "IDAT", z);
    chunk(out, "IEND", "");
    return out;
}

void viewerBegin() {
    int port = getenv("SIM_VIEW_PORT") ? atoi(getenv("SIM_VIEW_PORT")) : 8081;
    lfd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(lfd, (sockaddr *)&a, sizeof a) < 0 || listen(lfd, 8) < 0) { perror("viewer listen"); exit(1); }
    printf("[sim] viewer on http://127.0.0.1:%d/\n", port);
}

static void reply(int fd, const char *type, const std::string &body) {
    std::string h = std::string("HTTP/1.1 200 OK\r\nContent-Type: ") + type + "\r\nContent-Length: " + std::to_string(body.size()) +
                    "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    h += body;
    for (size_t off = 0; off < h.size();) {
        ssize_t w = send(fd, h.data() + off, h.size() - off, MSG_NOSIGNAL);
        if (w <= 0) return;
        off += size_t(w);
    }
}

void viewerPoll() {
    int fd = accept4(lfd, nullptr, nullptr, SOCK_CLOEXEC);
    if (fd < 0) return;
    char buf[1024];
    pollfd p{fd, POLLIN, 0};
    ssize_t n = poll(&p, 1, 500) > 0 ? recv(fd, buf, sizeof buf - 1, 0) : 0;
    if (n > 0) {
        buf[n] = 0;
        if (!strncmp(buf, "GET /screen.png", 15)) reply(fd, "image/png", png());
        else if (!strncmp(buf, "GET /screen.bmp", 15)) reply(fd, "image/bmp", bmp());
        else if (!strncmp(buf, "GET / ", 6)) reply(fd, "text/html", PAGE);
        else { const char *nf = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; send(fd, nf, strlen(nf), MSG_NOSIGNAL); }
    }
    close(fd);
}
