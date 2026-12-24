#!/usr/bin/env python3
"""discord_mock2.py -- v0.9.20.4: discord_mock.py with everything the app
does since then: replies, reactions, edits, deletes, pins, search, threads
and a forum, older messages, link previews, stickers, a poll, a server's
own emoji, files up (multipart) and down, read marks, hidden and muted
channels, who is in voice, profiles and friend requests.

    import discord_mock2 as D2; D2.start_all()

The state is D2.M (messages by channel), D2.POSTS (what was sent) and the
log of discord_mock.py. No Discord server is asked anything."""
import json
import os
import re
import sys
import time
import urllib.parse
from email.parser import BytesParser
from email.policy import HTTP

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import discord_mock as DM                           # noqa: E402

U = DM.U
U["ada"] = {"id": "9", "username": "ada", "global_name": "Ada", "avatar": "avada"}
U["helper"] = {"id": "8", "username": "helper", "global_name": "Helper", "bot": True}
BASE = "http://10.0.2.2:8765"
VIEW, SEND, REACT, ATTACH = 1 << 10, 1 << 11, 1 << 6, 1 << 15
EPOCH = 1420070400000


def sid(t):                                         # a Discord id made at unix time t
    return str((int(t * 1000) - EPOCH) << 22)


NOW = int(time.time())
_n = [0]


def msg(who, text, ago, **kw):
    """ago: seconds before now"""
    _n[0] += 1
    t = NOW - ago
    d = {"id": str(int(sid(t)) + _n[0]), "type": 0, "content": text, "author": U[who],
         "timestamp": time.strftime("%Y-%m-%dT%H:%M:%S.000000+00:00", time.gmtime(t)),
         "edited_timestamp": None, "mentions": [], "mention_everyone": False, "pinned": False,
         "attachments": [], "embeds": []}
    d.update(kw)
    return d


DAY = 86400
GEN = [msg("sam" if i % 3 else "ada", "older message number %d" % i, 9 * DAY - i * 600) for i in range(120)]
_plan = msg("ada", "**Release plan** for tomorrow:\n1. build both kernels\n2. test the *new* Discord\n3. ~~sleep~~ publish\n"
            "> no rush, it is a holiday\n`make x64` does the rest, see https://havendos.example/plan", 2 * DAY, pinned=True)
_code = msg("sam", "found it:\n```c\nif (n < 0)\n    return -1;   /* was: n == 0 */\n```\n:tada: is \U0001F389 and ||the bug was mine||", 2 * DAY - 100)
_reply = msg("ada", "perfect, thank you \U0001F44D", 2 * DAY - 200, type=19,
             message_reference={"message_id": _code["id"]}, referenced_message=_code)
_react = msg("sam", "who tests on a real laptop? <@5> maybe <#12>", 3600, mentions=[U["kyan"]], reactions=[
    {"emoji": {"id": None, "name": "\U0001F44D"}, "count": 3, "me": False},
    {"emoji": {"id": None, "name": "❤️"}, "count": 1, "me": True},
    {"emoji": {"id": "5550", "name": "haven"}, "count": 2, "me": False}])
_embed = msg("helper", "https://news.example/havendos", 3000, embeds=[{
    "type": "article", "title": "HavenDOS gets a real Discord", "url": "https://news.example/havendos", "color": 0x3498DB,
    "description": "Replies, reactions, files and *every* emoji, on a home-made system.", "provider": {"name": "Example News"},
    "thumbnail": {"url": BASE + "/attachments/e/1/n.png", "proxy_url": BASE + "/attachments/e/1/n.png", "width": 640, "height": 320}}])
_poll = msg("ada", "", 2500, poll={"question": {"text": "Which game next?"}, "answers": [
    {"answer_id": 1, "poll_media": {"text": "ClassiCube"}}, {"answer_id": 2, "poll_media": {"text": "Quake"}}],
    "results": {"is_finalized": False, "answer_counts": [{"id": 1, "count": 4, "me_voted": False}, {"id": 2, "count": 2, "me_voted": False}]}})
_files = msg("sam", "the log and a sticker <:haven:5550>", 2000, attachments=[
    {"id": "1", "filename": "boot-log.txt", "content_type": "text/plain; charset=utf-8", "size": 5210,
     "url": BASE + "/files/boot-log.txt", "proxy_url": BASE + "/files/boot-log.txt"}],
    sticker_items=[{"id": "4440", "name": "Wave", "format_type": 1}])
