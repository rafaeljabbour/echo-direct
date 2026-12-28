#!/usr/bin/env python3
"""A month of direct mode in minutes, on build/hassmic-host: `fake_direct_month.py [days]`, without a number a day and a half, which goes with every push.
Its clock runs SPEED times as fast and is put forward where nothing happens (build/fasttime.so), so a second is to all of the Echo what it always is.

About a hundred questions a day, with tools, to two kinds of AI; timers, an alarm every morning, reminders and routines; radio, podcasts, live conversations;
the button and the wake word in the middle; settings saved on the page; a second Echo that comes and goes, by the switch, by the plug and without the time;
services that fail; a Wi-Fi that is up and carries nothing for minutes; the clock put right, forward and back, and the end of summer time; a full flash.

Watched all the time (Watch): memory, open files and sockets, threads, the state folder, the time from a question to its answer.  The first days
against the last.  What was set has to ring or be said, once, and every question that can be answered is."""
import asyncio, collections, datetime, json, logging, mmap, os, random, re, shutil, signal, socket, ssl, statistics, struct, subprocess, sys, tempfile, threading, time, types
from http.server import ThreadingHTTPServer
DAYS = float(sys.argv[1]) if len(sys.argv) > 1 else 1.3; sys.argv = sys.argv[:1]
SPEED = int(os.environ.get("MONTH_SPEED", 40))
os.environ["TZ"] = "Europe/Berlin"; time.tzset()
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_direct_live as live, fake_direct_radio as radio
from fake_direct_faults import BUSY, Script, interrupted, text, use
from webclient import Browser, asked_of, microphone, wait_port
from aiohttp import web

ROOT = live.ROOT; PORT, ARB, HOUR, DAY = 26900, 26990, 3600, 86400
def start(year):    # three weeks before the clocks go back, on the last Sunday of October
    end = datetime.date(year, 10, 31); d = end - datetime.timedelta(days=(end.weekday() + 1) % 7 + 22); return time.mktime((year, 10, d.day, 5, 0, 0, 0, 0, -1))
START = next(t for t in map(start, range(time.localtime().tm_year, 9999)) if t > time.time())     # (the next one: what was made today, the certificate, is valid then)
OWN = "HASSMIC_MONTH"
SETUP = "ip link set lo multicast on up && ip route add 224.0.0.0/4 dev lo && mount --make-rprivate / && mount -t tmpfs -o size=4m tmpfs \"$1\" && shift && exec \"$@\""


class Clock:
    """The Echos' time, tests/fasttime.c's other half"""
    def __init__(self):
        fd, self.file = tempfile.mkstemp(); os.ftruncate(fd, 80); self.m = memoryview(mmap.mmap(fd, 80)).cast("q"); os.close(fd)
        self.put(0, SPEED); self.put(1, time.monotonic_ns()); self.put(2, 60 * 10 ** 9); self.put(3, 0); self.lock = threading.Lock(); self.put(8, time.monotonic_ns() + self.AHEAD); self.set(START)
        threading.Thread(target=self.run, daemon=True).start()
    AHEAD = 25 * 10 ** 6
    def run(self):
        """lets it go on, a moment at a time: when a busy computer holds up this process, and the services with it, it stands, and no Echo waits for them in vain"""
        while True:
            with self.lock:
                self.put(9, self.get(9) + 1); t = time.monotonic_ns(); self.put(1, self.get(1) + max(0, t - self.get(8))); self.put(8, t + self.AHEAD); self.put(9, self.get(9) + 1)
            time.sleep(0.004)
    def put(self, i, n): self.m[i] = int(n)                 # (in one store: struct.pack_into has a zero there for a moment, and an Echo that reads it sleeps for days)
    def get(self, i): return self.m[i]
    def now(self):                                          # since boot
        with self.lock: return (self.get(2) + SPEED * (min(time.monotonic_ns(), self.get(8)) - self.get(1))) / 1e9
    def wall(self): return self.now() + self.get(3) / 1e9
    def set(self, t): self.put(3, (t - self.now()) * 1e9)      # what the clock on the wall says from now on
    def sleep(self, s): time.sleep(s / SPEED)
    def skip(self, s):
        """S seconds pass, in steps that the Echo sees each of"""
        end = self.now() + s
        while (left := end - self.now()) > 0:
            if left > 5: self.put(2, self.get(2) + min(left, 200) * 1e9)
            time.sleep(0.4 / SPEED + 0.002)


