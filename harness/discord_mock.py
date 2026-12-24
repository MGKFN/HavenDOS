import json, http.server, threading, sys, time
TOKEN = "Bot testtoken"
G = [{"id": "100", "name": "Tech Haven Studios", "icon": "ths01"}, {"id": "200", "name": "MGKFN Gaming", "icon": "mg01"}]
# v0.9.15.4: enough servers that the rail has to scroll, half with icons
G += [{"id": str(300 + i), "name": "Server %d" % (i + 3), "icon": ("ic%02d" % i) if i % 2 == 0 else None} for i in range(22)]
CH = {"100": [
    {"id": "10", "type": 4, "name": "Text Channels", "position": 0},
    {"id": "11", "type": 0, "name": "general", "position": 0, "parent_id": "10"},
    {"id": "12", "type": 0, "name": "havendos", "position": 1, "parent_id": "10"},
    {"id": "13", "type": 2, "name": "Voice", "position": 2, "parent_id": "10"},
    {"id": "14", "type": 0, "name": "announcements", "position": 0}] +
    # v0.9.15.4: and enough channels that the list has to scroll
    [{"id": str(40 + i), "type": 0, "name": "channel-%02d" % i, "position": 3 + i, "parent_id": "10"} for i in range(24)],
    "200": [{"id": "21", "type": 0, "name": "clips", "position": 0}]}
