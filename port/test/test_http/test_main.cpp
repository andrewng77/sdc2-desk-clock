// Host tests for the HTTP client (sim/shim/HttpClient.cpp, the same file the ESP-IDF build uses) against a scripted server
// on 127.0.0.1: Content-Length, close-delimited and chunked bodies, errors, caps, timeouts, the watchdog feed, and the
// sim-only SIM_HTTP_REDIRECT. Nothing here leaves the machine. Three tests wait out the real timeout / 4 s limits.
#include <unity.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <string>
#include <ArduinoJson.h>
#include <malloc.h>
#include "ESP8266HTTPClient.h"
#include "forecast_stream.h"

// ---- what HttpClient.cpp takes from the Arduino shim ----
static uint32_t yields, maxGapMs, lastYield;
uint32_t millis() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint32_t(t.tv_sec * 1000u + t.tv_nsec / 1000000); }
void yield() { uint32_t n = millis(); if (lastYield && n - lastYield > maxGapMs) maxGapMs = n - lastYield; lastYield = n; yields++; }
void delay(uint32_t ms) { usleep(ms * 1000); yield(); }

// ---- heap high-water mark of this process (built with ArduinoJson's pool at the device's 1 KB, see flags) (our own malloc in front of glibc's; off under ASan) ----
static long heapLive, heapPeak, heapBlocks, heapPeakBlocks;
#ifndef __SANITIZE_ADDRESS__
extern "C" {
void *__libc_malloc(size_t), *__libc_realloc(void *, size_t), *__libc_calloc(size_t, size_t);
void __libc_free(void *);
}
static void track(long dBytes, long dBlocks) { heapLive += dBytes; heapBlocks += dBlocks; if (heapLive > heapPeak) { heapPeak = heapLive; heapPeakBlocks = heapBlocks; } }
// newlib adds 8 bytes of bookkeeping per block (and rounds to 8): charge the same here
static long cost(size_t n) { return long((n + 7) / 8 * 8 + 8); }
extern "C" void *malloc(size_t n) { size_t *p = (size_t *)__libc_malloc(n + 16); if (!p) return nullptr; p[0] = n; track(cost(n), 1); return p + 2; }
extern "C" void *calloc(size_t a, size_t b) { void *p = malloc(a * b); if (p) memset(p, 0, a * b); return p; }
extern "C" void free(void *q) { if (!q) return; size_t *p = (size_t *)q - 2; track(-cost(p[0]), -1); __libc_free(p); }
extern "C" void *realloc(void *q, size_t n) {
    if (!q) return malloc(n);
    size_t *p = (size_t *)q - 2, old = p[0];
    size_t *r = (size_t *)__libc_realloc(p, n + 16);
    if (!r) return nullptr;
    r[0] = n; track(cost(n) - cost(old), 0);
    return r + 2;
}
#endif

// ---- the scripted server: one connection per script ----
struct Script {
    std::string reply;        // raw bytes to send after the request
    size_t piece = 0;         // 0: all at once, else this many bytes per send, with `gapMs` between
    int gapMs = 0;
    bool hold = false;        // keep the connection open after the reply (never close)
    int dripSeconds = 0;      // after reply: one byte per second for this long
};
static Script script;
static int lfd, port, accepted;
static std::string lastRequest;
static pthread_t th;

static void *serve(void *) {
    int fd = accept(lfd, nullptr, nullptr);
    if (fd < 0) return nullptr;
    accepted++;
    char b[2048];
    lastRequest.clear();
    while (lastRequest.find("\r\n\r\n") == std::string::npos) {
        ssize_t n = recv(fd, b, sizeof b, 0);
        if (n <= 0) break;
        lastRequest.append(b, size_t(n));
    }
    size_t step = script.piece ? script.piece : script.reply.size();
    for (size_t i = 0; i < script.reply.size(); i += step) {
        if (send(fd, script.reply.data() + i, std::min(step, script.reply.size() - i), MSG_NOSIGNAL) < 0) break;
        if (script.gapMs) usleep(script.gapMs * 1000);
    }
    for (int s = 0; s < script.dripSeconds; s++) { if (send(fd, "x", 1, MSG_NOSIGNAL) < 0) break; sleep(1); }
    if (script.hold) { char c; recv(fd, &c, 1, 0); }  // until the client goes away
    close(fd);
    return nullptr;
}

