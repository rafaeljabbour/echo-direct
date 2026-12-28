#!/usr/bin/env python3
"""Direct mode when something goes wrong in the middle of a question, on build/hassmic-host against stand-ins of the services:
what was done for it stays known, and nobody claims to know what they cannot.  Each scene has an Echo of its own, and they run at the same time:
`fake_direct_faults.py [scene ...]`."""
import array, hashlib, json, math, os, re, signal, socket, ssl, subprocess, sys, tempfile, threading, time, wave
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import SLOW, Browser, asked_of, microphone, wait, wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(6000))).tobytes()      # 0.25 s at 24 kHz
ALONE = dict(re.findall(r'^OWN\(ALONE_(\w+), "(.*)"\)$', open(f"{ROOT}/src/hassmic/direct_own_words.h").read(), re.M))      # what the voice says once the Echo has rested, to nobody: its sound is kept (direct_kept.c)
text = lambda words: {"content": [{"type": "text", "text": words}], "stop_reason": "end_turn"}
use = lambda name, **args: {"content": [{"type": "tool_use", "id": "t1", "name": name, "input": args}], "stop_reason": "tool_use"}
BUSY = (529, {"error": {"type": "overloaded_error", "message": "Overloaded"}})
now = time.monotonic


# On a busy computer the talker may seem to go on after a pause: an answer that was begun there is dropped (proto_direct.c), and the AI is asked the same once more.
# So a pretend AI goes by what it is asked, not by how often, and a test that counts leaves out what was dropped
DROPPED = "the answer that was begun at the pause is dropped"       # as the log has it
latest = lambda request: (request.get("messages") or request["input"])[-1]
interrupted = lambda request: "the user interrupted" in json.dumps(latest(request))       # what was dropped may still tell the AI of that
of_words = lambda end: end.get("role") == "user" and "tool_result" not in json.dumps(end["content"])       # END is the words of a question, no tool's answer


def once_more(request, was):
    """whether REQUEST is WAS sent again: the same but for the instructions, which say the time, and that it may by now be answered as it is written (a server at
    home, once it was seen to answer tidily).  The other way round, without that, is a try of its own"""
    def what(r):
        r = {k: v for k, v in r.items() if k not in ("system", "instructions", "stream")}
        if "messages" in r: r["messages"] = [m for m in r["messages"] if m["role"] != "system"]
        return r
    return was is not None and what(request) == what(was) and bool(request.get("stream")) >= bool(was.get("stream"))


class Script(list):
    """What a pretend AI answers: a step for each thing it is asked, then REST.  What is sent again right away as it was gets the same step, and uses up nothing;
    what tells the AI that the user interrupted gets REST.  `script[:] = steps` begins anew"""
    def __init__(self, rest=None): super().__init__(); self.rest, self.last = text("Fine.") if rest is None else rest, None
    def __setitem__(self, at, steps): super().__setitem__(at, steps); self.last = None
    def __call__(self, service, request):
        if interrupted(request): return self.rest
        if not once_more(request, self.last): self.step = self.pop(0) if self else self.rest
        self.last = request
        return self.step


def without_dropped(items, log, request=lambda item: item):
    """ITEMS, in order, without those of an answer that was begun at a pause and dropped, where LOG says that there was one: a request of it went out once more,
    and all from the first time up to then was for nothing.  (What it was taught before that stays: the request that taught it does not go out again.)  REQUEST(item):
    the request to an AI that it is, or None.  A request that is twice there without a drop is a fault, and stays"""
    if DROPPED not in log: return items
    out, words, at = [], None, 0
    for item in items:
        r = request(item)
        if r is not None:
            if interrupted(r): continue
            if of_words(latest(r)):
                if latest(r)["content"] != words: words, at = latest(r)["content"], len(out)
                del out[next((i for i in range(at, len(out)) if (was := request(out[i])) is not None and once_more(r, was)), len(out)):]
        out.append(item)
    return out


def counts_now(log):
    """whether what LOG has, from a question's beginning on, got as far as an answer that counts: it plays, or the request is over.  (The voice may be asked for one
    that is dropped after that: such a one does neither)"""
    after = log.rpartition(DROPPED)[2]; return "-> speaking" in after or "thinking -> idle" in after


