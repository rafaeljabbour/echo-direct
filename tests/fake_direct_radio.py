#!/usr/bin/env python3
"""Internet radio and podcasts in direct mode (src/hassmic/direct_radio.c, direct_podcast.c) on build/hassmic-host against a stand-in of the directory
(Radio Browser, Podcast Index, LibriVox), of the stations and of the shows: a station found and played, stopped, ducked under a request and heard again, a drop
and the way back, a dead station and what plays instead, what cannot be played, other music, the page's side; a podcast
found, its newest episode, its place over a question, a stop and a restart, back and forward, older and newer, its end; a book from its first chapter on; stations in HLS and their faults; sounds to sleep by, made on the Echo, and the sleep timer.
Its parts run side by side, an Echo each; ONLY=voice, music, trouble, refused, page, podcast, shows, odd, book, chapters, bedtime, sounds, hls or speed: that one, ONLY=look: an Echo to look at the
page's card with, for a minute."""
import array, email.utils, json, math, os, re, select, signal, struct, subprocess, sys, tempfile, threading, time, urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import Browser, as_said, asked_of, microphone, req, wait, wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PARTS = ("voice", "music", "trouble", "refused", "page", "podcast", "shows", "odd", "book", "chapters", "bedtime", "sounds", "hls", "speed", "look"); ONLY = os.environ.get("ONLY", "")
PORT = 26240 + 2 * PARTS.index(ONLY or "look"); WEB = PORT + 1
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(24000))).tobytes()     # 1 s at 24 kHz
MP3 = open(f"{ROOT}/testdata/sine440_24k.mp3", "rb").read()                 # 1 s
seen, said, script, asked, listening, cut = [], [""], {}, [], [], threading.Event(); states = []      # states: how the speaker was, as the AI was told with each question
def told_now(what): assert states and re.fullmatch(r"\(The speaker as of now: volume \d+ percent, " + what + r"\.\)", states[-1]), (what, states[-1:])
state_of = {"flaky": 0, "directory": True}


FILE = b"ID3\4\0\0" + bytes([0, 300000 >> 14, 300000 >> 7 & 127, 300000 & 127]) + b"\xff\xfb\x90\x44" * 75000 + MP3 * 120       # 2 minutes behind a picture that looks like sound
TAG = len(FILE) - 120 * len(MP3); parts, sent = [], {}      # which bytes of which file were asked for; how much of a feed went out
DAY = 1798286400                                            # 2026-12-26 12:00 UTC
SHOWS = [("The Daily Breadcast", "Someone"), ("The Daily", "The New York Times"), ("The Daily", "A Copy"), ("99 Percent", "A Shop"), ("99% Invisible", "Roman Mars"), ("The 99% Invisible Breakdown", "99% Invisible"),
         ("Old First", "Archive"), ("Video Only", "TV"), ("Video Only: the sound", "TV"), ("Video Alone", "TV 2"), ("Shaky Show", "Bad Host"), ("No Parts", "Old Host"), ("Quick News", "Radio 1"), ("Odd &amp; Broken", "X"), ("Lost Feed", "X"), ("True Story", "Radio 2")]
BOOKS = [("Treasure Island", "English", "Robert Louis", "Stevenson"), ("Treasure Island (version 2)", "English", "Robert Louis", "Stevenson"), ("Treasure Island: A Play in 4 Acts", "English", "Jules Eckert", "Goodman"),
         ("Verwandlung", "German", "Franz", "Kafka"), ("Heidi", "English", "Johanna", "Spyri"), ("Heidi.", "German", "Johanna", "Spyri"), ("Short Tales", "English", "Various", "")]       # (as LibriVox has them: without the article; the German Heidi with a full stop, since a feed's address here is made of the title)


def serial(name, at):
    """The feed of a book, its first chapter first and no dates, as LibriVox writes it; of a serial show, the newest first"""
    slug = name.lower().replace(" ", "-").replace("(", "").replace(")", "").replace(":", ""); n = {"Short Tales": 26}.get(name, 30); dated = name == "True Story"
    def one(i): return (f"<item><title><![CDATA[{'Part' if dated else 'Chapter'} {i} ]]></title><itunes:episode><![CDATA[{i}]]></itunes:episode>" + (f"<pubDate>{email.utils.formatdate(DAY - (n - i) * 86400)}</pubDate>" if dated else "") +
                        f'<enclosure url="{at}/t/{slug}-{i}.mp3?a=1&amp;b=2" length="0" type="audio/mpeg" /><itunes:duration>\n    <![CDATA[00:02:00]]>\n  </itunes:duration></item>').encode()
    return [f"<?xml version='1.0'?><rss><channel><title><![CDATA[{name}]]></title><itunes:type>serial</itunes:type>".encode()] + [one(i) for i in (range(n, 0, -1) if dated else range(1, n + 1))] + [b"</channel></rss>"]


def feed(name, at):
    """The show's RSS, the newest first (Old First: last), as a list of pieces"""
    n = {"The Daily": 3000, "Old First": 60, "Quick News": 3}.get(name, 5); kind = 'audio/mpeg' if name not in ("Video Only", "Video Alone") else "video/mp4"
    def one(i):                                             # episode n is the newest
        slug = urllib.parse.quote(name.replace("&amp;", "and").replace("%", "").replace(" ", "-").lower())
        when = email.utils.formatdate(DAY - (n - i) * 86400) if i % 2 else time.strftime("%Y-%m-%dT%H:%M:%S+00:00", time.gmtime(DAY - (n - i) * 86400))
        return (f"<item><title><![CDATA[Episode {i} of <{name}> ]]]></title><itunes:title>no</itunes:title><!-- <title>no</title> -> --><description><![CDATA[" + "<p title='>'>words</p> " * 60 + "]]></description>"
                f"<guid isPermaLink=\"false\">{slug}-{i}</guid><pubDate>{when}</pubDate><enclosure length='1' type=\"{kind}\" url=\"{at}/t/{slug}-{i}.mp{3 + (name in ('Video Only', 'Video Alone'))}?a=1&amp;b=2\"/><itunes:duration>{'2:00' if i % 2 else '120'}</itunes:duration></item>\n").encode()
    order = range(1, n + 1) if name == "Old First" else range(n, 0, -1)
    head = f"<?xml version='1.0'?><rss><channel><title>{name}</title><image><title>x</title></image>".encode()
    if name.startswith("Odd"): return [head, b"<item><title>No file</title></item><item><title>Unfinished", b" &#233;&#x1F600;&bogus; &amp;amp; \xff\xc3 end</title><enclosure url='", f"{at}/t/odd-1.mp3".encode(), b"' type='audio/mpeg'></enclosure></item></channel>"]
    return [head] + [one(i) for i in order] + [b"</channel></rss>"]


