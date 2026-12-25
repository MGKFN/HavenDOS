# haven.get(), against the server of harness/ring3apps_0922.py; any key ends it
import haven

BASE = "http://10.0.2.2:8093/"


def error(url):
    try:
        haven.get(url)
    except Exception as e:
        return "%s: %s" % (type(e).__name__, e)
    return "no error"


haven.frame()
haven.clear()
haven.present()
said = []
try:
    b = haven.get(BASE + "big")
    said.append("%d bytes, %s" % (len(b), b == bytes(i & 255 for i in range(1000)) * 300))
except Exception as e:
    said.append("get: %s" % e)
said.append(error(BASE + "none"))
said.append(error("ftp://x"))
said.append(error("http://10.0.2.2:1/"))
raise Exception("\n".join(said))
