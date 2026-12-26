#!/usr/bin/env python3
"""Internet radio in direct mode (src/hassmic/direct_radio.c) on build/hassmic-host against a stand-in of the directory
(Radio Browser) and of the stations: a station found and played, stopped, ducked under a request and heard again, a drop
and the way back, a dead station and what plays instead, what cannot be played, other music, the page's side.
Its parts run side by side, an Echo each; ONLY=voice, music, trouble, refused or page: that one, ONLY=look: an Echo to look at the
page's card with, for a minute."""
import array, json, math, os, signal, struct, subprocess, sys, tempfile, threading, time, urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import Browser, req, wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PARTS = ("voice", "music", "trouble", "refused", "page", "look"); ONLY = os.environ.get("ONLY", "")
PORT = 26240 + 2 * PARTS.index(ONLY or "look"); WEB = PORT + 1
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(24000))).tobytes()     # 1 s at 24 kHz
MP3 = open(f"{ROOT}/testdata/sine440_24k.mp3", "rb").read()                 # 1 s
seen, said, script, asked, listening, cut = [], [""], {}, [], [], threading.Event()
state_of = {"flaky": 0, "directory": True}


def uid(n): return f"00000000-0000-4000-8000-{n:012d}"


def stations(at):
    s = lambda n, name, path, **k: {"stationuuid": uid(n), "name": name, "url": at + path, "url_resolved": at + path, "codec": "MP3", "bitrate": 128, "hls": 0, "lastcheckok": 1,
                                    "countrycode": "GB", "state": "", "tags": "", "clickcount": 10, **k}
    return [s(1, "CBC Radio One Toronto", "/live/cbc", countrycode="CA", state="Ontario", tags="news,talk", clickcount=300),
            s(2, "CBC Radio One Windsor", "/live/windsor", countrycode="CA", clickcount=900, tags="news"),
            s(3, "Smooth Jazz World", "/live/smooth", tags="jazz,smooth jazz", clickcount=5000),
            s(4, " JAZZ.FM91\n", "/list.pls", countrycode="CA", state="Toronto, Ontario", tags="jazz", clickcount=400),
            s(5, "Jazz Vidéo", "/live/x.m3u8", hls=1, tags="jazz", clickcount=9000),
            s(6, "Jazz in FLAC", "/live/flac", codec="FLAC", tags="jazz", clickcount=9000),
            s(7, "Dead Air", "/gone", clickcount=9000), s(8, "Dead Air Two", "/live/dead2", clickcount=10),
            s(9, "Ogg Only", "/ogg"), s(10, "Ogg Page", "/html"), s(11, "Hidden Playlist", "/hls.m3u8"),
            s(12, "Radio Çédille", "/live/titles", countrycode="FR"), s(13, "Flaky FM", "/live/flaky"), s(14, "Short Lived", "/live/short"),
            s(15, "Bad Address", "file:///etc/passwd"), s(16, "Around And Around", "/loop.m3u")]


