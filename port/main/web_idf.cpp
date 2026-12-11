// ESP-IDF backend of the ESP8266WebServer shim (sim/shim/ESP8266WebServer.h) on esp_http_server, plus the Wi-Fi reads
// the firmware makes (WiFi.status / RSSI / localIP). One httpd, one wildcard handler, port 80.
//
// The firmware is single threaded (its handlers touch the model and the screen), so httpd's task never runs them: it
// parses the request, hands it to the firmware task and waits; handleClient() (called from loop()) runs the matching
// route there and sends the answer. /safety/* is answered by httpd's own task (main.c), so it keeps working when the
// firmware task is stuck. Constructing the server touches nothing; httpd starts in begin().
#include "ESP8266WebServer.h"
#include "ESP8266mDNS.h"
#include "device.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
// http_parser (pulled in by esp_http_server.h) has enumerators named like the shim's HTTPMethod; rename its six.
#define HTTP_GET IDF_HTTP_GET
#define HTTP_POST IDF_HTTP_POST
#define HTTP_PUT IDF_HTTP_PUT
#define HTTP_DELETE IDF_HTTP_DELETE
#define HTTP_HEAD IDF_HTTP_HEAD
#define HTTP_OPTIONS IDF_HTTP_OPTIONS
#include "esp_http_server.h"
#undef HTTP_GET
#undef HTTP_POST
#undef HTTP_PUT
#undef HTTP_DELETE
#undef HTTP_HEAD
#undef HTTP_OPTIONS
#undef HTTP_ANY   // esp_http_server.h defines it as a macro (INT_MAX)
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "dc_pure.h"
#include "main_api.h"

MDNSResponder MDNS;          // stub: no mDNS on this build
ESP8266WiFiClass WiFi;

// ---- Wi-Fi reads (main.c owns the radio) ----
wl_status_t ESP8266WiFiClass::status() { return dc_sta_ip() ? WL_CONNECTED : WL_DISCONNECTED; }
int32_t ESP8266WiFiClass::RSSI() { return dc_rssi(); }
IPAddress ESP8266WiFiClass::localIP() { return IPAddress(dc_ip()); }

// The device token exists from first boot: deviceBegin() (upstream setup(), same task, before server.begin()) loads or makes it, and
// begin() below flags it. Until then dc_token_ready() is false (/safety/* answers 503) and the std::string is not read at all.
static volatile bool tokenReady;
bool dc_token_ready(void) { return tokenReady; }

bool dc_token_ok(httpd_req_t *r) {
    char t[48];
    return tokenReady && httpd_req_get_hdr_value_str(r, "X-Clock-Token", t, sizeof t) == ESP_OK && t[0] &&
           dc_ct_equal(t, deviceToken(), sizeof t);   // constant time: no timing side channel on the token
}

// An AP client has a peer address in 192.168.4.0/24. While the AP is up an unknown peer counts as one (fail closed).
bool dc_from_ap(httpd_req_t *r) {
    if (!dc_ap_up()) return false;
    sockaddr_in a;
    socklen_t n = sizeof a;
    if (getpeername(httpd_req_to_sockfd(r), reinterpret_cast<sockaddr *>(&a), &n) != 0 || a.sin_family != AF_INET) return true;
    return dc_in_ap_subnet(ntohl(a.sin_addr.s_addr));
}

// One choke point for every request (httpd's wildcard handler). While the rescue AP is up its clients reach only /safety/status and
// /safety/revert. Every request, GET included (/status and /safety/status must not be readable through DNS rebinding either),
// must carry a Host that is the clock itself and, if it has an Origin, an Origin that is: a web page on another site (CSRF, or
// DNS rebinding of a name that now points at the clock) cannot forge either header. The host program sends no Origin and
// Host = the clock's IP; the clock's own settings page is reached by that IP or claude-clock(.local), same as its API calls.
static bool guard(httpd_req_t *r) {
    if (!sc_ap_allows(dc_ap_up(), dc_from_ap(r), dc_route(r->uri))) return false;
    uint32_t sta = ntohl(dc_ip()), ap = dc_ap_up() ? 0xC0A80401u : 0;   // 192.168.4.1
    char h[48], o[64];
    esp_err_t eh = httpd_req_get_hdr_value_str(r, "Host", h, sizeof h), eo = httpd_req_get_hdr_value_str(r, "Origin", o, sizeof o);
    if ((eh != ESP_OK && eh != ESP_ERR_NOT_FOUND) || (eo != ESP_OK && eo != ESP_ERR_NOT_FOUND)) return false;   // too long
    return dc_req_ok(eh == ESP_OK ? h : nullptr, eo == ESP_OK ? o : nullptr, sta, ap);
}

