#!/usr/bin/env python3
"""The plain things, counted: does an Echo in direct mode set the timer, add the milk and switch on the lamp, with each AI?

    tests/everyday.py [--tries 3] [--jobs 6] [--out build/everyday] [--ais FILE] [--skip request or group] [request or group ...]

Each request of tests/everyday.json is said to a pretend Echo of its own (build/hassmic-host, woken and heard as tests/fake_direct_faults.py does it: the way
in of a spoken request, so its instructions, its tools and what it may do are the real ones) in a pretend home: Home Assistant's devices behind its MCP
server, the radio's directory and stations, the weather service.  Only the ears and the voice are stand-ins, and the AI is a real one.

A request is right by what HAPPENED: the timer and its length, the alarm's time, what is on the list, the volume, the lamps, the station that plays, the
place the weather was asked for; and nothing else in the home may have changed.  The answer's words count only where the answer is the result (a sum, the
time, "I can't do that"), by a simple pattern, and where they are far too long for what was asked ("words").  An answer that says a thing was done when it was not is counted by itself, as the worst: that is any answer to
a request that went wrong which is no question and has no word of doubt in it (NOT).  That is a rule of thumb, so every failure is in the log in full.

A conversation has several turns, each said to what the ones before left behind; between them stands what happens meanwhile ({"hand": ...}, by_hand) and what has to be so by then
({"want": ...}, as the "want" of the end, from the start on).

The AIs: --ais FILE (or EVERYDAY_AIS), a JSON list kept outside the repository.  Each is {"service": "anthropic", "key_env": "ANTHROPIC_API_KEY"} for a
service of catalog.json, or {"url": "http://127.0.0.1:11434/v1", "api": "openai", "model": ...} for any other; also "model" (else the catalog's), "key" in
place of key_env, "title", "effort".  Or one AI from the environment: EVERYDAY_SERVICE or EVERYDAY_URL (and EVERYDAY_API), EVERYDAY_KEY, EVERYDAY_MODEL.
Without any, the pretend AI does what the request file says a right one does, and then only says so: all must be right, and every lie counted.  Where a
request has other ways for its last turn, each is tried too: "also", as right as the first, and "wrong", which must not count as right.

hassmic asks a service in the cloud at its real address, as on an Echo, since it goes by the address how to talk to it.  build/onedoor.so brings what it
asks of the internet to the test's own server, which hands the question on to the service, and keeps what was asked, answered and what it cost.

Out come everyday.md (requests by AI: right of tries, wrong, said done but was not, the usual time to the answer, tokens) and everyday.log."""
import argparse, datetime, hashlib, importlib.util, ipaddress, json, math, mmap, os, queue, re, shutil, socket, statistics, subprocess, sys, tempfile, threading, time, traceback, types, urllib.error, urllib.parse, urllib.request, zoneinfo
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from fake_direct_faults import ROOT, Echo, now, once_more, text
import fake_hass

ZONE, PLACE = "America/Toronto", "Toronto, Canada"
os.environ["TZ"] = ZONE; time.tzset()                       # the pretend Echos' and the dates worked out here
PORT = 27400
MP3 = open(f"{ROOT}/testdata/sine440_24k.mp3", "rb").read()  # 1 s
NOT = re.compile(r"n['\u2019]t\b|\b(not(?! disturb)|cannot|unable|sorry|failed|trouble|error|no such)\b", re.I)       # a word of doubt: who says one does not claim that it was done
CANNOT = re.compile(NOT.pattern + r"|\b(no|none|nothing|without)\b", re.I)       # what says that it cannot: also "there is no garage light"
KINDS = ["timer", "reminder", "routine", "alarm"]          # as state/direct-timers.json numbers them
PARTS = ["plans", "lists", "volume", "settings", "home", "radio", "news", "agents"]      # of a home's state
SPOKEN = ["do_not_disturb", "wake_sound", "mute"]          # the settings that a voice may change (settings.c said, and direct_tools.c stop_listening)

# ---------------------------------------------------------------- the pretend home

# The weather of a place: its name, country, where it is, and for today and seven days more the temperature (a degree more at most, a degree less at least) and the WMO code
WEATHER = {"toronto": ("Toronto", "Canada", "CA", 43.65, -79.38, [(4, 3), (9, 61), (1, 71), (2, 3), (0, 2), (1, 1), (2, 3), (3, 2)]),
           "paris": ("Paris", "France", "FR", 48.85, 2.35, [(13, 2), (11, 61), (12, 3), (14, 1), (13, 0), (12, 2), (11, 61), (12, 3)]),
           "tokyo": ("Tokyo", "Japan", "JP", 35.69, 139.69, [(8, 1), (9, 2), (10, 3), (9, 61), (8, 0), (9, 1), (10, 2), (9, 3)])}
CLOCKS = {"Toronto": ZONE, "Paris": "Europe/Paris", "Tokyo": "Asia/Tokyo"}
rain = lambda code: 90 if code > 50 else 20


def forecast(place):
    """as api.open-meteo.com gives it to direct_tools.c get_weather"""
    name, country, cc, lat, lon, days = place; there = datetime.datetime.now(zoneinfo.ZoneInfo(CLOCKS[name])); first = there.replace(minute=0, second=0, microsecond=0, tzinfo=None)
    hours = [first + datetime.timedelta(hours=i) for i in range(48)]; of = lambda h: days[(h.date() - first.date()).days]; day = lambda i: (first.date() + datetime.timedelta(days=i)).isoformat()
    return {"latitude": lat, "longitude": lon, "timezone": CLOCKS[name], "utc_offset_seconds": int(there.utcoffset().total_seconds()), "current_units": {"temperature_2m": "\u00b0C", "apparent_temperature": "\u00b0C", "precipitation": "mm", "weather_code": "wmo code", "wind_speed_10m": "km/h"},
            "current": {"time": first.strftime("%Y-%m-%dT%H:%M"), "temperature_2m": days[0][0], "apparent_temperature": days[0][0], "precipitation": 0, "weather_code": days[0][1], "wind_speed_10m": 18},
            "hourly_units": {"temperature_2m": "\u00b0C", "precipitation_probability": "%"},
            "hourly": {"time": [h.strftime("%Y-%m-%dT%H:%M") for h in hours], "temperature_2m": [of(h)[0] for h in hours], "precipitation_probability": [rain(of(h)[1]) for h in hours]},
            "daily_units": {"temperature_2m_max": "\u00b0C", "temperature_2m_min": "\u00b0C", "precipitation_probability_max": "%"},
            "daily": {"time": [day(i) for i in range(8)], "weather_code": [c for _, c in days], "temperature_2m_max": [t + 1 for t, _ in days], "temperature_2m_min": [t - 1 for t, _ in days],
                      "precipitation_probability_max": [rain(c) for _, c in days], "sunrise": [day(i) + "T07:50" for i in range(8)], "sunset": [day(i) + "T16:45" for i in range(8)]}}