# A station in HLS: files of 24 AAC frames (or a second of MP3), a list of the newest three.  `hls` is what happens to it
AAC_FILE = 24 * 1024 / 24000
hls = {"files": [], "asked": [], "lost": set(), "gone": False, "stands": 0, "skip": 0, "lists": 0}


def packets(pid, data, first=True):
    """DATA in MPEG-TS packets"""
    out = b""
    while data:
        k, data = data[:184], data[184:]
        fill = 184 - len(k); head = bytes([0x47, (0x40 if first else 0) | pid >> 8, pid & 255, 0x30 if fill else 0x10])
        out += head + (bytes([fill - 1]) + (b"\0" + b"\xff" * (fill - 2) if fill > 1 else b"") if fill else b"") + k; first = False
    return out


def mpegts(sound, kind=0x0f, more=b""):
    pat = b"\0\0\xb0\x0d\0\1\xc1\0\0\0\1\xe1\0crc!"; body = b"\0\1\xc1\0\0\xe1\1\xf0\0" + bytes([kind]) + b"\xe1\1\xf0\0" + more + b"crc!"
    pes = b"".join(packets(0x101, b"\0\0\1\xc0\0\0\x80\x80\5\1\2\3\4\5" + sound[i:i + 2000]) for i in range(0, len(sound), 2000))
    return packets(0, pat) + packets(0x100, b"\0\2" + bytes([0xb0, len(body)]) + body) + pes


def aac(n):                                                 # one file: 64 kbit/s, which no list of frames says otherwise than by their headers
    size = 341; return b"".join(bytes([0xff, 0xf1, 0x58, 0x80 | size >> 11, size >> 3 & 255, (size & 7) << 5 | 0x1f, 0xfc]) + bytes([n & 255]) * (size - 7) for _ in range(24))


def hls_list(kind):
    if hls["stands"] > time.time(): n = hls["last"]
    else: n = hls["last"] = int(time.time() / AAC_FILE) % 1000000 + hls["skip"]
    odd = {"key": '#EXT-X-KEY:METHOD=AES-128,URI="k"\n', "map": '#EXT-X-MAP:URI="init.mp4"\n'}.get(kind, "")
    return (f"#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:2\n#EXT-X-MEDIA-SEQUENCE:{n - 2}\n{odd}" + "".join(f"#EXTINF:{AAC_FILE},\n{kind}-{i}.ts?token=T{n}\n" for i in range(n - 2, n + 1)) + ("#EXT-X-ENDLIST\n" if kind == "end" else "")).encode()


def uid(n): return f"00000000-0000-4000-8000-{n:012d}"


def stations(at):
    s = lambda n, name, path, **k: {"stationuuid": uid(n), "name": name, "url": at + path, "url_resolved": at + path, "codec": "MP3", "bitrate": 128, "hls": 0, "lastcheckok": 1,
                                    "countrycode": "GB", "state": "", "tags": "", "clickcount": 10, **k}
    return [s(1, "CBC Radio One Toronto", "/live/cbc", countrycode="CA", state="Ontario", tags="news,talk", clickcount=300),
            s(2, "CBC Radio One Windsor", "/live/windsor", countrycode="CA", clickcount=900, tags="news"),
            s(3, "Smooth Jazz World", "/live/smooth", tags="jazz,smooth jazz", clickcount=5000),
            s(4, " JAZZ.FM91\n", "/list.pls", countrycode="CA", state="Toronto, Ontario", tags="jazz", clickcount=400),
            s(5, "Jazz Vidéo", "/h/ts.m3u8", hls=1, codec="AAC", tags="jazz", clickcount=9000),
            s(6, "Jazz in FLAC", "/live/flac", codec="FLAC", tags="jazz", clickcount=9000),
            s(7, "Dead Air", "/gone", clickcount=9000), s(8, "Dead Air Two", "/live/dead2", clickcount=10),
            s(9, "Ogg Only", "/ogg"), s(10, "Ogg Page", "/html"), s(11, "Hidden Playlist", "/hls.m3u8"),
            s(12, "Radio Çédille", "/live/titles", countrycode="FR"), s(13, "Flaky FM", "/live/flaky"), s(14, "Short Lived", "/live/short"),
            s(15, "Bad Address", "file:///etc/passwd"), s(16, "Around And Around", "/loop.m3u"),
            {**s(17, "Radio Four", "/h/master.m3u8", hls=1, codec="AAC", clickcount=700), "url_resolved": at + "/h/ts.m3u8?token=OLD"},
            s(18, "Packed Radio", "/h/packed.m3u8", hls=1, codec="AAC+"), s(19, "Layer Three", "/h/mp3.m3u8", hls=1),
            *(s(20 + i, name, f"/h/{kind}.m3u8", hls=1, codec="AAC") for i, (name, kind) in enumerate((("Locked Radio", "key"), ("Boxed Radio", "map"), ("Seen Radio", "tv"), ("Old Recording", "end"), ("Empty Air", "none"))))]


def told(body):                                             # what a tool answered, where a request to the AI ends with that.  (One begun at a pause and dropped is no turn of its own: the AI goes by what it is asked, not by how often)
    last = json.loads(body)["messages"][-1]["content"]; return last[0]["content"] if isinstance(last, list) and last[0]["type"] == "tool_result" else None


ran = lambda s: s[1] == "messages" and told(s[2]) is not None and "the user interrupted" not in told(s[2])      # a request with what a tool did (a dropped answer's did not run)