// ---- server ----
static const size_t MAX_BODY = 4096;
// IDLE -> PENDING (httpd hands a request over) -> RUNNING (firmware task claimed it) -> IDLE. If httpd gives up on a request
// the firmware may still be running (never answered, or answered but the handler has not returned), state becomes ABANDONED
// and req_ is cleared under mtx: the late answer is dropped and the request pointer is never used after httpd's handler
// returned. The slot goes back to IDLE only when the firmware handler returns, so a late finish can not release a newer
// request; new requests get 503 until then. The transitions are dc_slot_* (dc_pure.cpp, host-tested); every call is under mtx.
enum { IDLE = DC_SLOT_IDLE, PENDING = DC_SLOT_PENDING, RUNNING = DC_SLOT_RUNNING, ABANDONED = DC_SLOT_ABANDONED };
static SemaphoreHandle_t mtx, done;
static volatile int state = IDLE;
static ESP8266WebServer *the;
static std::string curUri;   // path of the request being answered
static volatile int lastCode;   // status of the answer the firmware gave (set under mtx)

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

static const char *reason(int code) {
    switch (code) {
    case 200: return "OK";
    case 302: return "Found";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 409: return "Conflict";
    case 410: return "Gone";
    case 423: return "Locked";
    case 413: return "Payload Too Large";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    default: return code >= 500 ? "Error" : "Status";
    }
}

ESP8266WebServer::ESP8266WebServer(int port) : port_(port) {}
ESP8266WebServer::~ESP8266WebServer() {}

std::string ESP8266WebServer::lower(const char *s) {
    std::string o = s;
    for (char &c : o) c = char(tolower((unsigned char)c));
    return o;
}

void ESP8266WebServer::on(const String &uri, HTTPMethod method, THandlerFunction fn) { routes_.push_back(Route{uri.c_str(), method, fn}); }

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

static void reply(httpd_req_t *r, int code, const char *type, const char *body, ssize_t len, const std::string &extra) {
    char st[32];
    snprintf(st, sizeof st, "%d %s", code, reason(code));
    httpd_resp_set_status(r, st);       // httpd keeps the pointers until httpd_resp_send returns
    httpd_resp_set_type(r, type);
    std::string lines = extra;          // "Name: value\r\n" ...
    for (size_t p = 0; p < lines.size();) {
        size_t e = lines.find("\r\n", p), c = lines.find(": ", p);
        if (e == std::string::npos) break;
        if (c != std::string::npos && c < e) {
            lines[c] = 0;
            lines[e] = 0;
            httpd_resp_set_hdr(r, lines.c_str() + p, lines.c_str() + c + 2);
        }
        p = e + 2;
    }
    httpd_resp_send(r, body, len);
}

// The answer is written under mtx so httpd's timeout path can cancel the request without racing the write.
void ESP8266WebServer::send(int code, const char *contentType, const String &body) {
    xSemaphoreTake(mtx, portMAX_DELAY);
    if (req_) reply(static_cast<httpd_req_t *>(req_), code, contentType, body.c_str(), ssize_t(body.length()), extra_);
    sent_ = true;
    lastCode = code;
    xSemaphoreGive(mtx);
    extra_.clear();
    if (code == 200 && curUri == "/api/pair") dc_set_paired();   // a computer got the token: /safety/* wants it from now on
}

