# Dates and timezones for Clock & Calendar. HavenDOS has no timezone data,
# so the rules for daylight saving time are here. Everything is whole
# numbers: seconds or days since 1 January 1970.

# name, minutes from UTC in winter time, daylight saving rule
CITIES = (
    ("UTC", 0, ""),
    ("London", 0, "eu"), ("Dublin", 0, "eu"), ("Lisbon", 0, "eu"),
    ("Madrid", 60, "eu"), ("Paris", 60, "eu"), ("Rome", 60, "eu"),
    ("Berlin", 60, "eu"), ("Amsterdam", 60, "eu"), ("Vienna", 60, "eu"),
    ("Prague", 60, "eu"), ("Warsaw", 60, "eu"), ("Stockholm", 60, "eu"),
    ("Oslo", 60, "eu"), ("Copenhagen", 60, "eu"), ("Helsinki", 120, "eu"),
    ("Athens", 120, "eu"), ("Bucharest", 120, "eu"), ("Zurich", 60, "eu"),
    ("Brussels", 60, "eu"), ("Kyiv", 120, "eu"), ("Istanbul", 180, ""),
    ("Moscow", 180, ""), ("Dubai", 240, ""), ("Karachi", 300, ""),
    ("Kolkata", 330, ""), ("Bangkok", 420, ""), ("Singapore", 480, ""),
    ("Hong Kong", 480, ""), ("Shanghai", 480, ""), ("Tokyo", 540, ""),
    ("Sydney", 600, "au"), ("Auckland", 720, "nz"), ("Honolulu", -600, ""),
    ("Anchorage", -540, "us"), ("Los Angeles", -480, "us"),
    ("Denver", -420, "us"), ("Phoenix", -420, ""), ("Chicago", -360, "us"),
    ("New York", -300, "us"), ("Halifax", -240, "us"),
    ("St. John's", -210, "us"), ("Mexico City", -360, ""),
    ("Bogota", -300, ""), ("Lima", -300, ""), ("Sao Paulo", -180, ""),
)

FIXED = (-720, -660, -600, -570, -540, -480, -420, -360, -300, -240, -210,
         -180, -120, -60, 60, 120, 180, 210, 240, 270, 300, 330, 345, 360,
         390, 420, 480, 525, 540, 570, 600, 630, 660, 720, 765, 780, 840)


def offset_name(m):
    if m == 0:
        return "UTC"
    a = abs(m)
    return "UTC%s%02d:%02d" % ("-" if m < 0 else "+", a // 60, a % 60)


ZONES = list(CITIES) + [(offset_name(m) + " (fixed)", m, "") for m in FIXED]


def find(name):
    for z in ZONES:
        if z[0] == name:
            return z
    return None


def days(y, m, d):
    """days since 1970-01-01"""
    if m <= 2:
        y -= 1
        m += 12
    return 365 * y + y // 4 - y // 100 + y // 400 + (153 * (m - 3) + 2) // 5 + d - 719469


def date(n):
    """(year, month, day) of a day number"""
    n += 719468
    era = n // 146097
    e = n - era * 146097
    y = (e - e // 1460 + e // 36524 - e // 146096) // 365
    d = e - (365 * y + y // 4 - y // 100)
    m = (5 * d + 2) // 153
    d = d - (153 * m + 2) // 5 + 1
    m = m + 3 if m < 10 else m - 9
    return (y + era * 400 + (1 if m <= 2 else 0), m, d)


def weekday(n):
    """0 is Monday"""
    return (n + 3) % 7


def month_len(y, m):
    return (days(y + 1, 1, 1) if m == 12 else days(y, m + 1, 1)) - days(y, m, 1)


def sunday(y, m, nth):
    """the nth Sunday of a month as a day number; 0: the last one"""
    if nth == 0:
        n = days(y, m, month_len(y, m))
        return n - (weekday(n) + 1) % 7
    n = days(y, m, 1)
    return n + (6 - weekday(n)) + 7 * (nth - 1)


def offset(zone, utc):
    """minutes from UTC in this zone at this moment"""
    std, rule = zone[1], zone[2]
    if not rule:
        return std
    y = date((utc + std * 60) // 86400)[0]
    if rule == "eu":                      # last Sunday of March to October, 01:00 UTC
        on = sunday(y, 3, 0) * 86400 + 3600
        off = sunday(y, 10, 0) * 86400 + 3600
        summer = on <= utc < off
    elif rule == "us":                    # 2nd Sunday of March to 1st of November, 02:00
        on = sunday(y, 3, 2) * 86400 + 7200 - std * 60
        off = sunday(y, 11, 1) * 86400 + 3600 - std * 60
        summer = on <= utc < off
    else:                                 # the south: summer goes over New Year
        off = sunday(y, 4, 1) * 86400 + 7200 - std * 60
        on = (sunday(y, 10, 1) if rule == "au" else sunday(y, 9, 0)) * 86400 + 7200 - std * 60
        summer = utc < off or utc >= on
    return std + 60 if summer else std


def to_utc(zone, local):
    """the moment a clock in this zone shows `local`"""
    return local - offset(zone, local - zone[1] * 60) * 60