clock = Clock()
logging.getLogger("aiohttp.server").addFilter(lambda r: not (r.exc_info and issubclass(r.exc_info[0], ConnectionError)))       # (an Echo that hangs up)
class Follow(types.ModuleType):                             # `time`, for the stand-ins whose sound comes as it is played
    def __getattr__(self, name): return getattr(time, name)
radio.time = Follow("time"); radio.time.time = clock.wall; radio.time.sleep = clock.sleep


def certificate(d):
    """for this computer, good for the Echos' time too: files"""
    f = lambda n: os.path.join(d, n)
    subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-days", "3000", "-subj", "/CN=month", "-addext", "subjectAltName=IP:0.0.0.0,IP:127.0.0.1", "-keyout", f("key"), "-out", f("ca")], check=True, capture_output=True)
    return f("ca"), f("key")


class Services:
    """The AIs, speech both ways and a connected service over TLS, as the real ones; radio and podcasts beside them.  Each request to an AI is answered by
    what the question that is asked now has left of its steps"""
    def __init__(self, ca, key):
        self.words, self.steps, self.answer, self.told, self.fail, self.hold, self.said, self.asked, self.told_of = "", Script(False), "", [], {}, {}, collections.deque(maxlen=400), 0, collections.Counter()
        self.asks = []                                 # (of the voice: when, and what it named)
        ready = threading.Event()
        async def go():
            app = web.Application(client_max_size=1 << 24); app.router.add_get(live.Provider.PATH, live.live); app.router.add_post("/{all:.*}", self.post); app.router.add_get("/{all:.*}", self.look)
            safe = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); safe.load_cert_chain(ca, key)
            r = web.AppRunner(app); await r.setup(); s = web.TCPSite(r, "0.0.0.0", 0, ssl_context=safe); await s.start(); self.port = s._server.sockets[0].getsockname()[1]; ready.set(); await asyncio.Event().wait()
        threading.Thread(target=lambda: asyncio.run(go()), daemon=True).start(); assert ready.wait(10)
        self.tunes = ThreadingHTTPServer(("127.0.0.1", 0), radio.Web); self.tunes.daemon_threads = True; threading.Thread(target=self.tunes.serve_forever, daemon=True).start()
        self.at = f"https://0.0.0.0:{self.port}"; self.music = f"http://127.0.0.1:{self.tunes.server_port}"       # (an address that is none of a home: as long as a service in the cloud has)

    async def look(self, req):
        if req.path == "/cal.ics": return web.Response(text="BEGIN:VCALENDAR\r\n" + "".join(f"BEGIN:VEVENT\r\nUID:{i}\r\nSUMMARY:Thing {i}\r\nDTSTART:{time.localtime(START).tm_year}1001T100000Z\r\nRRULE:FREQ=DAILY;INTERVAL={i + 1}\r\nEND:VEVENT\r\n" for i in range(200)) + "END:VCALENDAR\r\n")
        return web.Response(status=404)

    async def post(self, req):
        what = req.path.rpartition("/")[2]; service = {"transcriptions": "stt", "speech": "tts", "messages": "ai", "completions": "ai"}.get(what, "house")
        if service in self.hold: await asyncio.sleep(self.hold[service] / SPEED)
        if service in self.fail: return web.json_response(self.fail[service][1], status=self.fail[service][0])
        if service == "house": return await live.home(req)
        body = await req.read()
        if service == "stt": return web.json_response({"text": self.words})
        if service == "tts": self.said.append(json.loads(body)["input"]); names = set(re.findall(r"(?:thing|daily) \d+", self.said[-1])); self.told_of.update(names); self.asks.append((clock.wall(), names)); return web.Response(body=live.SPEECH)
        j = asked_of(body); self.asked += 1; out = self.think(j, what == "messages")
        if what == "messages": return web.json_response(out)
        c = out["content"][0]
        return web.json_response({"choices": [{"message": {"role": "assistant", "content": c.get("text"), **({"tool_calls": [{"id": "c1", "type": "function", "function": {"name": c["name"], "arguments": json.dumps(c["input"])}}]} if c["type"] == "tool_use" else {})}}]})

    def think(self, j, claude):
        m = j["messages"][-1]; q = m["content"]; tools = [t.get("name") or t["function"]["name"] for t in j.get("tools", [])]
        if tools == ["notice"]: return text("done") if type(q) is list or not claude and m["role"] == "tool" else use("notice", facts=[{"fact": f"The user likes thing {self.asked % 90}.", "replaces": 0}] if self.asked % 5 == 0 else [])
        if type(q) is str and q.startswith("(The user planned"): return text("Routine: " + q.rpartition(") ")[2])
        if interrupted(j): pass                             # (of an answer begun at a pause and dropped)
        elif type(q) is list and q[0]["type"] == "tool_result": self.told.append(json.loads(q[0]["content"]))
        elif m["role"] == "tool": self.told.append(json.loads(q))
        return self.steps(None, j) or text(self.answer)

    def swallow(self, on):
        """nothing arrives any more, new connections neither, and nobody is told: the Wi-Fi says it is up (a filter on our end of all of them that drops everything)"""
        import ctypes; drop = ctypes.create_string_buffer(struct.pack("HBBI", 6, 0, 0, 0)); prog = struct.pack("HP", 1, ctypes.addressof(drop))
        for fd in os.listdir("/proc/self/fd"):
            try:
                if not os.readlink(f"/proc/self/fd/{fd}").startswith("socket:"): continue
                with socket.socket(fileno=os.dup(int(fd))) as s:
                    if s.family == socket.AF_INET and s.type == socket.SOCK_STREAM and s.getsockname()[1] in (self.port, self.tunes.server_port): s.setsockopt(socket.SOL_SOCKET, 26 if on else 27, prog)
            except OSError: pass