void ESP8266WebServer::send_P(int code, const char *contentType, const char *body) {
    xSemaphoreTake(mtx, portMAX_DELAY);
    if (req_) reply(static_cast<httpd_req_t *>(req_), code, contentType, body, HTTPD_RESP_USE_STRLEN, extra_);
    sent_ = true;
    lastCode = code;
    xSemaphoreGive(mtx);
    extra_.clear();
}

// Runs in the firmware task (called from loop()): answer the request the httpd task left in req_.
static std::string reqPath;
static int reqMethod;

void ESP8266WebServer::handleClient() {
    if (state != PENDING) return;
    xSemaphoreTake(mtx, portMAX_DELAY);
    bool mine = state == PENDING;
    state = dc_slot_claim(dc_slot_t(state));
    xSemaphoreGive(mtx);
    if (!mine) return;
    HTTPMethod method = HTTP_ANY;
    switch (reqMethod) {
    case IDF_HTTP_GET: method = HTTP_GET; break;
    case IDF_HTTP_POST: method = HTTP_POST; break;
    case IDF_HTTP_PUT: method = HTTP_PUT; break;
    case IDF_HTTP_DELETE: method = HTTP_DELETE; break;
    default: break;
    }
    bool routed = false;
    for (const Route &r : routes_)
        if (r.uri == reqPath && (r.method == HTTP_ANY || r.method == method)) {
            r.fn();
            if (!sent_) send(500, "text/plain", "no reply");
            routed = true;
            break;
        }
    if (!routed) {
        if (notFound_) notFound_();
        if (!sent_) send(404, "text/plain", "not found");
    }
    xSemaphoreTake(mtx, portMAX_DELAY);
    bool signal;
    state = dc_slot_finish(dc_slot_t(state), &signal);   // RUNNING: httpd still waits (told below); ABANDONED: nobody waits, the slot is free again
    if (signal) xSemaphoreGive(done);
    xSemaphoreGive(mtx);
}

// Runs in httpd's task: parse the request into the members, hand it to the firmware task, wait (at most 5 s) for its answer.
int ESP8266WebServer::onHttpd(void *vr) {
    httpd_req_t *r = static_cast<httpd_req_t *>(vr);
    if (!strncmp(r->uri, "/safety/", 8)) return dc_safety(r);   // not counted as "the firmware served something"
    if (state != IDLE || !the) {   // firmware not up yet (httpd starts before it) or still busy with an abandoned request
        reply(r, 503, "text/plain", "busy", HTTPD_RESP_USE_STRLEN, "");
        return ESP_OK;
    }
    std::string target = r->uri;
    size_t qm = target.find('?');
    reqPath = urlDecode(target.substr(0, qm));
    reqMethod = r->method;
    curUri = reqPath;
    headers_.clear();
    args_.clear();
    sent_ = false;
    extra_.clear();
    if (qm != std::string::npos) parseArgs(target.substr(qm + 1));
    for (const std::string &name : collect_) {   // headers named in collectHeaders() only, like the real server
        size_t n = httpd_req_get_hdr_value_len(r, name.c_str());
        if (!n) continue;
        std::string v(n, '\0');
        if (httpd_req_get_hdr_value_str(r, name.c_str(), &v[0], n + 1) == ESP_OK) headers_[name] = v;
    }
    if (r->method == IDF_HTTP_POST || r->method == IDF_HTTP_PUT) {
        size_t len = r->content_len;
        if (len > MAX_BODY) {
            reply(r, 413, "text/plain", "too large", HTTPD_RESP_USE_STRLEN, "");
            return ESP_OK;
        }
        std::string body(len, '\0');
        for (size_t got = 0; got < len;) {
            int n = httpd_req_recv(r, &body[got], len - got);
            if (n <= 0) return ESP_FAIL;   // closes the socket
            got += size_t(n);
        }
        char ct[64] = "";
        httpd_req_get_hdr_value_str(r, "Content-Type", ct, sizeof ct);
        if (lower(ct).find("application/x-www-form-urlencoded") != std::string::npos) parseArgs(body);
        else args_["plain"] = body;
    }
    xSemaphoreTake(done, 0);   // clear a stale token
    xSemaphoreTake(mtx, portMAX_DELAY);
    req_ = r;
    lastCode = 0;
    state = PENDING;
    xSemaphoreGive(mtx);
    if (xSemaphoreTake(done, pdMS_TO_TICKS(5000)) == pdTRUE) {
        state = IDLE;
        req_ = nullptr;
        if (lastCode / 100 == 2) dc_http_seen();   // the firmware answered with a 2xx: that, and only that, counts towards "kept"
        return ESP_OK;
    }
    xSemaphoreTake(mtx, portMAX_DELAY);
    int st = state;
    bool answered = sent_;   // the answer went out but the firmware has not signalled yet
    state = dc_slot_timeout(dc_slot_t(st), answered);   // never claimed: IDLE; still running unanswered: ABANDONED (it must not touch r any more)
    if (!(st == RUNNING && answered)) req_ = nullptr;
    xSemaphoreGive(mtx);
    if (st == RUNNING && answered) {   // the answer is out: give the handler 1 s to return
        bool finished = xSemaphoreTake(done, pdMS_TO_TICKS(1000)) == pdTRUE;
        xSemaphoreTake(mtx, portMAX_DELAY);
        if (!finished) finished = xSemaphoreTake(done, 0) == pdTRUE;   // it may have returned just now (it signals under mtx)
        state = dc_slot_grace_over(dc_slot_t(state), finished);       // still running: ABANDONED, never IDLE
        req_ = nullptr;
        xSemaphoreGive(mtx);
        if (lastCode / 100 == 2) dc_http_seen();
        return ESP_OK;
    }
    reply(r, 503, "text/plain", "busy", HTTPD_RESP_USE_STRLEN, "");
    return ESP_OK;
}