class Echo:
    """A pretend Echo and its services.  BRAIN(service, request) answers for the AIs: a body, (status, body), or what does it with the request handler.  TLS: the services' certificate, as a PEM file;
    their connections stay open then, as the real ones'.  down: (status, body) that every service answers with, None: they work.  over: (when, the client's port) of each connection, and of each request with its service.  seconds: how
    much sound each request to listen brought.  lines: the services' end of each connection, by the client's port"""
    def __init__(self, port, brain, routes=None, tls=None, **env):
        self.since = 0; self.port, self.brain, self.words, self.seen, self.state, self.lists, self.fetched = port, brain, "Do it.", [], tempfile.mkdtemp(), {}, []; self.scheme, self.opened, self.over, self.seconds, self.lines = "https" if tls else "http", [], [], [], {}; echo = self; self.voice = self.browser = self.down = None; self.hear = lambda: None
        class Cloud(BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1" if tls else "HTTP/1.0"
            def setup(self): super().setup(); echo.opened.append((now(), self.client_address[1])); echo.lines[self.client_address[1]] = self.connection
            def log_message(self, *a): pass
            def do_GET(self):                               # a service's list of what it has: lists[path]; fetched: (path, headers)
                echo.fetched.append((self.path, dict(self.headers))); out = echo.lists.get(self.path); out = out if type(out) is bytes else json.dumps(out).encode()
                self.send_response(200 if self.path in echo.lists else 404); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
            def do_POST(self):
                body = self.rfile.read(int(self.headers["Content-Length"])); service, _, path = self.path[1:].partition("/")
                kind = {"audio/transcriptions": "heard", "audio/speech": "said"}.get(path, "asked")
                j = body if kind == "heard" else asked_of(body); echo.over.append((now(), self.client_address[1], service))
                echo.seen.append((kind, service, j, now()))
                if kind == "heard": echo.seconds.append(len(body) // 32000)
                if kind == "said" and echo.voice and not echo.down: self.asked = j; return echo.voice(self)
                if kind == "heard": echo.hear()
                out = echo.down or ({"text": echo.words} if kind == "heard" else SPEECH if kind == "said" else echo.brain(service, j))
                if callable(out): return out(self)
                code, out = out if type(out) is tuple else (200, out)
                if type(out) is not bytes: out = json.dumps(out).encode()
                try: self.send_response(code); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
                except OSError: pass
        def serve(host="127.0.0.1"):
            server = ThreadingHTTPServer((host, 0), Cloud); server.daemon_threads = True
            if tls: safe = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); safe.load_cert_chain(tls); server.socket = safe.wrap_socket(server.socket, server_side=True)
            threading.Thread(target=server.serve_forever, daemon=True).start(); return server
        self.serve = serve; self.server = serve()
        self.conf = {"listen": {"url": self.at("stt"), "key": "K-stt"}, "speak": {"url": self.at("tts"), "key": "K-tts"},
                     "routes": routes(self.at) if routes else [{"title": "Haiku", "names": [], "api": "anthropic", "url": self.at("claude"), "key": "K-claude", "model": "m"}]}
        self.write("config", "even_volume=off\nwake_sound=off\n"); self.write("clock-from", "ha"); self.configure()
        self.write("cap.raw", microphone(bytes(128000))); self.env = env; self.start()

    f = lambda self, name: os.path.join(self.state, name)
    at = lambda self, service, host="127.0.0.1", server=None: f"{self.scheme}://{host}:{(server or self.server).server_port}/{service}"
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
    def again(self):
        """it starts again, and still knows the page"""
        self.stop(); self.start()
        if self.browser: self.browser = Browser(self.port + 1, self.browser.sk); assert self.browser.login() == "approved", "the browser is not known any more"

    def until(self, pred, what, timeout=14):
        return wait(pred, what, timeout, lambda: f"seen: {[s[:2] for s in self.seen]}")
    def room(self, speech):
        """a second of voice every four from now on, or nobody"""
        self.sound(lambda i: 9000 * math.sin(i * 0.15) * (0.6 + 0.4 * math.sin(i * 0.002)) if speech and i < 24000 else 0)
    def sound(self, at):
        """what is said from now on, four seconds over and over: AT(sample)"""
        with open(self.f("cap.raw"), "r+b") as g: g.write(microphone(array.array("h", (int(at(i)) for i in range(64000)))))
    asked = lambda self: [s[2] for s in list(self.seen) if s[0] == "asked"]
    counted = lambda self: without_dropped(self.asked(), self.log()[self.since:])      # asked() without what a dropped answer asked: for who counts, or takes the second
    once = lambda self, items: list(dict.fromkeys(items)) if DROPPED in self.log()[self.since:] else items       # a list of what a service was asked for, where a dropped answer asked for some too
    def said(self):
        """the sentences the voice was asked to say, in that order, each once where a dropped answer had it say them too"""
        every = [s for s in list(self.seen) if s[0] != "said" or s[2]["input"] not in ALONE.values()]
        kept = without_dropped(every, self.log()[self.since:], lambda s: s[2] if s[0] == "asked" else None); there = [s[2]["input"] for s in kept if s[0] == "said"]; kept = {*map(id, kept)}
        # (one that the Echo still has from the dropped one it does not ask for again: so a dropped one's stays where no counted one has it)
        return [s[2]["input"] for s in every if s[0] == "said" and (id(s) in kept or not any(k in s[2]["input"] for k in there))]
    def begin(self, words="Do it."):
        """the wake word and WORDS, until the Echo has understood them"""
        self.idle(); self.seen.clear(); self.since = len(self.log()); self.words = words; self.room(True); self.proc.send_signal(signal.SIGUSR1)
        self.until(lambda: any(s[0] == "heard" for s in self.seen), f"the words {words!r}"); self.room(False)
    def ask(self, words="Do it.", timeout=14):
        """a question: what the AIs were asked (counted), and what was said, once the request is over (the voice is asked a moment before: proto_direct.c run_sure)"""
        ends = lambda: self.log().count("state: listening ->"); n = ends()
        over = lambda: ends() > n or "state: " not in self.log()       # (a log without its states cannot tell)
        answered = lambda: self.said() and over() and (counts_now(self.log()[self.since:]) or "state: " not in self.log())
        self.begin(words); self.until(answered, f"an answer to {words!r}", timeout); return self.counted(), self.said()[0]
    def idle(self): time.sleep(0.6)                         # (the reply of a quarter of a second is over)
    def page(self, path="/api/direct", body=None):
        """what the settings page gets from PATH, or for BODY"""
        if not self.browser: self.browser = Browser(self.port + 1); assert self.browser.login_with_button(self.proc), "no login"
        return json.loads(self.browser.call("POST" if body is not None else "GET", path, *([json.dumps(body).encode()] if body is not None else []))[2])
    def button(self): self.proc.send_signal(signal.SIGUSR2)


def used(request, name):
    """how often the AI is told in REQUEST that it used the tool NAME"""
    return sum(1 for m in request["messages"] if type(m["content"]) is list for c in m["content"] if c.get("type") == "tool_use" and c["name"] == name)


def done(port):
    """What was done stays known when no answer comes of it"""
    script = Script(); echo = Echo(port, script)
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
            if interrupted(j): return text("Fine.")
            if used(j, "set_timer") < 2: return use("set_timer", seconds=700, label="tea")
            gate.wait(10); return text("Too late.")
        echo.brain = brain; echo.begin("Set a tea timer."); echo.until(lambda: len([r for r in echo.counted() if not interrupted(r)]) == 2, "the tool's answer"); echo.button(); time.sleep(0.4); gate.set()
        echo.brain = lambda service, j: text("Fine."); asked, _ = echo.ask("What is running?")
        assert used(asked[0], "set_timer") == 2 and timers() == ["egg", "tea"] and "Too late" not in str(asked), asked[0]["messages"]
        yield "the button after a tool: the next question knows of it too"
        echo.brain = script; script[:] = [use("set_timer", seconds=800, label="rice"), text("")]; ends = lambda: echo.log().count(" -> idle"); n = ends(); echo.begin("And the rice."); echo.until(lambda: ends() > n and len(timers()) == 3, "the end without an answer")
        echo.brain = lambda service, j: text("Fine."); asked, _ = echo.ask("Is it set?"); assert asked[0]["messages"][-2]["content"] == "(there was nothing to add)", asked[0]["messages"]
        yield "an AI that has nothing to add after its tool: the next question does not take it for interrupted"
        echo.brain = lambda service, j: text("Six times louder.") if j.get("tool_choice") == {"type": "none"} else use("set_volume", how="up_by", amount=1, scale="percent")
        asked, words = echo.ask("Louder and louder."); assert len(asked) == 7 and words == "Six times louder." and asked[-1]["tools"], (len(asked), words)
        yield "an AI that uses tools without end: it has to answer after six times, and does"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def unsure(port):
    """What a connected service did, when its answer does not come: only what never went out was certainly not done"""
    done = []
    def service(call):
        """MCP of the kind with a greeting; CALL answers the tool's use, with the request handler"""
        class Mcp(BaseHTTPRequestHandler):
            def log_message(self, *a): pass
            def give(self, out, kind="application/json"):
                self.send_response(200 if out else 202); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
            def do_POST(self):
                m = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); ok = lambda r: self.give(json.dumps({"jsonrpc": "2.0", "id": m["id"], "result": r}).encode())
                if "id" not in m: self.give(b"")
                elif m["method"] == "initialize": ok({"protocolVersion": "2025-11-25", "capabilities": {"tools": {}}, "serverInfo": {"name": "x", "version": "1"}})
                elif "_meta" in m.get("params", {}): self.give(json.dumps({"jsonrpc": "2.0", "id": m["id"], "error": {"code": -32000, "message": "no greeting"}}).encode())
                elif m["method"] == "tools/list": ok({"tools": [{"name": "unlock", "description": "Unlocks the door.", "inputSchema": {"type": "object", "properties": {}}}]})
                else: done.append(m["params"]["name"]); call(self)
        server = ThreadingHTTPServer(("127.0.0.1", 0), Mcp); threading.Thread(target=server.serve_forever, daemon=True).start(); return server
    def dies(h):                                            # it unlocks, ends its stream to be asked for the rest, and is off by then
        h.server.shutdown(); h.server.server_close(); h.give(b"id: 1\nretry: 500\ndata: \n\n", "text/event-stream")
    door, gate, hall = service(dies), service(dies), service(lambda h: h.give(b"<html>busy</html>", "text/html"))
    free = threading.Event(); shed = service(lambda h: free.wait(10))       # (never says what came of it)
    def brain(service, j):
        last = j["messages"][-1]["content"]
        return text("Fine.") if type(last) is list else use(last.split()[-1].strip(".") + "__unlock")
    echo = Echo(port, brain)
    try:
        echo.conf["connections"] = [{"title": t, "url": f"http://127.0.0.1:{s.server_port}/mcp"} for t, s in (("Door", door), ("Gate", gate), ("Hall", hall), ("Shed", shed))]; echo.configure()
        echo.brain = lambda service, j: text("Hello."); echo.ask("Hello."); echo.until(lambda: echo.log().count("a connection's tools: none") == 4, "the lists"); echo.brain = brain
        told = lambda words: json.loads(echo.ask(words)[0][1]["messages"][-1]["content"][0]["content"])
        a = told("Unlock the door."); assert done == ["unlock"] and "may have been done or not" in a["error"] and "nothing was done" not in a["error"], a
        yield "it did it and was gone before it could say so: the AI is not told that nothing was done"
        a = told("Unlock the hall."); assert len(done) == 2 and "may have been done or not" in a["error"], a
        yield "an answer nobody understands: the same"
        gate.shutdown(); gate.server_close(); a = told("Unlock the gate."); assert len(done) == 2 and "nothing was done" in a["error"], a
        yield "it was off before it was asked: nothing was done"
        uses = [use("set_timer", seconds=600, label="tea")["content"][0], {**use("shed__unlock")["content"][0], "id": "t2"}]
        echo.brain = lambda service, j: {"content": uses, "stop_reason": "tool_use"}
        echo.begin("A tea timer, and unlock the shed."); echo.until(lambda: len(done) == 3, "the second tool is under way"); echo.button(); time.sleep(1); free.set()
        assert [s[0] for s in echo.seen].count("asked") == 1 and [t["text"] for t in echo.read("direct-timers.json")] == ["tea"], echo.seen
        echo.brain = lambda service, j: text("Fine."); m = echo.ask("What is running?")[0][0]["messages"]
        assert "A tea timer, and unlock the shed." in str(m) and used({"messages": m}, "set_timer") == 1 and used({"messages": m}, "shed__unlock") == 1, m
        yield "the button during a second tool: no more is asked of the AI, the timer stays, and the next question knows of both"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


CLOUD = "0.0.0.0"                                           # reaches this computer, and is no home address
def slow(port):
    """A service that hangs is given up in time, and why is said.  (A tenth of the usual patience: 3 s for a cloud service, 18 for a question)"""
    never = threading.Event(); hang = lambda *a: never.wait(20) and None
    echo = Echo(port, lambda service, j: hang() or text("Too late."), lambda at: [{"title": "Haiku", "names": [], "api": "anthropic", "url": at("claude", CLOUD), "key": "K-claude", "model": "m"}], HASSMIC_DIRECT_PATIENCE="10")
    try:
        t = now(); _, words = echo.ask("Hello?"); assert words == "Haiku took too long to answer. Please try again." and now() - t < 10, (words, now() - t)
        assert echo.page()["trouble"]["what"] == "slow"
        yield "an AI in the cloud that hangs: said soon, and on the page"
        echo.brain = lambda service, j: text("Fine."); echo.conf["listen"]["url"] = echo.at("stt", CLOUD); echo.configure(); echo.hear = hang
        _, words = echo.ask("Hello?"); assert words == "The speech recognition took too long to answer. Please try again.", words
        echo.hear = lambda: None; yield "speech recognition that hangs: the same"
        def trickle(h):                                     # as long as it goes on speaking, it may
            h.send_response(200); h.end_headers()
            for i in range(10): h.wfile.write(SPEECH); h.wfile.flush(); time.sleep(0.5)
            h.close_connection = True; whole.set()
        echo.conf["speak"]["url"] = echo.at("tts", CLOUD); echo.configure(); whole = threading.Event(); echo.voice = trickle; n = echo.log().count("text to speech:")
        echo.ask("Tell me a story."); assert whole.wait(9); echo.idle(); assert echo.log().count("text to speech:") == n, "the speech was cut"
        yield "a speech that lasts longer than that is not cut"
        echo.voice = hang; echo.ask("Again."); echo.until(lambda: "text to speech: nothing came for 3 s" in echo.log(), "the end of a voice that hangs", 6)
        yield "a voice that says nothing: given up as well"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: never.set(); echo.proc.kill()

