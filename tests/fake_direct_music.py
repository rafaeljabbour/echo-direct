#!/usr/bin/env python3
"""Music by name in direct mode (src/hassmic/direct_music.c, mass.c) on build/hassmic-host against a stand-in of Music Assistant that keeps what plays where and
answers in the words of its 2.11.2 (seen from the real one, 2026-12-26): an album, a song of somebody else's, a kind of music with nothing in it, what is not there; which room, here
too, moved, stopped in one room only; a player that Music Assistant leaves out of a group without a word; the radio beside it; Home Assistant's tool for the same
thing not given with it; no tool while Music Assistant is away."""
import array, asyncio, json, math, os, re, signal, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from aiohttp import WSMsgType, web
from fake_direct_faults import Script, interrupted, without_dropped
from webclient import Browser, asked_of, microphone, req, wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); PORT, WEB, SS, MA = 26270, 26271, 26272, 26273
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(4800))).tobytes(); TOKEN = "T-" + "x" * 60
MP3 = open(f"{ROOT}/testdata/sine440_24k.mp3", "rb").read(); seen, script = [], Script({"content": [{"type": "text", "text": "Done."}], "stop_reason": "end_turn"})


class Web(BaseHTTPRequestHandler):                          # the AI services, Home Assistant's MCP server, a directory of stations and a station
    def log_message(self, *a): pass
    def give(self, out, kind="application/json"): self.send_response(200); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
    def do_GET(self):
        if not self.path.startswith("/live"): return self.give(json.dumps([{"stationuuid": "00000000-0000-4000-8000-000000000001", "name": "Jazz FM", "url": f"http://{self.headers['Host']}/live", "url_resolved": f"http://{self.headers['Host']}/live",
                                                                            "codec": "MP3", "bitrate": 128, "hls": 0, "lastcheckok": 1, "countrycode": "GB", "state": "", "tags": "jazz", "clickcount": 1}] if "search" in self.path else {}).encode())
        self.send_response(200); self.send_header("Content-Type", "audio/mpeg"); self.end_headers()
        try:
            while True: self.wfile.write(MP3); time.sleep(0.8)
        except OSError: pass
    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        if self.path == "/mcp":
            m = json.loads(body); t = lambda n: {"name": n, "description": n, "inputSchema": {"type": "object", "properties": {}}}
            if "id" not in m: self.send_response(202); self.send_header("Content-Length", "0"); self.end_headers(); return
            r = {"tools": [t(n) for n in HASS]} if m["method"] == "tools/list" else {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}}, "serverInfo": {"name": "ha", "version": "1"}}
            return self.give(json.dumps({"jsonrpc": "2.0", "id": m["id"], "result": r}).encode())
        if self.path.endswith("transcriptions"): return self.give(json.dumps({"text": "Do it."}).encode())
        if self.path.endswith("speech"): return self.give(SPEECH, "audio/pcm")
        seen.append(asked_of(body)); self.give(json.dumps(script("claude", seen[-1])).encode())

HASS = ["HassMediaSearchAndPlay", "HassMediaPause", "media_player__HassMediaUnpause", "media_playlists", "search_social_media",      # Home Assistant's until 2026.8, and four that do something else
        "media_player__HassMediaSearchAndPlay", "media_player__search_media", "media_player__play_media"]      # of 2026.9, and since 2026.10