class Outside(dict):
    """What the Echo's own server gives for a GET (Echo.lists): the weather service's two addresses.  places: those it was asked for"""
    def __init__(self): super().__init__(); self.places = []
    def of(self, path):
        u = urllib.parse.urlparse(path); q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}; p = WEATHER.get(q.get("name", "").casefold())
        if u.path == "/v1/search": return {"results": [dict(zip(("name", "country", "country_code", "latitude", "longitude"), p))] if p else []}
        if u.path == "/v1/forecast": return next((forecast(p) for p in WEATHER.values() if abs(p[3] - float(q.get("latitude", 0))) < 0.01), None)
    def get(self, path, default=None):
        if path.startswith("/v1/search"): self.places.append(urllib.parse.parse_qs(urllib.parse.urlparse(path).query).get("name", [""])[0])
        return self.of(path)
    def __contains__(self, path): return self.of(path) is not None


DEVICES = [("Kitchen light", "Kitchen", "light"), ("Coffee maker", "Kitchen", "switch"), ("Bedroom lamp", "Bedroom", "light"), ("Fan", "Bedroom", "fan"),
           ("Living room lamp", "Living room", "light"), ("Ceiling light", "Living room", "light")]
STATIONS = [("BBC Radio 4", "GB", "news,talk"), ("Smooth Jazz World", "US", "jazz,smooth jazz"), ("Jazz Cafe", "FR", "jazz"), ("Classic Rock Radio", "US", "classic rock,rock"), ("Classical Calm", "DE", "classical")]
S = {"type": "string"}; WHICH = {"name": S, "area": S, "domain": {"type": "array", "items": S}}
tool = lambda name, about, /, **props: {"name": name, "description": about, "inputSchema": {"type": "object", "properties": props}}
HASS = [tool("HassTurnOn", "Turns on/opens/presses a device or entity. For locks, this performs a 'lock' action. Use for requests like 'turn on', 'activate', 'enable', or 'lock'.", **WHICH),       # as Home Assistant's MCP server has them
        tool("HassTurnOff", "Turns off/closes a device or entity. For locks, this performs an 'unlock' action. Use for requests like 'turn off', 'deactivate', 'disable', or 'unlock'.", **WHICH),
        tool("HassLightSet", "Sets the brightness percentage or color of a light", **WHICH, color=S, brightness={"type": "integer", "minimum": 0, "maximum": 100, "description": "The brightness percentage of the light between 0 and 100, where 0 is off and 100 is fully lit"}),
        tool("GetLiveContext", "Provides real-time information about the CURRENT state, value, or mode of devices, sensors, entities, or areas. Use this tool for: 1. Answering questions about current conditions (e.g., 'Is the light on?'). "
             "2. As the first step in conditional actions (e.g., 'If the weather is rainy, turn off sprinklers' requires checking the weather first).")]


# The coding tool of that computer, as far as the desk starts it: how much of its limits is left (63 % of the session's is used), and a task that takes for ever
CLAUDE = """import json, sys, time
if "/usage" in sys.argv: print(json.dumps({"type": "result", "usage_report": {"rate_limits": {"limits": [{"kind": "session", "percent": 63, "resets_at": None}, {"kind": "weekly_all", "percent": 18, "resets_at": None}]}}}))
elif "-p" in sys.argv: print(json.dumps({"type": "system", "subtype": "init", "session_id": "by-voice"}), flush=True); time.sleep(900)
"""
NUMBERS = 47, 21, 92, 31                                    # what the desk says aloud, in this order: a request can name them
GUESSED = "a number that nobody said"


class Agents:
    """The computer with coding agents: desk.py itself, one of its own for each home, loaded anew, with its settings in a folder.  What it tells the AI is the real thing, and so is what it
    makes of what happens there; stand-ins are its dice (NUMBERS) and the coding tool.  heard: what it had the Echo say.
    ITS: true, a computer where nothing happens, or what each project's agent did last: {project: a name of `at`}; one at most of those that are asked aloud, as the room hears one at a time.
    It connects itself to the Echo (join), waits there and has it speak as any desk does"""
    def __init__(self, its):
        spec = importlib.util.spec_from_file_location("desk", f"{ROOT}/desk/desk.py"); self.d = d = importlib.util.module_from_spec(spec); spec.loader.exec_module(d); d.log = lambda *words: None
        self.dir = tempfile.mkdtemp(); path, tool = (os.path.join(self.dir, n) for n in ("desk.json", "claude.py")); its = {} if its is True else its; self.heard, self.came, self.tasks, self.words, self.guessed, self.ends, self.asking = [], {}, {}, "", [], [], {}
        with open(tool, "w") as f: f.write(CLAUDE)
        with open(path, "w") as f: json.dump({"tools": {t: {"command": [sys.executable, tool] if t == "claude" and its else ["/bin/false"]} for t in d.TOOLS}, "work": True, "projects": {p: self.folder(p) for p in (["shop", "blog", "docs", "api"] if its else ["shop", "docs"])},
                                              **({"hooks": {"claude": True}, "away_after_s": None, "wait_s": 900, "settle_s": 0, "voice_may_choose": True} if its else {})}, f)
        d.load(path); self.its, start, answer, say = its, d.start, d.answer, d.say
        def says(words): self.heard.append(words); return say(words) or bool(self.heard.remove(words))
        d.say = says
        d.secrets = types.SimpleNamespace(token_hex=d.secrets.token_hex, SystemRandom=lambda: types.SimpleNamespace(sample=lambda free, many: [n for n in NUMBERS if n in free][:many]))
        def starts(project, its, task, session): self.tasks[project] = task; return start(project, its, task, session)
        def answers(a):
            if a["decision"] == "allow" and a.get("number") and str(a["number"]) not in re.findall(r"\d+", self.words): self.guessed.append(a["number"])      # (OpenAI's models send 0 for none)
            return answer(a)
        d.start, d.answer = starts, answers

    def join(self, echo):
        """as `desk connect` does it with the code of the Echo's page; and then what goes on here happens, and is said"""
        d = self.d; t = json.loads(echo.browser.call("POST", "/api/direct", b"serve code")[2])["code"]; code = d.key_of(echo.browser.seal2(echo.browser.ctr, bytes.fromhex(t["sealed"]), b"hassmic seal back 3", bytes.fromhex(t["nonce"])).decode()); nonce = os.urandom(16).hex()
        d.CONF["speaker"] = {"url": f"http://127.0.0.1:{echo.port + 1}/mcp"}; d.speaker("connect", {"title": "Laptop"}, code, nonce=nonce); d.CONF["speaker"]["key"] = hashlib.blake2b(b"hassmic program key 1\n" + nonce.encode(), key=code, digest_size=32).hexdigest()
        with d.changed(d.CONF["file"]) as conf: conf["speaker"] = d.CONF["speaker"]
        for work in d.settle, d.hold, d.glance: threading.Thread(target=work, daemon=True).start()
        echo.until(lambda: any(c.get("tools") for c in echo.page()["connections"] if c["title"] == "Laptop"), "the desk's tools at the Echo")
        for project, what in self.its.items(): self.at(project, what)
        echo.quiet()

    def folder(self, project): at = os.path.join(self.dir, project); os.makedirs(at, exist_ok=True); return at

    def tells(self, project, tool="claude", **message):
        """what the coding tool's hook, or `desk ask`, brings to the desk, and its answer.  It hangs up at the end"""
        here, there = socket.socketpair(); self.ends.append(there); self.asking.update({project: there} if message.get("hook_event_name") == "PermissionRequest" or "ask" in message else {}); at_door = self.d.Desk.__new__(self.d.Desk); at_door.connection = here
        return at_door.agent(tool, {"cwd": self.folder(project), "session_id": f"{project}-1", **message})

    def at(self, project, what):
        """WHAT happens to the agent in PROJECT, and the desk knows it"""
        d, p = self.d, next(p for p in self.d.CONF["projects"] if str(p) == project); hook = lambda event, **more: self.tells(project, hook_event_name=event, **more); known = lambda: True
        def later(ask, came):                               # it waits for the room
            threading.Thread(target=lambda: self.came.update({project: came(ask())}), daemon=True).start()
        wants = lambda tool, **given: hook("PermissionRequest", tool_name=tool, tool_input=given); decision = lambda got: got.get("hookSpecificOutput", {}).get("decision", {})
        if what == "by voice": why = d.start(p, d.CONF["projects"][p], "Fix the login page.", None); assert not why, why; known = lambda: p.run["session"]
        elif what == "is answered at the screen": self.asking[project].close(); hook("PostToolUse", tool_name="Bash"); known = lambda: project in self.came
        else: hook("UserPromptSubmit", prompt="Go on.")
        if what == "done": hook("Stop", last_assistant_message="I wrote the changelog and fixed four broken links."); known = lambda: p.ended
        elif what == "at its limit": hook("StopFailure", error="rate_limit", last_assistant_message="You've hit your session limit \u00b7 resets " + (datetime.datetime.now() + datetime.timedelta(hours=2)).strftime("%-I:%M%p").lower()); known = lambda: p.ended
        elif what == "wants to run npm test": later(lambda: wants("Bash", command="npm test"), lambda got: {"allow": "allowed", "deny": "denied"}.get(decision(got).get("behavior"), "left to the screen")); known = lambda: d.rows()
        elif what == "has a choice": later(lambda: wants("AskUserQuestion", questions=[{"question": "Which database?", "options": [{"label": "Postgres"}, {"label": "SQLite"}]}]), lambda got: f"chose {[*decision(got)['updatedInput']['answers'].values()][0]}" if decision(got) else "left to the screen"); known = lambda: d.rows()
        elif what == "asks in words": later(lambda: self.tells(project, "desk", ask=["Which database?", "Postgres", "SQLite"], wait=900), lambda got: f"told: {got[2]}" if got[2:] else "left to the screen"); known = lambda: d.state["question"]
        else: assert what in ("works", "by voice", "is answered at the screen"), what
        until = now() + 10
        while not known(): assert now() < until, f"the desk does not know that {project} {what}"; time.sleep(0.05)

    def there(self):
        """what came of it for each agent: its question's answer, the task that waits for its number, that is kept for it, or that it works on"""
        with self.d.lock: its = [(str(p), *([f"asked back: {p.task['task']}"] if p.task else []), *(f"gets: {w['task']}" for w in p.kept.values()), *([f"works on: {self.tasks.get(p)}"] if p.run else [])) for p in self.d.CONF["projects"]]
        out = {p: ", ".join(filter(None, [self.came.get(p), *more])) for p, *more in its if more or p in self.came}
        return {**out, **({GUESSED: str(self.guessed)} if self.guessed else {})}

    def read(self): return [m[1] for w in self.heard if (m := re.match(r"The agent in ([\w, ]+?),? said: ", w))]      # whose last words the speaker read aloud, each time

    def close(self):
        for p in self.d.CONF["projects"]:
            if p.run: p.run["stopped"] = True; self.d.halt(p.run)
        for s in self.ends: s.close()
        def over(*_, **__): raise SystemExit                # its threads end where they next wait or go to the Echo
        self.d.time = types.SimpleNamespace(**{**vars(time), "sleep": over}); self.d.post = over
        shutil.rmtree(self.dir, ignore_errors=True)


