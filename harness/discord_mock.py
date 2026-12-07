import json, http.server, threading, sys, time
TOKEN = "Bot testtoken"
G = [{"id": "100", "name": "Tech Haven Studios"}, {"id": "200", "name": "MGKFN Gaming"}]
CH = {"100": [
    {"id": "10", "type": 4, "name": "Text Channels", "position": 0},
    {"id": "11", "type": 0, "name": "general", "position": 0, "parent_id": "10"},
    {"id": "12", "type": 0, "name": "havendos", "position": 1, "parent_id": "10"},
    {"id": "13", "type": 2, "name": "Voice", "position": 2, "parent_id": "10"},
    {"id": "14", "type": 0, "name": "announcements", "position": 0}],
    "200": [{"id": "21", "type": 0, "name": "clips", "position": 0}]}
U = {"kyan": {"id": "5", "username": "kyan", "global_name": "Kyan"},
     "bot": {"id": "1", "username": "HavenDOS", "global_name": None},
     "sam": {"id": "6", "username": "sam_dev", "global_name": "Sam"},
     "mila": {"id": "7", "username": "mila", "global_name": "Mila"}}
def msg(i, who, text, t, **kw):
    d = {"id": str(i), "type": 0, "content": text, "author": U[who], "timestamp": "2026-12-07T%s:00.000000+00:00" % t,
         "mentions": [], "attachments": [], "embeds": []}
    d.update(kw); return d
M = {"12": [msg(901, "kyan", "0.9.15 is out! Shutdown finally turns the laptop off — and there's a calendar now \U0001F389", "16:40"),
            msg(902, "sam", "nice!! does the online update work over the iPhone hotspot?", "16:41"),
            msg(903, "kyan", "yes, 0.9.13.3 -> 0.9.14 went fine. <@6> try the wallpapers in Settings > Appearance", "16:43",
                mentions=[U["sam"]]),
            msg(904, "sam", "Aurora is the one. Also the TH start button looks great", "16:45"),
            msg(905, "kyan", "next up: a Discord client... wait", "16:52")],
     "11": [msg(801, "sam", "hello <#12>", "15:00")], "14": [], "31": [msg(601, "sam", "yo did you see the new taskbar", "17:01"), msg(602, "kyan", "yeah it is smaller now", "17:02")], "32": [msg(501, "mila", "group chat test", "17:10")], "21": [msg(701, "kyan", "", "12:00", attachments=[{"id": "1"}])]}
class _L(list):
    def append(self, x):
        super().append(x); open("/tmp/discord_mock.log","a").write(repr(x)+"\n")
LOG = _L()
DMS = [{"id": "31", "type": 1, "last_message_id": "905", "recipients": [U["sam"]]},
       {"id": "32", "type": 3, "name": None, "last_message_id": "999", "recipients": [U["sam"], {"id": "7", "username": "mila", "global_name": "Mila"}]}]
nid = [1000]
class H(http.server.BaseHTTPRequestHandler):
    def _send(self, code, obj):
        b = json.dumps(obj).encode()
        self.send_response(code); self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def _auth(self):
        LOG.append((self.command, self.path, self.headers.get("Authorization"), self.headers.get("User-Agent")))
        a = self.headers.get("Authorization")
        if a == "usertoken": self.user = 1; return 1
        if a != TOKEN: self._send(401, {"message": "401: Unauthorized", "code": 0}); return 0
        self.user = 0
        return 1
    def do_GET(self):
        if not self._auth(): return
        p = self.path.split("?")[0].replace("/api/v10", "")
        if p == "/users/@me": return self._send(200, U["kyan"] if self.user else U["bot"])
        if p == "/users/@me/channels" and self.user: return self._send(200, DMS)
        if p == "/users/@me/relationships" and self.user: return self._send(200, [{"id": "6", "type": 1, "user": U["sam"]}, {"id": "7", "type": 1, "user": {"id": "7", "username": "mila", "global_name": "Mila"}}, {"id": "8", "type": 3, "user": U["bot"]}])
        if p == "/users/@me/guilds": return self._send(200, G)
        if p.startswith("/guilds/"): return self._send(200, CH.get(p.split("/")[2], []))
        if p.startswith("/channels/") and p.endswith("/messages"):
            return self._send(200, list(reversed(M.get(p.split("/")[2], []))))
        self._send(404, {"message": "404"})
    def do_POST(self):
        if not self._auth(): return
        n = int(self.headers.get("Content-Length", 0)); body = self.rfile.read(n)
        LOG.append(("BODY", body.decode(errors="replace")))
        p = self.path.replace("/api/v10", "")
        if p == "/users/@me/channels":
            rid = json.loads(body)["recipient_id"]
            for d in DMS:
                if d["recipients"][0]["id"] == rid: return self._send(200, d)
            d = {"id": "77" + rid, "type": 1, "last_message_id": None, "recipients": [{"id": rid, "username": "mila", "global_name": "Mila"}]}
            DMS.append(d); return self._send(200, d)
        c = p.split("/")[2]; d = json.loads(body)
        nid[0] += 1
        m = msg(nid[0], "kyan" if self.user else "bot", d["content"], time.strftime("%H:%M", time.gmtime())); M.setdefault(c, []).append(m)
        self._send(200, m)
    def log_message(self, *a): pass
def start(port=8765):
    s = http.server.ThreadingHTTPServer(("0.0.0.0", port), H)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s

# v0.9.15.1: a stand-in for discord.com/api/v10 over plain HTTP, for the
# Discord app (shell/discord.c). Put on the installed disk's root:
#   DISCORD.CFG:  token=testtoken (a bot) or token=usertoken (an account)
#                 api=http://10.0.2.2:8765/api/v10
# and boot with -nic user,model=e1000. Requests go to /tmp/discord_mock.log.
if __name__ == "__main__":
    start(); print("discord mock on :8765")
    while True: time.sleep(60)