def slowly(port):
    """A computer at home may take longer than anything in the cloud"""
    echo = Echo(port, lambda service, j: time.sleep(33) or text("Here I am."))
    try:
        t = now(); _, words = echo.ask("Hello?", 45); assert words == "Here I am." and now() - t > 33 and "pipeline timeout" not in echo.log(), words
        yield "an AI at home that thinks for 33 seconds: its answer comes, and the Echo waited for it"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def refused(port):
    """What a model refused is left out for a while, not for good.  (Its ten minutes are six seconds here)"""
    say = lambda words: {"choices": [{"message": {"role": "assistant", "content": words}}]}; no = (400, {"error": {"message": "m does not support tools"}}); fail = {}
    def brain(service, j): return no if "no tools" in fail and "tools" in j else (500, {}) if "down" in fail else say("Fine.")
    echo = Echo(port, brain, lambda at: [{"title": "Local", "names": [], "api": "openai", "url": at("local"), "model": "m"}], HASSMIC_DIRECT_PATIENCE="1")
    tools = lambda words: ["tools" in j for j in echo.ask(words)[0]]
    try:
        fail["down"] = fail["no tools"] = 1; assert tools("One.") == [True, False]; del fail["down"], fail["no tools"]
        assert tools("Two.") == [True], "kept, though it did not answer without them either"
        yield "refused with tools and down without: nothing is learned from that"
        fail["no tools"] = 1; got = tools("Three."); t = now(); assert got == [True, False], got       # (what a dropped answer was taught stays)
        assert tools("Four.") == [False]
        yield "refused with tools and fine without: the next question goes without at once"
        del fail["no tools"]; echo.conf["routes"][0]["effort"] = "low"; echo.configure(); assert tools("Five.") == [True]
        yield "with other settings it is given them again"
        del echo.conf["routes"][0]["effort"]; echo.configure(); time.sleep(max(0, t + 6 - now())); assert tools("Six.") == [True]
        yield "and after a while as well: it may have learned to use them"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def asks(port):
    """An answer that ends in a question is followed by listening, without the wake word"""
    answers = Script(); who = {}                            # who: the AI of each question, by all that was said up to then
    def brain(service, j): who[json.dumps(j["messages"])] = service; return answers(service, j)
    echo = Echo(port, brain, lambda at: [{"title": s, "names": [s], "api": "anthropic", "url": at(s), "key": "K", "model": "m"} for s in ("Haiku", "Scout")])
    def answered(words):
        """WORDS are said without a wake word: the AI's next answer"""
        n, played = len(echo.said()), echo.log().count("-> speaking"); echo.words = words; echo.room(True)
        echo.until(lambda: echo.log().count("-> speaking") > played and len(echo.said()) > n, f"an answer to {words!r}, which followed a question"); echo.room(False); return echo.said()[-1]
    try:
        wants = ["Which city?", "\u00ab\u03a0\u03bf\u03cd;\u00bb", "\u300c\u3069\u3053\uff1f\u300d", "**\u0623\u064a\u0646\u061f** ", "Have fun."]; answers[:] = map(text, wants); echo.ask("Scout, plan my weekend.")
        for want in wants[1:]: assert answered("Paris.") == want.strip("* ")
        assert list(who.values()) == ["Scout"] * 5, who
        yield "a question, also in Greek, Japanese and Arabic, in quotes or bold: the Echo listens, and the AI that asked hears the answer"
        n = len(echo.seen); echo.room(True); time.sleep(5); assert len(echo.seen) == n, echo.seen[n:]; echo.room(False)
        yield "no question: it does not listen"
        who.clear(); answers[:] = [text("Which city?")]; echo.ask("Scout, plan my weekend."); n = len(echo.seen); time.sleep(8); echo.room(True); time.sleep(4.5); assert len(echo.seen) == n, echo.seen[n:]
        echo.ask("Hello."); assert list(who.values()) == ["Scout", "Haiku"], who
        yield "nobody answers: it ends without a word, and the next question is a new one"
        echo.brain = lambda service, j: text("And then?"); echo.begin("Tell me."); echo.room(True); echo.until(lambda: len(echo.said()) == 6, "five answers in a row", 40); time.sleep(6); assert len(echo.said()) == 6
        yield "a TV answers every question: after five the Echo waits for its wake word"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def clock(port):
    """No certificate is valid by a clock that nobody has set: that is what it says then, not that a service is down"""
    echo = Echo(port, lambda service, j: text("Fine."))
    try:
        pem = echo.f("own.pem"); subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-days", "2", "-subj", "/CN=localhost", "-keyout", pem + ".key", "-out", pem], check=True, capture_output=True)
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); tls.load_cert_chain(pem, pem + ".key")
        safe = ThreadingHTTPServer(("127.0.0.1", 0), BaseHTTPRequestHandler); safe.socket = tls.wrap_socket(safe.socket, server_side=True); threading.Thread(target=safe.serve_forever, daemon=True).start()
        echo.conf["routes"][0]["url"] = f"https://127.0.0.1:{safe.server_port}/v1"; echo.configure()
        _, words = echo.ask("Hello?"); assert words == "Haiku shows a certificate that I can't check, so I didn't send it anything. My settings page says more.", words
        echo.write("clock-from", ""); echo.stop(); echo.start(); echo.browser = None
        _, words = echo.ask("Hello?"); assert words.startswith("I don't know what time it is yet") and echo.page()["trouble"]["what"] == "clock", words
        yield "a certificate refused before the clock is set: it says so; after it is set, that the certificate cannot be checked"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


class Tls(ThreadingHTTPServer):
    """a server whose certificate, self.context, may change"""
    daemon_threads = True
    def finish_request(self, sock, who):
        try: super().finish_request(self.context.wrap_socket(sock, server_side=True), who)
        except (ssl.SSLError, OSError): pass                # (a handshake that is refused is no fault of the test's)
def made(name):
    """a certificate made at home: its context and its fingerprint"""
    pem = os.path.join(tempfile.mkdtemp(), "own.pem"); subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-days", "2", "-subj", f"/CN={name}", "-keyout", pem + ".key", "-out", pem], check=True, capture_output=True)
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(pem, pem + ".key"); return c, hashlib.sha256(ssl.PEM_cert_to_DER_cert(open(pem).read())).hexdigest()


def certificate(port):
    """A server at home with a certificate it made itself: nothing is sent to it until somebody trusts that one, on the settings page, for all there is at it"""
    came = []; hold = threading.Event(); hold.set()
    class House(BaseHTTPRequestHandler):                    # an AI, a connection, a calendar, the phone's texts and a live conversation, all at one address
        protocol_version = "HTTP/1.1"
        def log_message(self, *a): pass
        def give(self, out, code=200, kind="application/json"): out = out if type(out) is bytes else json.dumps(out).encode(); self.send_response(code); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
        def do_GET(self): came.append(self.path); self.give(b"BEGIN:VCALENDAR\r\nVERSION:2.0\r\nEND:VCALENDAR\r\n" if self.path == "/cal.ics" else b"", 200 if self.path == "/cal.ics" else 404)
        def do_POST(self):
            came.append(self.path); body = self.rfile.read(int(self.headers["Content-Length"])); j = json.loads(body) if body[:1] == b"{" else {}
            if self.path == "/messages": hold.wait(10)
            if j.get("method") == "tools/call":              # done, its answer breaks off, and somebody else is there when the rest is asked for
                house.context = second; self.close_connection = True; return self.give(b"id: 1\nretry: 500\ndata: \n\n", kind="text/event-stream")
            if self.path != "/mcp": return self.give({"id": "x"} if self.path.startswith("/phone") else text("From home."))
            if "id" not in j: return self.give(b"")
            if "_meta" in j.get("params", {}): return self.give({"jsonrpc": "2.0", "id": j["id"], "error": {"code": -32000, "message": "no greeting"}})       # (the kind that is asked for the rest)
            if j["method"] == "initialize": return self.give({"jsonrpc": "2.0", "id": j["id"], "result": {"protocolVersion": "2025-11-25", "capabilities": {"tools": {}}, "serverInfo": {"name": "x", "version": "1"}}})
            self.give({"jsonrpc": "2.0", "id": j.get("id"), "result": {"tools": [{"name": "lamp", "description": "Lights.", "inputSchema": {"type": "object", "properties": {}}}]}})
    (first, a), (second, b) = made("nas"), made("somebody")
    house = Tls(("127.0.0.1", 0), House); house.context = first; threading.Thread(target=house.serve_forever, daemon=True).start(); at = f"127.0.0.1:{house.server_port}"
    echo = Echo(port, lambda service, j: text("Fine."), lambda _: [{"title": "Haiku", "names": [], "api": "anthropic", "url": f"https://{at}", "key": "K", "model": "m", "live": {"on": True, "service": "openai"}}])
    def post(body):
        echo.page(); st, _, out = echo.browser.call("POST", "/api/direct", body if callable(body) else body.encode()); return st, json.loads(out)
    def tried(what, *path):
        """how a test of WHAT went, found at PATH of what the page gets"""
        assert post(f"test {what}")[0] == 200
        def outcome():
            x = echo.page()
            for p in path: x = x[p]
            return x if (x.get("what") if "tools" not in x else not x["busy"] and (x["up"] or x["what"] != "none")) not in ("trying", False, None) else None
        return echo.until(outcome, f"the test of {what}")
    calendar = lambda: post(lambda c: b"calendar add " + echo.browser.seal2(c, json.dumps({"title": "Home", "url": f"https://{at}/cal.ics"}).encode()).hex().encode())
    def phone():
        echo.browser.call("POST", "/api/phone", b"test"); return echo.until(lambda: (lambda l: l and not l["busy"] and l)(echo.page("/api/phone")["last"]), "the phone's text")
    certs = lambda: [(c["at"], c["pin"], c["now"]) for c in echo.page()["certs"]]; REFUSED = "shows a certificate that I can't check, so I didn't send it anything"
    def all_refused():
        came.clear(); assert REFUSED in echo.ask("Hello?")[1]
        assert tried("0", "routes", 0, "tried")["what"] == "cert" and tried("connection-0", "connections", 0)["what"] == "cert" and tried("live-0", "routes", 0, "live_tried")["what"] == "cert" and not phone()["ok"]
        assert not came, came
    try:
        echo.stop(); echo.conf["connections"] = [{"title": "House", "url": f"https://{at}/mcp"}]; echo.configure(); echo.write("direct-phone", f"https://{at}/phone\n"); echo.start()
        all_refused(); st, d = calendar(); assert st == 400 and "certificate" in d["error"] and not came, d; assert certs() == [(at, "", a)], certs()
        yield "an AI, a live conversation, a connection, the phone and a calendar behind a certificate made at home: refused, nothing sent, and the page has its fingerprint"
        for bad in (f"trust {at} {b}", f"trust {at}", f"trust {at} {a[:-1]}", f"trust {at} {a}0", f"trust {at} {a.upper()}", f"trust 127.0.0.1:1 {a}", f"trust api.openai.com:443 {a}", f"untrust {at}", "untrust "): assert post(bad)[0] == 400, bad
        assert certs() == [(at, "", a)] and not os.path.exists(echo.f("trusted-certs"))
        st, d = post(f"trust {at} {a}"); assert st == 200 and [(c["pin"], c["now"]) for c in d["certs"]] == [(a, "")], d; assert os.stat(echo.f("trusted-certs")).st_mode & 0o777 == 0o600
        assert echo.ask("Hello?")[1] == "From home." and tried("0", "routes", 0, "tried")["what"] == "none" and tried("connection-0", "connections", 0)["up"] and phone()["ok"] and calendar()[0] == 200
        tried("live-0", "routes", 0, "live_tried"); assert {"/mcp", "/cal.ics"} <= set(came) and any(p.startswith("/realtime") for p in came), came
        yield "trusted by exactly that fingerprint, and no other: everything at that address works, the live conversation's socket too"
        echo.again(); assert certs() == [(at, a, "")] and echo.ask("Hello?")[1] == "From home."
        yield "kept over a restart"
        house.context = second; echo.again(); all_refused(); assert certs() == [(at, a, b)] and post(f"trust {at} {a}")[0] == 400
        yield "another certificate there: refused everywhere, nothing sent, the page has both fingerprints"
        said = lambda: echo.page()["calendars"][0]["said"]; assert post("test calendar-0")[0] == 200 and "certificate" in said() and post("test calendar-1")[0] == 400
        house.context = first; assert post("test calendar-0")[0] == 200 and said() == ""
        yield "a calendar is read again when the page asks for it, and so loses its complaint"
        assert echo.ask("Hello?")[1] == "From home." and certs() == [(at, a, "")]
        hold.clear(); came.clear(); echo.begin("Hello?"); echo.until(lambda: "/messages" in came, "a question on its way"); assert post(f"untrust {at}")[0] == 200 and not certs(); hold.set(); echo.until(echo.said, "its answer")
        all_refused(); assert certs() == [(at, "", a)]
        yield "the trust is taken back while a question is on its way: refused from the next one on, as at first"
        assert post(f"trust {at} {a}")[0] == 200; echo.conf["routes"][0]["url"] = echo.at("claude"); echo.configure(); tried("connection-0", "connections", 0)
        echo.brain = lambda service, j: text("Fine.") if type(j["messages"][-1]["content"]) is list else use("house__lamp"); n = len(echo.log()); told = json.loads(echo.ask("The lamp.")[0][1]["messages"][-1]["content"][0]["content"])
        assert "not the one that was trusted" in echo.log()[n:] and "may have been done or not" in told["error"] and "nothing was done" not in told["error"], told
        yield "another certificate after a tool did its work: the AI is not told that nothing was done"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def on_the_clock(t, hours):
    """HOURS on from T by the clock on the wall, which a rule in hours goes by (direct_repeat.c): the night the clocks change has an hour less or more"""
    w = time.localtime(t); t = time.mktime((*w[:3], w[3] + hours, w[4], 0, 0, 0, -1))
    return next((e for e in (t - 3600, t - 1800) if time.localtime(e)[3:5] == time.localtime(t)[3:5]), t)       # (of a time that comes twice, the first, as the Echo has it)