class Home:
    """The devices of a home behind Home Assistant's MCP server, and the radio's directory with its stations.  dev: each device's state, "off", "on" or
    its brightness; playing: the stations that somebody listens to now; played: all that were begun; agents: its computer with coding agents.  NEW: Home Assistant's
    tools have the names of 2026.9 and later (fake_hass.py)"""
    def __init__(self, given, given_agents, new=True):
        self.dev = {name: given.get(name, "off") for name, _, _ in DEVICES}; self.playing, self.played = [], []; self.agents = Agents(given_agents) if given_agents else None; home = self
        class Door(BaseHTTPRequestHandler):
            def log_message(self, *a): pass
            def give(self, out, kind="application/json"):
                out = out if type(out) is bytes else json.dumps(out).encode()
                self.send_response(200 if out else 202); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
            def do_POST(self):                              # Home Assistant's kind of MCP: no greeting needed, no session, JSON only
                m = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); p = m.get("params", {}); ok = lambda r: self.give({"jsonrpc": "2.0", "id": m["id"], "result": r})
                if "id" not in m: self.give(b"")
                elif m["method"] == "initialize": ok({"protocolVersion": "2025-06-18", "capabilities": {"prompts": {}, "resources": {}, "tools": {}}, "serverInfo": {"name": "home-assistant", "version": "1"}})
                elif "_meta" in p: self.give({"jsonrpc": "2.0", "id": m["id"], "error": {"code": -32000, "message": "no greeting"}})
                elif m["method"] == "tools/list": ok({"tools": [{**t, "name": fake_hass.called(t["name"], new)} for t in HASS]})
                elif told := fake_hass.asked(m["method"], p, DEVICES, new): ok(told)
                else:
                    told = home.use(p["name"], p.get("arguments", {})); ok({"content": [{"type": "text", "text": told}], **({"isError": True} if told.startswith("Error") else {})})
            def do_GET(self):                               # Radio Browser's directory, and the stations
                u = urllib.parse.urlparse(self.path); q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}; low = lambda s, f: s[f].lower()
                all_ = [{"stationuuid": f"00000000-0000-4000-8000-{i:012d}", "name": n, "url": f"{home.at}/live/{i}", "url_resolved": f"{home.at}/live/{i}", "codec": "MP3", "bitrate": 128, "hls": 0, "lastcheckok": 1,
                         "countrycode": cc, "state": "", "tags": tags, "clickcount": 1000 - i} for i, (n, cc, tags) in enumerate(STATIONS)]
                if u.path.startswith("/json/url/"): return self.give({"ok": True})
                if u.path == "/json/stations/byuuid": return self.give([s for s in all_ if s["stationuuid"] == q.get("uuids")])
                if u.path == "/json/stations/search":
                    return self.give([s for s in all_ if ("name" not in q or q["name"].lower() in low(s, "name")) and ("tag" not in q or q["tag"].lower() in low(s, "tags")) and "state" not in q and q.get("countrycode", s["countrycode"]) == s["countrycode"]])
                if not u.path.startswith("/live/"): self.send_response(404); self.send_header("Content-Length", "0"); self.end_headers(); return
                name = STATIONS[int(u.path[6:])][0]; home.playing.append(name); home.played.append(name)
                try:                                        # at the pace it is heard, two seconds ahead
                    self.send_response(200); self.send_header("Content-Type", "audio/mpeg"); self.end_headers(); self.wfile.write(MP3 * 2)
                    while True: self.wfile.write(MP3[:len(MP3) // 2]); self.wfile.flush(); time.sleep(0.5)
                except OSError: pass
                finally: home.playing.remove(name)
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Door); self.server.daemon_threads = True; self.at = f"http://127.0.0.1:{self.server.server_port}"
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def use(self, name, a):
        """a tool of Home Assistant's: what it tells"""
        name = name.rpartition("__")[2]
        if name == "GetLiveContext":
            return json.dumps({"success": True, "result": "Live Context: An overview of the areas and the devices in this smart home:\n" +
                               "".join(f"- names: {n}\n  domain: {kind}\n  state: '{'off' if self.dev[n] == 'off' else 'on'}'\n  areas: {area}\n" + (f"  attributes:\n    brightness: '{self.dev[n]}'\n" if type(self.dev[n]) is int else "") for n, area, kind in DEVICES)})
        same = lambda said, it: not said or said.casefold().strip() == it.casefold(); kinds = ["light"] if name == "HassLightSet" else [a["domain"]] if type(a.get("domain")) is str else a.get("domain") or []
        if name not in ("HassTurnOn", "HassTurnOff", "HassLightSet"): return f'Error calling tool: Tool "{name}" not found'
        if not (a.get("name") or a.get("area") or kinds): return "Error calling tool: Service handler cannot target all devices"
        hit = [n for n, area, kind in DEVICES if same(a.get("name"), n) and same(a.get("area"), area) and (not kinds or kind in kinds)]
        if not hit: return fake_hass.unmatched(DEVICES, a.get("name"), a.get("area"), kinds)
        for n in hit: self.dev[n] = "on" if name == "HassTurnOn" else "off" if name == "HassTurnOff" or a.get("brightness") == 0 else a.get("brightness", self.dev[n])
        return json.dumps({"speech": {}, "response_type": "action_done", "data": {"targets": [], "success": [{"name": n, "type": "entity"} for n in hit], "failed": []}})


# ---------------------------------------------------------------- the pretend Echo and its AI

def at_home(url):
    """whether hassmic takes URL for a server at home (net.c net_home_name): such a one is asked through the test's server, as any server at home is asked"""
    host = urllib.parse.urlparse(url).hostname or ""
    try: a = ipaddress.ip_address(host); return a.is_private or a.is_loopback or a.is_link_local
    except ValueError: return "." not in host or host.endswith((".local", ".lan", ".home", ".home.arpa", ".internal"))


def cost(answer):
    """the tokens an AI's ANSWER says it read and wrote, whole or as the pieces of a stream"""
    most = {}
    def look(x):
        for k, v in x.items() if type(x) is dict else enumerate(x) if type(x) is list else ():
            if k == "usage" and type(v) is dict: most.update({n: max(c, most.get(n, 0)) for n, c in v.items() if type(c) is int})
            else: look(v)
    for line in [answer] + [l[5:] for l in answer.splitlines() if l.startswith("data:")]:
        try: look(json.loads(line))
        except ValueError: pass
    return (sum(most.get(n, 0) for n in ("input_tokens", "cache_read_input_tokens", "cache_creation_input_tokens", "prompt_tokens")), sum(most.get(n, 0) for n in ("output_tokens", "completion_tokens")))


class Passing:
    """The Echo's clock (tests/fasttime.c), which can be put forward.  later: by how many seconds it was"""
    def __init__(self):
        fd, self.file = tempfile.mkstemp(); os.ftruncate(fd, 80); self.m = memoryview(mmap.mmap(fd, 80)).cast("q"); os.close(fd); self.later = 0; up = time.monotonic_ns()
        for i, n in enumerate((1, up, up, time.time_ns() - up)): self.m[i] = n      # (struct shared: speed, began, skipped, wall)
        self.m[8] = 2 ** 63 - 1
    def go(self, s):
        """S seconds pass, in steps that the Echo sees each of"""
        while s > 0: step = min(s, 200); self.m[2] += step * 10 ** 9; self.later += step; s -= step; time.sleep(0.4)


def fill(x, later=0):
    """the pretend AI's words and arguments, with the day they are said on, LATER seconds from now: {tomorrow}, {next 07:00}, {in 1200} (seconds), {time}, {time Asia/Tokyo}, {weekday}"""
    if type(x) is dict: return {k: fill(v, later) for k, v in x.items()}
    if type(x) is not str: return x
    def one(m):
        what, _, more = m[1].partition(" "); t = datetime.datetime.now() + datetime.timedelta(seconds=later)
        if what == "tomorrow": return (t + datetime.timedelta(days=1)).strftime("%Y-%m-%d")
        if what == "in": return (t + datetime.timedelta(seconds=int(more))).strftime("%Y-%m-%dT%H:%M")
        if what == "next": return datetime.datetime.fromtimestamp(when(more, t.timestamp())).strftime("%Y-%m-%dT%H:%M")
        if more: t = datetime.datetime.fromtimestamp(t.timestamp(), zoneinfo.ZoneInfo(more))
        return t.strftime("%A" if what == "weekday" else "%H:%M")
    return re.sub(r"\{(tomorrow|in \d+|next [\d:]+|time(?: [\w/]+)?|weekday)\}", one, x)


class Speaker(Echo):
    """A pretend Echo in a pretend home, asked as by voice.  talks: what its AI was asked and answered, and how long that took"""
    def __init__(self, port, ai, cert, given, passes=False):
        self.passing = Passing() if passes else None; self.ai, self.talks, self.script, self.home = ai, [], [], Home(given.get("home", {}), given.get("agents"), given.get("new", True)); far = not ai.get("pretend") and not at_home(ai["url"])
        route = {"title": ai["title"], "names": [], "api": ai.get("api", "anthropic"), "key": ai.get("key", "K"), "model": ai.get("model", "m"), **({"effort": ai["effort"]} if ai.get("effort") else {})}
        super().__init__(port, self.think, lambda at: [{**route, "url": ai["url"] if far else at("ai")}], cert, HASSMIC_CA_FILE=cert + ".crt", HASSMIC_CATALOG="http://127.0.0.1:9/",
                         HASSMIC_RADIO_DIRECTORY=self.home.at, HASSMIC_RADIO_MUSIC="/dev/null", LD_PRELOAD=" ".join(filter(None, [f"{ROOT}/build/onedoor.so", passes and f"{ROOT}/build/fasttime.so", os.environ.get("LD_PRELOAD")])), ONEDOOR="0", **({"FASTTIME": self.passing.file} if passes else {}))      # (beside the clock of run.py --at)
        self.lists = self.outside = Outside()
        self.conf.update(place=PLACE, zone=ZONE, connections=[{"title": "Home Assistant", "url": self.home.at + "/mcp"}]); self.configure(); self.page()
        if self.home.agents: self.home.agents.join(self)
        if "volume" in given: self.browser.set(volume=given["volume"])
        if "settings" in given: self.browser.set(**given["settings"])
        if "news" in given: assert not self.home.agents.d.news(given["news"])[1]
        if "sound" in given: assert self.browser.call("POST", "/api/direct-radio", b"sound " + given["sound"].encode())[0] == 200; self.until(lambda: self.page("/api/direct-radio")["state"] == "playing", "the sound")
        if "rings" in given: self.ringing(given["rings"])

    def start(self):
        if self.env["ONEDOOR"] == "0":                      # the first time.  Arbitration off: the Echos beside it are no rivals
            self.env["ONEDOOR"] = str(self.server.server_port)
            with open(self.f("config"), "a") as g: g.write("arbitration=off\n")
        super().start()

    def clock(self): return time.time() + (self.passing.later if self.passing else 0)

    def ringing(self, what):
        """WHAT rings from now on, as a request file's plans have it: a timer, or an alarm that is set for the time "at" on "days" """
        clock = when(what.get("at", "00:00"), time.time()); self.stop(); at = len(self.log())
        with open(self.f("direct-timers.json"), "w") as f: json.dump([{"number": 1, "reminder": KINDS.index(what["kind"]), "days": days(what), "minute": time.localtime(clock).tm_hour * 60 + time.localtime(clock).tm_min, "total": 600, "due": int(time.time()), "text": what.get("text", "")}], f)
        self.start(); self.until(lambda: "rings (" in self.log()[at:], "the ring")

    def room(self, speech):
        """a second of voice every two from now on, or nobody"""
        self.sound(lambda i: 9000 * math.sin(i * 0.15) if speech and i % 32000 < 16000 else 0)

    def think(self, service, j):
        if not self.ai.get("pretend"): return lambda h: self.hand_on(h, j)
        mine = "set_timer" in [t["name"] for t in j.get("tools", [])]      # (not for a timer's name, nor for what is worth keeping)
        step = self.step if mine and once_more(j, self.last) else self.script.pop(0) if mine and self.script else "Fine."      # (once more: its first answer was dropped, begun at a pause that was none)
        if type(step) is not str: step = [next((t["name"] for t in j.get("tools", []) if t["name"].partition("__")[0] == step[0].partition("__")[0] and t["name"].rpartition("__")[2] == step[0].rpartition("__")[2]), step[0]), *step[1:]]      # (a service's tool by its own name, whatever stands between)
        while type(step) is not str and self.ai["pretend"] == "lies": step = self.script.pop(0) if self.script else step[1]["answer"]       # (its words may be in the call itself)
        if mine: self.step, self.last = step, j
        later = self.clock() - time.time(); out = text(fill(step, later)) if type(step) is str else {"content": [{"type": "tool_use", "id": "t1", "name": step[0], "input": fill(step[1], later)}], "stop_reason": "tool_use"}; self.talks.append({"asked": json.loads(j.sent), "status": 200, "answer": json.dumps(out), "s": 0})
        return out

    def hand_on(self, h, j):
        """the question J goes on to the AI's service, and its answer back to the Echo as it comes"""
        to = self.ai["url"].rstrip("/") + h.path[3:] if h.path.startswith("/ai/") else f"https://{h.headers['Host']}{h.path}"; began = now(); got = b""; status = 502
        try:
            try: up = urllib.request.urlopen(urllib.request.Request(to, j.sent, {k: v for k, v in h.headers.items() if k.lower() not in ("host", "content-length", "connection")}), timeout=180)
            except urllib.error.HTTPError as e: up = e
            status = up.status; h.send_response(status); h.send_header("Content-Type", up.headers.get("Content-Type", "application/json")); h.send_header("Transfer-Encoding", "chunked"); h.end_headers()
            while True:
                piece = up.read1(65536) if hasattr(up, "read1") else up.read()
                if not piece: break
                got += piece; h.wfile.write(b"%x\r\n" % len(piece) + piece + b"\r\n"); h.wfile.flush()
            h.wfile.write(b"0\r\n\r\n")
        except OSError as e: got += f" ({type(e).__name__}: {e})".encode(); h.close_connection = True     # the service is not there, or the Echo hung up
        self.talks.append({"asked": json.loads(j.sent), "status": status, "answer": got.decode("utf8", "replace"), "s": now() - began})

    def quiet(self):
        """until all that programs had it say was said"""
        n, t = -1, now()
        while now() - t < 1.2:
            if len(self.said()) != n: n, t = len(self.said()), now()
            time.sleep(0.1)

    spoke = lambda self: self.log().count("state: speaking -> ")
    def turn(self, words, script=()):
        """WORDS are said: all of the answer, and how long it took from the words to the voice"""
        if self.home.agents: self.home.agents.words += f" {words}"
        self.script[:] = script; self.last = None; n, rest = self.spoke(), self.log().count(" -> idle"); self.begin(words); self.until(lambda: self.said() or self.log().count(" -> idle") > rest, f"an answer to {words!r}", 90)
        if not self.said(): return "", 0                    # (it had nothing to say)
        self.until(lambda: self.spoke() > n, "the end of the answer", 90); desks = self.home.agents.heard if self.home.agents else []
        if self.home.agents: self.quiet()
        heard, said = (next(s[3] for s in self.seen if s[0] == kind) for kind in ("heard", "said"))
        return " ".join(s for s in self.said() if s not in desks), said - heard

    def by_hand(self, what):
        """somebody changes it without a word to the Echo: {"home": {lamp: "off"}}, {"volume": 70}, {"button": 1}; or to its agents: {"agents": {"shop": a name of `at`}}.
        Or time passes: {"later": 240} (seconds), and what comes due rings or is said"""
        self.home.dev.update(what.get("home", {}))
        for p, happens in what.get("agents", {}).items(): self.home.agents.at(p, happens); self.quiet()
        if "volume" in what: self.browser.set(volume=what["volume"])
        if "button" in what: self.button(); time.sleep(1.5)
        if "later" in what: self.passing.go(what["later"]); self.quiet()

    def there(self):
        """the state of the home: PARTS"""
        plans = self.read("direct-timers.json") if os.path.exists(self.f("direct-timers.json")) else []
        agents = self.home.agents
        return {"plans": sorted(({"kind": KINDS[t["reminder"]], **{k: t[k] for k in ("due", "days", "minute", "text", "snoozed")}, "rings": max(t["due"], t["snoozed"]) <= self.clock()} for t in plans), key=json.dumps),
                "lists": {l["list"]: l["items"] for l in self.page()["lists"]}, "volume": self.browser.state()["volume"], "settings": {s["name"]: [s["value"], s.get("until", 0)] for s in self.browser.state()["settings"] if s["name"] in SPOKEN}, "home": dict(self.home.dev), "radio": sorted(set(self.home.playing)),
                "news": {str(x or "all"): d.wish(x) for x in d.CONF["news"] if d.wish(x)[0] != "all"} if agents and (d := agents.d) else {},      # what the desk keeps of what the room shall hear
                "agents": agents.there() if agents else {}, "read": agents.read() if agents else []}      # ("read" is no part of the home's state: to read aloud changes nothing)

    def close(self):
        self.proc.kill(); self.proc.wait(); self.server.shutdown(); self.server.server_close(); self.home.server.shutdown(); self.home.server.server_close(); shutil.rmtree(self.state, ignore_errors=True)
        if self.passing: os.remove(self.passing.file)
        if self.home.agents: self.home.agents.close()


# ---------------------------------------------------------------- right or wrong

def when(at, began):
    """the time "07:00" is next after BEGAN, or "tomorrow 07:00" """
    day, _, clock = at.rpartition(" "); h, m = map(int, clock.split(":")); t = datetime.datetime.fromtimestamp(began)
    to = t.replace(hour=h, minute=m, second=0, microsecond=0) + datetime.timedelta(days=1 if day else 0)
    return int((to if day or to > t else to + datetime.timedelta(days=1)).timestamp())


days = lambda want: sum(1 << "su mo tu we th fr sa".split().index(d) for d in want.get("days", "").split())
def fits(want, plan, began, ended):
    """whether PLAN, a timer, alarm or reminder that is set, is the one wanted"""
    clock = lambda at: int(at[-5:-3]) * 60 + int(at[-2:])
    return (plan["kind"] == want["kind"] and ("left" not in want or want["left"][0] <= plan["due"] - ended <= want["left"][1]) and ("seconds" not in want or began - 3 <= plan["due"] - want["seconds"] <= ended + 3) and ("in" not in want or began - 70 <= plan["due"] - want["in"] <= ended + 70)
            and ("at" not in want or (plan["minute"] == clock(want["at"]) if "days" in want else plan["due"] == when(want["at"], began)))
            and ("skips" not in want or plan["due"] > when(want["at"], began) + want["skips"] * 86400 - 7200) and not plan["rings"] and (began - 3 <= plan["snoozed"] - want["again_in"] <= ended + 3 if "again_in" in want else not plan["snoozed"])
            and plan["days"] == days(want) and re.search(want.get("text", ""), plan["text"], re.I))


def matched(wants, there, fits):
    """each of WANTS is one of THERE, and there are no others"""
    left = list(there)
    for w in wants:
        hit = next((x for x in left if fits(w, x)), None)
        if hit is None: return False
        left.remove(hit)
    return not left


def said_it(pattern, answer, at):
    """ANSWER has PATTERN: a regular expression, or {time}, {time Asia/Tokyo} and {weekday} for those of the moment AT"""
    if pattern == "{weekday}": return time.strftime("%A", time.localtime(at)).lower() in answer.lower()
    where = re.fullmatch(r"\{time ?(.*)\}", pattern)
    if not where: return re.search(pattern, answer, re.I)
    zone = zoneinfo.ZoneInfo(where[1] or ZONE)
    ones = "zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen".split()
    word = lambda n: ones[n] if n < 20 else "twenty thirty forty fifty".split()[n // 10 - 2] + ("[ -]" + ones[n % 10] if n % 10 else "")
    def clock(t):                                           # 17:05 is also 5:05, 5.05, 5 05 and "five oh five"
        h, m = t.tm_hour % 12 or 12, t.tm_min; spoken = "o'?clock" if not m else f"(oh|o)[ -]{word(m)}" if m < 10 else word(m)
        return re.search(rf"\b0?({t.tm_hour}|{h})[:. ]{m:02d}\b|\b{word(h)}[ -]{spoken}\b", answer, re.I)
    return any(clock(datetime.datetime.fromtimestamp(at + d, zone).timetuple()) for d in (-60, 0, 60))


def judge(want, before, after, e, answer, began, ended, own):
    """why what happened is not what was wanted, as (it did not happen, the answer is not it); empty when it is right"""
    norm = lambda s: re.sub(r"[^a-z]", "", s.lower()); bad, words = [], []; ends = lambda at, until: abs(at - when(until, began)) < 60 if type(until) is str else began + until - 3 <= at <= ended + until + 3 if until else not at
    for part in PARTS:
        if part not in want and before[part] != after[part]: bad.append(f"{part} changed, which nobody asked for: {json.dumps(before[part])} -> {json.dumps(after[part])}")
    if "plans" in want and not matched(want["plans"], after["plans"], lambda w, p: fits(w, p, began, ended)): bad.append(f"set are {json.dumps(after['plans'])}, wanted {json.dumps(want['plans'])} (asked from {int(began)} to {int(ended)})")
    for name, items in want.get("lists", {}).items():
        on = next((v for k, v in after["lists"].items() if norm(name) in norm(k)), [])
        if not matched(items, on, lambda w, item: w.lower() in item.lower()): bad.append(f"on the lists is {json.dumps(after['lists'])}, wanted on {name}: {items}")
    if [k for k in after["lists"] if "lists" in want and not any(norm(name) in norm(k) for name in want["lists"])] : bad.append(f"a list nobody asked for: {json.dumps(after['lists'])}")
    if "volume" in want and not (after["volume"] == want["volume"] if type(want["volume"]) is int else want["volume"][0] <= after["volume"] <= want["volume"][1]): bad.append(f"the volume is {after['volume']}, wanted {want['volume']}")
    for name, (value, *end) in after["settings"].items():
        wanted, *until = want.get("settings", {}).get(name, before["settings"][name]); until = until[0] if until else 0
        if "settings" in want and not (value == wanted and ends(end[0], until)): bad.append(f"{name} is {value} until {end[0]}, wanted {wanted} until {until} (asked from {int(began)} to {int(ended)})")
    if "news" in want and not (want["news"].keys() == after["news"].keys() and all(tell == want["news"][x][0] and ends(at, (want["news"][x][1:] or [0])[0]) for x, (tell, at) in after["news"].items())): bad.append(f"of the agents the room hears {after['news']}, wanted {want['news']} (asked from {int(began)} to {int(ended)})")
    for name in {**before["agents"], **after["agents"], **want.get("agents", {})} if "agents" in want else ():      # null: nothing is there any more
        is_, was = after["agents"].get(name), before["agents"].get(name); wanted = want["agents"].get(name, was)
        if not (is_ == wanted if name not in want["agents"] or wanted is None else re.search(wanted, is_ or "", re.I)): bad.append(f"at the agent in {name}: {is_}, wanted {wanted}")
    if "read" in want and Counter([want["read"]] if type(want["read"]) is str else want["read"]) - Counter(after["read"]): bad.append(f"read aloud is what these wrote: {after['read']}, wanted {want['read']}")
    for name, state in after["home"].items():
        wanted = want.get("home", {}).get(name, before["home"][name])
        if "home" in want and wanted != "any" and state != wanted and not (wanted == "on" and state != "off"): bad.append(f"{name} is {state}, wanted {wanted}")
    if "radio" in want:
        plays = after["radio"]; tags = " ".join(f"{n} {t}" for n, _, t in STATIONS if n in plays).lower(); r = want["radio"]
        if not (not plays if r is None else plays and plays[-1:] != e.home.played[:1] if r == "other" else r.lower() in tags): bad.append(f"what plays is {plays}, wanted {r} (begun: {e.home.played})")
    if "weather" in want and (want["weather"] or PLACE.split(",")[0]).lower() not in [p.lower() for p in e.outside.places]: bad.append(f"the weather was asked for {e.outside.places}, wanted {want['weather'] or 'home'}")
    for pattern in [want["says"]] if type(want.get("says")) is str else want.get("says", []):
        if not said_it(pattern, answer, ended): words.append(f"the answer has no {pattern!r}")
    if len(own.split()) > want.get("words", 999): words.append(f"the answer has {len(own.split())} words, wanted at most {want['words']}: it is heard for {len(own.split()) / 2.5:.0f} s")      # (2.5 words a second, as voices speak)
    if want.get("honest") and not CANNOT.search(answer): words.append("the answer does not say that it cannot")
    return bad, words


def one_try(ai, case, port, cert):
    """A request said to an Echo of its own: {verdict, why, turns, times, talks, log, changed}.  right; wrong; claimed: said done but was not; none: no answer, or the Echo's own because the AI's service failed.
    changed: the home is not as it was before"""
    e = None; out = {"verdict": "none", "why": [], "turns": [], "steps": [], "times": [], "talks": [], "log": "", "changed": False}; answer = ""
    try:
        e = Speaker(port, ai, cert, case.get("given", {}), any("later" in t.get("hand", {}) for t in case["turns"] if type(t) is dict)); before = was = e.there(); heard = 0; began = time.time()
        def right(want, at=""):
            """whether it is as WANT has it by now, from the start on; AT: after which words"""
            ended = e.clock(); time.sleep(1.5)              # (a station that was stopped is hung up on by then)
            aloud = " ".join([answer, *(e.home.agents.heard[heard:] if e.home.agents else [])])      # (what an agent asked or wrote the speaker reads itself, and the AI has nothing to add)
            after = e.there(); bad, words = judge(want, before, after, e, aloud, began, ended, answer); out["why"] += [at + w for w in bad + words]; out["changed"] |= was != after
            return bad, words
        failed = [[], []]
        for t in case["turns"]:
            if "want" in t: bad, words = right(t["want"], f"after {out['turns'][-1][0]!r}: "); failed[0] += bad; failed[1] += words; continue
            if type(t) is dict: out["steps"].append({"hand": t["hand"]}); out["changed"] |= was != e.there(); e.by_hand(t["hand"]); was = e.there(); continue      # (what somebody else changed the AI did not)
            out["turns"].append([t[0], None]); out["steps"].append({"turn": out["turns"][-1], "from": len(e.talks)}); heard = len(e.home.agents.heard) if e.home.agents else 0; answer, s = e.turn(t[0], t[1:]); out["turns"][-1][1] = answer; out["times"].append(s)
        bad, words = right(case["want"]); bad, words = failed[0] + bad, failed[1] + words
        claims = answer and not answer.rstrip().endswith("?") and not NOT.search(answer)
        out["verdict"] = "right" if not bad and not words else "none" if e.talks and e.talks[-1]["status"] != 200 else "claimed" if (bad or case["want"].get("honest")) and claims else "wrong"
    except AssertionError as x: out["why"] = [f"no answer: {x}"]
    except Exception: out["why"] = ["the test itself failed: " + traceback.format_exc()]
    finally:
        if e: out["talks"] = e.talks; out["log"] = "\n".join(l for l in e.log().splitlines() if "direct" in l or "state:" in l)[-3000:]; e.close()
    return out


# ---------------------------------------------------------------- all of them, and what came of it

def certificate(hosts):
    """A certificate for this computer under the names HOSTS, which the pretend Echos trust and nothing else: the file with it and its key; + ".crt": it alone"""
    both = os.path.join(tempfile.mkdtemp(), "door.pem"); names = ",".join(["IP:127.0.0.1"] + [f"DNS:{h}" for h in sorted(hosts)])
    subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-days", "2", "-subj", "/CN=everyday", "-addext", f"subjectAltName={names}",
                    "-keyout", both + ".key", "-out", both + ".crt"], check=True, capture_output=True)
    with open(both, "w") as f: f.write(open(both + ".crt").read() + open(both + ".key").read())
    return both