class Web(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    def log_message(self, *a): pass

    def answer(self, code, out, kind="application/json"):
        try: self.send_response(code); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
        except OSError: pass

    def do_POST(self):                                      # the clouds, as tests/fake_direct.py has them
        body = self.rfile.read(int(self.headers["Content-Length"])); service, _, path = self.path[1:].partition("/")
        seen.append((service, path, body))
        out = b""
        if path == "audio/transcriptions": out = json.dumps({"text": said[0]}).encode()
        elif path == "messages": out = json.dumps(script["claude"].pop(0) if script.get("claude") else {"content": [{"type": "text", "text": "Here you go."}], "stop_reason": "end_turn"}).encode()
        elif path == "audio/speech": out = SPEECH
        self.answer(200, out)

    def do_GET(self):
        u = urllib.parse.urlparse(self.path); q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}; at = f"http://127.0.0.1:{self.server.server_port}"
        if u.path.startswith("/json/"):
            asked.append((u.path, q, dict(self.headers)))
            if not state_of["directory"]: return self.answer(503, b"busy")
            if u.path.startswith("/json/url/"): return self.answer(200, b'{"ok":true}')
            all_ = stations(at)
            if u.path == "/json/stations/byuuid": return self.answer(200, json.dumps([s for s in all_ if s["stationuuid"] == q["uuids"]]).encode())
            low = lambda s, f: s[f].lower()
            hit = [s for s in all_ if ("name" not in q or q["name"].lower() in low(s, "name")) and ("tag" not in q or q["tag"].lower() in low(s, "tags"))
                   and ("state" not in q or q["state"].lower() in low(s, "state")) and q.get("countrycode", s["countrycode"]) == s["countrycode"]]
            return self.answer(200, json.dumps(sorted(hit, key=lambda s: -s["clickcount"])[:int(q["limit"])]).encode())
        if u.path.endswith("/models"): return self.answer(404, b"")
        if u.path == "/list.pls": return self.answer(200, b"[playlist]\r\nNumberOfEntries=1\r\nFile1=/moved\r\nTitle1=x\r\n", "audio/x-scpls")
        if u.path == "/moved": self.send_response(302); self.send_header("Location", "/live/jazz91"); self.end_headers(); return
        if u.path == "/loop.m3u": return self.answer(200, b"#EXTM3U\n#EXTINF:-1,x\nloop.m3u\n", "audio/x-mpegurl")
        if u.path == "/hls.m3u8": return self.answer(200, b"#EXTM3U\n#EXT-X-TARGETDURATION:10\n#EXTINF:10,\na.ts\n", "application/vnd.apple.mpegurl")
        if u.path == "/html": return self.answer(200, b"<html>" + b"no radio here " * 800, "text/html")
        if u.path == "/ogg": return self.answer(200, b"OggS" + bytes(20000), "application/ogg")
        if u.path in ("/gone", "/live/dead2") : return self.answer(404, b"")
        self.stream(u.path[6:])

    def stream(self, name):                                 # real time, a second and a half ahead, as a station sends
        if name == "flaky":
            state_of["flaky"] += 1
            if state_of["flaky"] in (2, 3): return self.answer(503, b"")
        if name == "short" and any(x == "short" for x in listening + ["short"] * state_of.get("short", 0)): return self.answer(503, b"")
        if name == "short": state_of["short"] = 1
        titles = name == "titles"; listening.append(name)
        try:
            if titles: self.wfile.write(b"ICY 200 OK\r\nicy-name:x\r\nicy-metaint:1000\r\nContent-Type:audio/mpeg\r\n\r\n")
            else: self.send_response(200); self.send_header("Content-Type", "audio/mpeg"); self.end_headers()
            t, sent, since = time.time(), 0, 0
            while not (cut.is_set() and name in ("flaky", "short")):
                if sent > (time.time() - t + 1.5) * len(MP3): time.sleep(0.02); continue
                piece = MP3[sent % len(MP3):][:500]; sent += len(piece)
                if titles:                                  # every 1000 bytes a length and so much text, which would be a click if it were played
                    out = b""
                    for i in range(len(piece)):
                        out += piece[i:i + 1]; since += 1
                        if since == 1000: since = 0; m = b"StreamTitle='\xff\xfb\x90 noise';".ljust(48, b"\0"); out += bytes([3]) + m
                    piece = out
                self.wfile.write(piece)
        except OSError: pass
        finally: listening.remove(name)


def until(pred, what, timeout=10):
    t = time.time() + timeout
    while time.time() < t:
        r = pred()
        if r: return r
        time.sleep(0.02)
    raise AssertionError(f"timeout: {what}; playing: {listening}; asked: {[a[:2] for a in asked]}")