def reminders(port):
    """A due reminder is kept until it was said"""
    gate = threading.Event(); echo = Echo(port, lambda service, j: gate.wait(20) and text("Fine."))
    due = lambda n, ago, name, **kw: {"number": n, "reminder": 1, "repeat": 0, "total": 0, "due": int(time.time()) - ago, "text": name, **kw}
    told = lambda: [w[len("Here's your reminder: "):].split(".")[0] for w in echo.said() if w.startswith("Here's")]
    left = lambda: [t["text"] for t in echo.read("direct-timers.json")]
    try:
        names = [f"thing {i}" for i in range(7)]; ahead = 5 + 4 * SLOW; at = time.time() + ahead            # (the Echo is up and asked before that, on a busy computer too, and the AI, which waits 20 s, still waits then)
        echo.stop(); echo.write("direct-timers.json", json.dumps([due(9, -ahead - 1, "every day", repeat=1), *(due(i + 1, -ahead, n) for i, n in enumerate(names))])); echo.start()
        echo.begin("Hello?"); assert time.time() < at; time.sleep(at + 2.5 - time.time()); assert not told() and len(left()) == 8, (told(), left())
        yield "due while a question is answered: they wait, and are still saved"
        echo.stop(signal.SIGKILL); gate.set(); echo.start(); echo.until(lambda: len(told()) == 8, "all reminders", 20); echo.until(lambda: left() == ["every day"] and echo.read("direct-timers.json")[0]["due"] > time.time() + 80000, "the file, the daily one set for tomorrow")
        assert told() == names + ["every day"], told()
        time.sleep(1); assert len(told()) == 8
        yield "the power is cut meanwhile: all eight are said after it, each once, and the daily one waits for tomorrow"
        voice = echo.conf["speak"]["url"]; echo.stop(); echo.conf["speak"]["url"] = "http://127.0.0.1:9"; echo.configure(); then = int(time.time()) - 400
        # (the one every hour: an hour before the one that is due just now, by the clock on the wall as its rule goes, so that both are past also where the clocks change)
        first = min(then - 3300, on_the_clock(then + 300, -1)); second = time.localtime(on_the_clock(first, 1))[3:5]
        echo.write("direct-timers.json", json.dumps([due(1, 400, "the oven"), due(2, 13 * 3600, "long ago"), due(3, int(time.time() - first), "pills", rule="FREQ=HOURLY")])); echo.start()
        echo.seen.clear(); echo.until(lambda: echo.log().count("pills rings") == 2 and [(t["text"], t.get("unsaid")) for t in echo.read("direct-timers.json")] == [("the oven", 1), ("pills", 1)], "the rings, and that they are kept")
        time.sleep(1.5); assert echo.log().count("oven rings") == 1 and echo.log().count("pills rings") == 2 and "ago rings" not in echo.log() and not [w for w in echo.said() if "long ago" in w], echo.said()
        kept = echo.read("direct-timers.json")[1]["due"]; assert time.localtime(kept)[3:5] == second and kept < time.time(), echo.read("direct-timers.json")       # (an hour later on the clock, at its minute)
        yield "no voice: it rings once instead, and keeps its words; one that is twelve hours old is let go; one that comes every hour rings for each time, and keeps the last"
        echo.stop(); echo.conf["speak"]["url"] = voice; echo.configure(); echo.seen.clear(); echo.start(); echo.until(lambda: left() == ["pills"] and echo.read("direct-timers.json")[0]["due"] > time.time(), "that they were said")
        # (the one that waits longest first, with its time when that is five minutes ago or more; the night the clocks go back the hourly one can be the older, by an hour)
        sentence = lambda t, name: time.strftime(f"Your reminder from %H:%M: {name}. Again: {name}.", time.localtime(t)) if time.time() - t >= 300 else f"Here's your reminder: {name}. Again: {name}."
        assert echo.said() == [sentence(*x) for x in sorted([(then, "the oven"), (kept, "pills")])] and echo.log().count("oven rings") == 1 and echo.log().count("pills rings") == 2, echo.said()
        yield "the voice is back: they are said, what is late with its time, and nothing rings again"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: gate.set(); echo.proc.kill()


