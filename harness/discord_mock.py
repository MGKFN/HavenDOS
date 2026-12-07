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
        super().append(x); open(_os.environ.get("MOCK_LOG","/tmp/discord_mock.log") if False else "/tmp/discord_mock.log","a").write(repr(x)+"\n")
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
        if self.path.endswith("/remote-auth/login"):
            self.user = 0; LOG.append(("POST", self.path, self.headers.get("Authorization"), self.headers.get("User-Agent")))
        elif not self._auth(): return
        n = int(self.headers.get("Content-Length", 0)); body = self.rfile.read(n)
        LOG.append(("BODY", body.decode(errors="replace")))
        p = self.path.replace("/api/v10", "")
        if p == "/users/@me/remote-auth/login":
            ok = json.loads(body).get("ticket") == "TICKET123" and RA["pub"] is not None
            return self._send(200, {"encrypted_token": ra_encrypt(b"usertoken")} if ok else {"message": "bad ticket"})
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

# ── v0.9.15.2: the remote-auth (QR login) gateway, ws://:8766/?v=2 ─────
# Plays Discord's part: hello, nonce check, fingerprint, then -- as if a
# phone scanned and approved -- pending_ticket and pending_login a few
# seconds apart. POST /users/@me/remote-auth/login answers with
# "usertoken" encrypted for the key the client sent.
import asyncio, base64, hashlib, os as _os
RA = {"pub": None, "events": []}
def _oaep():
    from cryptography.hazmat.primitives.asymmetric import padding
    from cryptography.hazmat.primitives import hashes
    return padding.OAEP(mgf=padding.MGF1(hashes.SHA256()), algorithm=hashes.SHA256(), label=None)
def ra_encrypt(data):
    return base64.b64encode(RA["pub"].encrypt(data, _oaep())).decode()
async def _ra(ws):
    from cryptography.hazmat.primitives.serialization import load_der_public_key
    origin = ws.request.headers.get("Origin")
    RA["events"].append(("origin", origin)); LOG.append(("RA origin", origin))
    if origin != "https://discord.com":
        await ws.close(4002); return
    await ws.send(json.dumps({"op": "hello", "heartbeat_interval": 41250, "timeout_ms": 120000}))
    nonce = _os.urandom(32)
    async for raw in ws:
        m = json.loads(raw); LOG.append(("RA <-", m.get("op")))
        if m["op"] == "init":
            der = base64.b64decode(m["encoded_public_key"])
            RA["pub"] = load_der_public_key(der)
            RA["fp"] = base64.urlsafe_b64encode(hashlib.sha256(der).digest()).decode().rstrip("=")
            await ws.send(json.dumps({"op": "nonce_proof", "encrypted_nonce": ra_encrypt(nonce)}))
        elif m["op"] == "nonce_proof":
            ok = m.get("nonce") == base64.urlsafe_b64encode(nonce).decode().rstrip("=")
            LOG.append(("RA nonce ok", ok))
            if not ok: await ws.close(4002); return
            await ws.send(json.dumps({"op": "pending_remote_init", "fingerprint": RA["fp"]}))
            async def phone():
                await asyncio.sleep(float(_os.environ.get("RA_SCAN_S", "6")))
                await ws.send(json.dumps({"op": "pending_ticket", "encrypted_user_payload": ra_encrypt(b"5:0:0:Kyan")}))
                await asyncio.sleep(float(_os.environ.get("RA_OK_S", "5")))
                await ws.send(json.dumps({"op": "pending_login", "ticket": "TICKET123"}))
            asyncio.ensure_future(phone())
        elif m["op"] == "heartbeat":
            await ws.send(json.dumps({"op": "heartbeat_ack"}))
def start_ra(port=8766):
    import websockets.asyncio.server as _wss
    def run():
        async def main():
            async with _wss.serve(_ra, "0.0.0.0", port):
                await asyncio.Future()
        asyncio.run(main())
    threading.Thread(target=run, daemon=True).start()

# v0.9.15.1: a stand-in for discord.com/api/v10 over plain HTTP, for the
# Discord app (shell/discord.c). Put on the installed disk's root:
#   DISCORD.CFG:  token=testtoken (a bot) or token=usertoken (an account)
#                 api=http://10.0.2.2:8765/api/v10
# and boot with -nic user,model=e1000. Requests go to /tmp/discord_mock.log.
if __name__ == "__main__":
    start(); start_ra(); print("discord mock on :8765, remote auth on :8766")
    while True: time.sleep(60)