_mine = msg("kyan", "I will test it tonight", 1500)
_thr = msg("ada", "Let's collect ideas for 0.9.21", 1000)
_thr["thread"] = {"id": _thr["id"], "name": "Ideas for 0.9.21", "message_count": 2, "parent_id": "11", "type": 11,
                  "last_message_id": sid(NOW - 500), "thread_metadata": {"archived": False}}
M = {"11": GEN + [_plan, _code, _reply, _react, _embed, _poll, _files, _mine, _thr],
     "12": [msg("sam", "the other channel", 900)], "13": [msg("ada", "voice text chat", 800)],
     _thr["id"]: [msg("ada", "a calendar that syncs", 700), msg("sam", "printing!", 500)],
     "600": [msg("sam", "My screen stays black after sleep", 5000), msg("ada", "Which laptop?", 4000)],
     "31": [msg("sam", "yo did you see the new taskbar", 1200), msg("kyan", "yeah it is smaller now", 1100)]}
THREADS = {"11": [_thr["thread"]], "16": [
    {"id": "600", "name": "Black screen after sleep", "parent_id": "16", "message_count": 2, "last_message_id": sid(NOW - 4000), "thread_metadata": {"archived": False}},
    {"id": "601", "name": "How do I install on NVMe?", "parent_id": "16", "message_count": 7, "last_message_id": sid(NOW - 9000), "thread_metadata": {"archived": False}}]}
EV = "100"
CH = [{"id": "10", "type": 4, "name": "Text Channels", "position": 0},
      {"id": "11", "type": 0, "name": "general", "position": 0, "parent_id": "10", "topic": "Everything about **HavenDOS**"},
      {"id": "12", "type": 0, "name": "havendos", "position": 1, "parent_id": "10", "last_message_id": M["12"][-1]["id"]},
      {"id": "14", "type": 5, "name": "announcements", "position": 2, "parent_id": "10", "last_message_id": sid(NOW - 60),
       "permission_overwrites": [{"id": EV, "type": 0, "allow": "0", "deny": str(SEND)}]},
      {"id": "15", "type": 0, "name": "staff-only", "position": 3, "parent_id": "10",
       "permission_overwrites": [{"id": EV, "type": 0, "allow": "0", "deny": str(VIEW)}]},
      {"id": "17", "type": 0, "name": "testers", "position": 4, "parent_id": "10", "last_message_id": sid(NOW - 90),
       "permission_overwrites": [{"id": EV, "type": 0, "allow": "0", "deny": str(VIEW)}, {"id": "7001", "type": 0, "allow": str(VIEW), "deny": "0"}]},
      {"id": "16", "type": 15, "name": "help-forum", "position": 5, "parent_id": "10"},
      {"id": "20", "type": 4, "name": "Voice Channels", "position": 1},
      {"id": "13", "type": 2, "name": "Lounge", "position": 0, "parent_id": "20"}]
ROLES = [{"id": EV, "name": "@everyone"}, {"id": "7001", "name": "Testers"}]
EMOJI = [{"id": "5550", "name": "haven", "animated": False, "available": True}, {"id": "5551", "name": "boot", "animated": False, "available": True}]
POSTS = []                                          # (channel, content, reply to, [(file name, bytes)])
SLOW = [0]                                          # seconds an answer to a sent message takes
READY = {"users": [U["sam"], U["ada"]],
         "user_guild_settings": {"entries": [{"guild_id": "100", "muted": False, "channel_overrides": [{"channel_id": "17", "muted": True}]}]},
         "read_state": {"entries": [{"id": "12", "last_message_id": "1", "mention_count": 2}, {"id": "14", "last_message_id": "1", "mention_count": 0},
                                    {"id": "17", "last_message_id": "1", "mention_count": 0}]},
         "guilds": [{"id": "100", "channels": CH, "threads": [], "voice_states": [{"user_id": "9", "channel_id": "13"}]}],
         "private_channels": []}


def find(ch, mid):
    for m in M.get(ch, []):
        if m["id"] == mid:
            return m
    return None