class Echo:
    def __init__(self, at):
        self.dir = tempfile.mkdtemp(); self.f = lambda n: os.path.join(self.dir, n); self.at = at
        with open(self.f("config"), "w") as f: f.write("even_volume=off\nwake_sound=off\nmusic_duck=16\nweb_password=\n")
        conf = {"listen": {"url": at + "/stt", "key": "K-stt"}, "speak": {"url": at + "/tts", "key": "K-tts"}, "place": "Toronto, Canada", "zone": "America/Toronto",
                "routes": [{"title": "Haiku", "names": [], "api": "anthropic", "url": at + "/claude", "key": "K-claude", "model": "claude-haiku-5-5"}]}
        with open(self.f("direct.json"), "w") as f: json.dump(conf, f)
        with open(self.f("clock-from"), "w") as f: f.write("ha")
        tab = b"CA\t+4339-07923\tAmerica/Toronto\tEastern\nDE\t+5230+01322\tEurope/Berlin\n"      # bionic's file, its country list alone
        with open(self.f("tzdata"), "wb") as f: f.write(b"tzdata2025a\0" + struct.pack(">III", 24, 24, 24) + tab)
        voice = array.array("h", (int(9000 * math.sin(i * 0.15) * (0.6 + 0.4 * math.sin(i * 0.002))) if i < 18000 else 0 for i in range(38000)))      # somebody speaks, 1.1 s, and so long not
        with open(self.f("cap"), "wb") as f: f.write(voice.tobytes())
        open(self.f("other"), "w").close(); self.run()

    def run(self):
        env = dict(os.environ, HASSMIC_STATE=self.dir, HASSMIC_PLAY=self.f("play"), HASSMIC_CAP=self.f("cap"), HASSMIC_CLOCK_FROM=self.f("clock-from"), HASSMIC_RADIO_MUSIC=self.f("radio"),
                   HASSMIC_RADIO_DIRECTORY=f"http://127.0.0.1:9,{self.at}", HASSMIC_RADIO_BACKOFF_MS="60", HASSMIC_FAKE_SOURCE=self.f("other"), HASSMIC_TZDATA=self.f("tzdata"), HASSMIC_LOG_TOPICS="all")
        self.p = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(PORT), "-n", "Test Echo", "-B", "-W", str(WEB), "-z", "0"], env=env, stderr=open(self.f("log"), "a"), start_new_session=True)
        wait_port(PORT, secs=20); time.sleep(0.3)

    def text(self): return open(self.f("log")).read()
    def heard(self): return os.path.getsize(self.f("radio")) if os.path.exists(self.f("radio")) else 0
    def level(self, secs=0.3):                              # of the last so many seconds that were written (24 kHz stereo)
        d = open(self.f("radio"), "rb").read(); d = d[len(d) % 4:][-int(24000 * secs) * 4:]
        a = array.array("h", d); return math.sqrt(sum(x * x for x in a) / len(a)) if a else 0
    def grows(self, what="sound", timeout=10): n = self.heard(); until(lambda: self.heard() > n + 40000 or self.heard() < n and self.heard() > 40000, what, timeout)
    def silent(self): time.sleep(0.4); n = self.heard(); time.sleep(0.4); return self.heard() == n

    def tool(self, words, name="radio", wait=True, **args):       # says WORDS, the AI uses the tool: what it is told of it
        seen.clear(); said[0] = words; open(self.f("play"), "wb").close()
        script["claude"] = [{"content": [{"type": "tool_use", "id": "t1", "name": name, "input": args}], "stop_reason": "tool_use"}]
        self.p.send_signal(signal.SIGUSR1)
        two = until(lambda: [json.loads(s[2]) for s in seen if s[1] == "messages"][1:], f"the tool's answer to {words!r}", 25)
        assert "radio" in [t["name"] for t in two[0]["tools"]]
        if wait: until(lambda: os.path.getsize(self.f("play")) >= len(SPEECH), "the reply")
        return json.loads(two[0]["messages"][-1]["content"][0]["content"])