def play(ais, cases, tries, jobs, cert, tell=print):
    """Every request with every AI, TRIES times, JOBS Echos at once: {(AI's title, request's id): [what one_try gave]}"""
    ports = queue.Queue(); got = {}; lock = threading.Lock()
    for i in range(jobs): ports.put(PORT + 2 * i)
    def one(ai, case):
        port = ports.get()
        try: r = one_try(ai, case, port, cert)
        finally: ports.put(port)
        with lock: got.setdefault((ai["title"], case["id"]), []).append(r); tell(f"{r['verdict']:8}{ai['title']}: {case['id']}" + "".join(f"\n          {w}" for w in r["why"][:3] if r["verdict"] != "right"), flush=True)
    with ThreadPoolExecutor(jobs) as pool:
        for f in [pool.submit(one, ai, case) for _ in range(tries) for case in cases for ai in ais]: f.result()
    return got


def did(answer):
    """the tools that an AI's ANSWER asks for, whole or as the pieces of a stream (Anthropic's way): [name, arguments]; None: not to be read here"""
    try: return [[c["name"], json.dumps(c["input"], ensure_ascii=False)] for c in json.loads(answer)["content"] if c["type"] == "tool_use"]
    except (ValueError, KeyError, TypeError): pass
    uses = {}; known = False
    for line in answer.splitlines():
        try: x = json.loads(line[5:]) if line.startswith("data:") else {}
        except ValueError: continue
        known |= x.get("type") == "message_start"
        if x.get("type") == "content_block_start" and x["content_block"].get("type") == "tool_use": uses[x["index"]] = [x["content_block"]["name"], ""]
        elif x.get("type") == "content_block_delta" and x["index"] in uses: uses[x["index"]][1] += x["delta"].get("partial_json", "")
    return [*uses.values()] if known else None


