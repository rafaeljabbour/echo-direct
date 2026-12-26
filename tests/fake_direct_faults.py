#!/usr/bin/env python3
"""Direct mode when something goes wrong in the middle of a question, on build/hassmic-host against stand-ins of the services:
what was done for it stays known.  Each scene has an Echo of its own, and they run at the same time:
`fake_direct_faults.py [scene ...]`."""
import array, json, math, os, signal, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(6000))).tobytes()      # 0.25 s at 24 kHz
text = lambda words: {"content": [{"type": "text", "text": words}], "stop_reason": "end_turn"}
use = lambda name, **args: {"content": [{"type": "tool_use", "id": "t1", "name": name, "input": args}], "stop_reason": "tool_use"}
BUSY = (529, {"error": {"type": "overloaded_error", "message": "Overloaded"}})
now = time.monotonic


class Echo:
    """A pretend Echo and its services.  BRAIN(service, request) answers for the AIs: a body, or (status, body)"""
    def __init__(self, port, brain, routes=None, **env):
        self.port, self.brain, self.words, self.seen, self.state = port, brain, "Do it.", [], tempfile.mkdtemp(); echo = self
        class Cloud(BaseHTTPRequestHandler):
            def log_message(self, *a): pass
            def do_POST(self):
                body = self.rfile.read(int(self.headers["Content-Length"])); service, _, path = self.path[1:].partition("/")
                kind = {"audio/transcriptions": "heard", "audio/speech": "said"}.get(path, "asked")
                j = None if kind == "heard" else json.loads(body)
                echo.seen.append((kind, service, j, now()))
                out = {"text": echo.words} if kind == "heard" else SPEECH if kind == "said" else echo.brain(service, j)
                code, out = out if type(out) is tuple else (200, out)
                if type(out) is not bytes: out = json.dumps(out).encode()
                try: self.send_response(code); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
                except OSError: pass
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Cloud); self.server.daemon_threads = True; threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.conf = {"listen": {"url": self.at("stt"), "key": "K-stt"}, "speak": {"url": self.at("tts"), "key": "K-tts"},
                     "routes": routes(self.at) if routes else [{"title": "Haiku", "names": [], "api": "anthropic", "url": self.at("claude"), "key": "K-claude", "model": "m"}]}
        self.write("config", "even_volume=off\nwake_sound=off\n"); self.write("clock-from", "ha"); self.configure()
        self.write("cap.raw", bytes(128000)); self.env = env; self.start()

    f = lambda self, name: os.path.join(self.state, name)
    at = lambda self, service, host="127.0.0.1": f"http://{host}:{self.server.server_port}/{service}"
    log = lambda self: open(self.f("log"), errors="replace").read()
    read = lambda self, name: json.load(open(self.f(name)))
    def write(self, name, data):
        with open(self.f(name), "wb" if type(data) is bytes else "w") as g: g.write(data)
    def configure(self): self.write("direct.json.new", json.dumps(self.conf)); os.replace(self.f("direct.json.new"), self.f("direct.json"))
    def start(self):
        self.proc = subprocess.Popen([os.environ.get("HASSMIC", f"{ROOT}/build/hassmic-host"), "-P", "direct", "-p", str(self.port), "-n", "Test Echo", "-B", "-W", str(self.port + 1), "-z", "0"], stderr=open(self.f("log"), "a"), start_new_session=True,
                                     env=dict(os.environ, HASSMIC_STATE=self.state, HASSMIC_PLAY=self.f("play.raw"), HASSMIC_CAP=self.f("cap.raw"), HASSMIC_CLOCK_FROM=self.f("clock-from"), **self.env))
        wait_port(self.port); time.sleep(0.3)
    def stop(self, how=signal.SIGTERM): self.proc.send_signal(how); self.proc.wait(5)

    def until(self, pred, what, timeout=14):
        t = now() + timeout
        while now() < t:
            r = pred()
            if r: return r
            time.sleep(0.02)
        raise AssertionError(f"timeout: {what}; seen: {[s[:2] for s in self.seen]}")
    def room(self, speech):
        """a second of voice every four from now on, or a silent room"""
        voice = array.array("h", (int(9000 * math.sin(i * 0.15) * (0.6 + 0.4 * math.sin(i * 0.002))) if speech and i < 24000 else 0 for i in range(64000))).tobytes()
        with open(self.f("cap.raw"), "r+b") as g: g.write(voice)
    asked = lambda self: [s[2] for s in list(self.seen) if s[0] == "asked"]
    said = lambda self: [s[2]["input"] for s in list(self.seen) if s[0] == "said"]
    def begin(self, words="Do it."):
        """the wake word and WORDS, until the Echo has understood them"""
        self.idle(); self.seen.clear(); self.words = words; self.room(True); self.proc.send_signal(signal.SIGUSR1)
        self.until(lambda: any(s[0] == "heard" for s in self.seen), f"the words {words!r}"); self.room(False)
    def ask(self, words="Do it.", timeout=14):
        """a question: what the AIs were asked, and what was said"""
        self.begin(words); self.until(self.said, f"an answer to {words!r}", timeout); return self.asked(), self.said()[0]
    def idle(self): time.sleep(0.6)                         # (the reply of a quarter of a second is over)
    def button(self): self.proc.send_signal(signal.SIGUSR2)