def voice(e):
    a = e.tool("Play CBC Radio One.", action="play", search="CBC Radio One", kind="name")
    assert a == {"station": "CBC Radio One Toronto", "country": "CA", "playing": True}, a      # the town's, though the other has more listeners
    until(lambda: listening == ["cbc"], "one connection"); e.grows()
    names = [q for p, q, h in asked if p == "/json/stations/search"]; assert names[0]["hidebroken"] == "true" and names[0]["name"].lower() == "cbc radio one", names
    until(lambda: any(p == "/json/url/" + uid(1) for p, q, h in asked), "the directory told which was started")
    assert all(h["User-Agent"].startswith("hassmic") and "Cookie" not in h for p, q, h in asked) and "Toronto" not in json.dumps([a[1] for a in asked]), asked
    print("ok   a station by its name, the town's first; one connection, the directory told once")

    time.sleep(1.3); loud = e.level(); assert loud > 1000, loud
    seen.clear(); script.clear(); said[0] = "What time is it?"; open(e.f("play"), "wb").close(); e.p.send_signal(signal.SIGUSR1)
    until(lambda: e.level() < loud * 0.4, "ducked under the request", 6); assert listening == ["cbc"]
    until(lambda: os.path.getsize(e.f("play")) >= len(SPEECH), "the reply", 15); until(lambda: e.level() > loud * 0.8, "loud again after the reply")
    print("ok   the wake word: quieter while the Echo listens and speaks, then as before")

    a = e.tool("Stop the radio.", action="stop"); assert a == {"stopped": True}, a
    until(lambda: not listening, "the connection's end"); assert e.silent(), "it plays on"
    assert "no radio plays" in e.tool("Stop the radio.", action="stop")["error"]
    e.p.send_signal(signal.SIGUSR2); until(lambda: listening == ["cbc"], "the button goes on with it"); e.grows()
    e.p.send_signal(signal.SIGUSR2); until(lambda: not listening, "the button stops it"); assert e.silent()
    a = e.tool("Go on.", "music", do="play"); assert a == {"done": True}, a
    until(lambda: listening == ["cbc"], "the music tool goes on with it"); e.grows()
    a = e.tool("Pause it.", "music", do="pause"); assert a == {"done": True}, a; until(lambda: not listening, "the music tool pauses it")
    e.p.send_signal(signal.SIGUSR2); until(lambda: listening == ["cbc"], "the button"); e.grows(); seen.clear(); said[0] = "Stop."; e.p.send_signal(signal.SIGUSR1)
    until(lambda: not listening, "a spoken \"stop\"", 15); assert "messages" not in [s[1] for s in seen], "an AI was asked about it"
    print("ok   stop, the action button, the music tool and a spoken \"stop\"; stopped, there is no connection")


def music(e):
    asked.clear(); a = e.tool("Play some jazz radio.", action="play", search="jazz music", kind="genre"); assert a["station"] == "JAZZ.FM91" and a["playing"] is True, a
    until(lambda: listening == ["jazz91"], "through a playlist and a redirect"); assert asked[0][1]["tag"] == "jazz" and asked[0][1]["countrycode"] == "CA", asked
    a = e.tool("Next station.", action="next"); assert a["station"] == "Smooth Jazz World", a; until(lambda: listening == ["smooth"], "the next one alone")
    print("ok   a kind of music: the country's first, a .pls and a redirect followed; the next station")

    with open(e.f("other"), "w") as f: f.write("play")
    until(lambda: not listening, "other music started"); assert e.silent()
    a = e.tool("Play the radio.", action="play"); assert a["station"] == "Smooth Jazz World", a; until(lambda: open(e.f("other")).read().strip() == "paused", "the other music pauses")
    print("ok   the newest music wins, both ways; \"play the radio\" is the last station")

    a = e.tool("Play Radio Cedille.", action="play", search="radio cedille"); assert "error" in a or a["station"] == "Radio Çédille", a
    a = e.tool("Play Radio Çédille.", action="play", search="Radio Çédille"); assert a["station"] == "Radio Çédille", a
    until(lambda: listening == ["titles"], "an old server"); e.grows(); time.sleep(1); d = array.array("h", open(e.f("radio"), "rb").read()[80000:180000])
    assert max(abs(d[i + 2] - d[i]) for i in range(0, len(d) - 2, 2)) < 6000, "the titles are played as sound"
    print("ok   an \"ICY\" server, its titles taken out of the sound")