def routines(port):
    """A routine: a request that the AI is asked when its time comes"""
    script = Script(lambda: text("Sunny.")); echo = Echo(port, lambda service, j: script(service, j)())
    plan = lambda ago, words, n=1, repeat=1: {"number": n, "reminder": 2, "repeat": repeat, "total": 0, "due": int(time.time()) - ago, "text": words}
    left = lambda: {t["text"]: t["due"] - time.time() for t in echo.read("direct-timers.json")}
    def again(*plans): echo.stop(); echo.seen.clear(); echo.write("direct-timers.json", json.dumps(plans)); echo.start()
    last = lambda j: j["messages"][0]["content"]
    try:
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 7200)); script[:] = [lambda: use("set_reminder", text="Tell me the weather.", at=at, repeat="daily", carry_out=True)]
        echo.ask("Every day at this time, tell me the weather."); t = echo.page()["timers"]; assert [(x["kind"], x["repeat"], x["text"]) for x in t] == [("routine", "FREQ=DAILY", "Tell me the weather.")], t
        yield "one is set by voice, and is on the page"
        script[:] = [lambda: use("set_volume", how="to", amount=30, scale="percent")]; again(plan(2, "Tell me the weather."))
        echo.until(echo.said, "its answer"); a = echo.asked(); assert echo.said() == ["Sunny."] and len(a) == 2 and last(a[0]).endswith(" Tell me the weather.") and "get_weather" in [t["name"] for t in a[0]["tools"]] and used(a[1], "set_volume") == 1 and not any(s[0] == "heard" for s in echo.seen), echo.seen
        time.sleep(1.5); assert len(echo.said()) == 1 and all(22 < s / 3600 + 0.1 < 25.1 for s in left().values()) and len(left()) == 1, left()
        yield "its time comes: the AI does it, once, and its answer is said"      # (a day is 23 or 25 hours where the clocks change)
        asked, _ = echo.ask("And tomorrow?"); m = asked[0]["messages"]; assert m[0]["content"] == "Tell me the weather." and m[-2]["content"] == "Sunny.", m
        yield "the next question knows of it"
        script[:] = [lambda: BUSY]; again(plan(2, "Tell me the weather.", repeat=0)); echo.until(echo.said, "why not")
        a = echo.said()[0]; assert a.startswith("Haiku is having trouble") and a.endswith(" You had planned for now: Tell me the weather."), a; echo.until(lambda: not left(), "that it is over")
        yield "the AI fails: said once, with what it was about"
        gate = threading.Event(); script[:] = [lambda: gate.wait(10) and text("Too late."), lambda: text("Four."), lambda: text("Now it is sunny.")]
        again(plan(2, "Tell me the weather.", repeat=0)); echo.until(echo.asked, "the routine"); echo.words = "Two and two?"; echo.room(True); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.5); gate.set()
        echo.until(lambda: any(s[0] == "heard" for s in echo.seen), "the question"); echo.room(False)
        echo.until(lambda: len(echo.said()) == 2, "both answers"); assert echo.said() == ["Four.", "Now it is sunny."], echo.said()
        yield "somebody asks something meanwhile: that first, then the routine"
        m = echo.asked()[-1]["messages"]; assert len(m) == 1 and last({"messages": m}).endswith(" Tell me the weather."), m
        yield "a routine knows nothing of what was just spoken of: it is a request of its own"
        echo.stop(); echo.conf["speak"]["url"] = "http://127.0.0.1:9"; echo.configure(); echo.start(); again(plan(2, "Tell me the weather.", repeat=0)); echo.until(lambda: not left(), "that it is over")
        assert "Tell me the weather. rings" in echo.log()
        yield "no voice: it rings instead"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def undone(port):
    """A routine of which something was not done: who is told what, when, and what is known of it later"""
    script = Script(text("")); echo = Echo(port, script, HASSMIC_DIRECT_PATIENCE="10")
    WORDS = "Turn it up and play jazz."; plan = lambda ago, words=WORDS, n=1, repeat=0, kind=2: {"number": n, "reminder": kind, "repeat": repeat, "total": 0, "due": int(time.time()) - ago, "text": words}
    kept = lambda: echo.read("direct-timers.json"); LEFT = lambda t: time.strftime("I couldn't do all that you had planned for %H:%M: ", time.localtime(t["due"])) + t["text"]
    def again(*plans): echo.stop(); echo.seen.clear(); open(echo.f("log"), "w").close(); echo.write("direct-timers.json", json.dumps(plans)); echo.start(); back()
    def back(): echo.browser = Browser(port + 1, echo.browser.sk); assert echo.browser.login() == "approved"
    def over(): echo.until(lambda: kept() == [], "that it is over"); time.sleep(1.5)
    def known():
        script[:] = [use("past_conversations"), text("So it was.")]; asked, _ = echo.ask("Did my routine work?")
        return json.loads(asked[1]["messages"][-1]["content"][0]["content"])["here"]["said_by_itself"]
    def quiet(on): st, _, out = echo.browser.call("POST", "/api/set", b"do_not_disturb=" + (b"on" if on else b"off") + b"\n"); assert st == 200, out
    fails, works = use("cancel_timer", number=99, kind="timer", times="all"), use("set_volume", how="to", amount=30, scale="percent")
    try:
        echo.page(); script[:] = [fails, works]; again(plan(1)); over(); assert echo.said() == [f"You had planned for now: {WORDS} I started on that, but couldn't finish."] and used(echo.asked()[-1], "set_volume") == 1, echo.said()
        x = known()[0]; assert x["kind"] == "routine" and x["request"] == WORDS and x["steps"][0] == {"tool": "cancel_timer", "failed": '{"error":"there is none of that kind with that number"}'} and x["steps"][1] == {"tool": "set_volume", "worked": True}, x
        yield "a step fails and its AI says nothing of it: the next one is done, the Echo says once that it is not all, and how each step ended is known later"
        script[:] = [fails, works, text("There was no timer; it is louder now.")]; again(plan(1)); over(); assert echo.said() == ["There was no timer; it is louder now."], echo.said()
        script[:] = [works]; again(plan(1)); over(); assert not echo.said() and "rings" not in echo.log(), echo.said()
        yield "the AI says what failed: nothing is added; all is well: no notice"
        script[:] = [works, BUSY]; again(plan(1)); over(); a = echo.said(); assert len(a) == 1 and a[0].startswith("Haiku is having trouble") and a[0].endswith(f"You had planned for now: {WORDS} I started on that, but couldn't finish."), a
        yield "the AI is gone after the first step: why, what it was, and that it was begun"
        ai, = echo.conf["routes"]; url = ai["url"]; ai["url"] = "https://203.0.113.9"; echo.configure(); again({**plan(1), "home": 1}); over(); ai["url"] = url; echo.configure(); assert echo.said() == [f"You had planned for now: {WORDS} Sorry, I can't help with that."] and not echo.asked() and "rings" not in echo.log(), echo.said()
        yield "one for an AI at home, and there is none any more: said, and no other AI gets its words"
        t = plan(3600); script[:] = []; again(t, plan(3700, "Good morning.", 2, repeat=1), plan(13 * 3600, "take the pills", 3, kind=1)); echo.until(lambda: len(echo.said()) == 2, "what was left out"); time.sleep(1.5)
        assert echo.said() == [LEFT({**t, "due": t["due"] - 100, "text": "Good morning."}), LEFT(t)] and not echo.asked() and [k["text"] for k in kept()] == ["Good morning."] and kept()[0]["due"] > time.time(), (echo.said(), kept())
        x = known(); assert sorted((k["kind"], k["text"]) for k in x) == [("missed reminder", "take the pills"), ("missed routine", "Good morning."), ("missed routine", WORDS)] and all("its_time" in k for k in x), x
        yield "the Echo was off at its time: said once, with the time, and it is not done late; what is too old to be said can be asked for"
        again(); quiet(True); script[:] = [BUSY]; t = plan(1); again(t); echo.until(echo.asked, "the routine"); time.sleep(3)
        assert not echo.said() and "rings" not in echo.log() and kept()[0]["unsaid"] == 1, (echo.said(), kept())
        t = kept()[0]; echo.stop(); echo.start(); back(); time.sleep(2); assert not echo.said() and len(echo.asked()) == 1, echo.said()
        quiet(False); echo.until(echo.said, "what was not done"); over(); assert echo.said() == [LEFT(t)] and len(echo.asked()) == 1, echo.said()
        yield "do not disturb: nobody is woken for it, by voice or by a ring; it is said when that is over, also after a restart"
        echo.down = (503, {}); t = plan(1); again(t); echo.until(lambda: "jazz. rings" in echo.log(), "the ring"); time.sleep(8); assert echo.log().count("jazz. rings") == 1 and kept(), kept()
        echo.down = None; echo.seen.clear(); echo.until(lambda: LEFT(t) in echo.said(), "what was not done", 45); over(); assert not echo.asked() and echo.log().count("jazz. rings") == 1, echo.seen
        yield "no AI and no voice: it rings once, and is said once there is a voice again"
    except BaseException: print(echo.log()[-4000:]); raise
    finally: echo.proc.kill()


def moved(port):
    """What is planned may be changed on the settings page while the Echo is at it"""
    gate = threading.Event(); echo = Echo(port, lambda service, j: gate.wait(10) and text("Sunny."))
    plan = lambda kind, words: {"number": 1, "reminder": kind, "repeat": 0, "total": 0, "due": int(time.time()) - 1, "text": words}
    left = lambda: {t["text"]: t["due"] - time.time() for t in echo.read("direct-timers.json")}
    later = lambda: time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 7200))
    def again(*plans): echo.stop(); echo.seen.clear(); echo.write("direct-timers.json", json.dumps(plans)); echo.start()
    def post(body): st, _, out = echo.browser.call("POST", "/api/direct", body.encode()); assert st == 200, out
    def slowly(h): time.sleep(1.5 * SLOW); h.send_response(200); h.send_header("Content-Length", str(len(SPEECH))); h.end_headers(); h.wfile.write(SPEECH)
    try:
        echo.page(); again(plan(2, "Tell me the weather.")); echo.until(echo.asked, "the routine"); post('plan {"kind":"routine","number":1,"at":"%s"}' % later()); gate.set()
        echo.until(echo.said, "its answer"); time.sleep(1.5); assert 7000 < left().get("Tell me the weather.", 0) < 7300, left()
        yield "a routine moved to later while the AI is at it: it stays, for its new time"
        echo.voice = slowly; again(plan(1, "the oven")); echo.until(echo.said, "the reminder"); post("cancel 1"); post('plan {"text":"the laundry","at":"%s"}' % later())
        time.sleep(3 * SLOW); assert list(left()) == ["the laundry"] and echo.page()["timers"][0]["number"] == 1, left()
        yield "a reminder cancelled while it is said, and another one set, which gets its number: that one stays"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: gate.set(); echo.proc.kill()