static void start(const Script &s) {
    script = s;
    accepted = 0;
    lfd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(lfd, (sockaddr *)&a, sizeof a);
    socklen_t l = sizeof a;
    getsockname(lfd, (sockaddr *)&a, &l);
    port = ntohs(a.sin_port);
    listen(lfd, 1);
    pthread_create(&th, nullptr, serve, nullptr);
}
static void stop() { shutdown(lfd, SHUT_RDWR); close(lfd); pthread_join(th, nullptr); }
static String url(const char *path = "/p?x=1") { return String("http://127.0.0.1:") + port + path; }

static std::string ok(const std::string &body, const char *extra = "") {
    return "HTTP/1.0 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n" + extra + "\r\n" + body;
}
static std::string chunked(const std::string &body, size_t n, const char *head = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n") {
    std::string o = head;
    char b[32];
    for (size_t i = 0; i < body.size(); i += n) {
        size_t k = std::min(n, body.size() - i);
        snprintf(b, sizeof b, "%zX;ext=1\r\n", k);
        o += b + body.substr(i, k) + "\r\n";
    }
    return o + "0\r\nTrailer: x\r\n\r\n";
}

void setUp() { yields = 0; maxGapMs = 0; lastYield = 0; unsetenv("SIM_HTTP_REDIRECT"); }
void tearDown() {}

void test_content_length_body_and_request_line() {
    Script s; s.reply = ok("{\"a\":1}");
    start(s);
    WiFiClient cl; HTTPClient h;
    TEST_ASSERT_TRUE(h.begin(cl, url()));
    TEST_ASSERT_EQUAL(200, h.GET());
    TEST_ASSERT_EQUAL_STRING("{\"a\":1}", h.getString().c_str());
    h.end();
    stop();
    TEST_ASSERT_TRUE(lastRequest.find("GET /p?x=1 HTTP/1.0\r\n") == 0);
    TEST_ASSERT_TRUE(lastRequest.find("\r\nHost: 127.0.0.1:") != std::string::npos);
    TEST_ASSERT_TRUE(lastRequest.find("\r\nConnection: close\r\n") != std::string::npos);
    TEST_ASSERT_TRUE(yields > 0);  // the watchdog is fed while waiting
}

void test_body_that_ends_when_the_server_closes() {
    Script s; s.reply = "HTTP/1.0 200 OK\r\n\r\nhello world";
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(200, h.GET());
    TEST_ASSERT_EQUAL_STRING("hello world", h.getString().c_str());
    stop();
}

void test_error_status_is_returned_with_its_body() {
    Script s; s.reply = "HTTP/1.0 401 Unauthorized\r\nContent-Length: 3\r\n\r\nbad";
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(401, h.GET());
    TEST_ASSERT_EQUAL_STRING("bad", h.getString().c_str());
    stop();
}

void test_chunked_body_in_tiny_pieces() {
    std::string body;
    for (int i = 0; i < 700; i++) body += char('a' + i % 26);
    Script s; s.reply = chunked(body, 100); s.piece = 7;
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(200, h.GET());
    TEST_ASSERT_EQUAL_STRING(body.c_str(), h.getString().c_str());
    stop();
}

void test_chunked_body_through_the_stream_and_find() {
    Script s; s.reply = chunked("xxaaabxx{\"list\":[1,2]}", 5);
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(200, h.GET());
    WiFiClient &st = h.getStream();
    TEST_ASSERT_TRUE(st.find("aab"));  // a match that starts after a partial one: "aaab"
    char b[8] = {};
    TEST_ASSERT_EQUAL(2, st.readBytes(b, 2));
    TEST_ASSERT_EQUAL_STRING("xx", b);
    TEST_ASSERT_FALSE(st.find("nothing like this"));  // runs to the end
    TEST_ASSERT_EQUAL(0, st.readBytes(b, 4));
    stop();
}