def trouble(e):
    cut.clear(); state_of["flaky"] = 0; a = e.tool("Flaky.", action="play", search="Flaky FM"); assert a["station"] == "Flaky FM", a
    until(lambda: listening == ["flaky"], "it"); e.grows(); cut.set(); until(lambda: not listening, "the drop"); cut.clear()
    until(lambda: listening == ["flaky"], "the way back"); assert state_of["flaky"] == 4, state_of; e.grows()
    print("ok   a drop: connected again, though the server refuses twice")
    a = e.tool("Short.", action="play", search="Short Lived"); assert a["playing"] is True, a; e.grows()
    cut.set(); until(lambda: not listening, "the drop"); until(lambda: "radio: given up" in e.text(), "giving up", 12); cut.clear(); assert e.silent()
    print("ok   one that does not come back: given up after a few tries, with the reason in the log")
    a = e.tool("Dead air.", action="play", search="Dead Air"); assert "does not play" in a["error"] and "404" in a["error"], a
    a = e.tool("Try.", action="play", search="xyzzy plugh"); assert "no station was found" in a["error"], a
    state_of["directory"] = False; a = e.tool("Try.", action="play", search="CBC"); state_of["directory"] = True; assert "cannot be reached" in a["error"], a
    assert "favourite" in e.tool("Try.", action="play", search="my favourite station")["error"]; assert not listening
    print("ok   a dead station, nothing found, no directory, no favourite: said so")


def refused(e):
    for what, words in (("Ogg Only", "cannot play"), ("Ogg Page", "cannot play"), ("Hidden Playlist", "HLS"), ("Around And Around", "playlist")):
        a = e.tool("Try.", action="play", search=what); assert "does not play" in a["error"] and words in a["error"], (what, a)
    for what in ("Jazz in FLAC", "Jazz Vidéo", "Bad Address"):
        a = e.tool("Try.", action="play", search=what); assert a.get("station") not in (what,), (what, a); e.tool("No more radio.", action="stop")
    print("ok   what the Echo cannot play is not chosen; what turns out so is said")
    assert not listening; e.tool("Smooth.", action="play", search="Smooth Jazz World"); e.tool("A timer.", "set_timer", seconds=3, label="tea")
    time.sleep(1); loud = e.level(); assert loud > 1000, loud; until(lambda: "alarm: tea rings" in e.text(), "the timer rings"); until(lambda: e.level() < loud * 0.4, "quieter under the ring")
    e.p.send_signal(signal.SIGUSR2); until(lambda: e.level() > loud * 0.8, "loud again"); assert listening == ["smooth"]
    print("ok   a ringing timer: quieter under it; the button ends the ring, not the radio")
    e.p.terminate(); e.p.wait(5); open(e.f("direct-timers.json"), "w").write(json.dumps([{"number": 1, "reminder": 3, "days": 0, "total": 0, "due": int(time.time()) + 9, "text": "work"}])); e.run()
    e.tool("Smooth.", action="play", search="Smooth Jazz World"); until(lambda: e.level() > loud * 0.8, "it plays"); until(lambda: "alarm: work rings" in e.text(), "the alarm rings", 14); until(lambda: e.level() < loud * 0.4, "quieter under it")
    n = e.text().count("alarm: off"); e.p.send_signal(signal.SIGUSR2); until(lambda: e.text().count("alarm: off") > n, "the ring's end"); until(lambda: e.level() > loud * 0.8, "loud again"); print("ok   an alarm rings over the radio, which is as loud as before after it")