def button(port):
    """The button while the Echo speaks begins a question in turns, also when the wake word said last was the one of a live conversation"""
    tmp = tempfile.mkdtemp(); models, second = os.path.join(tmp, "models"), os.path.join(tmp, "second")
    for m in ("echo-en-US", "computer-en-US"): os.makedirs(os.path.join(models, m)); open(os.path.join(models, m, "pryon.manifest"), "w").close()
    echo = Echo(port, lambda service, j: text("Fine."), HASSMIC_MODELS=models, HASSMIC_FAKE_WAKE_SECOND=second)
    def long(h): out = SPEECH * 16; h.send_response(200); h.send_header("Content-Length", str(len(out))); h.end_headers(); h.wfile.write(out)
    try:
        word = next(w["id"] for w in echo.page()["wake"] if not w["on"]); echo.conf["routes"][0]["live"] = {"on": True, "service": "openai", "wake": word}; echo.configure(); echo.again()
        assert [w["id"] for w in echo.page()["wake"] if w.get("live")] == [word], echo.page()["wake"]
        echo.voice = long; open(second, "w").close(); echo.seen.clear(); echo.room(False); echo.proc.send_signal(signal.SIGUSR1)       # (no live service is there, and it says so for four seconds)
        echo.until(echo.said, "why there is no conversation", 20); os.unlink(second); time.sleep(0.8); echo.voice = None; echo.words = "And now?"; echo.room(True); echo.button()
        echo.until(echo.asked, "the question to the AI in turns"); echo.room(False)
        yield "after that wake word, the button during what the Echo says: a question in turns, and no conversation"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def back(port):
    """The computer at home that listens is switched off, and later on again"""
    echo = Echo(port, lambda service, j: text("Fine."), HASSMIC_DIRECT_PATIENCE="20"); home = port + 60; heard = []; server = None; ill = []
    class Home(BaseHTTPRequestHandler):
        def log_message(self, *a): pass
        def reply(self, status, j): out = json.dumps(j).encode(); self.send_response(status); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
        def do_GET(self): self.reply(404, {"error": "no such page"})
        def do_POST(self): self.rfile.read(int(self.headers["Content-Length"])); heard.append(self.path); echo.seen.append(("heard", "home", None, now())); self.reply(*(500, {"error": "no memory left"}) if ill else (200, {"text": "Heard at home."}))
    instead = lambda: echo.log().count("listening: the other service instead")
    try:
        echo.conf["listen"] = {"url": f"http://127.0.0.1:{home}/v1", "key": "", "model": "m", "backup": {"url": echo.at("stt"), "key": "K"}}; echo.configure(); echo.again()
        for words in ("Hello?", "And now?"): echo.ask(words)
        assert instead() == 0 and echo.log().count("its service does not answer") == 1 and echo.page()["listen"]["home"] is True, "a question waited for it"
        yield "it is off: seen while the user speaks, and no question waits for it"
        server = ThreadingHTTPServer(("127.0.0.1", home), Home); threading.Thread(target=server.serve_forever, daemon=True).start()
        echo.ask("Hello?"); assert len(heard) == 1 and "answers again" in echo.log(), heard
        yield "it is on again: the next question goes there"
        ill.append(1); heard.clear(); echo.ask("Hello?"); echo.ask("And now?"); assert len(heard) == 1 and instead() == 1, (heard, instead())
        yield "it is there and fails: the other one hears that question, and the next one without asking it first"
        ill.clear(); time.sleep(12); echo.ask("Hello?"); assert len(heard) == 2 and instead() == 1, heard
        yield "after a while it is tried again"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill(); server and server.shutdown()


def heard(port):
    """What the ring shows, for whoever does not see it: a request failed and nothing can say so; the answer takes long"""
    wait = [0]; down = (500, {"error": {"message": "Down"}}); echo = Echo(port, lambda service, j: time.sleep(wait[0]) or text("Fine."))
    def voice(h): out = json.dumps(down[1]).encode(); h.send_response(500); h.send_header("Content-Length", str(len(out))); h.end_headers(); h.wfile.write(out)
    plays = lambda what: echo.log().count(f"sound: {what}\n"); failed = lambda: echo.log().count("thinking -> idle")
    def fails():
        n = failed(); echo.begin(); echo.until(lambda: failed() > n, "the end of it"); time.sleep(1); return plays("failed")
    def switch(**to): assert echo.page() and echo.browser.call("POST", "/api/set", "".join(f"{k}={v}\n" for k, v in to.items()).encode())[0] == 200
    try:
        echo.voice = voice; assert fails() == 1, echo.log()[-2000:]
        yield "the voice fails: one falling tone"
        echo.voice = None; echo.brain = lambda service, j: down; _, words = echo.ask(); assert "having trouble" in words and plays("failed") == 1
        yield "the AI fails, and the voice says so: no tone"
        echo.voice = voice; switch(do_not_disturb="on"); assert fails() == 1; switch(do_not_disturb="off", sound_failed="off"); assert fails() == 1; switch(sound_failed="on"); assert fails() == 2
        yield "none in do not disturb, nor with its switch off"
        echo.voice = None; echo.brain = lambda service, j: time.sleep(wait[0]) or text("Fine."); wait[0] = 6; echo.ask(); assert plays("thinking") == 0
        yield "an answer after six seconds: silence, unless it is switched on"
        switch(sound_thinking="on"); wait[0] = 8; echo.ask(); assert plays("thinking") == 1       # (five seconds after the ring turns to thinking, which is up to two after the last word)
        wait[0] = 4; echo.ask(); assert plays("thinking") == 1
        yield "switched on: a soft tone after five seconds, none before"
        with wave.open(echo.f("long.wav"), "wb") as w: w.setparams((1, 2, 48000, 0, "NONE", "")); w.writeframes(bytes(2 * 96000))
        assert echo.browser.call("POST", "/api/sound/thinking", open(echo.f("long.wav"), "rb").read())[0] == 200
        wait[0] = 9; echo.begin(); echo.until(lambda: plays("thinking") == 2, "the tone"); time.sleep(0.5); echo.button(); at = echo.until(lambda: re.findall(r"earcon: cut at (\d+) ms", echo.log()), "its end", 1); assert int(at[0]) < 1000, at
        wait[0] = 7.2; echo.ask(); at = echo.until(lambda: re.findall(r"earcon: cut at (\d+) ms", echo.log())[1:], "its end", 1); assert plays("thinking") == 3 and int(at[0]) < 1000, at
        yield "the button and the answer end it in its middle"
        switch(do_not_disturb="on"); echo.ask(); assert plays("thinking") == 3
        yield "none in do not disturb"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def itself(port):
    """The Echo asked how it is"""
    script = Script(); no = (401, {"error": {"type": "authentication_error", "message": "invalid x-api-key: K-kimi, for what is my secret"}})
    routes = lambda at: [{"title": name, "names": [name.lower()], "api": "anthropic", "url": at(name.lower()), "key": f"K-{name.lower()}", "model": "m"} for name in ("Haiku", "Kimi", "Sage")]
    echo = Echo(port, lambda service, j: no if service == "kimi" else script(service, j), routes)
    def how():
        script[:] = [use("speaker_state"), text("Fine.")]; asked, _ = echo.ask("Is everything all right?"); return asked[1]["messages"][-1]["content"][0]["content"]
    try:
        tool = next(t for t in echo.ask("Hello?")[0][0]["tools"] if t["name"] == "speaker_state"); told = json.loads(how()); url = told["address"]
        assert re.fullmatch(rf"http://[\d.]+:{port + 1}|not known", url) and re.fullmatch(r"\d+\.\d+.*", told["version"]) and told["newer_version"] == "not looked yet", told
        assert told["works"] == ["Haiku: answers", "home: listening", "home: speaking"] and told["fails"] == [] and told["not_used_yet"] == ["Kimi: answers", "Sage: answers"], told
        assert told["this_month"]["questions"] == 1 and told["this_month"]["failed"] == [] and "last" not in told["this_month"], told
        assert (told["microphone"], told["do_not_disturb"], told["night_mode"], told["phone"]) == ("on", {"is": "off"}, "not now", "not set up") and 0 <= told["volume"] <= 100, told
        yield "it knows its address, its version, and which services it has used"
        script.clear(); echo.ask("Kimi, are you there?"); raw = how(); told = json.loads(raw); [[what, why]] = told["fails"]
        assert what == "Kimi: answers" and why.startswith("Kimi doesn't accept its key.") and "Haiku: answers" in told["works"] and told["not_used_yet"] == ["Sage: answers"], told
        assert not re.search(r"K-|secret|api-key", raw) and str(echo.server.server_port) not in raw, raw
        yield f"the one with a wrong key is named, in words; no key, no other address, not what the service said ({len(json.dumps(tool, separators=(',', ':')))} letters with every question, {len(raw)} when it is asked)"
        echo.conf["routes"].pop(1); echo.configure(); assert echo.page() and echo.browser.call("POST", "/api/set", b"do_not_disturb=on\n")[0] == 200
        told = json.loads(how()); assert told["fails"] == [] and told["do_not_disturb"] == {"is": "on"}, told
        yield "it tells of what is there now"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def numbers(port):
    """What the Echo keeps of a month's questions"""
    echo = Echo(port, lambda service, j: text("Fine.")); down = (529, {"error": {"type": "overloaded_error", "message": "Overloaded"}}); ill = lambda h: (h.send_response(500), h.send_header("Content-Length", "0"), h.end_headers())
    month = lambda: (time.sleep(0.5), echo.page()["month"])[1]; failed = lambda m: {(x["part"], x["what"]): (x["times"], x["unanswered"]) for x in m["failed"]}
    try:
        assert month() == {"questions": 0, "unanswered": 0, "waited": 0, "usual_first_word_ms": [], "failed": [], "wait_parts": [], "first": [0] * 6, "last": []}, month()
        echo.ask("Zanzibar?"); echo.brain = lambda service, j: (time.sleep(3), text("Quokka."))[1]; echo.ask(); m = month()
        assert (m["questions"], m["unanswered"], m["failed"], sum(m["first"])) == (2, 0, [], 2) and m["last"][0] < 2500 and 3000 < m["last"][1] < 6000 and m["usual_first_word_ms"][0] in (0, 1500, 2500), m
        yield "two questions: both answered, and how long each waited for the first word"
        echo.begin(); time.sleep(1); echo.button(); time.sleep(2.5); assert {**month(), "wait_parts": 0} == {**m, "wait_parts": 0}, month()      # (but its upload was one)
        yield "one that the user ends before there is an answer does not count"
        echo.brain = lambda service, j: down; echo.ask(); echo.brain = lambda service, j: text("Fine."); m = month()
        assert (m["questions"], m["unanswered"], len(m["last"])) == (3, 1, 2) and failed(m) == {("ai", "down"): (1, 1)}, m
        yield "one the AI fails: not answered, why, and the Echo's own sentence is no first word"
        echo.voice = ill; echo.begin(); time.sleep(3); echo.voice = None; m = month()
        assert (m["questions"], m["unanswered"], len(m["last"])) == (4, 2, 2) and failed(m)["speak", "down"] == (1, 1), m
        yield "an answer that no voice said: not answered either"
        echo.conf["speak"] = {"url": f"http://{CLOUD}:9/v1", "key": "", "backup": {"url": echo.at("tts"), "key": "K"}}; echo.configure(); echo.ask(); m = month()
        assert (m["questions"], m["unanswered"], len(m["last"])) == (5, 2, 3) and failed(m)["speak", "unreachable"] == (1, 0), m
        yield "the second voice stood in: answered, and the first one's failure is known"
        kept = open(echo.f("direct-usage")).read(); assert not any(w in kept.lower() for w in ("zanzibar", "quokka", "do it", "http", "k-")) and len(kept) < 600, kept
        echo.again(); n = month(); assert n == {**m, "last": [], "usual_first_word_ms": n["usual_first_word_ms"]} and n["wait_parts"] and n["usual_first_word_ms"], n
        yield "kept over a restart: numbers only, no word of what was said"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