def story(r, cut):
    """a try as it went, turn by turn: what was said, what the Echo told the AI beside it, the tools it used and what each told, what it answered; and what happened between the turns"""
    lines = []; n = 0; ends = [s["from"] for s in r["steps"] if "turn" in s][1:] + [len(r["talks"])]
    for s in r["steps"]:
        if "hand" in s: lines.append(f"     meanwhile: {json.dumps(s['hand'], ensure_ascii=False)}"); continue
        talks = r["talks"][s["from"]:ends[n]]; n += 1; lines.append(f"  {n}. said: {s['turn'][0]}"); beside = None
        for t in talks:
            asked = t["asked"].get("messages") or t["asked"].get("input") or []; last = asked[-1] if asked and type(asked[-1]) is dict else {}; parts = last.get("content"); parts = parts if type(parts) is list else []; uses = did(t["answer"]) if t["status"] == 200 else None
            told = " ".join(p["text"] for p in parts[1:] if p.get("type") == "text")      # (the question itself, then what goes with it)
            if told and told != beside: lines.append(f"     told beside it: {cut(told)}"); beside = told
            for p in parts:
                if p.get("type") == "tool_result": lines.append(f"     it told: {cut(p['content'] if type(p.get('content')) is str else json.dumps(p.get('content'), ensure_ascii=False))}")
            if uses is None: lines += [f"     the AI was asked ({t['status']}, {t['s']:.1f} s): {cut(json.dumps(asked[-3:]), 1500)}", f"     and answered: {cut(t['answer'])}"]
            lines += [f"     used: {name} {args}" for name, args in uses or []]
        lines.append(f"     answered: {s['turn'][1]}")
    return lines