def page(e):
    b = Browser(WEB); assert req(WEB, "GET", "/api/direct-radio")[0] == 401 and req(WEB, "POST", "/api/direct-radio", b"stop")[0] == 401, "unsigned: let in"
    assert b.login_with_button(e.p), "no login"
    def post(body, want=200):
        st, _, out = b.call("POST", "/api/direct-radio", body.encode()); assert st == want, (body, st, out); return json.loads(out)
    get = lambda: json.loads(b.call("GET", "/api/direct-radio")[2])
    d = get(); assert d["running"] and not d["favourites"] and d["state"] in ("off", "failed", "paused"), d
    assert post("search jazz")["search"]["busy"]; d = until(lambda: (lambda d: None if d["search"]["busy"] else d)(get()), "the search")
    assert [s["name"] for s in d["search"]["stations"]] == ["JAZZ.FM91", "Smooth Jazz World"] and "127.0.0.1" not in json.dumps(d), d
    post(f"play {uid(3)}"); until(lambda: get()["state"] == "playing", "it plays"); assert listening == ["smooth"] and get()["station"]["name"] == "Smooth Jazz World"
    d = post(f"star {uid(3)}"); assert [f["name"] for f in d["favourites"]] == ["Smooth Jazz World"], d
    post(f"star {uid(4)}"); d = post(f"name {uid(4)} Dinner time"); assert d["favourites"][1]["own"] == "Dinner time", d
    post("search cbc"); until(lambda: not get()["search"]["busy"], "another search"); post(f"star {uid(1)}"); assert len(post(f"unstar {uid(1)}")["favourites"]) == 2
    assert post("stop")["state"] == "paused"; until(lambda: not listening, "stopped")
    for bad in ("play", "play x", f"play {uid(99)}", "star http://127.0.0.1/", "search ", "search", "dance", f"dance {uid(3)}", ""): assert "error" in post(bad, 400), bad
    print("ok   page: signed only; search, play, stop, the star, a name of one's own; no address in it, none taken")
    f = e.f("direct-radio.json"); until(lambda: "Dinner time" in open(f).read(), "kept"); assert os.stat(f).st_mode & 0o777 == 0o600
    e.p.terminate(); e.p.wait(5); saved = json.load(open(f)); saved["favourites"][0]["url"] = e.at + "/gone"       # the station moved since
    with open(f, "w") as g: json.dump(saved, g)
    e.run(); asked.clear()
    a = e.tool("Play dinner time.", action="play", search="dinner time"); assert a["station"] == "JAZZ.FM91" and not any(p.endswith("search") for p, q, h in asked), (a, asked)
    a = e.tool("Play smooth jazz world.", action="play", search="Smooth Jazz World"); assert a.get("playing") is True, a
    until(lambda: json.load(open(f))["favourites"][0]["url"].endswith("/live/smooth"), "its new address kept")
    a = e.tool("Play my favourite station.", action="play", search="my favourite"); assert a["station"] == "Smooth Jazz World", a
    a = e.tool("No more radio.", action="stop"); assert a["stopped"]
    print("ok   favourites: kept, played by their names without a search, one that moved found again")


def main():
    if not ONLY:
        runs = [subprocess.Popen([sys.executable, os.path.abspath(__file__)], env=dict(os.environ, ONLY=part), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) for part in PARTS[:5]]
        for r in runs: print(r.communicate()[0], end="")
        if any(r.returncode for r in runs): sys.exit(1)
        print("PASS"); return
    server = ThreadingHTTPServer(("127.0.0.1", 0), Web); server.daemon_threads = True; threading.Thread(target=server.serve_forever, daemon=True).start()
    e = Echo(f"http://127.0.0.1:{server.server_port}")
    try:
        if ONLY == "look":
            print(f"http://localhost:{WEB}/#/ai, a minute long; a login is approved by itself", flush=True)
            for _ in range(120):
                if e.text().count("login waits") > e.text().count("login approved"): e.p.send_signal(signal.SIGUSR2)
                time.sleep(0.5)
            return
        {"voice": voice, "music": music, "trouble": trouble, "refused": refused, "page": page}[ONLY](e)
        text = e.text(); assert not any(k in text for k in ("K-stt", "K-tts", "K-claude")), "a key in the log"
    except BaseException:
        print("".join(open(e.f("log")).readlines()[-50:]), file=sys.stderr); raise
    finally: e.p.kill()


main()
