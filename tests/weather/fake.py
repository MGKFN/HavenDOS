#!/usr/bin/env python3
"""fake.py PORT -- answers like Open-Meteo.com for apps/weather's tests (the
layout is the one of its documentation), so that they need no internet. The
app asks here when its DATA folder has a file "server" with the address."""
import json
import sys
import urllib.parse as U
from http.server import BaseHTTPRequestHandler, HTTPServer

TOWNS = [("Berlin", "Land Berlin", "Germany", 52.52437, 13.41053), ("Berlin", "New Hampshire", "United States", 44.46867, -71.18508),
         ("Zürich", "Zurich", "Switzerland", 47.36667, 8.55), ("São Paulo", "São Paulo", "Brazil", -23.5475, -46.63611)]


def answer(path):
    u = U.urlsplit(path)
    q = U.parse_qs(u.query)
    if u.path == "/v1/search":
        n = q["name"][0].lower()
        r = [{"id": i, "name": t[0], "latitude": t[3], "longitude": t[4], "elevation": 74.0, "admin1": t[1], "country": t[2], "population": 1}
             for i, t in enumerate(TOWNS) if t[0].lower().startswith(n)]
        return dict({"generationtime_ms": 0.5}, **({"results": r} if r else {}))
    south = float(q["latitude"][0]) < 0
    warm, codes = (24, (0, 1, 2, 3, 95, 80, 61)) if south else (-2, (71, 3, 45, 2, 0, 66, 63))
    hours = [(20 + i) % 24 for i in range(24)]
    return {"latitude": 52.52, "longitude": 13.42, "utc_offset_seconds": 3600, "timezone": "Europe/Berlin",
            "current": {"time": "2026-12-24T20:15", "interval": 900, "temperature_2m": warm + .4, "relative_humidity_2m": 86, "apparent_temperature": warm - 4.6,
                        "is_day": 0, "weather_code": codes[0], "wind_speed_10m": 14.8},
            "hourly": {"time": ["2026-12-%02dT%02d:00" % (24 + (h < 20), h) for h in hours], "temperature_2m": [warm + abs(12 - h) / -3 + 3 for h in hours],
                       "weather_code": [codes[i // 4] for i in range(24)], "precipitation_probability": [i * 4 for i in range(24)], "is_day": [int(8 <= h < 16) for h in hours]},
            "daily": {"time": ["2026-12-%02d" % (24 + i) for i in range(7)], "weather_code": list(codes), "temperature_2m_max": [warm + 3 + i % 3 for i in range(7)],
                      "temperature_2m_min": [warm - 3 - i % 4 for i in range(7)], "precipitation_probability_max": [80, 10, None, 0, 5, 60, 90],
                      "sunrise": ["2026-12-%02dT08:15" % (24 + i) for i in range(7)], "sunset": ["2026-12-%02dT15:56" % (24 + i) for i in range(7)]}}


class H(BaseHTTPRequestHandler):
    def do_GET(self):
        b = json.dumps(answer(self.path), ensure_ascii=False).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)

    def log_message(self, *a):
        pass


if __name__ == "__main__":
    HTTPServer(("127.0.0.1", int(sys.argv[1])), H).serve_forever()
