// Reads OpenWeather's /forecast answer (40 steps, ~16 KB) from the HTTP stream into a FcAgg, one step at a time through an
// ArduinoJson filter (dt, main.temp_min / temp_max, weather[0].id): the body is never held, only the step in hand.
// Header-only: needs ArduinoJson and the WiFiClient stream, so it is not part of forecast.cpp (pure logic).
#pragma once
#include <ArduinoJson.h>
#include <ESP8266WiFi.h>
#include <math.h>
#include "forecast.h"

// True when the "list" was read through to its closing "]" (a cut-off answer is false, whatever was read stays in `agg`).
inline bool fcReadSteps(WiFiClient &s, FcAgg &agg) {
    JsonDocument filter;
    filter["dt"] = true;
    filter["main"]["temp_min"] = true;
    filter["main"]["temp_max"] = true;
    filter["weather"][0]["id"] = true;
    if (!s.find("\"list\"") || !s.find("[")) return false;
    for (int i = 0; i < 48; i++) {  // 40 steps, a few spare
        JsonDocument step;
        if (deserializeJson(step, s, DeserializationOption::Filter(filter))) return false;
        if (step["dt"].is<uint32_t>() && step["main"]["temp_min"].is<double>() && step["main"]["temp_max"].is<double>())
            agg.add(step["dt"].as<uint32_t>(), int(lround(step["main"]["temp_min"].as<double>() * 10)),
                    int(lround(step["main"]["temp_max"].as<double>() * 10)), step["weather"][0]["id"] | 0);
        char ch = 0;  // after a step: "," (the next one) or "]" (the end); anything else, or the data ending, is a cut-off
        while (s.readBytes(&ch, 1) == 1 && ch != ',' && ch != ']') {}
        if (ch == ']') return true;
        if (ch != ',') return false;
    }
    return false;
}