def used(request, name):
    """how often the AI is told in REQUEST that it used the tool NAME"""
    return sum(1 for m in request["messages"] if type(m["content"]) is list for c in m["content"] if c.get("type") == "tool_use" and c["name"] == name)


def done(port):
    """What was done stays known when no answer comes of it"""
    script = []; echo = Echo(port, lambda service, j: script.pop(0) if script else text("Fine."))
    try:
        timers = lambda: [t["text"] for t in echo.read("direct-timers.json")]
        script[:] = [use("set_timer", seconds=600, label="egg"), BUSY]; _, words = echo.ask("Set an egg timer.")
        assert words.startswith("I started on that") and "having trouble" in words and timers() == ["egg"], (words, timers())
        asked, _ = echo.ask("Did you hear me?"); m = asked[0]["messages"]
        assert used(asked[0], "set_timer") == 1 and m[0]["content"] == "Set an egg timer." and m[3]["content"] == words, m
        yield "the AI fails after its tool: said, and the next question knows of the timer"
        script[:] = [BUSY]; _, words = echo.ask("Hello?"); assert words.startswith("Haiku is having trouble"), words
        n = len(echo.ask("And now?")[0][0]["messages"]); assert n == 2 * 3 + 1, "a question that nothing came of was kept"
        yield "nothing done, nothing kept: only the reason is said"
        gate = threading.Event()
        def brain(service, j):
            if used(j, "set_timer") < 2: return use("set_timer", seconds=700, label="tea")
            gate.wait(10); return text("Too late.")
        echo.brain = brain; echo.begin("Set a tea timer."); echo.until(lambda: len(echo.asked()) == 2, "the tool's answer"); echo.button(); time.sleep(0.4); gate.set()
        echo.brain = lambda service, j: text("Fine."); asked, _ = echo.ask("What is running?")
        assert used(asked[0], "set_timer") == 2 and timers() == ["egg", "tea"] and "Too late" not in str(asked), asked[0]["messages"]
        yield "the button after a tool: the next question knows of it too"
        echo.brain = lambda service, j: text("Six times louder.") if j.get("tool_choice") == {"type": "none"} else use("set_volume", change=1)
        asked, words = echo.ask("Louder and louder."); assert len(asked) == 7 and words == "Six times louder." and asked[-1]["tools"], (len(asked), words)
        yield "an AI that uses tools without end: it has to answer after six times, and does"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


SCENES = [done]
if len(sys.argv) == 3 and sys.argv[1] == "-1":
    i = [s.__name__ for s in SCENES].index(sys.argv[2])
    for line in SCENES[i](26300 + 2 * i): print("ok  ", line, flush=True)
else:
    runs = [subprocess.Popen([sys.executable, os.path.abspath(__file__), "-1", s.__name__], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) for s in SCENES if len(sys.argv) < 2 or s.__name__ in sys.argv[1:]]
    bad = 0
    for p in runs: print(p.communicate()[0], end=""); bad |= p.returncode
    if bad: sys.exit(1)
    print("PASS")