class Echo:
    def __init__(self, name, slot, services, ca, state):
        self.name, self.slot, self.s, self.port, self.dir, self.proc, self.tail, self.pos, self.state, self.rings, self.browser, self.rang, self.bytes = name, slot, services, PORT + 10 * slot, state, None, collections.deque(maxlen=300), 0, "idle", False, None, collections.Counter(), 0
        self.beside = tempfile.mkdtemp(); self.log = os.path.join(self.beside, "log"); self.cap = os.path.join(self.beside, "cap.raw"); s = services; at = s.at
        os.makedirs(state, exist_ok=True); self.write("config", "even_volume=off\nwake_sound=off\n"); self.write("clock-from", "ntp")
        self.put_off = collections.Counter()           # (what it was about to say when a request came: asked of the voice again after it)
        self.went = []                                 # (when what a wake word had cut went on, as nobody said anything: the voice is asked once more for the same hearing)
        self.conf = {"listen": {"url": f"{at}/stt", "key": "K-stt"}, "speak": {"url": f"{at}/tts", "key": "K-tts"}, "place": "Berlin", "zone": "Europe/Berlin",
                     "routes": [{"title": "Claude", "names": ["claude"], "api": "anthropic", "url": f"{at}/claude", "key": "K-claude", "model": "c"},
                                {"title": "The other one", "names": ["buddy"], "api": "openai", "url": f"{at}/v1beta/openai", "key": live.KEY, "model": "g", "live": {"on": True, "service": "gemini"}}],
                     "connections": [{"title": "House", "url": f"{at}/house", "key": "K-house", "on": True}]}
        self.write("direct.json", json.dumps(self.conf)); self.write("direct-calendars", f"Family\t{at}/cal.ics\n")
        self.write("arbitration", f"join 1\nctr 0\nnet {7:016x} {'A' * 43}=\n")
        self.room(False)
        self.env = dict(os.environ, HASSMIC_STATE=state, HASSMIC_CAP=self.cap, HASSMIC_PLAY="/dev/null", HASSMIC_VOIP="/dev/null", HASSMIC_RADIO_MUSIC="/dev/null", HASSMIC_CLOCK_FROM=self.f("clock-from"), HASSMIC_CA_FILE=ca, HASSMIC_MDNS_FILE=self.f("none"),
                        HASSMIC_ARB_ADDR="127.255.255.255", HASSMIC_ARB_RIVALS="0", HASSMIC_PEER_PORTS=f"echo-a={PORT + 1} echo-b={PORT + 11}", HASSMIC_RADIO_DIRECTORY=s.music, HASSMIC_PODCAST_DIRECTORY=f"{s.music}/podcasts?term=",
                        HASSMIC_TEST_SCORE=str(700 - slot), HASSMIC_LOG_TOPICS="all", MALLOC_ARENA_MAX="2",       # (as on an Echo; the PC's would keep half a MB more for each thread)
                        GLIBC_TUNABLES="glibc.malloc.tcache_count=0",      # (or what is given back and a thread keeps for itself counts as in use: up to 180 kB more after a month, and nothing had grown)
                        LD_PRELOAD=os.environ.get("FASTTIME_SO", f"{ROOT}/build/fasttime.so"), FASTTIME=f"{clock.file}:{slot}")
    f = lambda self, name: os.path.join(self.dir, name)
    def write(self, name, words):
        with open(self.f(name), "w") as g: g.write(words)
    def room(self, speech):
        """a second of voice every two and a half, or a silent room"""
        with open(self.cap, "r+b" if os.path.exists(self.cap) else "wb") as g: g.write(microphone(live.tone(300, 1, 16000) + bytes(48000) if speech else bytes(80000)))
    def start(self):
        self.proc = subprocess.Popen([os.environ.get("HASSMIC", f"{ROOT}/build/hassmic-host"), "-P", "direct", "-p", str(self.port), "-n", self.name, "-B", "-W", str(self.port + 1), "-z", "0", "-o", "0", "-a", str(ARB), "-i", str(self.port + 2)], env=self.env, stderr=open(self.log, "a"), start_new_session=True)
        wait_port(self.port, self.port + 1); self.state, self.rings = "idle", False
    def stop(self, how=signal.SIGTERM): self.proc.send_signal(how); self.proc.wait(10); self.look(); self.proc = None
    overs = 0
    def wake(self): self.proc.send_signal(signal.SIGUSR1)
    def button(self): self.proc.send_signal(signal.SIGUSR2)

    def get(self, path):
        """what its page gets"""
        if not self.browser: self.browser = Browser(self.port + 1); assert self.browser.login_with_button(self.proc), "no login"
        st, _, out = self.browser.call("GET", path); assert st == 200, (path, st); return json.loads(out)

    def look(self):
        """reads on in its log, which is emptied now and then as main.sh does"""
        with open(self.log, "rb") as g: g.seek(self.pos); new = g.read()
        new = new[:new.rfind(b"\n") + 1]; self.pos += len(new); self.bytes += len(new)
        for line in new.decode(errors="replace").splitlines():
            self.tail.append(line)
            if m := re.search(r"state: \w+ -> (\w+)", line): self.state = m[1].lower()
            elif m := re.search(r"alarm: (.*) rings", line): self.rings = True; self.rang[m[1]] += 1
            elif "alarm: off" in line: self.rings = False
            elif "a conversation is over" in line: self.overs += 1
            elif "said after it: " in line: self.put_off.update(set(re.findall(r"(?:thing|daily) \d+", line)))
            elif "what it cut goes on" in line: self.went.append(datetime.datetime.fromisoformat(line[:23] + "+00:00").timestamp())
        if self.pos > 1 << 20: os.truncate(self.log, 0); self.pos = 0
    def until(self, pred, what, secs=60):
        end = max(clock.now() + secs, 0); real = time.monotonic() + secs / SPEED + 2          # (a busy computer: two seconds of its own are always given)
        while True:
            self.look(); r = pred()
            if r: return r
            if self.proc.poll() is not None: raise AssertionError(f"{self.name} is gone ({self.proc.returncode}): {what}")
            if clock.now() > end and time.monotonic() > real: raise AssertionError(f"timeout: {what} ({self.state}, said {list(self.s.said)[-3:]})")
            time.sleep(0.002)
    def rest(self, secs=90):
        """until it does nothing; what rings is stopped"""
        since = [None]
        def done():
            if self.rings: self.button(); clock.sleep(1); return False
            if self.state != "idle" or live.sessions and not live.sessions[-1].over: since[0] = None; return False
            since[0] = since[0] or clock.now(); return clock.now() - since[0] > 0.8
        self.until(done, "it rests", secs)