class MusicAssistant:
    """Three speakers: this Echo, the living room, and one that plays with nobody (its server says yes and leaves it out)"""
    def __init__(self): self.me = ""; self.cmds = []; self.ws = None; self.on = {}; self.lead = {}; self.names = {"pl1": "Kitchen", "pl2": "Living Room", "pl3": "Old Speaker"}
    def track(self, i): t = [("So What", "Miles Davis"), ("Bohemian Rhapsody", "Queen"), ("Jóga", "Björk")][i]; return {"item_id": str(i), "provider": "library", "name": t[0], "media_type": "track", "uri": f"library://track/{i}", "available": True, "artists": [{"name": t[1]}]}
    def search(self, q, kinds):                             # as it does: the words of the name, or "artist - name"
        by, _, name = q.rpartition(" - "); fold = lambda s: s.lower().replace("ö", "o").replace("ó", "o"); has = lambda s: any(w in fold(s).split() for w in fold(name).split())
        item = lambda kind, i, name, by=None, ok=True: {"item_id": str(i), "provider": "library", "name": name, "media_type": kind, "uri": f"library://{kind}/{i}", "available": ok, **({"artists": [{"name": by}]} if by else {})}
        all_ = {"artist": [item("artist", 1, "Björk"), item("artist", 2, "Miles Davis")], "album": [item("album", 9, "Kind of Blue", "Somebody Gone", False), item("album", 1, "Kind of Blue (Legacy Edition)", "Miles Davis"), item("album", 2, "Kind of Blue", "Miles Davis"), item("album", 3, "Portrait in Jazz", "Bill Evans")],
                "track": [self.track(0), self.track(1), self.track(2)], "playlist": [item("playlist", 1, "Running"), item("playlist", 2, "Polka Party")], "genre": [item("genre", 1, "Jazz"), item("genre", 2, "Polka")]}
        assert set(kinds) <= set(all_), kinds
        return {k + "s": [x for x in v if k in kinds and has(x["name"])] for k, v in all_.items()}
    def owner(self, p): return self.lead.get(p, p)
    def player(self, p):
        o = self.owner(p); state, what = self.on.get(o, ("idle", None)); members = [p] + [k for k, v in self.lead.items() if v == p]
        return {"player_id": p, "provider": "sendspin", "type": "player", "name": self.names[p], "available": True, "enabled": True, "hide_in_ui": False, "playback_state": state, "volume_level": 40, "volume_control": "native",
                "group_members": members if len(members) > 1 else [], "synced_to": self.lead.get(p), "active_group": None, "can_group_with": [x for x in self.names if x != p], "current_media": what and {"title": what[0], "artist": what[1]},
                "output_protocols": [{"output_protocol_id": "native", "protocol_domain": "sendspin", "is_native": True}], "protocols": [{"protocol_id": self.me if p == "pl1" else p + "-client", "domain": "sendspin", "role": "native"}]}
    async def told(self):
        for p in self.names: await self.ws.send_str(json.dumps({"event": "player_updated", "object_id": p, "data": self.player(p)}))
    def free(self, p):                                      # out of its group; who led it hands it on
        if p in self.lead: del self.lead[p]; return
        rest = [k for k, v in self.lead.items() if v == p]
        for k in rest: del self.lead[k]
        for k in rest[1:]: self.lead[k] = rest[0]
        if rest: self.on[rest[0]] = self.on.get(p); self.on.pop(p, None)
    async def answer(self, cmd, a):
        q = a.get("queue_id") or a.get("player_id")
        if cmd == "players/all": return [self.player(p) for p in self.names]
        if cmd == "player_queues/get_active_queue": return {"queue_id": self.owner(q), "active": True, "display_name": self.names[self.owner(q)], "items": 1, "current_index": 0, "state": "idle", "shuffle_enabled": False, "repeat_mode": "off"}
        if cmd == "music/search": return self.search(a["search_query"], a["media_types"])
        if cmd == "player_queues/play_media":
            assert a["option"] == "replace" and self.owner(q) == q, a; _, _, kind, i = a["media"].split("/")
            if kind == "genre" and i == "2": raise Exception("There is nothing to play here.")
            t = self.track({"album": 0, "track": int(i), "genre": 0, "playlist": 1, "artist": 2}[kind]); self.on[q] = ("playing", (t["name"], t["artists"][0]["name"]))
        elif cmd == "player_queues/resume":
            if q not in self.on: raise Exception(f"The queue of {self.names[q]} is empty.")
            self.on[q] = ("playing", self.on[q][1])
        elif cmd == "player_queues/pause": self.on[q] = ("paused", self.on[q][1])
        elif cmd == "player_queues/next": self.on[q] = ("playing", ("Freddie Freeloader", "Miles Davis"))
        elif cmd == "players/cmd/ungroup": self.free(q)
        elif cmd == "players/cmd/set_members":
            for p in a.get("player_ids_to_add") or []:
                if p != "pl3": self.free(p); self.lead[p] = a["target_player"]
            for p in a.get("player_ids_to_remove") or []: self.lead.pop(p, None)
        elif cmd == "player_queues/transfer": s, t = a["source_queue_id"], a["target_queue_id"]; self.free(t); self.on[t] = self.on.pop(s); [self.lead.pop(k) for k, v in list(self.lead.items()) if v == s]
        await self.told()
    async def serve(self, request):
        ws = web.WebSocketResponse(); await ws.prepare(request); self.ws = ws
        await ws.send_str(json.dumps({"server_id": "ma", "server_version": "2.11.2", "schema_version": 133, "min_supported_schema_version": 28, "base_url": f"http://127.0.0.1:{MA}", "onboard_done": True}))
        async for m in ws:
            m = json.loads(m.data) if m.type == WSMsgType.TEXT else None
            if not m: break
            cmd, a = m["command"], m.get("args") or {}
            if cmd == "auth": assert a["token"] == TOKEN; r = {"authenticated": True, "user": {"username": "me"}}
            else:
                self.cmds.append((cmd, a))
                try: r = await self.answer(cmd, a)
                except Exception as e: await ws.send_str(json.dumps({"message_id": m["message_id"], "error_code": 999, "details": str(e)})); continue
            await ws.send_str(json.dumps({"message_id": m["message_id"], "result": r}))
        return ws


