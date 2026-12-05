#!/usr/bin/env -S python3 -I
"""Local stand-in for api.openweathermap.org, for the simulator only (SIM_HTTP_REDIRECT=127.0.0.1:PORT).

Serves /data/2.5/weather, /data/2.5/forecast (honours cnt) and /geo/1.0/direct with canned data shaped like OpenWeather's
documented examples. Forecast times are generated relative to now (the clock only shows days that are still to come).
Latitude below 20 degrees gives a tropical set, otherwise a cold one (snow, negative temperatures).
usage: fixture_server.py [--port 8090] [--chunked] [--dry] [--wet]   --chunked answers HTTP/1.1 chunked even to an HTTP/1.0 request;
--dry: no rain / snow in the forecast (the weather card then shows "feels +34° · 78%"); --wet: rain all along (the card shows "78% · rain 17h")
Binds 127.0.0.1 only; the appid is never logged.
"""
import json
import math
import sys
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.parse import parse_qs, urlparse

CHUNKED = "--chunked" in sys.argv
DRY = "--dry" in sys.argv
WET = "--wet" in sys.argv
ICON = {2: "11", 3: "09", 5: "10", 6: "13", 7: "50", 8: "01"}
NAME = {211: ("Thunderstorm", "thunderstorm"), 300: ("Drizzle", "light intensity drizzle"), 500: ("Rain", "light rain"),
        501: ("Rain", "moderate rain"), 600: ("Snow", "light snow"), 601: ("Snow", "snow"), 800: ("Clear", "clear sky"),
        801: ("Clouds", "few clouds"), 802: ("Clouds", "scattered clouds"), 803: ("Clouds", "broken clouds"),
        804: ("Clouds", "overcast clouds")}

# per solar day (0 = today): (night id, day id, afternoon id, low C, high C)
TROPICAL = [(803, 802, 500, 26, 31), (802, 802, 211, 26, 32), (804, 804, 804, 26, 30), (300, 300, 300, 25, 29),
            (801, 800, 801, 26, 33), (803, 500, 501, 26, 30), (802, 802, 802, 26, 31)]
DRYT = [(803, 802, 801, 26, 31)] * 7
WETT = [(501, 501, 501, 26, 30)] * 7
COLD = [(804, 600, 600, -7, -3), (601, 601, 601, -8, -4), (804, 804, 804, -6, -2), (800, 800, 800, -14, -9),
        (803, 500, 500, 0, 2), (803, 803, 803, -1, 3), (800, 800, 800, -4, 0)]