// ---- the Wi-Fi setup page (SC_ROUTE_SETUP) --------------------------------------------------------------------------
// Served by httpd's OWN task, beside /safety/*, and deliberately not handed to the firmware task through onHttpd(): this
// page exists for a clock that has no network, which is exactly the state in which the firmware task may be unhealthy, and
// routing it through the request slot would make it share the firmware's 5 s timeout and its 503 "busy" behaviour.
// Our own page, not upstream's src/portal.cpp: that one is not built here, and its save path waits on a WiFi.begin() that
// is a no-op in this port. One file, no sub-resources: a phone on a captive network fetches those unreliably, and httpd
// serialises requests with only 4 sockets.
static const char SETUP_PAGE[] = R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Clock Wi-Fi</title>
<style>body{margin:0;background:#141210;color:#FFE8B0;font:16px -apple-system,system-ui,sans-serif}
main{max-width:420px;margin:0 auto;padding:24px 16px}h1{font-size:22px;margin:0 0 4px}
p{color:#A8987C;margin:0 0 20px}label{display:block;margin:16px 0 6px;color:#A8987C}
input{box-sizing:border-box;width:100%;padding:12px;border-radius:10px;border:1px solid #3A322A;
background:#1E1A16;color:#FFE8B0;font:inherit}
button{width:100%;margin-top:20px;padding:14px;border:0;border-radius:10px;background:#D84000;color:#fff;font:600 17px inherit}
.m{margin-top:18px;color:#A8987C;font-size:14px}
select{box-sizing:border-box;width:100%;padding:12px;border-radius:10px;border:1px solid #3A322A;
background:#1E1A16;color:#FFE8B0;font:inherit}</style></head>
<body><main><h1>Clock Wi-Fi</h1>
<p>Choose the network for this clock, then type the code shown on the clock's screen.</p>
<form method="POST" action="/setup/save">
<label for="n">Nearby networks</label><select id="n"><option value="">Searching...</option></select>
<label for="s">Network name</label><input id="s" name="ssid" maxlength="32" required autocomplete="off"
autocapitalize="none" autocorrect="off" spellcheck="false">
<label for="p">Password</label><input id="p" name="pass" type="password" maxlength="63" autocomplete="off">
<label for="c">Code on the clock</label><input id="c" name="code" maxlength="6" required autocomplete="off">
<button>Connect</button></form>
<div class="m">2.4 GHz networks only. Leave the password empty for an open network.</div>
<script>function fill(a){n.innerHTML='';var o=document.createElement('option');o.value='';
o.textContent=a.length?'Choose a network':'None found - type the name below';n.appendChild(o);
a.forEach(function(x){var e=document.createElement('option');e.value=x.s;
e.textContent=x.s+(x.e?'  (locked)':'')+'  '+(x.r>-60?'****':x.r>-70?'***':x.r>-80?'**':'*');n.appendChild(e)})}
function scan(t){fetch('/setup/scan').then(function(r){return r.json()}).then(function(a){fill(a);
if(!a.length&&t<4)setTimeout(function(){scan(t+1)},1500)}).catch(function(){if(t<4)setTimeout(function(){scan(t+1)},2000);else fill([])})}
n.onchange=function(){if(n.value){s.value=n.value;p.focus()}};scan(0);</script>
</main></body></html>)HTML";

static esp_err_t dc_setup_page(httpd_req_t *r) {
    reply(r, 200, "text/html; charset=utf-8", SETUP_PAGE, HTTPD_RESP_USE_STRLEN, "Cache-Control: no-store\r\n");
    return ESP_OK;
}

// A small "saved" page. The clock drops this association within a second or two of applying, so the phone usually loses the
// network while reading it: it says what will happen rather than promising a result it cannot deliver.
static const char SETUP_SAVED[] = R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Saved</title>
<style>body{margin:0;background:#141210;color:#FFE8B0;font:16px -apple-system,system-ui,sans-serif}
main{max-width:420px;margin:0 auto;padding:24px 16px}h1{font-size:22px;margin:0 0 12px}p{color:#A8987C}</style></head>
<body><main><h1>Saved</h1><p>The clock is joining your network now. This setup network will disappear.</p>
<p>If the clock still shows the setup screen after a minute, join it again and check the password.</p></main></body></html>)HTML";

// POST /setup/save: ssid, pass, code. The AP is open, so arriving through it proves nothing -- the code shown on the clock's
// screen is the authorisation, and it is checked here, not in sc_ap_allows (which only ever restricts AP clients and so
// cannot protect anything). Runs in httpd's task; it only STORES, and the firmware task applies it a moment later, because
// reconfiguring the radio here would block the web server and the reply would be lost when the AP follows the station to
// another channel.
static esp_err_t dc_setup_save(httpd_req_t *r) {
    char body[512];
    int len = r->content_len;
    if (len <= 0 || len >= (int)sizeof body) { reply(r, 400, "text/plain", "bad body", HTTPD_RESP_USE_STRLEN, ""); return ESP_OK; }
    int got = 0;
    while (got < len) {   // httpd_req_recv returns short reads
        int n = httpd_req_recv(r, body + got, len - got);
        if (n <= 0) { reply(r, 400, "text/plain", "short body", HTTPD_RESP_USE_STRLEN, ""); return ESP_OK; }
        got += n;
    }
    body[len] = 0;

    char code[16] = {0}, ssid[33] = {0}, pass[64] = {0};
    bool haveCode = dc_form_field(body, "code", code, sizeof code);
    bool haveSsid = dc_form_field(body, "ssid", ssid, sizeof ssid);
    bool havePass = dc_form_field(body, "pass", pass, sizeof pass);   // legitimately empty for an open network
    memset(body, 0, sizeof body);                                     // the password was in here

    esp_err_t rc = ESP_OK;
    if (!haveCode || !dc_setup_code_ok(dc_setup_code(), code)) {
        dc_setup_code_bad();   // re-rolls the code after a few, so it cannot be ground down while the AP is up
        reply(r, 403, "text/plain", "wrong code", HTTPD_RESP_USE_STRLEN, "");
    } else if (!haveSsid || !ssid[0] || !havePass) {
        // haveSsid/havePass are false when a value did not fit: never store half a password
        reply(r, 400, "text/plain", "bad network or password", HTTPD_RESP_USE_STRLEN, "");
    } else if (!dc_wifi_save(ssid, pass)) {
        reply(r, 500, "text/plain", "could not store", HTTPD_RESP_USE_STRLEN, "");
    } else {
        reply(r, 200, "text/html; charset=utf-8", SETUP_SAVED, HTTPD_RESP_USE_STRLEN, "");
    }
    // Note: these are plain memsets and the compiler is free to drop them as dead stores, and does. They are kept as
    // intent, not as a guarantee; the release image has no memory reader and dc_wifi_pass holds the same secret anyway.
    memset(pass, 0, sizeof pass);
    memset(ssid, 0, sizeof ssid);
    return rc;
}

// GET /setup/scan: JSON list of nearby networks, built by main.c (it owns the radio; esp_wifi.h also cannot be included here,
// its enums clash with the shim's). Blocking but bounded: see dc_wifi_scan_json in main.c.
static esp_err_t dc_setup_scan(httpd_req_t *r) {
    reply(r, 200, "application/json", dc_wifi_scan_json(), HTTPD_RESP_USE_STRLEN, "Cache-Control: no-store\r\n");
    return ESP_OK;
}

static bool started;
static esp_err_t wild(httpd_req_t *r) {
    if (!guard(r)) return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "forbidden");
    // The setup page answers from httpd's task whether or not the firmware is up: a clock that needs a network given to it
    // is often a clock whose firmware task is not healthy.
    if (dc_route(r->uri) == SC_ROUTE_SETUP) {
        if (r->method == IDF_HTTP_GET) return strcmp(r->uri, "/setup/scan") ? dc_setup_page(r) : dc_setup_scan(r);
        if (r->method == IDF_HTTP_POST) return dc_setup_save(r);
        // sc_ap_allows admits this route for EVERY method, so anything else must stop here: letting PUT/DELETE fall
        // through would hand an unauthenticated AP peer the firmware task's request slot, which was a 403 before.
        reply(r, 405, "text/plain", "method", HTTPD_RESP_USE_STRLEN, "");
        return ESP_OK;
    }
    if (!the) {   // firmware not attached yet: only /safety/*
        if (!strncmp(r->uri, "/safety/", 8)) return dc_safety(r);
        reply(r, 503, "text/plain", "starting", HTTPD_RESP_USE_STRLEN, "");
        return ESP_OK;
    }
    return the->onHttpd(r);
}

// Starts httpd with the wildcard handler. main.c calls this before the firmware task exists, so /safety/* is up first;
// requests for anything else get 503 until upstream's server.begin() has attached the server object.
extern "C" void dc_httpd_start(void) {
    if (started) return;
    mtx = xSemaphoreCreateMutex();
    done = xSemaphoreCreateBinary();
    if (!mtx || !done) return;
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 4608;
    c.lru_purge_enable = true;
    c.max_uri_handlers = 4;
    // LWIP_MAX_SOCKETS is 10 (sdkconfig): httpd needs max_open_sockets + 3 (listen + 2 control, httpd_main.c), the HTTP client 1, so 4 leaves 2 spare
    c.max_open_sockets = 4;
    c.uri_match_fn = httpd_uri_match_wildcard;
    httpd_handle_t h;
    if (httpd_start(&h, &c) != ESP_OK) return;
    static const int methods[] = {IDF_HTTP_GET, IDF_HTTP_POST, IDF_HTTP_PUT, IDF_HTTP_DELETE};
    for (int m : methods) {
        httpd_uri_t u = {};
        u.uri = "/*";
        u.method = httpd_method_t(m);
        u.handler = wild;
        httpd_register_uri_handler(h, &u);
    }
    started = true;
}

void ESP8266WebServer::begin() {
    dc_httpd_start();   // normally already running; port 80 is fixed
    httpd_ = this;
    the = this;
    tokenReady = deviceToken()[0] != 0;   // deviceBegin() ran before server.begin() in upstream's setup()
}