def until(pred, what, timeout=12):
    t = time.time() + timeout
    while time.time() < t:
        if (r := pred()): return r
        time.sleep(0.02)
    raise AssertionError("timeout: " + what)


def main():
    server = ThreadingHTTPServer(("127.0.0.1", 0), Web); server.daemon_threads = True; threading.Thread(target=server.serve_forever, daemon=True).start(); at = f"http://127.0.0.1:{server.server_port}"
    ma = MusicAssistant(); loop = asyncio.new_event_loop(); threading.Thread(target=loop.run_forever, daemon=True).start(); site = []
    async def up(): app = web.Application(); app.router.add_get("/ws", ma.serve); run = web.AppRunner(app, shutdown_timeout=0.1); await run.setup(); await web.TCPSite(run, "127.0.0.1", MA).start(); site[:] = [run]
    now = lambda c: asyncio.run_coroutine_threadsafe(c, loop).result(10); now(up())
    d = tempfile.mkdtemp(); f = lambda n: os.path.join(d, n); open(f("config"), "w").write("even_volume=off\nwake_sound=off\nweb_password=\n")
    json.dump({"listen": {"url": at + "/stt", "key": "K"}, "speak": {"url": at + "/tts", "key": "K"}, "connections": [{"title": "Home", "url": at + "/mcp", "key": "T-ha"}],
               "routes": [{"title": "Haiku", "names": [], "api": "anthropic", "url": at + "/claude", "key": "K", "model": "claude-haiku-5-5"}]}, open(f("direct.json"), "w"))
    voice = array.array("h", (int(9000 * math.sin(i * 0.15) * (0.6 + 0.4 * math.sin(i * 0.002))) if i < 18000 else 0 for i in range(38000))); open(f("cap"), "wb").write(microphone(voice)); open(f("adopted"), "w").close()
    env = dict(os.environ, HASSMIC_STATE=d, HASSMIC_PLAY=f("play"), HASSMIC_CAP=f("cap"), HASSMIC_MUSIC=f("music"), HASSMIC_RADIO_MUSIC=f("radio"), HASSMIC_RADIO_DIRECTORY=at, HASSMIC_LOG_TOPICS="all")
    p = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(PORT), "-n", "Kitchen", "-B", "-W", str(WEB), "-z", str(SS)], env=env, stderr=open(f("log"), "a"), start_new_session=True)
    text = lambda: open(f("log"), errors="replace").read()

    def tool(name="play_music", **args):                    # the AI uses it: what it is told
        seen.clear(); ma.cmds.clear(); script[:] = [{"content": [{"type": "tool_use", "id": "t1", "name": name, "input": args}], "stop_reason": "tool_use"}]
        since = len(text()); answers = lambda: [r for r in without_dropped(list(seen), text()[since:]) if not interrupted(r)][1:]       # the requests after its first, of the question that counts
        p.send_signal(signal.SIGUSR1); two = until(answers, f"the answer of {args}", 25); time.sleep(0.6); two = answers() or two
        return json.loads(two[0]["messages"][-1]["content"][0]["content"])
    names = lambda: [t["name"] for t in seen[0]["tools"]]
    def is_(a, want): assert a == want, (a, want)
    try:
        wait_port(PORT, WEB, SS); ma.me = until(lambda: re.search(r"sendspin: player (\S+) on", text()), "Sendspin").group(1); b = Browser(WEB); assert b.login_with_button(p), "no login"
        until(lambda: any(c["up"] for c in json.loads(b.call("GET", "/api/direct")[2])["connections"]), "Home Assistant's tools")
        assert "error" in tool("music", do="next"); assert "play_music" not in names() and "home__HassMediaSearchAndPlay" in names(), names()
        assert req(WEB, "POST", "/api/mass", b"x -")[0] == 401; assert "mass" in b.state(), "the page knows nothing of Music Assistant"
        st = b.call("POST", "/api/mass", lambda c: f"{f'http://127.0.0.1:{MA}'.encode().hex()} {b.seal(c, TOKEN.encode() + bytes(64 - len(TOKEN) % 64)).hex()}".encode()); assert st[0] == 200, st
        until(lambda: b.state()["mass"]["state"] == "up" and b.state()["mass"]["self"], "connected, and its own player found")
        print("ok   no tool before Music Assistant is connected (Home Assistant's is there); connected on the settings page, without a screen")

        is_(tool(do="play", search="Kind of Blue", artist="Miles Davis", kind="album"), {"playing": "Kind of Blue", "by": "Miles Davis", "kind": "album", "rooms": ["Kitchen"]})
        assert "play_music" in names() and [n for n in names() if n.startswith("home__")] == ["home__HassMediaPause", "home__media_player__HassMediaUnpause", "home__media_playlists", "home__search_social_media"], names()
        t = next(t for t in seen[0]["tools"] if t["name"] == "play_music"); is_(t["input_schema"]["properties"]["room"]["enum"], ["Kitchen", "Living Room", "Old Speaker"])
        assert [a["media"] for c, a in ma.cmds if c.endswith("play_media")] == ["library://album/2"], ma.cmds
        print("ok   an album by its name: the one of that name that can be played; Home Assistant's own search is not given beside it, by none of the names it has had")
        is_(tool("music", do="now"), {"playing": "So What · Miles Davis"}); is_(tool(do="now"), {"here": "So What · Miles Davis", "playing": [{"what": "So What · Miles Davis", "rooms": ["Kitchen"]}]})
        is_(tool(do="add_room", room="Living Room"), {"done": True, "rooms": ["Kitchen", "Living Room"]}); assert ("players/cmd/set_members", {"target_player": "pl1", "player_ids_to_add": ["pl2"]}) in ma.cmds, ma.cmds
        assert "did not let" in tool(do="add_room", room="Old Speaker")["error"]; is_(ma.lead, {"pl2": "pl1"})
        print("ok   heard in another room too; a speaker that is left out of the group is told of")
        is_(tool(do="next", room="Living Room"), {"done": True}); assert ("player_queues/next", {"queue_id": "pl1"}) in ma.cmds; is_(tool(do="stop", room="Living Room"), {"done": True}); assert not ma.lead and ma.on["pl1"][0] == "playing", (ma.lead, ma.on)
        is_(tool(do="move", room="Living Room"), {"done": True, "rooms": ["Living Room"]}); is_(set(ma.on), {"pl2"}); is_(tool(do="add_room"), {"done": True, "rooms": ["Kitchen", "Living Room"]}); is_(tool(do="move"), {"done": True, "rooms": ["Kitchen"]})
        assert not ma.lead and set(ma.on) == {"pl1"}, (ma.lead, ma.on); assert "plays there already" in tool(do="move")["error"]
        print("ok   stopped in one room, the other plays on; moved there and back")

        is_(tool(do="play", search="Running", kind="album"), {"playing": "Running", "kind": "playlist", "exactly_that": False, "rooms": ["Kitchen"]}); is_(tool(do="play", search="Portrait in Jazz"), {"playing": "Portrait in Jazz", "by": "Bill Evans", "kind": "album", "rooms": ["Kitchen"]})
        is_(tool(do="play", search="Bjork", kind="artist"), {"playing": "Björk", "kind": "artist", "rooms": ["Kitchen"]}); is_(tool(do="play", search="polka", kind="genre"), {"playing": "Polka Party", "kind": "playlist", "exactly_that": False, "rooms": ["Kitchen"]})
        is_(tool(do="play", search="Bohemian Rhapsody", artist="Pink Floyd", kind="song"), {"playing": "Bohemian Rhapsody", "by": "Queen", "kind": "song", "exactly_that": False, "rooms": ["Kitchen"]})
        print("ok   another kind than was asked for, somebody else's song, a name without its accent, an empty kind of music: what fits best, and said so")
        was = dict(ma.on)
        assert "nothing of that name" in tool(do="play", search="xyzzy")["error"]; assert "is empty" in tool(do="play", room="Living Room")["error"] and "no speaker of that name" in tool(do="play", search="Running", room="Attic")["error"] and "error" in tool(do="dance"); is_(ma.on, was)
        is_(tool(do="play", search="So What", kind="song", room="living room"), {"playing": "So What", "by": "Miles Davis", "kind": "song", "rooms": ["Living Room"]}); is_(ma.on["pl1"], was["pl1"]); is_(tool(do="stop", room="Living Room"), {"done": True})
        is_(tool(do="play", room="Living Room"), {"goes_on": "So What · Miles Davis", "rooms": ["Living Room"]})
        print("ok   nothing of that name, nothing to go on with, no such room: said so, and what plays is left alone")

        a = tool("radio", action="play", search="jazz", kind="genre"); assert a["station"] == "Jazz FM", a; is_(tool(do="now")["here"], "Jazz FM"); is_(tool("music", do="now")["station"], "Jazz FM"); is_(tool(do="stop"), {"done": True}); assert "no radio plays" in tool("radio", action="stop")["error"]
        print("ok   the radio beside it: \"what is this\" and \"stop\" are of what plays here")
        now(site[0].cleanup()); until(lambda: b.state()["mass"]["state"] != "up", "it is gone"); tool("music", do="next"); assert "play_music" not in names() and "home__HassMediaSearchAndPlay" in names(), names()
        now(up()); until(lambda: b.state()["mass"]["state"] == "up" and b.state()["mass"]["self"], "it is back", 40); tool("music", do="next"); assert "play_music" in names()
        print("ok   Music Assistant away: its tool goes, and comes back with it"); assert TOKEN not in text(), "the token in the log"
        print("PASS")
    except BaseException: print("\n".join(text().splitlines()[-40:]), file=sys.stderr); print(ma.cmds[-6:], ma.on, ma.lead, file=sys.stderr); raise
    finally: p.kill()


if __name__ == "__main__": main()