def ev(t, d, ch):
    d = dict(d); d["channel_id"] = ch
    if ch != "31":
        d["guild_id"] = "100"
    loop = DM.GW.get("loop")
    if loop:
        DM.asyncio.run_coroutine_threadsafe(DM._gw_bcast(t, d), loop)


_Base = DM.H


class H(_Base):
    def _send(self, code, obj):
        if code != 204:
            return _Base._send(self, code, obj)
        self.send_response(204); self.end_headers()  # no body and no length, as Discord does
        return None

    def _json(self):
        n = int(self.headers.get("Content-Length") or 0)
        b = self.rfile.read(n)
        if "multipart" not in (self.headers.get("Content-Type") or ""):
            DM.LOG.append(("BODY", b.decode(errors="replace")))
            return json.loads(b) if b.strip() else {}, []
        msg_ = BytesParser(policy=HTTP).parsebytes(b"Content-Type: " + self.headers["Content-Type"].encode() + b"\r\n\r\n" + b)
        d, files = {}, []
        for part in msg_.iter_parts():
            name = part.get_param("name", header="content-disposition")
            if name == "payload_json":
                d = json.loads(part.get_payload(decode=True))
            else:
                files.append((part.get_filename(), part.get_payload(decode=True)))
        DM.LOG.append(("MULTIPART", json.dumps(d), [(f, len(c)) for f, c in files]))
        return d, files

    def do_GET(self):
        path = self.path.split("?")[0]
        if path.startswith(("/emojis/", "/stickers/")):
            return self._png()
        if path.startswith("/files/"):
            DM.LOG.append(("FILE", self.path))
            b = ("HavenDOS boot log line\n" * 300)[:5210].encode()
            self.send_response(200); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
            return None
        if path.startswith(("/icons/", "/avatars/", "/attachments/")):
            return self._png()
        if not self._auth():
            return None
        p = path.replace("/api/v10", ""); q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
        s = p.split("/")
        if p == "/users/@me":
            return self._send(200, U["kyan"])
        if p == "/users/@me/guilds":
            return self._send(200, [dict(g, owner=False, permissions=str(VIEW | SEND | REACT | ATTACH)) for g in DM.G[:4]])
        if p == "/users/@me/channels":
            return self._send(200, DM.DMS)
        if p == "/users/@me/relationships":
            return self._send(200, [{"id": "6", "type": 1, "user": U["sam"]}, {"id": "9", "type": 3, "user": U["ada"]}])
        if re.fullmatch(r"/users/@me/guilds/\d+/member", p):
            return self._send(200, {"user": U["kyan"], "roles": ["7001"] if s[4] == "100" else []})
        if re.fullmatch(r"/users/\d+/profile", p):
            u = next((x for x in U.values() if x["id"] == s[2]), None)
            return self._send(200, {"user": dict(u, bio="Builds **HavenDOS** things.\nAsk me about :penguin: \U0001F427"),
                                    "user_profile": {"pronouns": "they/them", "bio": "Builds **HavenDOS** things.\nAlways \U0001F427"},
                                    "mutual_guilds": [{"id": "100"}, {"id": "200"}]})
        if p == "/guilds/100/channels":
            return self._send(200, CH)
        if re.fullmatch(r"/guilds/\d+", p):
            return self._send(200, {"id": s[2], "roles": ROLES, "emojis": EMOJI if s[2] == "100" else []})
        if re.fullmatch(r"/(guilds|channels)/\d+/messages/search", p):
            w = q["content"][0].lower(); hits = []
            for c, l in M.items():
                if (c == s[2]) if s[1] == "channels" else c != "31":
                    hits += [dict(m, channel_id=c) for m in l if w in m["content"].lower()]
            hits.sort(key=lambda m: -int(m["id"]))
            return self._send(200, {"total_results": len(hits), "messages": [[m] for m in hits[:25]]})
        if re.fullmatch(r"/channels/\d+/threads/search", p):
            return self._send(200, {"threads": THREADS.get(s[2], []), "has_more": False})
        if re.fullmatch(r"/channels/\d+/messages/pins", p):
            return self._send(200, {"items": [{"pinned_at": m["timestamp"], "message": m} for m in reversed(M.get(s[2], [])) if m["pinned"]], "has_more": False})
        if re.fullmatch(r"/channels/\d+/messages", p):
            l = sorted(M.get(s[2], []), key=lambda m: int(m["id"])); n = int(q.get("limit", ["50"])[0])
            if "before" in q:
                l = [m for m in l if int(m["id"]) < int(q["before"][0])]
            if "around" in q:
                i = next((i for i, m in enumerate(l) if m["id"] == q["around"][0]), 0); l = l[max(0, i - n // 2):i + n // 2]
            return self._send(200, list(reversed(l[-n:])))
        if p.startswith("/guilds/"):
            return self._send(200, DM.CH.get(s[2], []))
        return self._send(404, {"message": "404: Not Found", "code": 0})

    def do_POST(self):
        p = self.path.split("?")[0].replace("/api/v10", ""); s = p.split("/")
        if not re.fullmatch(r"/channels/\d+/(messages|typing|messages/\d+/ack)|/read-states/ack-bulk", p):
            return _Base.do_POST(self)
        if not self._auth():
            return None
        d, files = self._json()
        if s[-1] in ("typing", "ack", "ack-bulk"):
            return self._send(204, {})
        time.sleep(SLOW[0])
        ref = (d.get("message_reference") or {}).get("message_id")
        POSTS.append((s[2], d["content"], ref, files))
        m = msg("kyan", d["content"], NOW - int(time.time()))
        if ref:
            m.update(type=19, message_reference={"message_id": ref}, referenced_message=find(s[2], ref))
        for i, (n, b) in enumerate(files):
            m["attachments"].append({"id": str(i), "filename": n, "size": len(b), "url": BASE + "/files/" + n, "proxy_url": BASE + "/files/" + n, "content_type": "text/plain"})
        M.setdefault(s[2], []).append(m)
        self._send(200, dict(m, channel_id=s[2])); ev("MESSAGE_CREATE", m, s[2])
        return None

    def do_PATCH(self):
        if not self._auth():
            return None
        d, _ = self._json(); s = self.path.replace("/api/v10", "").split("/"); m = find(s[2], s[4])
        if not m or m["author"] is not U["kyan"]:
            return self._send(403, {"message": "Cannot edit a message authored by another user"})
        m["content"] = d["content"]; m["edited_timestamp"] = "2026-12-24T18:00:00+00:00"
        self._send(200, dict(m, channel_id=s[2])); ev("MESSAGE_UPDATE", m, s[2])
        return None

    def _change(self, on):
        if not self._auth():
            return None
        self._json()
        s = self.path.split("?")[0].replace("/api/v10", "").split("/")
        if s[1] == "users" and s[3] == "relationships":
            return self._send(204, {})
        if s[3] == "messages" and s[4] == "pins":
            find(s[2], s[5])["pinned"] = on
            return self._send(204, {})
        m = find(s[2], s[4])
        if not m:
            return self._send(404, {"message": "Unknown Message"})
        if len(s) == 5 and not on:
            M[s[2]].remove(m); self._send(204, {}); ev("MESSAGE_DELETE", {"id": m["id"]}, s[2]); return None
        if s[5] == "reactions":
            e = urllib.parse.unquote(s[6]); nm, _, i = e.partition(":")
            rs = m.setdefault("reactions", [])
            r = next((r for r in rs if r["emoji"]["name"] == nm), None)
            if on and not r:
                r = {"emoji": {"id": i or None, "name": nm}, "count": 0, "me": False}; rs.append(r)
            r["count"] += 1 if on else -1; r["me"] = on
            if r["count"] <= 0:
                rs.remove(r)
            self._send(204, {})
            ev("MESSAGE_REACTION_ADD" if on else "MESSAGE_REACTION_REMOVE", {"message_id": m["id"], "user_id": "5", "emoji": {"id": i or None, "name": nm}}, s[2])
            return None
        return self._send(404, {"message": "404"})

    def do_PUT(self): return self._change(True)
    def do_DELETE(self): return self._change(False)




def start_all():
    DM.H = H
    DM.GW["ready"] = READY
    DM.GW["script"] = True                          # nobody chats by himself here
    DM.start(); DM.start_ra(); DM.start_gw()


if __name__ == "__main__":
    start_all()
    print("discord mock 2 on :8765, :8766, :8767")
    while True:
        time.sleep(60)