def step(dt, lon, table, i):
    solar = dt + int(lon / 15 * 3600)
    day, hour = solar // 86400 - (table_start[0] // 86400), solar % 86400 // 3600
    night, mid, pm, lo, hi = table[min(max(day, 0), len(table) - 1)]
    wid = night if hour < 6 or hour >= 21 else pm if 12 <= hour < 18 else mid
    k = math.cos((hour - 14) / 24 * 2 * math.pi) * 0.5 + 0.5  # warmest at 14:00 solar
    temp = round(lo + (hi - lo) * k, 2)
    main, desc = NAME[wid]
    s = {"dt": dt, "main": {"temp": temp, "feels_like": round(temp + 1.4, 2), "temp_min": round(temp - 0.4, 2),
                            "temp_max": round(temp + 0.9, 2), "pressure": 1011, "sea_level": 1011, "grnd_level": 1009,
                            "humidity": 80, "temp_kf": 0.5},
         "weather": [{"id": wid, "main": main, "description": desc,
                      "icon": ICON[wid // 100 if wid < 800 else 8] + ("d" if 6 <= hour < 19 else "n")}],
         "clouds": {"all": 75}, "wind": {"speed": 2.1 + i % 3, "deg": 200 + i, "gust": 4.2}, "visibility": 10000,
         "pop": 0.4}
    if wid // 100 in (3, 5):
        s["rain"] = {"3h": 0.9}
    if wid // 100 == 6:
        s["snow"] = {"3h": 0.7}
    s["sys"] = {"pod": "d" if 6 <= hour < 19 else "n"}
    s["dt_txt"] = time.strftime("%Y-%m-%d %H:%M:%S", time.gmtime(dt))
    return s


table_start = [0]


def forecast(lat, lon, cnt):
    now = int(time.time())
    first = (now // 10800 + 1) * 10800  # the next 3-hour boundary, like OpenWeather
    table_start[0] = first + int(lon / 15 * 3600) - (first + int(lon / 15 * 3600)) % 86400  # solar midnight of day 0
    table = DRYT if DRY else WETT if WET else TROPICAL if abs(lat) < 20 else COLD
    steps = [step(first + 10800 * i, lon, table, i) for i in range(cnt)]
    return {"cod": "200", "message": 0, "cnt": cnt, "list": steps,
            "city": {"id": 1880252, "name": "Singapore", "coord": {"lat": lat, "lon": lon}, "country": "SG", "population": 1,
                     "timezone": 28800, "sunrise": first - 40000, "sunset": first + 3000}}


def weather(lat, lon):
    cold = abs(lat) >= 20
    return {"coord": {"lon": lon, "lat": lat}, "weather": [{"id": 601 if cold else 802, "main": "Snow" if cold else "Clouds",
            "description": "snow" if cold else "scattered clouds", "icon": "13d" if cold else "03d"}], "base": "stations",
            "main": {"temp": -4.4 if cold else 29.6, "feels_like": -9.1 if cold else 34.1, "temp_min": 28.7, "temp_max": 30.9,
                     "pressure": 1010, "humidity": 78}, "visibility": 10000, "wind": {"speed": 5.1 if cold else 2.57, "deg": 200},
            "clouds": {"all": 40}, "dt": int(time.time()), "sys": {"country": "SG"}, "timezone": 28800, "id": 1880252,
            "name": "Singapore", "cod": 200}


GEO = {"edge": {"name": "Edge", "lat": -0.005, "lon": 0.125}}  # the clock must say -0.01,0.13 (half away from zero)


class H(BaseHTTPRequestHandler):
    server_version = "fixture"
    protocol_version = "HTTP/1.1" if CHUNKED else "HTTP/1.0"

    def log_message(self, *a):
        pass

    def reply(self, code, obj):
        body = json.dumps(obj, separators=(",", ":")).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        if CHUNKED:
            self.send_header("Transfer-Encoding", "chunked")
            self.send_header("Connection", "close")
            self.end_headers()
            for i in range(0, len(body), 1000):
                part = body[i:i + 1000]
                self.wfile.write(b"%x;x=y\r\n" % len(part) + part + b"\r\n")
            self.wfile.write(b"0\r\n\r\n")
        else:
            self.end_headers()
            self.wfile.write(body)
        self.close_connection = True
        shown = self.path.split("&appid=")[0] + ("&appid=***" if "appid=" in self.path else "")
        print("%s %d %dB%s" % (shown, code, len(body), " chunked" if CHUNKED else ""), flush=True)

    def do_GET(self):
        u = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(u.query).items()}
        if not q.get("appid"):
            return self.reply(401, {"cod": 401, "message": "Invalid API key."})
        try:
            lat, lon = float(q.get("lat", 0)), float(q.get("lon", 0))
        except ValueError:
            return self.reply(400, {"cod": "400", "message": "wrong latitude"})
        if u.path == "/data/2.5/weather":
            return self.reply(200, weather(lat, lon))
        if u.path == "/data/2.5/forecast":
            return self.reply(200, forecast(lat, lon, min(int(q.get("cnt", 40)), 40)))
        if u.path == "/geo/1.0/direct":
            g = GEO.get(q.get("q", "").lower(), {"name": "Singapore", "lat": 1.2899175, "lon": 103.8519072})
            return self.reply(200, [dict(g, country="SG", local_names={"en": g["name"]})])
        self.reply(404, {"cod": "404", "message": "not found"})


if __name__ == "__main__":
    port = int(sys.argv[sys.argv.index("--port") + 1]) if "--port" in sys.argv else 8090
    HTTPServer(("127.0.0.1", port), H).serve_forever()