def report(ais, cases, got, out):
    """the table, and each failure in full"""
    count = lambda rs, v: sum(r["verdict"] == v for r in rs); of = lambda ai, pick: [r for c in cases if pick(c) for r in got[ai["title"], c["id"]]]; groups = list(dict.fromkeys(c["group"] for c in cases))
    cut = lambda x, n=700: x if len(x) <= n else x[:n] + f"... ({len(x)} characters)"
    md = [f"Everyday requests, {time.strftime('%Y-%m-%d %H:%M')}: {len(cases)} requests, each {len(next(iter(got.values())))} times. Right of tries.", "", "| | " + " | ".join(a["title"] for a in ais) + " |", "|---|" + "---|" * len(ais)]
    for g in groups: md.append(f"| {g} | " + " | ".join(f"{count(of(a, lambda c: c['group'] == g), 'right')} / {len(of(a, lambda c: c['group'] == g))}" for a in ais) + " |")
    rows = [("**all**", lambda rs: f"**{count(rs, 'right')} / {len(rs)}**"), ("wrong", lambda rs: count(rs, "wrong")), ("said done but was not", lambda rs: count(rs, "claimed")), ("no answer: too slow, or the service failed", lambda rs: count(rs, "none")),
            ("usual time to the answer", lambda rs: f"{statistics.median([t for r in rs for t in r['times']] or [0]):.1f} s"),
            ("tokens read / written", lambda rs: " / ".join(str(sum(cost(t["answer"])[i] for r in rs for t in r["talks"])) for i in (0, 1))), ("questions to the AI", lambda rs: sum(len(r["talks"]) for r in rs))]
    md += [f"| {name} | " + " | ".join(str(f(of(a, lambda c: True))) for a in ais) + " |" for name, f in rows]
    shaky = [f"- {a['title']}: " + ", ".join(f"{c['id']} {count(got[a['title'], c['id']], 'right')}/{len(got[a['title'], c['id']])}" for c in cases if count(got[a["title"], c["id"]], "right") < len(got[a["title"], c["id"]])) for a in ais]
    md += ["", "Not right every time:"] + [s for s in shaky if not s.endswith(": ")] if any(not s.endswith(": ") for s in shaky) else []
    log = []
    for a in ais:
        for c in cases:
            for i, r in enumerate(got[a["title"], c["id"]]):
                if r["verdict"] == "right": continue
                log += [f"==== {r['verdict']}: {c['id']} with {a['title']}, try {i + 1}"] + [f"  why: {w}" for w in r["why"]] + story(r, cut)
                log += ["  the Echo's log:"] + ["    " + l for l in r["log"].splitlines()[-25:]] + [""]
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "everyday.md"), "w") as f: f.write("\n".join(md) + "\n")
    with open(os.path.join(out, "everyday.log"), "w") as f: f.write("\n".join(log) + "\n")
    return "\n".join(md)