class Web(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    def log_message(self, *a): pass

    def answer(self, code, out, kind="application/json"):
        try: self.send_response(code); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
        except OSError: pass

    def do_POST(self):                                      # the clouds, as tests/fake_direct.py has them
        body = self.rfile.read(int(self.headers["Content-Length"])); service, _, path = self.path[1:].partition("/"); raw = asked_of(body) if path == "messages" else None; body = as_said(body)
        seen.append((service, path, body)); states.extend(raw.now if raw else [])
        out = b""
        if path == "audio/transcriptions": out = json.dumps({"text": said[0]}).encode()
        elif path == "messages": out = json.dumps(script["claude"] if script.get("claude") and not told(body) else {"content": [{"type": "text", "text": "Here you go."}], "stop_reason": "end_turn"}).encode()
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
        if u.path == "/podcasts":
            asked.append((u.path, q, dict(self.headers)))
            if not state_of["directory"]: return self.answer(503, b"busy")
            words = q["term"].lower().replace("%", "").split()
            hit = [s for s in SHOWS if all(w in (s[0] + " " + s[1]).lower().replace("%", "").replace(":", "").split() for w in words)]
            return self.answer(200, json.dumps({"results": [{"collectionName": n, "artistName": a, "feedUrl": f"{at}/feed/{urllib.parse.quote(n)}" + ("?copy" if a == "A Copy" else "")} for n, a in hit]}).encode())
        if u.path == "/books":                              # what begins so, without a book's article; 404 for none
            asked.append((u.path, q, dict(self.headers))); assert q["title"][0] == "^", q
            if not state_of["directory"]: return self.answer(503, b"busy")
            hit = [b for b in BOOKS if b[0].lower().startswith(q["title"][1:].lower())]
            return self.answer(200 if hit else 404, json.dumps({"books": [{"title": t, "language": l, "url_rss": f"{at}/feed/{urllib.parse.quote(t)}", "authors": [{"id": "1", "first_name": a, "last_name": z}]} for t, l, a, z in hit]} if hit else {"error": "Audiobooks could not be found"}).encode())
        if u.path.startswith("/feed/"):
            name = urllib.parse.unquote(u.path[6:]); sent[name] = 0
            if name == "Lost Feed" or state_of.get("feeds") == "gone": return self.answer(404, b"")
            self.send_response(200); self.end_headers(); held = state_of.get("feeds") == "held"
            try:
                for piece in serial(name, at) if name == "True Story" or name in [b[0] for b in BOOKS] else feed(name, at):
                    if held and sent[name] > 1 << 20:       # the rest only if the Echo does not hang up (what is sent and never read lies in the kernel, up to megabytes of it)
                        if select.select([self.connection], [], [], 8)[0]: return
                        held = False
                    self.wfile.write(piece); sent[name] += len(piece)
            except OSError: pass
            return
        if u.path.startswith("/t/"):                        # a counting service in front of the file, as most shows have
            assert q == {"a": "1", "b": "2"} or "odd" in u.path, self.path
            self.send_response(302); self.send_header("Location", "/ep/" + u.path[3:]); self.end_headers(); return
        if u.path.startswith("/ep/"): return self.episode(u.path[4:-4])
        if u.path.endswith("/models"): return self.answer(404, b"")
        if u.path == "/list.pls": return self.answer(200, b"[playlist]\r\nNumberOfEntries=1\r\nFile1=/moved\r\nTitle1=x\r\n", "audio/x-scpls")
        if u.path == "/moved": self.send_response(302); self.send_header("Location", "/live/jazz91"); self.end_headers(); return
        if u.path == "/loop.m3u": return self.answer(200, b"#EXTM3U\n#EXTINF:-1,x\nloop.m3u\n", "audio/x-mpegurl")
        if u.path == "/hls.m3u8": return self.answer(200, b"#EXTM3U\n#EXT-X-TARGETDURATION:10\n#EXT-X-MAP:URI=\"i\"\n#EXTINF:10,\na.m4s\n", "application/vnd.apple.mpegurl")
        if u.path.startswith("/h/"): return self.hls(u.path[3:], u.query)
        if u.path == "/html": return self.answer(200, b"<html>" + b"no radio here " * 800, "text/html")
        if u.path == "/ogg": return self.answer(200, b"OggS" + bytes(20000), "application/ogg")
        if u.path in ("/gone", "/live/dead2") : return self.answer(404, b"")
        self.stream(u.path[6:])

    def hls(self, name, query):
        kind = name.split(".")[0].split("-")[0]
        if hls["gone"]: return self.answer(503, b"")
        if name == "master.m3u8":
            hls["lists"] += 1
            v = lambda kbps, to, more="": f"#EXT-X-STREAM-INF:BANDWIDTH={kbps}000{more}\n{to}\n"
            return self.answer(200, ("#EXTM3U\n" + v(48, "low.m3u8") + v(230, "tv.m3u8", ',CODECS="avc1.42C01E,mp4a.40.2",RESOLUTION=416x234') + v(128, "moved.m3u8", ',CODECS="mp4a.40.2"') + v(320, "high.m3u8")).encode(), "application/vnd.apple.mpegurl")
        if name == "moved.m3u8": self.send_response(302); self.send_header("Location", "/h/ts.m3u8?session=1"); self.end_headers(); return
        if name.endswith(".m3u8"): return self.answer(200, hls_list(kind), "application/x-mpegURL")
        n = int(name.split("-")[1][:-3]); hls["asked"].append(n)
        if kind == "none" or n in hls["lost"]: return self.answer(404, b"")
        hls["files"].append(n)
        out = {"packed": b"ID3\4\0\0\0\0\0\x3f" + b"\xff\xfb\x90\x44" * 15 + b"\0\0\0" + aac(n), "mp3": mpegts(MP3, 3), "tv": mpegts(aac(n), more=b"\x1b\xe1\2\xf0\0")}
        self.answer(200, out.get(kind) or mpegts(aac(n)), "video/mp2t")

    def episode(self, name):
        rng = self.headers.get("Range"); a = int(rng[6:].split("-")[0]) if rng else 0; parts.append((name, a)); out = FILE[:TAG + 3 * len(MP3)] if name.startswith("quick") else FILE[:TAG + state_of.get("chapter", 120) * len(MP3)] if name.startswith(("treasure", "true", "short-t")) else FILE
        if a >= len(out): return self.answer(416, b"")
        if name.startswith("no-parts"): a = 0
        self.send_response(206 if rng and not name.startswith("no-parts") else 200); self.send_header("Content-Type", "application/octet-stream"); self.send_header("Content-Length", str(len(out) - a)); self.end_headers()
        end = a + 60000 if name.startswith("shaky") and a else len(out); listening.append(name)
        if name.startswith("shaky") and not a: end = TAG // 2       # it hangs up in the middle of the tag, and then again and again
        try: self.wfile.write(out[a:end])
        except OSError: pass
        finally: listening.remove(name)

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
    return wait(pred, what, timeout, lambda: f"playing: {listening}; asked: {[a[:2] for a in asked]}")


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
        with open(self.f("cap"), "wb") as f: f.write(microphone(voice))
        open(self.f("other"), "w").close(); self.run()

    def run(self):
        env = dict(os.environ, HASSMIC_STATE=self.dir, HASSMIC_PLAY=self.f("play"), HASSMIC_CAP=self.f("cap"), HASSMIC_CLOCK_FROM=self.f("clock-from"), HASSMIC_RADIO_MUSIC=self.f("radio"),
                   HASSMIC_RADIO_DIRECTORY=f"http://127.0.0.1:9,{self.at}", HASSMIC_RADIO_BACKOFF_MS="60", HASSMIC_PODCAST_DIRECTORY=f"{self.at}/podcasts?term=", HASSMIC_BOOK_DIRECTORY=f"{self.at}/books?title=%5E", HASSMIC_FAKE_SOURCE=self.f("other"), HASSMIC_TZDATA=self.f("tzdata"), HASSMIC_LOG_TOPICS="all")
        if ONLY == "hls": env["LD_LIBRARY_PATH"] = ":".join(filter(None, [f"{ROOT}/build/fakeff", os.environ.get("LD_LIBRARY_PATH")]))           # an Echo whose firmware decodes AAC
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
        script["claude"] = {"content": [{"type": "tool_use", "id": "t1", "name": name, "input": args}], "stop_reason": "tool_use"}
        self.p.send_signal(signal.SIGUSR1)
        two = until(lambda: [s[2] for s in seen if ran(s)], f"the tool's answer to {words!r}", 25)
        assert "radio" in [t["name"] for t in json.loads(two[0])["tools"]]
        if wait: until(lambda: os.path.getsize(self.f("play")) >= len(SPEECH), "the reply")
        return json.loads(told(two[0]))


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
    until(lambda: os.path.getsize(e.f("play")) >= len(SPEECH), "the reply", 15); until(lambda: e.level() > loud * 0.8, "loud again after the reply"); told_now("the radio plays")
    print("ok   the wake word: quieter while the Echo listens and speaks, then as before")

    a = e.tool("Stop the radio.", action="stop"); assert a == {"stopped": True}, a
    until(lambda: not listening, "the connection's end"); assert e.silent(), "it plays on"
    assert "no radio plays" in e.tool("Stop the radio.", action="stop")["error"]; told_now("nothing plays")
    e.p.send_signal(signal.SIGUSR2); until(lambda: listening == ["cbc"], "the button goes on with it"); e.grows()
    e.p.send_signal(signal.SIGUSR2); until(lambda: not listening, "the button stops it"); assert e.silent()
    a = e.tool("Go on.", "music", do="play"); assert a == {"done": True}, a
    until(lambda: listening == ["cbc"], "the music tool goes on with it"); e.grows()
    a = e.tool("Pause it.", "music", do="pause"); assert a == {"done": True}, a; until(lambda: not listening, "the music tool pauses it")
    e.p.send_signal(signal.SIGUSR2); until(lambda: listening == ["cbc"], "the button"); e.grows(); seen.clear(); said[0] = "Stop."; e.p.send_signal(signal.SIGUSR1)
    until(lambda: not listening, "a spoken \"stop\"", 15); assert "messages" not in [s[1] for s in seen], "an AI was asked about it"
    def once(**args):                                       # the AI's words come with the call: what is said, and how often it was asked
        seen.clear(); said[0] = "Play it."; open(e.f("play"), "wb").close(); script["claude"] = {"content": [{"type": "tool_use", "id": "t1", "name": "radio", "input": {**args, "answer": "As you wish."}}], "stop_reason": "tool_use"}
        e.p.send_signal(signal.SIGUSR1); until(lambda: os.path.getsize(e.f("play")) >= len(SPEECH), "the reply", 25)
        return next(json.loads(s[2])["input"] for s in seen if s[1] == "audio/speech") == "As you wish.", 1 + sum(map(ran, seen))
    assert once(action="play", search="CBC Radio One Toronto", kind="name") == (True, 1) and once(action="play", search="CBC Radio One", kind="name") == once(action="play", search="jazz", kind="genre") == (False, 2) and once(action="stop") == (True, 1)
    until(lambda: not listening, "it stopped"); print("ok   the station that was named, or a stop: the AI's words for it are said at once; another station: it is told which")
    print("ok   stop, the action button, the music tool and a spoken \"stop\"; stopped, there is no connection")


def music(e):
    asked.clear(); a = e.tool("Play some jazz radio.", action="play", search="jazz music", kind="genre"); assert a["station"] == "JAZZ.FM91" and a["playing"] is True, a
    until(lambda: listening == ["jazz91"], "through a playlist and a redirect"); assert asked[0][1]["tag"] == "jazz" and asked[0][1]["countrycode"] == "CA", asked
    a = e.tool("Next station.", action="next"); assert a["station"] == "Smooth Jazz World", a; until(lambda: listening == ["smooth"], "the next one alone")
    print("ok   a kind of music: the country's first, a .pls and a redirect followed; the next station")

    with open(e.f("other"), "w") as f: f.write("play")
    until(lambda: not listening, "other music started"); assert e.silent()
    a = e.tool("Play the radio.", action="play"); assert a["station"] == "Smooth Jazz World", a; until(lambda: open(e.f("other")).read().strip() == "paused", "the other music pauses"); told_now("music plays")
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
    for what, words in (("Ogg Only", "cannot play"), ("Ogg Page", "cannot play"), ("Hidden Playlist", "cannot play"), ("Around And Around", "playlist")):
        a = e.tool("Try.", action="play", search=what); assert "does not play" in a["error"] and words in a["error"], (what, a)
    for what in ("Jazz in FLAC", "Jazz Vidéo", "Radio Four", "Layer Three", "Bad Address"):         # (HLS: this Echo has no AAC)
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


def speed(e):
    """An episode at twice its speed (direct_speed.c): its place is one in the file, however fast that is heard"""
    b = Browser(WEB); assert b.login_with_button(e.p), "no login"
    at = lambda: json.loads(b.call("GET", "/api/direct-radio")[2])["podcast"]["at"]; do = lambda path, ask: b.call("POST", path, ask.encode())[0] == 200
    def heard(secs):                                        # so many seconds of the episode go by: how many of sound that took, and its pitch
        a = at(); until(lambda: at() > a, "the next second"); a, n = at(), e.heard(); until(lambda: at() >= a + secs, f"{secs} s of it", 20); n = e.heard() - n
        d = array.array("h", open(e.f("radio"), "rb").read()[-96000 // 4 * 4:])[::2]; return n / 96000, sum(x < 0 <= y for x, y in zip(d, d[1:])) * 24000 / len(d)
    assert do("/api/direct", "speed 200"); e.tool("The Daily.", wait=False, action="play", kind="podcast", search="The Daily New York Times"); e.grows()
    n, hz = heard(8); assert abs(n - 4) < 0.7 and abs(hz - 440) < 6, (n, hz); assert do("/api/direct", "speed 50"); time.sleep(0.5); n, hz = heard(3); assert abs(n - 6) < 1.2 and abs(hz - 440) < 6, (n, hz)
    print("ok   an episode at twice and at half its speed, changed while it plays: the pitch stays, its place counts its own seconds")
    assert do("/api/direct", "speed 250") and do("/api/direct-radio", "seek 60"); until(lambda: at() >= 62, "a minute on"); a = at(); assert do("/api/direct-radio", "seek -30"); x = at(); assert a - 31 <= x <= a - 25, (a, x)
    assert do("/api/direct-radio", "seek 75"); until(lambda: json.loads(b.call("GET", "/api/direct-radio")[2])["state"] == "off", "its end", 30); until(lambda: e.silent(), "the end", 10); print("ok   back thirty seconds are thirty of the episode; it comes to its end")


def secs(clock): v = 0; [v := v * 60 + int(x) for x in clock.split(":")]; return v
def kept(e): f = e.f("direct-podcasts.json"); return json.load(open(f)) if os.path.exists(f) else []


def podcast(e):
    state_of["feeds"] = "held"; a = e.tool("Play the latest Daily.", action="play", kind="podcast", search="The Daily New York Times"); del state_of["feeds"]
    assert a == {"podcast": "The Daily", "by": "The New York Times", "episode": "Episode 3000 of <The Daily> ]", "date": time.strftime("%A %Y-%m-%d %H:%M", time.localtime(DAY)), "length": "2:00", "playing": True}, a
    assert [x[1] for x in asked] == [{"term": "The Daily New York Times"}] and asked[0][2]["User-Agent"] == "hassmic", asked
    size = sum(map(len, feed("The Daily", e.at))); assert sent["The Daily"] < size / 3, (sent, size); e.grows()
    assert e.level() > 1000 and parts == [("the-daily-3000", 0)], parts; d = array.array("h", open(e.f("radio"), "rb").read()[:80000]); assert max(abs(d[i + 2] - d[i]) for i in range(0, len(d) - 2, 2)) < 6000, "the picture is played as sound"
    print("ok   the newest episode of a show with 3000: the feed is left early, the picture before the sound skipped")

    time.sleep(1); seen.clear(); script.clear(); said[0] = "What time is it?"; open(e.f("play"), "wb").close(); q = len(e.text()); e.p.send_signal(signal.SIGUSR1)
    until(lambda: "audio: radio stream 24000" in e.text()[q:], "it goes on", 20); assert os.path.getsize(e.f("play")) >= len(SPEECH), "it goes on before the reply is over"
    t = e.text()[q:]; assert t.index("audio: radio stream closed") < t.index("thinking -> speaking") < t.index("audio: radio stream 24000"), t; e.grows("it goes on"); assert len(parts) == 1, parts; told_now("a podcast or audiobook plays")
    print("ok   a question in between: silent, not only quieter, and then on from there")

    a = e.tool("No more of it.", action="stop"); assert a == {"stopped": True}, a; assert e.silent(); k = until(lambda: [x for x in kept(e) if x["ms"] > 2000], "its place kept")[0]
    assert k["show"] == "The Daily" and abs((k["byte"] - TAG) / len(MP3) * 1000 - k["ms"]) < 400 and not k["ended"] and os.stat(e.f("direct-podcasts.json")).st_mode & 0o777 == 0o600, (k, TAG, len(MP3))
    e.p.kill(); e.p.wait(5); e.run(); asked.clear()
    a = e.tool("Go on where I was.", action="resume"); assert a["episode"].startswith("Episode 3000 ") and 0 <= secs(a["goes_on_at"]) - k["ms"] // 1000 <= 1 and a["playing"] is True, (a, k)
    assert parts[-1] == ("the-daily-3000", k["byte"]) and not asked, (parts, k); e.grows()
    print("ok   stopped, the power cut, \"go on where I was\": from that byte, without the directory")

    time.sleep(1.5); a = e.tool("Thirty seconds on.", action="seek", seconds=30); at = secs(a["goes_on_at"]); assert 30 + k["ms"] // 1000 <= at < 40 + k["ms"] // 1000, (a, k); assert abs((parts[-1][1] - TAG) / len(MP3) - at) < 2, (parts, at)
    time.sleep(1.5); a = e.tool("Back 20.", action="seek", seconds=-20); assert at - 20 <= secs(a["goes_on_at"]) < at - 10, (a, at)
    a = e.tool("From the beginning.", action="seek", seconds=-99999); assert "goes_on_at" not in a and parts[-1][1] == 0, (a, parts); e.grows()
    time.sleep(1.2); assert "not that long" in e.tool("An hour on.", action="seek", seconds=3600)["error"]; e.grows()
    print("ok   thirty seconds on, back, to the beginning; not past its end")

    a = e.tool("The episode before.", action="previous"); assert a["episode"].startswith("Episode 2999 ") and a["date"].startswith("Friday 2026-12-25"), a
    a = e.tool("The next.", "music", do="next"); assert a == {"done": True}, a; until(lambda: parts[-1][0] == "the-daily-3000", "the newer one"); a = e.tool("What's playing?", "music", do="now"); assert a["show"] == "The Daily" and a["episode"], a; assert "no newer" in e.tool("Next.", action="next")["error"]
    f = e.f("direct-podcasts.json"); e.tool("No more of it.", action="stop"); e.p.kill(); e.p.wait(5); s = json.load(open(f))
    h = 14695981039346656037
    for c in b"the-daily-2700": h = (h ^ c) * 1099511628211 % 2 ** 64
    s[0].update(id=f"{h:016x}", episode="Episode 2700", byte=TAG + 10 * len(MP3), ms=10000, ended=False)
    with open(f, "w") as g: json.dump(s, g)
    e.run(); a = e.tool("Go on.", action="resume", search="the daily", kind="podcast"); assert a["episode"].startswith("Episode 2700 ") and a["goes_on_at"] == "0:10", a
    for want in range(2699, 2696, -1): a = e.tool("The one before.", action="previous"); assert a["episode"].startswith(f"Episode {want} "), a
    print("ok   older and newer episodes, also around one from long ago")


def shows(e):
    a = e.tool("Play 99 percent invisible.", action="play", kind="podcast", search="99 percent invisible"); assert (a["podcast"], a["by"]) == ("99% Invisible", "Roman Mars"), a
    a = e.tool("Play the Daily.", action="play", kind="podcast", search="The Daily"); assert a["by"] == "The New York Times" and "note" not in a, a
    a = e.tool("Play the Daily.", action="play", kind="podcast", search="the breadcast podcast by someone"); assert a["podcast"] == "The Daily Breadcast" and "exactly" in a["note"], a
    a = e.tool("Play the video.", action="play", kind="podcast", search="Video Only"); assert a["podcast"] == "Video Only: the sound", a
    a = e.tool("Play Old First.", action="play", kind="podcast", search="Old First"); assert a["episode"].startswith("Episode 60 "), a; a = e.tool("The one before.", action="previous"); assert a["episode"].startswith("Episode 59 "), a
    print("ok   a name said otherwise, one of two shows of a name, a feed with the oldest first")
    a = e.tool("Play the news.", action="play", kind="podcast", search="Quick News Radio 1"); assert a["playing"] is True and a["podcast"] == "Quick News", a
    until(lambda: any(k["show"] == "Quick News" and k["ended"] for k in kept(e)), "its end", 12); assert e.silent(); n = parts.count(("quick-news-3", 0)); assert n == 1 and "given up" not in e.text(), parts
    d = open(e.f("radio"), "rb").read(); a = e.tool("Go on.", action="resume"); assert "no newer one" in a["error"], a
    a = e.tool("Play the news again.", action="play", kind="podcast", search="Quick News"); assert a["playing"] is True and "goes_on_at" not in a, a
    print("ok   an episode's end: silence, no error, nothing after it; played again it begins at the beginning")
    a = e.tool("Go on with 99% Invisible.", action="resume", search="99% Invisible"); assert a["podcast"] == "99% Invisible" and a["playing"] is True, a
    a = e.tool("Play some jazz.", action="play", search="Smooth Jazz World"); assert a["station"] == "Smooth Jazz World", a; until(lambda: listening == ["smooth"], "the station alone")
    assert "live" in e.tool("Back.", action="seek", seconds=-30)["error"] and "heard here" in e.tool("Go on.", action="resume", search="Serial")["error"]
    with open(e.f("other"), "w") as f: f.write("play")
    until(lambda: not listening, "other music started"); a = e.tool("Go on where I was.", action="resume"); assert a["podcast"] == "99% Invisible", a; until(lambda: open(e.f("other")).read().strip() == "paused", "the other music pauses")
    print("ok   each show has its place; the radio and other music in between")


def odd(e):
    a = e.tool("Shaky.", action="play", kind="podcast", search="Shaky Show"); assert a["playing"] is True, a; t = time.time(); e.grows(); until(lambda: len(parts) > 4, "connected again and again", 20)
    at = [x[1] for x in parts]; assert at[0] == 0 and at[1] and all(y == x + 60000 for x, y in zip(at[1:], at[2:])), at; print("ok   a server that hangs up, also inside the picture: asked for the rest each time, nothing twice")
    a = e.tool("No parts.", action="play", kind="podcast", search="No Parts"); e.grows(); time.sleep(1.2); a = e.tool("On.", action="seek", seconds=60); assert secs(a["goes_on_at"]) >= 60 and a["playing"] is True, a; e.grows(); print("ok   one that sends no parts of a file: the rest of it is picked out")
    a = e.tool("Odd.", action="play", kind="podcast", search="Odd & Broken"); assert a["podcast"] == "Odd & Broken" and a["episode"] == "Unfinished é😀&bogus; &amp; end" and "date" not in a, a
    e.tool("No more of it.", action="stop"); state_of["feeds"] = "gone"; e.p.kill(); e.p.wait(5); e.run(); a = e.tool("Go on.", action="resume"); assert a["podcast"] == "Odd & Broken" and a["playing"] is True, a; state_of["feeds"] = ""
    for what, why in (("Video Alone", "cannot play"), ("Lost Feed", "cannot be reached"), ("Nothing At All", "no podcast of that name")):
        a = e.tool("Try.", action="play", kind="podcast", search=what); assert why in a["error"], (what, a)
    state_of["directory"] = False; a = e.tool("Try.", action="play", kind="podcast", search="Quick News"); state_of["directory"] = True; assert "directory of podcasts cannot be reached" in a["error"], a
    assert "known" in e.tool("Keep it.", action="keep")["error"]; print("ok   titles and feeds as they come; what cannot be played or found is said; a feed that is gone: the file goes on")
    b = Browser(WEB); assert b.login_with_button(e.p), "no login"
    get = lambda: json.loads(b.call("GET", "/api/direct-radio")[2]); do = lambda x, want=200: (lambda r: r[0] == want or print(x, r))(b.call("POST", "/api/direct-radio", x.encode()))
    e.tool("99.", action="play", kind="podcast", search="99% Invisible Roman Mars"); time.sleep(1.5); d = get(); assert d["state"] == "playing" and d["station"] is None and d["podcast"]["show"] == "99% Invisible" and d["podcast"]["length"] == 120, d; assert "127.0.0.1" not in json.dumps(d)
    assert do("seek 30"); until(lambda: get()["podcast"]["at"] >= 30, "thirty on"); assert do("stop"); d = get(); assert d["state"] == "paused" and e.silent(); assert do("seek -30"); x = get(); assert x["state"] == "paused" and x["podcast"]["at"] == max(0, d["podcast"]["at"] - 30), (d, x)
    assert do("go"); until(lambda: get()["state"] == "playing", "it goes on"); assert do("seek 9999", 400) and do("seek", 200) and do("go", 400); print("ok   page: what plays, back and forward, pause and going on")


def book(e):
    a = e.tool("Play True Story.", action="play", kind="podcast", search="True Story"); assert a["podcast"] == "True Story" and a["episode"] == "Part 1" and a["playing"] is True, a
    a = e.tool("Read me Treasure Island.", action="play", kind="book", search="The Treasure Island by Robert Louis Stevenson")
    assert a == {"book": "Treasure Island", "by": "Robert Louis Stevenson", "episode": "Chapter 1", "length": "2:00", "language": "English", "playing": True,
                 "also_found": [{"search": "Treasure Island (version 2)", "language": "English"}]}, a
    assert [q["title"] for p, q, h in asked if p == "/books"][-1] == "^Treasure Island", asked; e.grows(); assert parts[-1] == ("treasure-island-1", 0), parts
    print("ok   a serial show and a book begin at the beginning; found with its article and its author; other readings told")

    a = e.tool("Next chapter.", action="next"); assert a["episode"] == "Chapter 2" and a["book"] == "Treasure Island", a; time.sleep(1.5); a = e.tool("Forty on.", action="seek", seconds=40); assert 40 < secs(a["goes_on_at"]) < 50, a; time.sleep(1.5)
    a = e.tool("No more of it.", action="stop"); assert a == {"stopped": True}, a; k = until(lambda: [x for x in kept(e) if x["ms"] > 40000], "its place kept")[0]; assert k["episode"] == "Chapter 2" and k["serial"] and k["kind"] == "book", k
    e.p.kill(); e.p.wait(5); e.run(); asked.clear(); a = e.tool("Go on with my book.", action="resume", kind="book", search="my book"); assert a["episode"] == "Chapter 2" and 0 <= secs(a["goes_on_at"]) - k["ms"] // 1000 <= 1 and not asked, (a, k); time.sleep(1.2)
    a = e.tool("The chapter before.", action="previous"); assert a["episode"] == "Chapter 1", a; assert "first" in e.tool("The one before.", action="previous")["error"]
    a = e.tool("The chapter after.", action="next"); assert a["episode"] == "Chapter 2", a; time.sleep(1.2); e.tool("No more of it.", action="stop"); a = e.tool("Read me Treasure Island.", action="play", kind="book", search="Treasure Island"); assert a["episode"] == "Chapter 2" and secs(a["goes_on_at"]) >= 1, a
    a = e.tool("Another reader.", action="play", kind="book", search="Treasure Island (version 2)"); assert a["book"] == "Treasure Island (version 2)" and a["episode"] == "Chapter 1", a
    a = e.tool("From the first chapter.", action="play", kind="book", search="Treasure Island", seconds=-99999); assert a["book"] == "Treasure Island" and a["episode"] == "Chapter 1" and "goes_on_at" not in a, a
    print("ok   stopped in chapter 2, the power cut, \"go on with my book\"; the chapter before and after; another reader; from the beginning again")

    a = e.tool("Read me Heidi.", action="play", kind="book", search="Heidi"); assert (a["book"], a["language"], a["also_found"]) == ("Heidi", "English", [{"search": "Heidi.", "language": "German"}]), a
    a = e.tool("Lies mir Heidi vor.", action="play", kind="book", search="Heidi", language="german"); assert (a["book"], a["language"], a["also_found"]) == ("Heidi.", "German", [{"search": "Heidi", "language": "English"}]), a
    a = e.tool("In English again.", action="play", kind="book", search="Heidi", language="English"); assert (a["book"], a["language"]) == ("Heidi", "English"), a
    a = e.tool("Lis-moi Heidi.", action="play", kind="book", search="Heidi", language="French"); assert (a["book"], a["language"]) == ("Heidi", "English") and len(a["also_found"]) == 1, a
    print("ok   a book that is there in two languages: the one asked for first, the other told; a language it is not in: as the directory has them")
    a = e.tool("Lies mir die Verwandlung vor.", action="play", kind="book", search="Die Verwandlung Kafka"); assert a["book"] == "Verwandlung" and a["language"] == "German" and "also_found" not in a and "note" not in a, a
    assert "no free audiobook" in e.tool("Try.", action="play", kind="book", search="The Hunger Games")["error"]; state_of["directory"] = False; a = e.tool("Try.", action="play", kind="book", search="Dracula"); state_of["directory"] = True; assert "directory of books cannot be reached" in a["error"], a
    state_of["feeds"] = "gone"; e.p.kill(); e.p.wait(5); e.run(); a = e.tool("Go on.", action="resume", kind="book"); state_of["feeds"] = ""; assert a["book"] == "Verwandlung" and a["playing"] is True, a
    print("ok   another language; a book that is not there, no directory; a feed that is gone: the chapter goes on")


def chapters(e):
    state_of["chapter"] = 3; a = e.tool("Read me Treasure Island.", action="play", kind="book", search="Treasure Island"); assert a["episode"] == "Chapter 1", a
    until(lambda: kept(e)[0]["episode"] == "Chapter 3" and not kept(e)[0]["ended"], "its end begins the next, and that one's the one after", 20); assert [p[0] for p in parts] == [f"treasure-island-{i}" for i in (1, 2, 3)], parts
    e.tool("Pause it.", "music", do="pause"); assert e.silent(); time.sleep(4); assert e.silent() and len(parts) <= 4, parts
    print("ok   the end of a chapter begins the next one; stopped, none begins")

    state_of["chapter"] = 1; parts.clear(); a = e.tool("Read me Short Tales.", action="play", kind="book", search="Short Tales", minutes=1); t = time.time(); assert a["episode"] == "Chapter 1" and a["stops_in_minutes"] == 1, a
    until(lambda: kept(e)[0]["episode"] == "Chapter 26" and kept(e)[0]["ended"], "all 26, more than are read of a feed at once", 58); assert [p[0] for p in parts] == [f"short-tales-{i}" for i in range(1, 27)] and time.time() - t < 58, parts
    assert e.silent(); a = e.tool("Go on.", action="resume"); assert "last" in a["error"], a; a = e.tool("Read me Short Tales.", action="play", kind="book", search="Short Tales"); assert a["episode"] == "Chapter 1", a
    print("ok   a book to its end, and from its beginning after it")


def bedtime(e):
    state_of["chapter"] = 7; parts.clear(); a = e.tool("Read me Treasure Island for a minute.", action="play", kind="book", search="Treasure Island", seconds=-99999, minutes=1); t = time.time(); assert a["stops_in_minutes"] == 1, a
    until(lambda: "sleep timer said" in e.text(), "the sleep timer's end", 70); assert 55 < time.time() - t < 66; until(e.silent, "silence"); n = len(parts); time.sleep(8); assert e.silent() and len(parts) == n > 4, parts
    print("ok   the sleep timer ends it, whichever chapter it is in")


def sounds(e):
    asked.clear(); state_of["directory"] = False; a = e.tool("Play rain.", action="play", search="rain sounds", kind="sound"); assert a == {"sound": "rain", "playing": True}, a
    until(lambda: e.level() > 700, "it comes up"); e.grows(); a = e.tool("Another one.", action="next"); assert a == {"sound": "sea", "playing": True}, a; told_now("a sound to sleep by plays"); assert not asked and not listening, asked
    a = e.tool("Whales.", action="play", search="whale song", kind="sound"); assert "rain and sea" in a["error"], a; e.grows(); assert "always there" in e.tool("Keep it.", action="keep")["error"]
    with open(e.f("other"), "w") as f: f.write("play")
    until(lambda: "radio stream" in e.text() and e.silent(), "other music started"); a = e.tool("White noise.", action="play", search="white noise", kind="sound"); until(lambda: open(e.f("other")).read().strip() == "paused", "the other music pauses")
    a = e.tool("Pause it.", "music", do="pause"); assert a == {"done": True} and e.silent(), a; e.p.send_signal(signal.SIGUSR2); e.grows("the button goes on with it"); e.p.send_signal(signal.SIGUSR2); until(e.silent, "the button")
    print("ok   a sound made on the Echo, without a directory or a server: next, what there is not, other music, stop, the button")

    b = Browser(WEB); assert b.login_with_button(e.p), "no login"; get = lambda: json.loads(b.call("GET", "/api/direct-radio")[2]); do = lambda x: b.call("POST", "/api/direct-radio", x.encode())[0]
    assert "nothing plays" in e.tool("Stop in ten.", "music", do="stop_in", minutes=10)["error"]; d = get(); assert [s["id"] for s in d["sounds"]] == ["white", "pink", "brown", "rain", "sea"] and d["stops_in"] == 0, d
    assert do("sound sea") == 200 and do("sound whale") == 400 and do("sound") == 400; d = until(lambda: (lambda d: d if d["state"] == "playing" else None)(get()), "it plays"); assert d["sound"] == "sea" and d["station"] is None and d["podcast"] is None, d
    a = e.tool("Pink noise for an hour.", action="play", search="pink noise", kind="sound", minutes=60); assert a == {"sound": "pink noise", "stops_in_minutes": 60, "playing": True}, a; assert 3500 < get()["stops_in"] <= 3600, get()
    a = e.tool("What's playing?", "music", do="now"); assert a == {"sound": "pink noise", "stops_in_minutes": 60}, a; assert "do is" in e.tool("What is this?", "music", do="what")["error"] and get()["state"] == "playing"
    past = json.dumps(json.loads(next(s[2] for s in seen if ran(s)))["messages"]); assert "for whatever is asked now, use the tool again" in past, past      # (what played then is looked up anew)
    assert "error" in e.tool("Whales for a minute.", action="play", search="whales", kind="sound", minutes=1); assert 3500 < get()["stops_in"], get(); assert do("stop") == 200 and get()["stops_in"] == 0
    print("ok   page: the sounds, one played; the time left; a stop ends the sleep timer too")

    state_of["directory"] = True; assert e.tool("What's playing?", "music", do="now") == {"playing": "nothing"}; a = e.tool("Smooth.", action="play", search="Smooth Jazz World"); assert a["playing"] is True, a; a = e.tool("What's playing?", "music", do="now"); assert a == {"song": "not known", "station": "Smooth Jazz World"}, a; a = e.tool("Stop in a minute.", "music", do="stop_in", minutes=1); t = time.time(); assert a == {"stops_in_minutes": 1}, a
    time.sleep(8); loud = e.level(); assert loud > 1000, loud; a = e.tool("Next thing.", action="play", search="white noise", kind="sound"); assert a == {"sound": "white noise", "stops_in_minutes": 1, "playing": True}, a; until(lambda: not listening, "the station's end")
    until(lambda: time.time() > t + 32, "half the time", 40); loud = e.level(); until(lambda: time.time() > t + 49, "the last ten seconds", 20); low = e.level(); assert 0.05 * loud < low < 0.5 * loud, (loud, low)
    until(lambda: "sleep timer said" in e.text(), "its end", 16); assert 57 < time.time() - t < 63, time.time() - t; until(e.silent, "silence"); assert e.level() < 0.02 * loud, e.level()
    a = e.tool("Go on.", "music", do="play"); e.grows(); time.sleep(3.5); assert e.level() > 0.7 * loud and get()["stops_in"] == 0, (loud, e.level())
    print("ok   the sleep timer: of whatever plays, also what is played after it; it fades out, ends on time, and is over then")


def hls_part(e):
    def once(): f = hls["files"]; assert f == sorted(set(f)), f; return f          # none twice, none before another
    a = e.tool("Play Radio Four.", action="play", search="Radio Four", kind="name"); assert a == {"station": "Radio Four", "country": "GB", "playing": True}, a
    e.grows(); f = e.f("direct-radio.json"); kept = until(lambda: os.path.exists(f) and json.load(open(f))["last"], "kept"); assert kept["url"].endswith("/h/master.m3u8"), kept
    until(lambda: len(once()) > 7, "it goes on", 12); assert once() == list(range(hls["files"][0], hls["files"][-1] + 1)) and hls["lists"] < 3 and e.level() > 1000, hls
    print("ok   a station in HLS: the list that fits, through a redirect, its files in order; its own address is kept")

    n = hls["last"]; hls["lost"] = {n + 2}; until(lambda: hls["files"][-1] > n + 4, "over the lost file", 12); assert hls["asked"].count(n + 2) == 2 and n + 2 not in once(), hls
    hls["stands"] = time.time() + 4; time.sleep(4); assert "connecting again" not in e.text(); n = hls["files"][-1]; until(lambda: hls["files"][-1] > n + 1, "the list moves again"); once(); e.grows()
    print("ok   a lost file is asked for again, then left out; a list that stands still is waited for")
    hls["gone"] = True; until(lambda: "connecting again" in e.text(), "the drop", 15); hls["gone"] = False; n = hls["files"][-1]; until(lambda: hls["files"][-1] > n + 1, "the way back", 15); once(); e.grows()
    hls["files"].clear(); hls["skip"] = -5000; until(lambda: len(once()) > 3, "it counts anew", 15); e.grows()
    print("ok   connected again after a drop, and nothing heard twice; a station that counts anew goes on")
    a = e.tool("Stop the radio.", action="stop"); assert a == {"stopped": True}, a; time.sleep(1); n = len(hls["asked"]); time.sleep(2); assert len(hls["asked"]) == n and e.silent(), "it still asks"
    for name in ("Packed Radio", "Layer Three"): a = e.tool("Play.", action="play", search=name); assert a.get("station") == name and a["playing"] is True, a; e.grows()
    print("ok   stopped it asks for nothing; plain AAC behind a tag, MP3")
    for name, words in (("Locked Radio", "encrypted"), ("Boxed Radio", "cannot play"), ("Seen Radio", "television"), ("Old Recording", "recording"), ("Empty Air", "404")):
        a = e.tool("Try.", action="play", search=name); assert "does not play" in a["error"] and words in a["error"], (name, a)
    print("ok   what is encrypted, MP4, television, a recording or empty: said so")


def main():
    if not ONLY:
        runs = [subprocess.Popen([sys.executable, os.path.abspath(__file__)], env=dict(os.environ, ONLY=part), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) for part in PARTS[:-1]]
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
        {"voice": voice, "music": music, "trouble": trouble, "refused": refused, "page": page, "podcast": podcast, "shows": shows, "odd": odd, "book": book, "chapters": chapters, "bedtime": bedtime, "sounds": sounds, "hls": hls_part, "speed": speed}[ONLY](e)
        text = e.text(); assert not any(k in text for k in ("K-stt", "K-tts", "K-claude")), "a key in the log"
    except BaseException:
        print("".join(open(e.f("log")).readlines()[-50:]), file=sys.stderr); raise
    finally: e.p.kill()


if __name__ == "__main__": main()
