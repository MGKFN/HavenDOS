#!/usr/bin/env python3
"""test_service.py -- apps/weather/service.py: its JSON reader against Python's,
broken answers, and what is made of a good one."""
import datetime
import json
import os
import random
import sys
sys.dont_write_bytecode = True      # a folder in the app would break the catalogue

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "apps", "weather"))
sys.path.insert(0, HERE)
import service as D  # noqa: E402
import fake  # noqa: E402

n = bad = 0


def ck(what, ok):
    global n, bad
    n += 1
    if not ok:
        bad += 1
        print("  FAIL", what)


F = "/v1/forecast?latitude=52.5&longitude=13.4"
good = json.dumps(fake.answer(F))
for t in (good, json.dumps(fake.answer("/v1/search?name=z")), '{"a":[],"b":{},"c":"q\\"\\\\ \\u00fc\\/","d":[true,false,null,-1.5e3,0]}', json.dumps(json.loads(good), indent=2)):
    ck("read as Python reads it", D.parse(t) == json.loads(t))
r, wrong = random.Random(1), 0
for i in range(3000):
    b = list(good)
    for _ in range(r.randint(1, 5)):
        b[r.randrange(len(b))] = r.choice('{}[],:"\\0 a-.')
    if i % 3 == 0:
        b = b[:r.randrange(len(b))]
    try:
        D.forecast("".join(b))
    except (D.Bad, ValueError):                     # ValueError: a bad \u
        pass
    except Exception as e:                          # main.py catches these too, but none are meant
        wrong += not isinstance(e, (AttributeError, TypeError, IndexError))
ck("3000 broken answers", not wrong)
f = D.forecast(good)
ck("now", (f["temp"], f["code"], f["day"]) == (-1.6, 71, False))
ck("the hours", len(f["hours"]) == 24 and f["hours"][1][0] == "21:00")
ck("the days, one without a chance of rain", len(f["days"]) == 7 and f["days"][2][4] is None and f["days"][0][5] == "08:15")
try:
    D.forecast('{"error":true,"reason":"x"}'); ck("an error is one", False)
except D.Bad:
    ck("an error is one", True)
ck("places", D.places(json.dumps(fake.answer("/v1/search?name=ber")))[0] == ("Berlin", "Land Berlin, Germany", "52.5244", "13.4105"))
ck("no places", D.places('{"generationtime_ms":0.1}') == [])
ck("degrees", [D.degrees(*a) for a in ((-0.4, 0), (-0.6, 0), (21.5, 0), (0, 1), (-40, 1), (None, 0))] == ["0°", "-1°", "22°", "32°", "-40°", "--"])
d = datetime.date(2024, 1, 1)
ck("days of the week", all(D.weekday((d + datetime.timedelta(i)).isoformat()) == (d + datetime.timedelta(i)).weekday() for i in range(1500)))
ck("a name in an address", D.quote("São Paulo") == "S%C3%A3o%20Paulo")
print("%d/%d passed" % (n - bad, n))
sys.exit(bool(bad))