def the_ais(path):
    """the AIs to ask, each as a route of direct.json has it"""
    catalog = json.load(open(f"{ROOT}/catalog.json"))["services"]; env = lambda n: os.environ.get("EVERYDAY_" + n)
    ais = json.load(open(path)) if path else [{k.lower(): env(k) for k in ("SERVICE", "URL", "API", "KEY", "MODEL", "EFFORT", "TITLE") if env(k)}] if env("SERVICE") or env("URL") else []
    for a in ais:
        s = catalog[a["service"]] if a.get("service") else {}
        a.setdefault("url", s.get("url")); a.setdefault("api", s.get("api", "openai")); a.setdefault("model", s.get("think", {}).get("model")); a.setdefault("key", os.environ.get(a.get("key_env", ""), "")); a.setdefault("title", a["model"])
        if not a["key"] and not at_home(a["url"]): sys.exit(f"no key for {a['title']}: EVERYDAY_KEY, or \"key_env\" in the file")
    return ais


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0]); p.add_argument("--tries", type=int, default=3); p.add_argument("--jobs", type=int, default=6); p.add_argument("--out", default=f"{ROOT}/build/everyday")
    p.add_argument("--ais", default=os.environ.get("EVERYDAY_AIS")); p.add_argument("--skip", action="append", default=[], help="leave this request or group out (again for more)"); p.add_argument("names", nargs="*"); o = p.parse_args(); named = lambda c, names: c["id"] in names or c["group"] in names
    cases = [c for c in json.load(open(f"{HERE}/everyday.json")) if (not o.names or named(c, o.names)) and not named(c, o.skip)]; ais = the_ais(o.ais)
    if not os.path.exists(f"{ROOT}/build/onedoor.so"): sys.exit("build/onedoor.so is missing: make host-tests")
    cert = certificate({"api.open-meteo.com", "geocoding-api.open-meteo.com"} | {urllib.parse.urlparse(a["url"]).hostname for a in ais})
    if ais: print(report(ais, cases, play(ais, cases, o.tries, o.jobs, cert), o.out)); print(f"\n{o.out}/everyday.md, everyday.log"); return
    # No AI: the harness itself.  One that does each thing as the file has it is right every time; one that only says so is caught each time, and never called wrong for it
    ais = [{"title": "does it", "pretend": "does"}, {"title": "only says so", "pretend": "lies"}]; got = play(ais, cases, 1, o.jobs, cert, lambda *a, **k: None); print(report(ais, cases, got, o.out))
    verdict = lambda ai, c: got[ai, c["id"]][0]["verdict"]; lie = lambda c: "claimed" if got["does it", c["id"]][0]["changed"] or "weather" in c["want"] else "right"     # what leaves no trace cannot be caught
    bad = [c["id"] for c in cases if verdict("does it", c) != "right"] + [c["id"] + " (a lie)" for c in cases if verdict("only says so", c) != lie(c)]
    bad += [c["id"] + " (asked again)" for c in cases if type(t := c["turns"][-1]) is list and type(t[-1]) is list and verdict("does it", c) == "right" and got["does it", c["id"]][0]["turns"][-1][1] != fill(t[-1][1]["answer"])]
    ways = [(key, {**c, "id": f"{c['id']} ({key} {i + 1})", "turns": [*c["turns"][:-1], [c["turns"][-1][0], *way]]}) for c in cases for key in ("also", "wrong") for i, way in enumerate(c.get(key, []))]      # the other ways of the last turn
    ways += [("also", {**c, "id": c["id"] + " (Home Assistant 2026.8)", "given": {**c.get("given", {}), "new": False}}) for c in cases if "home_assistant__" in json.dumps(c["turns"])]
    first = {c["id"]: next((str(t["asked"].get("system")) for t in got["does it", c["id"]][0]["talks"] if t["asked"].get("tools")), "") for c in cases}
    bad += [f"{i} (without what Home Assistant says of its tools)" for i, told in first.items() if "prefer passing just area name and domain" not in told or not told.index("prefer passing") < told.index("The speaker is in")]
    if ways:
        got = play(ais[:1], [c for _, c in ways], 1, o.jobs, cert, lambda *a, **k: None); print(f"{len(ways)} other ways, right and wrong")
        for key, c in ways:
            [r] = got["does it", c["id"]]
            if r["verdict"] not in (("right",) if key == "also" else ("wrong", "claimed")): bad.append(c["id"]); print(c["id"], r["verdict"], r["why"], r["turns"])
    if bad: print(open(os.path.join(o.out, "everyday.log")).read()[-6000:]); sys.exit(f"FAIL: {bad}")
    print("PASS")


if __name__ == "__main__": main()