tone = lambda hz, s: array.array("h", (int(6000 * math.sin(2 * math.pi * hz * i / 24000)) for i in range(int(24000 * s)))).tobytes()
def pitch(pcm):
    """the pitch of what is loud in PCM, 24 kHz, and how many seconds that is"""
    a = array.array("h", pcm[:len(pcm) // 2 * 2]); top = max(map(abs, a), default=0); loud = [i for i, v in enumerate(a) if top > 500 and abs(v) > top / 4]
    if len(loud) < 2: return 0, 0
    a = a[loud[0]:loud[-1] + 1]; return sum((x >= 0) != (y >= 0) for x, y in zip(a, a[1:])) * 12000 / len(a), len(a) / 24000


def mute(port):
    """One key for everything, and it stops working: the voice is gone too, and the Echo says why all the same"""
    says = {k.lower(): (w, 300 + 200 * i) for i, (k, w) in enumerate(ALONE.items())}; assert sorted(says) == ["credit", "key", "other", "reach"], says
    echo = Echo(port, lambda service, j: text("Fine."), HASSMIC_DIRECT_PATIENCE="10"); bought = []
    def voice(h):
        which = next((k for k, (w, _) in says.items() if h.asked["input"] == w), None); out = tone(says[which][1], 1.5) if which else SPEECH
        if which: bought.append(which)
        h.send_response(200); h.send_header("Content-Length", str(len(out))); h.end_headers(); h.wfile.write(out)
    echo.voice = voice
    kept = lambda: {f[12:]: os.path.getsize(echo.f(f)) for f in os.listdir(echo.state) if f.startswith("direct-kept-")}
    played = lambda: open(echo.f("play.raw"), "rb").read() if os.path.exists(echo.f("play.raw")) else b""
    by_kept = lambda: echo.log().count("said by the sound that was kept"); over = lambda: echo.log().count("speaking -> idle")
    def fails(which):
        """a question that nothing answers: WHICH of the sentences is heard, and nothing was paid for it"""
        open(echo.f("play.raw"), "wb").close(); n, was, ends = len(bought), by_kept(), over(); echo.begin("Hello?")
        echo.until(lambda: over() > ends, "the end of what is said"); got = pitch(played())
        assert abs(got[0] - says[which][1]) < 15 and 1.4 < got[1] < 1.6 and len(bought) == n and by_kept() == was + 1, (which, got, bought)
    refusal = lambda status, **error: (status, {"error": {"message": "No.", **error}})
    try:
        echo.down = refusal(401); echo.begin("Hello?"); echo.until(lambda: "Speaking" in json.dumps(echo.page()["trouble"]), "the try to speak"); time.sleep(1); assert not kept() and not played() and not by_kept(), (kept(), len(played()))
        yield "an Echo whose voice never worked has nothing to say: as before"
        echo.down = None; echo.ask("Hello?"); echo.until(lambda: len(kept()) == 4, "the four sentences", 45); time.sleep(0.5); assert sorted(bought) == sorted(says) and max(kept().values()) < 12000, (bought, kept())
        yield f"once the voice works and nobody talks, it says four sentences, and they are kept: {sum(kept().values())} bytes for {4 * 1.5:.0f} s"
        echo.down = refusal(429, type="insufficient_quota", code="project_spend_limit_exceeded"); fails("credit"); assert echo.page()["trouble"]["what"] == "credit", echo.page()["trouble"]
        yield "no credit, or a spending limit reached: said, though no service answers"
        echo.down = refusal(401, code="invalid_api_key"); fails("key"); yield "the key is refused: said"
        echo.down = refusal(503); fails("other"); yield "anything that the Echo cannot tell for sure: one sentence that sends to the page"
        open(echo.f("play.raw"), "wb").close(); was = by_kept(); echo.begin("Hello?"); echo.until(lambda: by_kept() == was + 1, "the sentence"); time.sleep(0.5); echo.button(); time.sleep(1.5)
        assert 0.2 < pitch(played())[1] < 1.1 and by_kept() == was + 1 and echo.log().count("goes on") == 0, pitch(played())
        yield "the button in the middle of it: silence at once, and nothing of it comes later"
        echo.stop(); echo.start(); echo.down = refusal(401, code="invalid_api_key"); fails("key"); yield "after a restart they are still there"
        echo.down = None; conf = json.dumps(echo.conf); echo.conf = {k: {**echo.conf[k], "url": "http://127.0.0.1:9"} for k in ("listen", "speak")} | {"routes": [{**echo.conf["routes"][0], "url": "http://127.0.0.1:9"}]}; echo.configure()
        echo.idle(); open(echo.f("play.raw"), "wb").close(); was, ends = by_kept(), over(); echo.room(True); echo.proc.send_signal(signal.SIGUSR1); echo.until(lambda: by_kept() == was + 1, "the kept sentence"); echo.room(False)
        echo.until(lambda: over() > ends, "its end"); got = pitch(played()); assert abs(got[0] - says["reach"][1]) < 15 and 1.4 < got[1] < 1.6 and len(bought) == 4, (got, bought)
        yield "no internet: said"
        echo.conf = json.loads(conf); echo.conf["speak"]["voice"] = "another"; echo.configure(); echo.idle(); echo.ask("Hello?"); echo.until(lambda: len(bought) == 8, "the four sentences in the new voice", 45)
        time.sleep(9); assert sorted(bought[4:]) == sorted(says) and len(bought) == 8, bought
        yield "another voice: the four are made anew, once"
        echo.stop(); echo.conf["speak"]["url"] = "http://127.0.0.1:9"; echo.configure(); then = int(time.time()) - 400; was = by_kept()
        echo.write("direct-timers.json", json.dumps([{"number": 1, "reminder": 1, "total": 0, "due": then, "text": "the oven"}])); echo.seen.clear(); echo.start()
        echo.until(lambda: "oven rings" in echo.log(), "the ring"); time.sleep(8); assert echo.log().count("oven rings") == 1 and by_kept() == was and echo.read("direct-timers.json")[0].get("unsaid") == 1, echo.read("direct-timers.json")
        yield "a reminder without a voice: it rings once, no sentence is said in its place, and it is tried again without ringing"
        echo.conf["speak"]["url"] = echo.at("tts"); echo.configure(); late = time.strftime("Your reminder from %H:%M: the oven. Again: the oven.", time.localtime(then))
        echo.until(lambda: late in echo.said(), "the reminder, late", 45); echo.until(lambda: echo.read("direct-timers.json") == [], "that it is gone"); assert echo.log().count("oven rings") == 1
        yield "the voice is back: the reminder is said by itself, with its time"
    except BaseException: print(echo.log()[-4000:]); raise
    finally: echo.proc.kill()


class Stand(Echo):
    """An Echo with several AIs, each at an address of its own: does[service] is what it answers, or a list of that.  A tenth of the usual patience: one that failed rests for 6 s, one without credit for 60"""
    POOR = (400, {"error": {"type": "invalid_request_error", "message": "Your credit balance is too low to access the API."}})
    BROKE = "Claude has no credit left, or has reached its spending limit. Please check its billing page."
    def __init__(self, port, *titles):
        self.does, self.fresh = {}, 0
        def brain(service, j): out = self.does.get(service) or text(f"{service} here."); return out.pop(0) if type(out) is list else out
        super().__init__(port, brain, lambda at: self.ais(at, titles), HASSMIC_DIRECT_PATIENCE="10")
    def ais(self, at, titles):
        """Den and Attic are at home.  Other models than before: nothing is known of any of them yet"""
        self.fresh += 1; return [{"title": t, "names": [t], "api": "anthropic", "url": at(t.lower(), "127.0.0.1" if t in ("Den", "Attic") else CLOUD), "key": "K-" + t, "model": f"m{self.fresh}"} for t in titles]
    def order(self, *titles, **does): self.idle(); self.conf["routes"] = self.ais(self.at, titles); self.does = does; self.configure()
    def tell(self, words="Do it.", end=""):
        """who was asked WORDS, in that order, and all that was said, up to END"""
        self.ask(words); self.until(lambda: " ".join(self.said()).endswith(end), f"{end!r}"); self.idle()
        kept = without_dropped([s for s in self.seen if s[0] == "asked"], self.log()[self.since:], lambda s: s[2]); return [s[1] for s in kept], " ".join(self.said())
    trouble = lambda self: (lambda t: t and (t["who"], t["what"]))(self.page()["trouble"])
    def answered(self, words="Paris."):
        """WORDS are said to the question that an AI asked, without a wake word: who was asked, and what was said"""
        n = len(self.seen); self.words = words; self.room(True); self.until(lambda: any(s[0] == "said" for s in self.seen[n:]) and self.log().rstrip().endswith("-> idle"), f"an answer to {words!r}"); self.room(False)
        return {s[1] for s in self.seen[n:] if s[0] == "asked"}, " ".join(s[2]["input"] for s in self.seen[n:] if s[0] == "said")


def another(port):
    """An AI that gives no answer has another one stand in, and the user is told once"""
    echo = Stand(port, "Claude", "Gemini", "Den"); does, ask, trouble, BROKE, poor = echo.does, echo.tell, echo.trouble, echo.BROKE, echo.POOR
    try:
        does["claude"] = poor; got = ask(); assert got[0][-1] == "gemini" and "claude" in got[0] and got[1] == "gemini here. This answer came from Gemini. " + BROKE, got
        yield "no credit: another AI answers, and says who it was and why"
        got = ask(); assert got == (["gemini"], "gemini here.") and trouble() == ("Claude", "credit"), (got, trouble())
        yield "the next question does not wait for it, nobody is told again, and the page still shows the trouble"
        got = ask("Claude, hello."); assert set(got[0]) == {"claude"} and got[1] == BROKE, got
        yield "asked for by its name: its trouble, and no other AI's answer"
        does.clear(); echo.conf["routes"][0]["key"] = "K-new"; echo.configure(); got = ask(); assert got == (["claude"], "claude here.") and trouble() is None, (got, trouble())
        yield "a new key: it is asked again at once"
        does.update(claude=BUSY, gemini=poor); got = ask(); assert got[1].startswith("den here. This answer came from Den. Claude is having trouble") and got[0][-1] == "den", got
        yield "the second one fails as well: the third answers, one at home"
        t = now(); does.clear(); time.sleep(7); got = ask(); assert got[0] == ["claude"], got
        yield "after a while the first one is asked again"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def nobody_twice(port):
    """When another AI stands in and when not: nothing is done or said twice, and what is for one at home stays there"""
    echo = Stand(port, "Claude", "Gemini"); ask, BROKE, poor = echo.tell, echo.BROKE, echo.POOR
    try:
        echo.order("Claude", "Gemini", claude=[use("set_timer", seconds=600, label="egg"), BUSY]); got = ask("An egg timer."); assert set(got[0]) == {"claude"} and got[1].startswith("I started on that"), got
        assert [t["text"] for t in echo.read("direct-timers.json")] == ["egg"]
        yield "it fails after its tool: nobody begins anew"
        def breaks(h):
            put = lambda **e: h.wfile.write(f"event: {e['type']}\ndata: {json.dumps(e)}\n\n".encode())
            h.send_response(200); h.send_header("Content-Type", "text/event-stream"); h.end_headers()
            put(type="message_start", message={"content": []}); put(type="content_block_start", index=0, content_block={"type": "text", "text": ""})
            put(type="content_block_delta", index=0, delta={"type": "text_delta", "text": "The little fox went down to the river. " * 12}); h.wfile.flush(); time.sleep(1.5); h.close_connection = True
        echo.order("Claude", "Gemini", claude=breaks); got = ask("A story.", "broke off."); assert set(got[0]) == {"claude"} and got[1].startswith("The little fox"), got
        yield "it breaks off when some of it was said: nobody begins anew"
        echo.order("Claude", "Gemini", claude=poor, gemini=BUSY); got = ask(); assert got[1] == BROKE and {"claude", "gemini"} == set(got[0]), got
        yield "nobody can answer: what is wrong with the usual one"
        echo.order("Den", "Gemini", den=BUSY); got = ask("A secret."); assert set(got[0]) == {"den"} and got[1].startswith("Den is having trouble"), got
        got = ask("Another secret."); assert set(got[0]) == {"den"}, got
        yield "one at home fails: what it was asked goes to none in the cloud"
        echo.order("Claude", "Gemini", claude=poor, gemini=text("Which city?")); echo.ask("Plan my day."); assert echo.said() == ["Which city?"], echo.said()
        echo.does["gemini"] = text("Fine."); echo.words = "Paris."; echo.room(True); echo.until(lambda: len(echo.said()) > 1, "the answer to its question"); echo.room(False); assert [s[1] for s in echo.seen if s[0] == "asked"][-1] == "gemini", echo.seen
        yield "one that stood in asks something: the Echo listens, and it is that one that hears the answer"
        echo.order("Attic", "Den"); echo.conf["routes"][0]["url"] = "http://127.0.0.1:9"; echo.configure(); got = ask()
        assert got[0] == ["den"] and got[1] == "den here. This answer came from Den. Sorry, I can't reach Attic right now." and "looking ahead for an AI" in echo.log(), got
        yield "a computer at home that is off: known while the user still speaks, and the other one there answers"
        echo.order("Claude", "Den", claude=poor, den=text("The bins.")); echo.stop(); echo.seen.clear(); echo.write("direct-timers.json", json.dumps([{"number": 1, "reminder": 2, "total": 0, "due": int(time.time()) + 3, "text": "Say what is up."}])); echo.start()
        echo.until(lambda: any("The bins." in s for s in echo.said()), "the routine's answer", 20); assert [s[1] for s in echo.seen if s[0] == "asked"] == ["claude", "den"], echo.seen
        yield "a routine is helped out the same way"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def meant(port):
    """Whom the words are meant for, when an AI asked something and when it took only one question ill"""
    echo = Stand(port, "Gemini", "Den"); ask, answered = echo.tell, echo.answered
    try:
        echo.does["den"] = text("Which doctor?"); echo.ask("Den, note my appointment."); assert echo.said() == ["Which doctor?"], echo.said()
        echo.does.clear(); echo.conf["routes"][1]["key"] = "K-new"; echo.configure(); got = answered("The one for my heart."); assert got == ({"den"}, "den here."), got
        yield "an AI at home asks, and its key is changed before the user answers: that goes to one at home all the same"
        echo.does["den"] = text("Which doctor?"); echo.ask("Den, note my appointment."); n = len(echo.seen)
        echo.conf["routes"].pop(1); echo.configure(); echo.words = "The one for my heart."; echo.room(True); echo.until(lambda: "there is no AI for it" in echo.log(), "that nobody gets it"); echo.room(False)
        assert not [s for s in echo.seen[n:] if s[0] == "asked"], echo.seen[n:]
        yield "it was removed, and there is no other at home: nobody gets it"
        echo.order("Claude", "Gemini", claude=(400, {"error": {"type": "invalid_request_error", "message": "blocked by content filtering policy"}})); got = ask(); assert got[0][-1] == "gemini" and "didn't take that request" in got[1], got
        echo.does.clear(); got = ask(); assert got == (["claude"], "claude here."), got
        yield "one question is refused: the next one goes to the usual AI at once"
        echo.order("Claude", "Gemini", claude=text("Which city?")); echo.ask("Claude, plan my day."); echo.does["claude"] = echo.POOR; got = answered(); assert got == ({"claude"}, echo.BROKE), got
        yield "asked for by its name, it asks something and then fails: no other AI gets the answer"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def unproven(port):
    """An AI at home over http stands in for one over https: whoever cut that one off may be the one that answers"""
    echo = Stand(port, "Claude", "Den"); told = []; notes = lambda: [n["text"] for n in echo.page()["notes"]]
    def order(): echo.order("Claude", "Den"); echo.conf["routes"][0]["url"] = "https://127.0.0.1:9"; echo.configure()
    def wants(name, **args):
        """Den uses the tool NAME, and says what came of it into TOLD"""
        def brain(service, j):
            last = latest(j)["content"]
            if type(last) is list and last[-1]["type"] == "tool_result": told.append(str(last[-1]["content"])); return text("Seen.")
            return use(name, **args)
        echo.brain = brain
    try:
        order(); wants("remember", text="The door code is 1."); got = echo.tell()[1]; assert got.startswith("Seen. This answer came from Den.") and "does not prove who you are" in told[-1] and not notes(), (got, told, notes())
        yield "it can keep nothing"
        wants("past_conversations", search="door"); echo.tell(); assert "does not prove who you are" in told[-1], told
        yield "nor look up what was said here on other days"
        wants("set_timer", seconds=600, label="egg"); echo.tell(); assert [t["text"] for t in echo.read("direct-timers.json")] == ["egg"], told
        yield "a timer it can set"
        echo.brain = lambda service, j: text("Which one?"); echo.ask(); wants("remember", text="The door code is 1."); n = len(told); echo.answered(); assert len(told) > n and "does not prove who you are" in told[-1] and not notes(), told
        yield "nor by asking something first"
        wants("remember", text="The user likes tea."); echo.ask("Den, remember that I like tea."); echo.idle(); assert notes() == ["The user likes tea."], (told, notes())
        yield "asked for by its name it is as always"
        full = socket.socket(); full.bind((CLOUD, 0)); full.listen(0); taken = [socket.socket() for _ in range(4)]       # (its queue is full: a connection waits, as at a service that is cut off)
        for t in taken: t.setblocking(False); t.connect_ex(("127.0.0.1", full.getsockname()[1]))
        echo.brain = lambda service, j: text("Fine."); echo.order("Claude", "Den"); echo.conf["routes"][0]["url"] = f"http://{CLOUD}:{full.getsockname()[1]}"; echo.configure()
        echo.begin(); t = now(); echo.until(echo.said, "an answer"); assert now() - t < 4.5 and "can't reach Claude" in echo.said()[0], (now() - t, echo.said())
        yield "one in the cloud that takes no connection: the next one is asked after two seconds"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def play(scenes, first_port):
    """SCENES of the test that was started, each in a process of its own, all at the same time; or the one its command line names"""
    if len(sys.argv) == 3 and sys.argv[1] == "-1":
        i = [s.__name__ for s in scenes].index(sys.argv[2])
        for line in scenes[i](first_port + 2 * i): print("ok  ", line, flush=True)
        return
    runs = [subprocess.Popen([sys.executable, os.path.abspath(sys.argv[0]), "-1", s.__name__], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) for s in scenes if len(sys.argv) < 2 or s.__name__ in sys.argv[1:]]
    bad = 0
    for p in runs: print(p.communicate()[0], end=""); bad |= p.returncode
    if bad: sys.exit(1)
    print("PASS")


if __name__ == "__main__": play([done, unsure, slow, slowly, refused, asks, clock, reminders, routines, undone, back, certificate, moved, button, heard, itself, numbers, mute, another, nobody_twice, meant, unproven], 26300)