// a realistic /forecast body: 40 steps of OpenWeather's documented shape (~500 bytes each, ~20 KB), `first` = the first step
static std::string forecastBody(uint32_t first, int steps = 40, bool closeList = true) {
    std::string body = "{\"cod\":\"200\",\"message\":0,\"cnt\":40,\"list\":[";
    for (int i = 0; i < steps; i++) {
        char b[700];
        snprintf(b, sizeof b,
                 "%s{\"dt\":%u,\"main\":{\"temp\":%d.5,\"feels_like\":296.98,\"temp_min\":%d.1,\"temp_max\":%d.9,\"pressure\":1015,\"sea_level\":1015,"
                 "\"grnd_level\":933,\"humidity\":69,\"temp_kf\":-1.11},\"weather\":[{\"id\":%d,\"main\":\"Rain\",\"description\":\"light rain\",\"icon\":\"10d\"}],"
                 "\"clouds\":{\"all\":100},\"wind\":{\"speed\":0.62,\"deg\":349,\"gust\":1.18},\"visibility\":10000,\"pop\":0.32,\"rain\":{\"3h\":0.26},"
                 "\"sys\":{\"pod\":\"d\"},\"dt_txt\":\"2022-08-30 15:00:00\"}",
                 i ? "," : "", unsigned(first + 10800u * i), 20 + i % 10, 20 + i % 10, 25 + i % 10, 500 + i % 3);
        body += b;
    }
    if (closeList) body += "],\"city\":{\"id\":3163858,\"name\":\"Zocca\",\"coord\":{\"lat\":44.34,\"lon\":10.99},\"country\":\"IT\",\"timezone\":7200}}";
    return body;
}

static bool readDays(const std::string &reply, FcDay *days, int &n, uint32_t now, size_t piece = 61) {
    Script s; s.reply = reply; s.piece = piece;
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(200, h.GET());
    FcAgg agg(now);
    bool end = fcReadSteps(h.getStream(), agg);
    n = agg.finish(days);
    h.end();
    stop();
    return end;
}

void test_forecast_stream_gives_the_five_days() {
    setenv("TZ", "SGT-8", 1); tzset();
    uint32_t first = 1796443200u;  // 2026-12-05 04:00 UTC = 12:00 SGT (Sat)
    std::string body = forecastBody(first);
    for (int mode = 0; mode < 2; mode++) {
        FcDay d[FC_DAYS];
        int n = 0;
        TEST_ASSERT_TRUE(readDays(mode ? chunked(body, 333) : ok(body), d, n, first - 3600));
        TEST_ASSERT_EQUAL(FC_DAYS, n);  // Sat (4 steps left) .. Wed
        TEST_ASSERT_EQUAL(6, d[0].wday);
        TEST_ASSERT_EQUAL(3, d[4].wday);
        TEST_ASSERT_TRUE(d[0].hi > d[0].lo);
        TEST_ASSERT_EQUAL(int(FcCls::Rain), int(d[0].cls));
    }
    // a different "now": the stream is the same, today has no step left -> tomorrow first
    FcDay d[FC_DAYS];
    int n = 0;
    TEST_ASSERT_TRUE(readDays(ok(body), d, n, first + 86400));
    TEST_ASSERT_EQUAL(FC_DAYS, n);  // Saturday is over: Sun .. Thu (Thu has 4 steps)
    TEST_ASSERT_EQUAL(0, d[0].wday);
    TEST_ASSERT_EQUAL(4, d[4].wday);
}

void test_forecast_stream_cut_off_or_wrong_is_not_complete() {
    uint32_t first = 1796443200u;
    std::string body = forecastBody(first);
    FcDay d[FC_DAYS];
    int n = 0;
    size_t cuts[] = {20, 60, 700, body.find("\"dt\":", 1000) - 1, 3000, 9000, body.find("],\"city\"") - 1, body.find("],\"city\"")};
    for (size_t c : cuts) {
        Script dummy;
        TEST_ASSERT_FALSE_MESSAGE(readDays(ok(body.substr(0, c)), d, n, first - 3600), std::to_string(c).c_str());
    }
    TEST_ASSERT_FALSE(readDays(ok("{\"cod\":\"401\",\"message\":\"Invalid API key\"}"), d, n, first));
    TEST_ASSERT_FALSE(readDays(ok("not json at all"), d, n, first));
    TEST_ASSERT_FALSE(readDays(ok("{\"list\":[{\"dt\":1,}]}"), d, n, first));
    TEST_ASSERT_FALSE(readDays(ok(forecastBody(first, 40, false) + ";"), d, n, first));  // garbage where "]" should be
    TEST_ASSERT_FALSE(readDays(ok("{\"list\":[]}"), d, n, first));  // never happens; no days either way
    TEST_ASSERT_EQUAL(0, n);
    // steps without the numbers we need are skipped, the rest still count
    std::string odd = "{\"list\":[{\"dt\":" + std::to_string(first) + ",\"main\":{}},{\"dt\":" + std::to_string(first + 10800) +
                      ",\"main\":{\"temp_min\":20.0,\"temp_max\":25.0},\"weather\":[]},{\"dt\":" + std::to_string(first + 21600) +
                      ",\"main\":{\"temp_min\":19.0,\"temp_max\":24.0},\"weather\":[{\"id\":801}]}]}";
    TEST_ASSERT_TRUE(readDays(ok(odd), d, n, first - 3600));
    TEST_ASSERT_EQUAL(1, n);
    TEST_ASSERT_EQUAL(190, d[0].lo);
    TEST_ASSERT_EQUAL(250, d[0].hi);
}