class Watch:
    """What the Echo has and uses, at rest, all along"""
    WHAT = ("memory in use, kB", "of it from malloc, kB", "open files", "of them sockets", "threads", "state folder, kB", "files left over", "question to first sound, ms", "log, bytes a question")
    def __init__(self, echo): self.e, self.rows, self.sizes, self.asked, self.logged, self.most = echo, [], [], 0, 0, collections.Counter()
    def look(self, asked):
        e = self.e; e.rest(); clock.skip(400); e.rest(); clock.sleep(12); e.look(); p = f"/proc/{e.proc.pid}"      # (what a conversation leaves goes after five minutes, the connections after ten seconds)
        def links():
            for f in os.listdir(f"{p}/fd"):
                try: yield os.readlink(f"{p}/fd/{f}")
                except OSError: pass
        fds = list(links()); threads = len(os.listdir(f"{p}/task")); own = sum(int(l.split()[1]) for l in open(f"{p}/smaps_rollup") if l.startswith("Private_")); files = {n: os.path.getsize(e.f(n)) for n in os.listdir(e.dir)}
        # (last: the page's question has a connection and a thread of its own, which may still be there after the answer)
        paces = e.get("/api/direct")["month"]["last"]
        row = [own, clock.get(4 + e.slot) // 1024, len(fds), sum(x.startswith("socket:") for x in fds), threads, sum(files.values()) // 1024, sum(".tmp" in n for n in files), int(statistics.median(paces)) if paces else 0, (e.bytes - self.logged) // max(1, asked - self.asked)]
        self.asked, self.logged = asked, e.bytes; self.rows.append((clock.now(), row)); self.sizes.append(files); self.fds = fds
    def verdict(self, days):
        """the medians of the days after the first against those of the last ones; what grows is named"""
        n = len(self.rows); k = max(3, n // 8); first, last = self.rows[k // 2:k // 2 + k], self.rows[-k:]; bad = []
        mid = lambda rows, i: statistics.median(r[1][i] for r in rows)
        month = days > 5           # (less is too little to judge the pace by, and the lists and what was said still fill)
        may = [600 if month else 1500, 64 if month else 200, 0, 0, 0, None, 0, 150 if month else None, 200 if month else None]      # more than at the beginning, before it is a fault
        print(f"{'':30} {'start':>9} {'end':>9} {'most':>9}")
        for i, what in enumerate(self.WHAT):
            a, b, m = mid(first, i), mid(last, i), max(r[1][i] for r in self.rows); over = may[i] is not None and b > a + may[i]
            print(f"{what:30} {a:9.0f} {b:9.0f} {m:9.0f}  {'GROWS' if over else 'steady' if may[i] is not None else 'not judged'}")
            if over: bad.append(f"{what}: {a} -> {b}")
        for f in sorted(set().union(*self.sizes)):
            sizes = [s.get(f, 0) for s in self.sizes]
            if max(sizes) > 2000 or max(sizes) != min(sizes): print(f"  state/{f:28} {sizes[k // 2]:7} {sizes[-1]:7} {max(sizes):7}")
        return bad


class Month:
    """What happens in the home"""
    def __init__(self, a, b, s): self.a, self.b, self.s, self.n, self.rng, self.due, self.unanswered, self.watch, self.off, self.took = a, b, s, 0, random.Random(int(os.environ.get("MONTH_SEED", 7))), {}, 0, Watch(a), 0, collections.Counter()

    def begin(self, words, *steps, both=False):
        a, s = self.a, self.s; a.rest(); self.n += 1; s.words, s.steps[:], s.answer = words, steps, f"Answer {self.n}."; s.told.clear(); a.room(True)
        if both and self.b.proc: self.b.room(True); self.b.wake()
        self.at = clock.now(); a.wake()
    def ask(self, words, *steps, want=None, **kw):
        """a question, to the end of its answer; what the tools told.  WANT: what is said instead of the answer"""
        self.begin(words, *steps, **kw); want = want or self.s.answer
        try: self.a.until(lambda: any(want in x for x in list(self.s.said)[-6:]), f"{want!r} to {words!r}")
        finally: self.a.room(False); self.b.room(False)
        self.a.rest(); return list(self.s.told)
    def pass_(self, secs):
        """SECS of the home's day go by.  What is due then has its time: a ring is stopped, words are heard to their end"""
        end = clock.now() + secs
        while (left := end - clock.now()) > 0:
            now = clock.wall(); due = [x for t in json.load(open(self.a.f("direct-timers.json"))) if (x := (t["snoozed"] or t["due"]) - now) > -1]
            clock.skip(min([left] + [x + 0.5 for x in due])); self.a.rest()
    def tool(self, name, **args): return self.ask(self.rng.choice(("Do it.", "Buddy, do it.")), use(name, **args))

    # -------------------------------------------------------- what is asked and done
    def plain(self): self.ask(self.rng.choice(("What is two plus two?", "Buddy, tell me a joke.", "I live in Berlin and like tea " + "very " * self.rng.randrange(60) + "much.")))
    def both(self): self.ask("Who is nearer?", both=True)
    def timer(self):
        name = f"tea {self.n}"; secs = self.rng.randrange(60, 1500); r = self.tool("set_timer", seconds=secs, label=name)
        if r and r[0].get("started"): self.due[name] = clock.wall() + secs
    def reminder(self):
        name = f"thing {self.n}"; t = clock.wall() + self.rng.randrange(300, 20000); r = self.tool("set_reminder", text=name, at=time.strftime("%Y-%m-%dT%H:%M", time.localtime(t)), carry_out=self.n % 3 == 0)
        if r and r[0].get("set"): self.due[name] = t
    def lists(self): self.tool("lists", do="add", list="shopping", items=[f"Item {self.rng.randrange(70)}"]); self.tool("lists", do="clear" if self.rng.random() < 0.2 else "show", list="shopping")
    def memory(self): self.tool("remember", text=f"Fact {self.rng.randrange(60)}, asked for."); self.tool("forget", number=self.rng.randrange(1, 30))
    def small(self):
        for name, args in self.rng.sample([("list_timers", {}), ("set_volume", {"how": "to", "amount": self.rng.randrange(20, 60), "scale": "percent"}), ("calendar", {}), ("past_conversations", {"search": "tea"}), ("nonsense", {}), ("cancel_timer", {"number": 999})], 2): self.tool(name, **args)
        self.ask("Buddy, the lamp.", use("house__lamp"), use("room_sense"))
    def button(self):
        """the button while it thinks, or speaks"""
        self.s.hold["ai" if self.n % 2 else "tts"] = 2; self.begin("Wait."); asked = self.s.asked; self.a.until(lambda: self.s.asked > asked or self.a.state == "thinking", "it thinks"); clock.sleep(self.rng.random() * 3); self.a.button(); self.a.room(False); self.s.hold.clear(); self.a.rest()
    def again(self):
        """the wake word in the middle of a question"""
        self.begin("Wait."); clock.sleep(1 + self.rng.random() * 4); self.a.room(False); self.n += 1; self.s.words, self.s.steps[:], self.s.answer = "And now?", [], f"Answer {self.n}."; self.a.room(True); self.a.wake()
        self.a.until(lambda: any(self.s.answer in x for x in list(self.s.said)[-6:]), "the answer to the second one"); self.a.room(False); self.a.rest()
    def fails(self):
        for service, answer, words in (("ai", BUSY, "having trouble"), ("ai", (401, {"error": {"message": "invalid x-api-key"}}), "accept its key"), ("ai", (404, {"error": {"message": "model: x"}}), "know the model"), ("stt", (500, {}), "speech recognition is having trouble")):
            self.s.fail[service] = answer      # (all of them each time: a day has to show what a month would)
            try: self.ask("Hello?", want=words)
            finally: self.s.fail.clear()
        self.s.fail["tts"] = (503, {}); self.begin("Hello?"); clock.sleep(6); self.a.room(False); self.s.fail.clear(); self.a.rest(); self.plain()
    def radio(self):
        if self.rng.random() < 0.5: r = self.tool("radio", action="play", search="Smooth Jazz World")
        else: r = self.tool("radio", action="play", kind="podcast", search="99% Invisible")
        assert r and r[0].get("playing"), r
        clock.sleep(self.rng.randrange(10, 40)); self.plain(); clock.sleep(5)
        if self.rng.random() < 0.3: self.tool("radio", action="next"); clock.sleep(5)
        self.tool("radio", action="stop"); self.a.until(lambda: not radio.listening, "the end of the stream")
    def talk(self, how=None):
        """a live conversation, with a tool, talked over, and one of its ends"""
        n = len(live.sessions); self.begin("Talk to buddy.", use("start_conversation", **{"with": "buddy", "topic": False})); s = self.a.until(lambda: len(live.sessions) > n and len(live.sessions[-1].audio) > 6400 and live.sessions[-1], "a conversation"); self.a.room(False)
        for i in range(self.rng.randrange(1, 4)):
            s.voice(440, 6); clock.sleep(2)
            if i: self.a.room(True); clock.sleep(1.5); self.a.room(False); clock.sleep(1.5)
            s.heard(f"Words {self.n}."); s.tool(("list_timers", {})); clock.sleep(1); del s.audio[:]
        how = how or self.rng.choice(("button", "drop", "close", "goodbye"))
        if how == "button": self.a.button()
        elif how == "drop": s.drop()
        elif how == "close": s.close()
        elif how == "goodbye": s.tool(("end_conversation", {}))
        if how != "swallowed": self.a.until(lambda: s.over, "its end"); clock.sleep(2); self.a.rest(); del live.sessions[:-1]
        return s
    def page(self):
        a = self.a; d = a.get("/api/direct"); [a.get(p) for p in ("/api/state", "/api/direct-radio", "/api/phone")]; conf = json.loads(json.dumps(a.conf)); conf["place"] = f"Town {self.n}"
        if self.n % 2: conf["routes"][0]["model"] = f"c{self.n}"      # (which is tried then)
        st, _, out = a.browser.call("POST", "/api/direct", lambda c: b"save " + a.browser.seal2(c, json.dumps({"rev": d["rev"], **conf}).encode()).hex().encode()); full = b"saved" in out
        assert st == 200 or full, out
        a.browser.call("POST", "/api/direct", f"remember Typed {self.n % 50}.".encode()); clock.sleep(3); a.rest()
    def other(self):
        """the second Echo comes, goes, loses its power, starts without the time"""
        b = self.b
        if b.proc: b.stop(self.rng.choice((signal.SIGTERM, signal.SIGKILL))); return
        if self.rng.random() < 0.3:                         # started without the time: it has it after a while
            b.write("clock-from", ""); b.start(); clock.sleep(20); b.write("clock-from", "ntp")
        else: b.start()
        clock.skip(60); self.both(); self.tool("announce", echo="all", message=f"Dinner {self.n}."); self.tool("set_timer", echo="echo-b", seconds=600, label="there")
    def swallowed(self):
        """the Wi-Fi carries nothing for three minutes: while it is asked, in a conversation, in a podcast.  It says why within its time, and all is well after"""
        self.off += 1; phase = self.off % 3
        if phase == 0: s = self.talk("swallowed")
        elif phase == 1: self.tool("radio", action="play", kind="podcast", search="99% Invisible"); clock.sleep(5)
        self.s.swallow(True); heard = len(self.a.tail)
        try:
            if phase == 2: self.begin("Hello?"); self.a.until(lambda: self.a.state == "thinking", "it thinks"); self.a.room(False)
            clock.sleep(180); self.a.look()
            if phase == 2: assert self.a.state == "idle", f"it waits for nothing: {self.a.state}"
        finally: self.s.swallow(False)
        if phase == 0: s.drop(); clock.sleep(1); del live.sessions[:]
        self.a.rest(200); clock.sleep(5); self.plain(); self.tool("radio", action="stop"); self.a.rest()
    def back(self):
        """the clock is put back twenty minutes just after a question: what the Echo does by itself some minutes later does not wait for them"""
        self.plain(); clock.sleep(3); clock.set(clock.wall() - 1200); self.a.look(); n = self.a.overs
        clock.skip(400); self.a.until(lambda: self.a.overs > n, "a look through the conversation, with the clock put back", 30); self.a.rest()
    def unheard(self):
        """a routine is due while neither the AI nor the voice can be reached: it rings"""
        name = f"thing {90000 + self.n}"; self.a.rest(); self.tool("set_reminder", text=name, at=time.strftime("%Y-%m-%dT%H:%M", time.localtime(clock.wall() + 180)), carry_out=True)
        self.s.fail.update(ai=(503, {}), tts=(503, {})); was = self.a.rang[name]
        try: self.pass_(240); assert self.a.rang[name] == was + 1, f"{name}: nobody heard of it"
        finally: self.s.fail.clear()
    def full(self):
        """nothing more can be written: it goes on answering, and says what it could not keep; then there is room again"""
        with open(self.a.f("ballast"), "wb", buffering=0) as g:
            try:
                while g.write(bytes(4096)): pass
            except OSError: pass
        try:
            for _ in range(6): self.plain()
            r = self.tool("set_timer", seconds=900, label="lost"); assert "could not be saved" in str(r), r
            self.tool("remember", text="No room."); self.page()
        finally: os.remove(self.a.f("ballast"))
        self.plain(); self.timer()

    # -------------------------------------------------------- the days
    def live(self, days):
        a_day = 100 if days > 5 else 50; end = clock.now() + days * DAY; often = [self.plain] * 40 + [self.timer] * 6 + [self.reminder] * 5 + [self.lists] * 3 + [self.memory] * 3 + [self.small] * 5 + [self.button] * 6 + [self.again] * 6 + [self.fails] * 3 + [self.radio] * 3 + [self.talk] * 3 + [self.page] * 3 + [self.other] * 2
        rare = [self.swallowed, self.unheard, self.full, self.back, self.swallowed, lambda: clock.set(clock.wall() + 1000), self.swallowed, lambda: clock.set(clock.wall() - 30), self.full]
        at, seen, day, began, bag = 0, 0, 0, time.monotonic(), []
        for i, (h, d) in enumerate(((6, 3), (7, 2), (8, 1))): self.tool("set_alarm" if d == 3 else "set_reminder", **{"label" if d == 3 else "text": "wake up" if d == 3 else f"daily {i}"}, at=time.strftime("%Y-%m-%dT", time.localtime(clock.wall() + DAY)) + f"0{h}:45", repeat=["mon", "tue", "wed", "thu", "fri", "sat", "sun"], **({"carry_out": True} if d == 2 else {}))
        for what in dict.fromkeys(often): what()             # (each once, before anything is counted)
        self.watch.look(self.n)
        while clock.now() < end:
            bag = bag or self.rng.sample(often, len(often)); before = self.n; what = bag.pop(); t = time.monotonic(); what(); self.a.look(); self.took[what.__name__] += time.monotonic() - t
            if (clock.now() - 60) / DAY > (at + 1) * days / (len(rare) + 1) and at < len(rare): rare[at](); at += 1
            if self.n - seen >= min(25, 100 * days / 12): seen = self.n; self.watch.look(self.n)
            if int(clock.now() / DAY) > day: day = int(clock.now() / DAY); print(f"day {day:2}: {self.n} questions, {time.monotonic() - began:.0f} s, {self.watch.rows[-1][1]}", flush=True)
            left = max(self.n - before, 1) * DAY * 0.67 / a_day; h = time.localtime(clock.wall()).tm_hour
            self.pass_(left * self.rng.uniform(0.3, 1.7) if 5 <= h < 23 else 7 * HOUR)
        self.watch.look(self.n)


def heard(s, a, b):
    """how often a name was heard from the voice: not what a request came before, and once where a wake word cut it and it went on"""
    again = collections.Counter()
    for t in a.went + b.went: again.update(next((names for asked, names in s.asks if t - 1 <= asked < t + 30), ()))
    return lambda n: max(s.told_of[n] - a.put_off[n] - b.put_off[n] - again[n], min(s.told_of[n], 1))


def main():
    tmp = tempfile.mkdtemp(); ca, key = certificate(tmp); s = Services(ca, key); a = Echo("Echo A", 0, s, ca, os.environ[OWN]); b = Echo("Echo B", 1, s, ca, os.path.join(tmp, "b")); a.start(); m = Month(a, b, s)
    try:
        clock.skip(60); m.live(DAYS); bad = m.watch.verdict(DAYS)
        a.look(); b.look(); said = heard(s, a, b)
        late = [n for n, t in m.due.items() if t < clock.wall() - 3600]; times = lambda n: max(a.rang[n], said(n))        # (both: its voice broke off on the way, so it rang)
        odd = {n: times(n) for n in late if times(n) != 1}
        for n, h in (("wake up", 6), ("daily 1", 7), ("daily 2", 8)):        # (each morning from the second one on; one of the last hour may still be on its way)
            least, most = ((datetime.datetime.fromtimestamp(clock.wall() - ago) - datetime.timedelta(hours=h, minutes=45)).date() - datetime.date.fromtimestamp(START) for ago in (3600, 0))
            if a.rang[n] + s.told_of[n] < least.days or times(n) > most.days: odd[n] = f"{a.rang[n]} + {s.told_of[n]} times in {most.days} mornings"
        print(f"ok   {m.n} questions in {DAYS:g} days; {len(late)} timers, reminders and routines came due")
        print({k: round(v) for k, v in m.took.most_common()}, "each morning, rung and said:", {n: (a.rang[n], s.told_of[n]) for n in ("wake up", "daily 1", "daily 2")})
        assert not odd, odd
        assert not bad, bad
        print("PASS")
    except BaseException: print("\n".join(list(a.tail)[-60:])); raise
    finally:
        for e in (a, b): e.proc and e.proc.kill()
        os.unlink(clock.file); shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    if OWN not in os.environ:
        d = tempfile.mkdtemp(); os.execvpe("unshare", ["unshare", "-rnm", "sh", "-c", SETUP, "sh", d, sys.executable, os.path.abspath(__file__), str(DAYS)], dict(os.environ, **{OWN: d}))
    main()
