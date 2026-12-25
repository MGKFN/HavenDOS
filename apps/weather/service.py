# Weather: what the service sends, and what its numbers mean.
#
# Open-Meteo.com: free for non-commercial use, no key, CC BY 4.0.

PLACES = "https://geocoding-api.open-meteo.com/v1/search?count=8&language=en&format=json&name="
FORECAST = ("https://api.open-meteo.com/v1/forecast?timezone=auto&forecast_days=7&forecast_hours=24"
            "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m"
            "&hourly=temperature_2m,weather_code,precipitation_probability,is_day"
            "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset")


class Bad(Exception):
    pass


# ── JSON, as much of it as is sent ─────────────────────────────────

def parse(s):
    v, i = _value(s, _skip(s, 0), 0)
    return v


def _skip(s, i):
    while i < len(s) and s[i] in " \t\r\n":
        i += 1
    return i


def _string(s, i):
    out = []
    i += 1
    while True:
        a, b = s.find('"', i), s.find("\\", i)
        if a < 0:
            raise Bad("a text without an end")
        if b < 0 or a < b:
            out.append(s[i:a])
            return "".join(out), a + 1
        out.append(s[i:b])
        c = s[b + 1:b + 2]
        i = b + 2
        if c == "u":
            out.append(chr(int(s[i:i + 4], 16)))
            i += 4
        else:
            out.append({"n": "\n", "t": "\t", "r": "", "b": "", "f": ""}.get(c, c))


def _value(s, i, deep):
    if i >= len(s) or deep > 20:
        raise Bad("it ends too early")
    c = s[i]
    if c == '"':
        return _string(s, i)
    if c in "{[":
        end, out = ("}", {}) if c == "{" else ("]", [])
        i = _skip(s, i + 1)
        if s[i:i + 1] == end:
            return out, i + 1
        while True:
            if c == "{":
                if s[i:i + 1] != '"':
                    raise Bad("no name")
                k, i = _string(s, i)
                i = _skip(s, i)
                if s[i:i + 1] != ":":
                    raise Bad("no colon")
                v, i = _value(s, _skip(s, i + 1), deep + 1)
                out[k] = v
            else:
                v, i = _value(s, i, deep + 1)
                out.append(v)
            i = _skip(s, i)
            if s[i:i + 1] == end:
                return out, i + 1
            if s[i:i + 1] != ",":
                raise Bad("no comma")
            i = _skip(s, i + 1)
    for w, v in (("true", True), ("false", False), ("null", None)):
        if s[i:i + len(w)] == w:
            return v, i + len(w)
    j = i
    while j < len(s) and s[j] in "+-0123456789.eE":
        j += 1
    if j == i:
        raise Bad("not a value")
    t = s[i:j]
    try:
        return (float(t) if "." in t or "e" in t or "E" in t else int(t)), j
    except ValueError:
        raise Bad("not a number")


# ── what the numbers mean ──────────────────────────────────────────

# code: words, picture. Pictures: sun, few (sun and cloud), cloud, fog,
# drizzle, rain, sleet, snow, storm
WORDS = {
    0: ("Clear", "sun"), 1: ("Mostly clear", "few"), 2: ("Partly cloudy", "few"), 3: ("Cloudy", "cloud"),
    45: ("Fog", "fog"), 48: ("Freezing fog", "fog"),
    51: ("Light drizzle", "drizzle"), 53: ("Drizzle", "drizzle"), 55: ("Heavy drizzle", "drizzle"),
    56: ("Freezing drizzle", "sleet"), 57: ("Freezing drizzle", "sleet"),
    61: ("Light rain", "drizzle"), 63: ("Rain", "rain"), 65: ("Heavy rain", "rain"),
    66: ("Freezing rain", "sleet"), 67: ("Freezing rain", "sleet"),
    71: ("Light snow", "snow"), 73: ("Snow", "snow"), 75: ("Heavy snow", "snow"), 77: ("Snow grains", "snow"),
    80: ("Light showers", "drizzle"), 81: ("Showers", "rain"), 82: ("Heavy showers", "rain"),
    85: ("Snow showers", "snow"), 86: ("Heavy snow showers", "snow"),
    95: ("Thunderstorm", "storm"), 96: ("Storm with hail", "storm"), 97: ("Heavy thunderstorm", "storm"), 99: ("Storm with hail", "storm"),
}


def words(code):
    return WORDS.get(code, ("", "cloud"))


def degrees(c, f):
    """a temperature in Celsius as it is shown; None where none came"""
    if c is None:
        return "--"
    v = c * 9 / 5 + 32 if f else c
    n = int(v + 0.5) if v >= 0 else -int(-v + 0.5)
    return "%d\u00b0" % n


def weekday(date):
    """0 Monday .. 6 Sunday, of 2026-12-24"""
    y, m, d = int(date[:4]), int(date[5:7]), int(date[8:10])
    if m < 3:
        y -= 1
    return (y + y // 4 - y // 100 + y // 400 + (0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4)[m - 1] + d - 1) % 7


def quote(s):
    out = ""
    for b in s.encode():
        c = chr(b)
        out += c if c.isalpha() and b < 128 or c.isdigit() and b < 128 or c in "-_." else "%%%02X" % b
    return out


def places(text):
    """[(name, "region, country", lat, lon)]"""
    out = []
    for r in parse(text).get("results") or []:
        if r.get("latitude") is None or r.get("longitude") is None:
            continue
        where = [w for w in (r.get("admin1"), r.get("country")) if w and w != r.get("name")]
        out.append((r.get("name") or "?", ", ".join(where), "%.4f" % r["latitude"], "%.4f" % r["longitude"]))
    return out


def forecast(text):
    """a dict of what the window shows, or Bad"""
    v = parse(text)
    if not isinstance(v, dict) or v.get("error") or "current" not in v or "hourly" not in v or "daily" not in v:
        raise Bad("no forecast in the answer")
    c, h, d = v["current"], v["hourly"], v["daily"]

    def at(t, k, i):
        x = t.get(k) or []
        return x[i] if i < len(x) else None
    return {
        "time": c.get("time") or "", "temp": c.get("temperature_2m"), "feels": c.get("apparent_temperature"),
        "damp": c.get("relative_humidity_2m"), "wind": c.get("wind_speed_10m"), "code": c.get("weather_code"), "day": c.get("is_day") != 0,
        "hours": [(t[11:16], at(h, "temperature_2m", i), at(h, "weather_code", i), at(h, "precipitation_probability", i), at(h, "is_day", i) != 0)
                  for i, t in enumerate(h.get("time") or [])],
        "days": [(t, at(d, "weather_code", i), at(d, "temperature_2m_min", i), at(d, "temperature_2m_max", i),
                  at(d, "precipitation_probability_max", i), (at(d, "sunrise", i) or "")[11:16], (at(d, "sunset", i) or "")[11:16])
                 for i, t in enumerate(d.get("time") or [])],
    }