#ifndef __SANITIZE_ADDRESS__
void test_heap_high_water_of_the_forecast_stream() {  // our share of the fetch's heap (lwIP's socket and its 5.8 KB window are on top)
    uint32_t first = 1796443200u;
    std::string body = forecastBody(first);
    setenv("TZ", "SGT-8", 1); tzset();
    { time_t t = 1; struct tm x; localtime_r(&t, &x); }  // the C library's own one-time allocations, not ours
    lastRequest.reserve(1024);                           // and the test server's
    for (int mode = 0; mode < 2; mode++) {
        Script s; s.reply = mode ? chunked(body, 1000) : ok(body); s.piece = 1400;
        start(s);
        long base = heapLive;
        heapPeak = heapLive; heapPeakBlocks = heapBlocks;
        {
            String u = url("/data/2.5/forecast?units=metric&lat=1.29&lon=103.85&appid=0123456789abcdef0123456789abcdef");
            WiFiClient cl; HTTPClient h;
            h.begin(cl, u);
            TEST_ASSERT_EQUAL(200, h.GET());
            char pm[80];
            snprintf(pm, sizeof pm, "  after GET: peak so far %ld bytes, live %ld bytes", heapPeak - base, heapLive - base);
            TEST_MESSAGE(pm);
            FcAgg agg(first - 3600);
            TEST_ASSERT_TRUE(fcReadSteps(h.getStream(), agg));
            FcDay d[FC_DAYS];
            TEST_ASSERT_EQUAL(FC_DAYS, agg.finish(d));
            h.end();
        }
        char m[96];
        snprintf(m, sizeof m, "forecast stream heap high-water %s: %ld bytes in %ld blocks", mode ? "chunked" : "plain", heapPeak - base, heapPeakBlocks - 0);
        TEST_MESSAGE(m);
        TEST_ASSERT_TRUE(heapPeak - base <= 3072);
        TEST_ASSERT_EQUAL(base, heapLive);  // nothing left behind
        stop();
    }
}
#endif

void test_body_cap_of_8k() {
    Script s; s.reply = ok(std::string(8192, 'a'));
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    h.GET();
    TEST_ASSERT_EQUAL(8192, int(h.getString().length()));  // exactly the cap is fine
    stop();
    s.reply = ok(std::string(8193, 'a'));
    start(s);
    WiFiClient c2; HTTPClient h2;
    h2.begin(c2, url());
    h2.GET();
    TEST_ASSERT_EQUAL(0, int(h2.getString().length()));  // one more: truncated and failed
    stop();
}

void test_a_body_with_a_nul_is_not_cut_at_it() {
    Script s; s.reply = ok(std::string("ab\0cd", 5));
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    h.GET();
    String b = h.getString();
    TEST_ASSERT_EQUAL(5, int(b.length()));
    TEST_ASSERT_EQUAL_MEMORY("ab\0cd", b.c_str(), 5);
    stop();
}

void test_cut_off_bodies_fail() {
    Script s; s.reply = "HTTP/1.0 200 OK\r\nContent-Length: 100\r\n\r\n0123456789";
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(200, h.GET());
    TEST_ASSERT_EQUAL(0, int(h.getString().length()));
    stop();
    s.reply = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n64\r\n0123456789";  // a 100-byte chunk, 10 arrive
    start(s);
    WiFiClient c2; HTTPClient h2;
    h2.begin(c2, url());
    TEST_ASSERT_EQUAL(200, h2.GET());
    TEST_ASSERT_EQUAL(0, int(h2.getString().length()));
    stop();
}