U = {"kyan": {"id": "5", "username": "kyan", "global_name": "Kyan", "avatar": "avkyan"},
     "bot": {"id": "1", "username": "HavenDOS", "global_name": None},
     "sam": {"id": "6", "username": "sam_dev", "global_name": "Sam", "avatar": "avsam"},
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
            msg(905, "kyan", "next up: a Discord client... wait", "16:52"),
            # v0.9.15.4: a picture (Discord gives its real size; the client asks for a smaller PNG)
            msg(906, "kyan", "the new desktop", "16:53", attachments=[{"id": "9061", "filename": "desktop.png",
                "content_type": "image/png", "width": 1280, "height": 800, "size": 1,
                "url": "https://cdn.example/attachments/12/9061/desktop.png",
                "proxy_url": "http://10.0.2.2:8765/attachments/12/9061/desktop.png?ex=1&is=2&hm=abc"}]),
            msg(907, "kyan", "", "16:54", attachments=[{"id": "9071", "filename": "photo.jpg",
                "content_type": "image/jpeg", "width": 600, "height": 900, "size": 1,
                "proxy_url": "http://10.0.2.2:8765/attachments/12/9071/photo.jpg"}])],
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
    def _png(self):
        """v0.9.15.4: the CDN and media proxy -- a PNG of the size asked for"""
        import io, urllib.parse
        from PIL import Image, ImageDraw
        u = urllib.parse.urlparse(self.path); q = urllib.parse.parse_qs(u.query)
        LOG.append(("IMG", self.path))
        if u.path.startswith("/attachments/") and q.get("format", [""])[0] != "png":
            return self._send(415, {"message": "this client only reads png"})
        sz = int(q.get("size", ["0"])[0]) or 0
        w = int(q.get("width", [sz or 64])[0]); h = int(q.get("height", [sz or 64])[0])
        seed = sum(u.path.encode()) % 360
        im = Image.new("RGB", (w, h))
        d = ImageDraw.Draw(im)
        import colorsys
        for y in range(h):
            r, g, b = colorsys.hsv_to_rgb(((seed + y * 60 / max(h, 1)) % 360) / 360, 0.6, 0.85)
            d.line([(0, y), (w, y)], fill=(int(r * 255), int(g * 255), int(b * 255)))
        d.ellipse([w // 4, h // 4, w * 3 // 4, h * 3 // 4], outline=(255, 255, 255), width=max(2, w // 24))
        d.text((6, 6), u.path.split("/")[-1][:12], fill=(255, 255, 255))
        bio = io.BytesIO(); im.save(bio, "PNG"); b = bio.getvalue()
        self.send_response(200); self.send_header("Content-Type", "image/png")
        self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        if self.path.startswith(("/icons/", "/avatars/", "/attachments/")): return self._png()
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
        if p == "/auth/logout": return self._send(204, {})
        if p == "/users/@me/remote-auth/login":
            ok = json.loads(body).get("ticket") == "TICKET123" and RA["pub"] is not None
            return self._send(200, {"encrypted_token": ra_encrypt(b"usertoken")} if ok else {"message": "bad ticket"})
        if p == "/users/@me/channels":
            rid = json.loads(body)["recipient_id"]
            for d in DMS:
                if d["recipients"][0]["id"] == rid: return self._send(200, d)
            d = {"id": "77" + rid, "type": 1, "last_message_id": None, "recipients": [{"id": rid, "username": "mila", "global_name": "Mila"}]}
            DMS.append(d); return self._send(200, d)
        if not p.endswith("/messages"): return self._send(200, {})      # typing, read marks
        c = p.split("/")[2]; d = json.loads(body)
        nid[0] += 1
        m = msg(nid[0], "kyan" if self.user else "bot", d["content"], time.strftime("%H:%M", time.gmtime())); M.setdefault(c, []).append(m)
        self._send(200, m)
        try: gw_post_hook(m, c)
        except NameError: pass
    def log_message(self, *a): pass
def _tls_ctx():
    """v0.9.15.3: MOCK_TLS=<dir> (https_0912.py --make-certs, /tmp/hd_https)
    serves REST as https:// and the gateway as wss:// with <dir>/good.pem,
    for an ISO built to trust <dir>/ca.pem -- two TLS connections at once,
    as on discord.com."""
    d = _os.environ.get("MOCK_TLS")
    if not d: return None
    import ssl
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    c.load_cert_chain(d + "/good.pem", d + "/good.key")
    return c
def start(port=8765):
    s = http.server.ThreadingHTTPServer(("0.0.0.0", port), H)
    if _tls_ctx(): s.socket = _tls_ctx().wrap_socket(s.socket, server_side=True)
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


# ── v0.9.15.3: the gateway, ws://:8767/?v=10&encoding=json ──────────────
# Plays Discord's gateway: HELLO, IDENTIFY -> READY (with friends'
# presences), heartbeats answered, then a script of what other people do:
# Sam types and posts in #havendos, edits and deletes, mentions Kyan in
# #general, DMs him, goes Do Not Disturb -- then op 7 RECONNECT, which the
# client must answer with RESUME (and get what it missed replayed). A
# message POSTed over REST comes back as MESSAGE_CREATE too, as on Discord.
# GW_HB_MS (heartbeat interval) and GW_STEP_S (seconds between script
# steps) tune it. Everything is logged to LOG as ("GW ...", ...).
GW = {"conns": set(), "sent": [], "seq": 0, "sess": "sess-9153", "reconnected": False, "script": False}
def _gw_ev(t, d):
    GW["seq"] += 1
    ev = {"op": 0, "t": t, "s": GW["seq"], "d": d}
    GW["sent"].append(ev)
    return ev
async def _gw_bcast(t, d):
    ev = _gw_ev(t, d)
    LOG.append(("GW ->", t, ev["s"]))
    for c in list(GW["conns"]):
        try: await c.send(json.dumps(ev))
        except Exception: pass
def gw_post_hook(m, channel):
    """REST created a message: the gateway tells everyone, as Discord does."""
    d = dict(m); d["channel_id"] = channel
    if channel in ("11", "12", "14"): d["guild_id"] = "100"
    loop = GW.get("loop")
    if loop: asyncio.run_coroutine_threadsafe(_gw_bcast("MESSAGE_CREATE", d), loop)
async def _gw_script():
    step = float(_os.environ.get("GW_STEP_S", "4"))
    await asyncio.sleep(float(_os.environ.get("GW_START_S", "8")))
    sam = U["sam"]
    await _gw_bcast("TYPING_START", {"channel_id": "12", "guild_id": "100", "user_id": "6",
                                     "timestamp": int(time.time()), "member": {"user": sam, "nick": None}})
    await asyncio.sleep(step)
    m = msg(1201, "sam", "this one came over the gateway, no refresh!", time.strftime("%H:%M", time.gmtime()))
    m.update(channel_id="12", guild_id="100"); M["12"].append(m)
    await _gw_bcast("MESSAGE_CREATE", m)
    await asyncio.sleep(step)
    await _gw_bcast("MESSAGE_UPDATE", {"id": "904", "channel_id": "12", "guild_id": "100",
                                       "content": "Aurora is the one (edited live)", "author": sam,
                                       "edited_timestamp": "2026-12-08T15:00:00+00:00", "mentions": []})
    await _gw_bcast("MESSAGE_DELETE", {"id": "902", "channel_id": "12", "guild_id": "100"})
    await asyncio.sleep(step)
    m = msg(1202, "sam", "<@5> look at #general", "15:01", mentions=[U["kyan"]])
    m.update(channel_id="11", guild_id="100"); M["11"].append(m)
    await _gw_bcast("MESSAGE_CREATE", m)
    m = msg(1203, "sam", "psst, a DM for you", "15:02")
    m.update(channel_id="31"); M["31"].append(m)
    await _gw_bcast("MESSAGE_CREATE", m)
    m = msg(1204, "mila", "clips are up", "15:02")
    m.update(channel_id="21", guild_id="200"); M["21"].append(m)
    await _gw_bcast("MESSAGE_CREATE", m)
    await _gw_bcast("PRESENCE_UPDATE", {"user": {"id": "6"}, "status": "dnd", "guild_id": "100"})
    await asyncio.sleep(step)
    if _os.environ.get("GW_RECONNECT", "1") == "1":
        GW["reconnected"] = True
        LOG.append(("GW ->", "op7 RECONNECT"))
        for c in list(GW["conns"]):
            await c.send(json.dumps({"op": 7, "d": None}))
        await asyncio.sleep(1.0)
        # what happens while it is away is replayed on RESUME
        m = msg(1205, "sam", "sent while you were reconnecting", "15:03")
        m.update(channel_id="12", guild_id="100"); M["12"].append(m)
        await _gw_bcast("MESSAGE_CREATE", m)
async def _gw(ws):
    GW["conns"].add(ws)
    LOG.append(("GW open", ws.request.path))
    hb = int(_os.environ.get("GW_HB_MS", "41250"))
    await ws.send(json.dumps({"op": 10, "d": {"heartbeat_interval": hb}}))
    try:
        async for raw in ws:
            m = json.loads(raw); op = m.get("op"); d = m.get("d")
            if GW.get("reject") and op == 2:
                LOG.append(("GW <-", "IDENTIFY refused")); await ws.close(4004, "Authentication failed"); return
            if op == 1:
                LOG.append(("GW <-", "heartbeat", d))
                await ws.send(json.dumps({"op": 11}))
            elif op == 2:
                tok = d.get("token")
                LOG.append(("GW <-", "IDENTIFY", tok, d.get("intents"), json.dumps(d.get("properties"))))
                if tok not in ("usertoken", TOKEN):
                    await ws.close(4004, "Authentication failed"); return
                user = U["kyan"] if tok == "usertoken" else U["bot"]
                ready = {"v": 10, "user": user, "session_id": GW["sess"],
                         "resume_gateway_url": ("wss" if _tls_ctx() else "ws") + "://10.0.2.2:8767", "guilds": [],
                         "presences": [{"user": {"id": "6"}, "status": "online"},
                                       {"user": {"id": "7"}, "status": "idle"}]}
                ready.update(GW.get("ready", {}))          # harness/discord_mock2.py: read marks, voice, mutes
                await ws.send(json.dumps(_gw_ev("READY", ready)))
                if not GW["script"]:
                    GW["script"] = True; asyncio.ensure_future(_gw_script())
            elif op == 6:
                LOG.append(("GW <-", "RESUME", d.get("session_id"), d.get("seq")))
                if GW.get("reject"):
                    await ws.close(4004, "Authentication failed"); return
                if d.get("session_id") != GW["sess"]:
                    await ws.send(json.dumps({"op": 9, "d": False})); continue
                for ev in GW["sent"]:
                    if ev["s"] > d.get("seq", 0) and ev["t"] != "READY":
                        await ws.send(json.dumps(ev))
                await ws.send(json.dumps(_gw_ev("RESUMED", {})))
            else:
                LOG.append(("GW <-", "op", op))
    finally:
        GW["conns"].discard(ws)
        LOG.append(("GW closed", ws.close_code))
def gw_send_all(obj):
    """From another thread (the harness): a raw op to every connection."""
    async def go():
        for c in list(GW["conns"]): await c.send(json.dumps(obj))
    asyncio.run_coroutine_threadsafe(go(), GW["loop"]).result(5)
def start_gw(port=8767):
    import websockets.asyncio.server as _wss
    def run():
        async def main():
            GW["loop"] = asyncio.get_running_loop()
            async with _wss.serve(_gw, "0.0.0.0", port, ssl=_tls_ctx()):
                await asyncio.Future()
        asyncio.run(main())
    threading.Thread(target=run, daemon=True).start()

# v0.9.15.1: a stand-in for discord.com/api/v10 over plain HTTP, for the
# Discord app (shell/discord.c). Put on the installed disk's root:
#   DISCORD.CFG:  token=testtoken (a bot) or token=usertoken (an account)
#                 api=http://10.0.2.2:8765/api/v10
#                 gw=ws://10.0.2.2:8767/?v=10&encoding=json   (v0.9.15.3)
# and boot with -nic user,model=e1000. Requests go to /tmp/discord_mock.log.
if __name__ == "__main__":
    start(); start_ra(); start_gw(); print("discord mock on :8765, remote auth on :8766, gateway on :8767")
    while True: time.sleep(60)
