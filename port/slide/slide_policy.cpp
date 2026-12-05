#include "slide_policy.h"
#include <string.h>
#include <ArduinoJson.h>

SlideAct slideDecide(SlideState &s, const SlideIn &in) {
    bool quiet = in.on && in.eligible && in.eventMs == s.lastEvent;
    s.lastEvent = in.eventMs;
    if (!quiet) {
        s.idleSince = in.now;
        if (s.active) { s.active = false; return SLIDE_STOP; }
        return SLIDE_NONE;
    }
    if (s.active) return SLIDE_NONE;
    if (int32_t(in.now - s.idleSince) >= int32_t(in.idleMs)) { s.active = true; return SLIDE_START; }
    return SLIDE_NONE;
}

void slideCfgParse(SlideCfg &c, const char *json, size_t len) {
    c.n = 0;
    c.bad = false;
    if (!json) return;
    JsonDocument doc;
    if (deserializeJson(doc, json, len) != DeserializationError::Ok || !doc.is<JsonObject>()) { c.bad = true; return; }
    for (JsonPair kv : doc.as<JsonObject>()) {
        const char *k = kv.key().c_str();
        if (c.n >= SLIDE_MAX_ITEMS || strlen(k) >= SLIDE_NAME_MAX) continue;
        strcpy(c.name[c.n], k);
        c.on[c.n++] = !(kv.value().is<bool>() && !kv.value().as<bool>());
    }
}

bool slideEnabled(const SlideCfg &c, const char *name) {
    if (c.bad) return false;
    for (size_t i = 0; i < c.n; i++)
        if (!strcmp(c.name[i], name)) return c.on[i];
    return true;
}

SlideKind slideKindOf(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return SLIDE_NONE_KIND;
    char e[6];
    size_t n = strlen(dot + 1);
    if (n == 0 || n >= sizeof e) return SLIDE_NONE_KIND;
    for (size_t i = 0; i <= n; i++) e[i] = char(dot[1 + i] >= 'A' && dot[1 + i] <= 'Z' ? dot[1 + i] + 32 : dot[1 + i]);
    if (!strcmp(e, "jpg") || !strcmp(e, "jpeg")) return SLIDE_JPEG;
    if (!strcmp(e, "gif")) return SLIDE_GIF;
    return SLIDE_NONE_KIND;
}

size_t slidePlaylist(const char (*names)[SLIDE_NAME_MAX], size_t n, const SlideCfg &c, uint8_t *out, size_t outMax) {
    size_t k = 0;
    for (size_t i = 0; i < n && k < outMax; i++)
        if (slideKindOf(names[i]) != SLIDE_NONE_KIND && slideEnabled(c, names[i])) out[k++] = uint8_t(i);
    return k;
}