void test_bad_answers() {
    const char *bad[] = {"", "garbage\r\n\r\n", "HTTP/1.1 99 X\r\n\r\n", "HTTP/1.0 200 OK\r\nHost: truncated header"};
    for (const char *r : bad) {
        Script s; s.reply = r;
        start(s);
        WiFiClient cl; HTTPClient h;
        h.begin(cl, url());
        TEST_ASSERT_EQUAL_MESSAGE(-1, h.GET(), r);
        stop();
    }
    Script s; s.reply = "HTTP/1.0 200 OK\r\n" + std::string(3000, 'x') + ": y\r\n\r\n";  // headers over 2 KB
    start(s);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(-1, h.GET());
    stop();
    s.reply = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\nabc";  // not hex
    start(s);
    WiFiClient c2; HTTPClient h2;
    h2.begin(c2, url());
    TEST_ASSERT_EQUAL(200, h2.GET());
    TEST_ASSERT_EQUAL(0, int(h2.getString().length()));
    stop();
}

void test_connection_refused_and_url_checks() {
    WiFiClient cl; HTTPClient h;
    TEST_ASSERT_TRUE(h.begin(cl, "http://127.0.0.1:1/x"));
    uint32_t t = millis();
    TEST_ASSERT_EQUAL(-1, h.GET());
    TEST_ASSERT_TRUE(millis() - t < 2000);
    TEST_ASSERT_FALSE(h.begin(cl, "https://127.0.0.1/x"));
    TEST_ASSERT_FALSE(h.begin(cl, "ftp://x/"));
    TEST_ASSERT_FALSE(h.begin(cl, "127.0.0.1/x"));
    TEST_ASSERT_FALSE(h.begin(cl, "http:///x"));
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1:0/x"));
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1:70000/x"));
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1:80x/x"));    // trailing junk after the port
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1:80x"));
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1:/x"));       // empty, signed or spaced port
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1:+80/x"));
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1:-1/x"));
    TEST_ASSERT_TRUE(h.begin(cl, "http://127.0.0.1:80"));
    TEST_ASSERT_TRUE(h.begin(cl, "http://127.0.0.1:80?q=1"));
    TEST_ASSERT_TRUE(h.begin(cl, "http://127.0.0.1:8080/x"));
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1/a b"));
    TEST_ASSERT_FALSE(h.begin(cl, "http://127.0.0.1/a\r\nX: y"));
    TEST_ASSERT_FALSE(h.begin(cl, (String("http://") + std::string(64, 'a').c_str() + "/x")));
    TEST_ASSERT_TRUE(h.begin(cl, "http://host?x=1"));  // no path: "/?x=1"
    TEST_ASSERT_EQUAL(-1, HTTPClient().GET());          // never begun
}

void test_sim_redirect_sends_only_openweathermap_to_the_fixture() {
    Script s; s.reply = ok("{}");
    start(s);
    setenv("SIM_HTTP_REDIRECT", (std::string("127.0.0.1:") + std::to_string(port)).c_str(), 1);
    WiFiClient cl; HTTPClient h;
    h.begin(cl, "http://api.openweathermap.org/data/2.5/weather?lat=1&lon=2&appid=k");
    TEST_ASSERT_EQUAL(200, h.GET());
    h.end();
    TEST_ASSERT_TRUE(lastRequest.find("GET /data/2.5/weather?lat=1&lon=2&appid=k HTTP/1.0\r\nHost: api.openweathermap.org\r\n") == 0);
    // any other host is refused while the override is set: nothing connects
    WiFiClient c2; HTTPClient h2;
    h2.begin(c2, "http://ubilling.net.ua/aerialalerts/");
    TEST_ASSERT_EQUAL(-1, h2.GET());
    WiFiClient c3; HTTPClient h3;
    h3.begin(c3, url());  // not even 127.0.0.1 directly
    TEST_ASSERT_EQUAL(-1, h3.GET());
    TEST_ASSERT_EQUAL(1, accepted);
    stop();
}

// A silent server after 3 of 10 body bytes: how long getString() waits for the rest. `step` = setTimeout() (0: not called).
static uint32_t silentWaitMs(uint16_t step) {
    Script s; s.reply = "HTTP/1.0 200 OK\r\nContent-Length: 10\r\n\r\nabc"; s.hold = true;
    start(s);
    WiFiClient cl; HTTPClient h;
    if (step) h.setTimeout(step);
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(200, h.GET());
    uint32_t t = millis();
    TEST_ASSERT_EQUAL(0, int(h.getString().length()));
    uint32_t took = millis() - t;
    TEST_ASSERT_TRUE(maxGapMs <= 1300);  // the watchdog is fed at least every ~1 s
    h.end();
    stop();
    return took;
}

void test_a_silent_server_times_out_after_the_set_timeout() {   // upstream passes 2500
    uint32_t took = silentWaitMs(2500);
    TEST_ASSERT_TRUE_MESSAGE(took >= 2400 && took < 3500, "setTimeout(2500): one wait is 2.5 s");
    took = silentWaitMs(1000);
    TEST_ASSERT_TRUE_MESSAGE(took >= 900 && took < 1800, "setTimeout(1000): one wait is 1 s");
}

void test_the_whole_request_is_capped_at_4_seconds_even_with_a_longer_step() {
    uint32_t took = silentWaitMs(0);    // default step 5 s > the 4 s cap
    TEST_ASSERT_TRUE_MESSAGE(took >= 3400 && took < 4600, "no setTimeout: the 4 s cap wins over the 5 s default step");
    took = silentWaitMs(9000);
    TEST_ASSERT_TRUE_MESSAGE(took >= 3400 && took < 4600, "setTimeout(9000): still 4 s in all");
}

void test_a_slow_drip_is_cut_off_at_4_seconds() {
    Script s; s.reply = "HTTP/1.0 200 OK\r\n\r\n"; s.dripSeconds = 20;  // one byte per second: each wait is satisfied, the total is not
    start(s);
    WiFiClient cl; HTTPClient h;
    h.setTimeout(2500);
    uint32_t t = millis();
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(200, h.GET());
    String b = h.getString();
    uint32_t took = millis() - t;
    TEST_ASSERT_TRUE_MESSAGE(took >= 3500 && took < 5000, "the whole request is bounded to 4 s");
    TEST_ASSERT_TRUE(maxGapMs <= 1300);
    h.end();
    stop();
}

void test_a_per_request_total_of_8_seconds_for_the_forecast_stream() {   // setTotalTimeout(8000): only that request
    Script s; s.reply = "HTTP/1.0 200 OK\r\nContent-Length: 10\r\n\r\nabc"; s.hold = true;
    start(s);
    WiFiClient cl; HTTPClient h;
    h.setTimeout(9000);
    h.setTotalTimeout(8000);
    h.begin(cl, url());
    TEST_ASSERT_EQUAL(200, h.GET());
    uint32_t t = millis();
    TEST_ASSERT_EQUAL(0, int(h.getString().length()));
    uint32_t took = millis() - t;
    TEST_ASSERT_TRUE_MESSAGE(took >= 7400 && took < 8800, "setTotalTimeout(8000): the request is cut at 8 s");
    TEST_ASSERT_TRUE(maxGapMs <= 1300);
    h.end();
    stop();
    TEST_ASSERT_TRUE_MESSAGE(silentWaitMs(0) < 4600, "another request keeps the 4 s cap");
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_content_length_body_and_request_line);
    RUN_TEST(test_body_that_ends_when_the_server_closes);
    RUN_TEST(test_error_status_is_returned_with_its_body);
    RUN_TEST(test_chunked_body_in_tiny_pieces);
    RUN_TEST(test_chunked_body_through_the_stream_and_find);
    RUN_TEST(test_forecast_stream_gives_the_five_days);
    RUN_TEST(test_forecast_stream_cut_off_or_wrong_is_not_complete);
#ifndef __SANITIZE_ADDRESS__
    RUN_TEST(test_heap_high_water_of_the_forecast_stream);
#endif
    RUN_TEST(test_body_cap_of_8k);
    RUN_TEST(test_a_body_with_a_nul_is_not_cut_at_it);
    RUN_TEST(test_cut_off_bodies_fail);
    RUN_TEST(test_bad_answers);
    RUN_TEST(test_connection_refused_and_url_checks);
    RUN_TEST(test_sim_redirect_sends_only_openweathermap_to_the_fixture);
    RUN_TEST(test_a_silent_server_times_out_after_the_set_timeout);
    RUN_TEST(test_the_whole_request_is_capped_at_4_seconds_even_with_a_longer_step);
    RUN_TEST(test_a_slow_drip_is_cut_off_at_4_seconds);
    RUN_TEST(test_a_per_request_total_of_8_seconds_for_the_forecast_stream);
    return UNITY_END();
}
