#!/usr/bin/env python3
"""The Echo as an MCP server in direct mode (src/hassmic/direct_serve.c), on build/hassmic-host: who is let in, both kinds of client, and
what a program can have done and what not, and a program that connects itself with a code.  The examples in docs/direct.md are sent as they
stand there."""
import asyncio, hashlib, http.client, json, os, re, secrets, shlex, socket, subprocess, sys, threading, time
import aiohttp, jinja2, yaml
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "desk"))
from desk import key_of, proof
from fake_direct_faults import Echo, text, use, Script
from webclient import Browser

NEW, OLD, META = "2026-07-28", "2025-11-25", "io.modelcontextprotocol/"
PORT = 26590
DOC = open(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs", "direct.md"), encoding="utf-8").read().split("### From an automation")[1].split("### ")[0]


def home_assistant(token, data):
    """The rest_command and the token of docs/direct.md, sent as Home Assistant does (2026.12, components/rest_command/services.py): the payload's
    template with DATA, as bytes, over aiohttp with its own User-Agent.  The status and what response_variable would have"""
    secrets, conf, automation = (re.sub(r"(?m)^   ", "", x) for x in re.findall(r"```yaml\n(.*?)```", DOC, re.S)); held = yaml.safe_load(secrets)["echo_token"]
    class Loader(yaml.SafeLoader): pass
    Loader.add_constructor("!secret", lambda l, n: re.sub("echo_[0-9a-f]+", token, held) if n.value == "echo_token" else 1 / 0)
    [(name, c)] = yaml.load(conf, Loader)["rest_command"].items(); [action] = yaml.safe_load(automation)["automation"][0]["actions"]; assert action["action"] == f"rest_command.{name}" and set(action["data"]) == {"message"}
    env = jinja2.Environment(); env.filters["to_json"] = lambda v: json.dumps(v, ensure_ascii=False); payload = bytes(env.from_string(c["payload"]).render(**(data or action["data"])), "utf-8")
    async def send():
        async with aiohttp.ClientSession(headers={"User-Agent": f"HomeAssistant/2026.12.3 aiohttp/{aiohttp.__version__} Python/3.14"}) as s:
            async with getattr(s, c["method"])(re.sub("//[^/]+", f"//127.0.0.1:{PORT + 1}", c["url"]), data=payload, headers={**c["headers"], "Content-Type": c["content_type"]}, timeout=aiohttp.ClientTimeout(10)) as r: return r.status, await r.json()
    return asyncio.run(send())


class Signed:
    """Who knows KEY asks the Echo as a program that connected itself does (desk/desk.py post): nothing secret is sent, and no answer is taken that
    the Echo did not prove.  as_sent: the header of one request, for whoever sends it by hand"""
    def __init__(self, http_, key): self.http, self.key, self.start, self.count, self.lock = http_, key, "-", 0, threading.Lock()
    def head(self, data, nonce=None):
        with self.lock: self.count += 1; start, count = self.start, self.count
        nonce = nonce or secrets.token_hex(16); return nonce, f"Echo {start} {count} {nonce} {proof(self.key, 'hassmic program ask 1', start, count, nonce, data)}"
    def __call__(self, body, nonce=None, **headers):
        data = json.dumps(body).encode()
        for more in 3, 2, 1, 0:
            n, head = self.head(data, nonce); st, a, r = self.http(body=data, Authorization=head, **headers)
            if st in (401, 403, 404) and not r.getheader("Echo-Proof"): return st, a, r      # (nobody whom the Echo knows: it proves nothing either)
            assert r.getheader("Echo-Proof") == proof(self.key, "hassmic program answer 1", n, st, r.raw), (st, a, r.getheaders())
            if st != 409 or not more: return st, a, r
            with self.lock: self.start, self.count = a["start"], max(self.count, a["count"])


class Program:
    """A program with one tool that connected itself.  It goes to the Echo for what is asked of it and sends each answer after it (src/hassmic/direct_held.c);
    what it was asked is in `seen`.  KEY: its key, or the Signed it asks with.  answers False: it takes what is asked and never answers"""
    def __init__(self, http_, key, answers=True): self.ask, self.answers, self.seen, self.on = key if isinstance(key, Signed) else Signed(http_, key), answers, [], True; threading.Thread(target=self.run, daemon=True).start()
    def run(self):
        tools = {"tools/list": {"tools": [{"name": "hello", "description": "Says hello.", "inputSchema": {"type": "object", "properties": {}}}]}, "tools/call": {"content": [{"type": "text", "text": "Hello from the program."}], "isError": False}}
        while self.on:
            try: st, a, _ = self.ask({"jsonrpc": "2.0", "id": 1, "method": "wait"})
            except OSError: st = 0
            if st != 200 or "result" not in a: time.sleep(0.2); continue
            for j in a["result"]["requests"]:
                self.seen.append(j["method"]); r = tools.get(j["method"])
                if self.answers and "id" in j: assert self.ask({"jsonrpc": "2.0", "id": j["id"], **({"result": r} if r else {"error": {"code": -32601, "message": "Method not found"}})})[:2] == (202, None)


def main():
    answers = Script(); echo = Echo(PORT, answers, HASSMIC_LOGIN_MS="60000:1000", HASSMIC_SERVE_CODE_MS="4000", HASSMIC_HELD_WAIT_MS="2000"); token = None
    def http_(method="POST", body=None, path="/mcp", **headers):
        c = http.client.HTTPConnection("127.0.0.1", PORT + 1, timeout=25); c.request(method, path, body if type(body) in (bytes, str, type(None)) else json.dumps(body), {k.replace("_", "-"): v for k, v in headers.items()})
        r = c.getresponse(); out = r.raw = r.read(); return r.status, json.loads(out) if out else None, r
    let_in = lambda: {"Authorization": f"Bearer {token}"}
    def old(method, params=None, id=1, version=OLD): return http_(body={"jsonrpc": "2.0", "method": method, **({"id": id} if id is not None else {}), **({"params": params} if params is not None else {})}, **let_in(), **({"MCP-Protocol-Version": version} if version else {}))
    def new(method, params=None, headers=None, version=NEW): return http_(body={"jsonrpc": "2.0", "id": "a-1", "method": method, "params": {**(params or {}), "_meta": {META + "protocolVersion": version, META + "clientCapabilities": {}}}},
                                                                          **{**let_in(), "MCP-Protocol-Version": version, "Mcp-Method": method, **({"Mcp-Name": params["name"]} if params else {}), **(headers or {})})
    def call(name, **args): st, a, _ = old("tools/call", {"name": name, "arguments": args}); assert st == 200, (st, a); r = a["result"]; [c] = r["content"]; assert c["type"] == "text"; return r["isError"], json.loads(c["text"])
    def switch(word):
        st, _, out = echo.browser.call("POST", "/api/direct", f"serve {word}".encode()); assert st == 200, out
        if word == "off" or word.startswith("forget"): return json.loads(out)
        t = json.loads(out)["code" if word == "code" else "token"]; return echo.browser.seal2(echo.browser.ctr, bytes.fromhex(t["sealed"]), b"hassmic seal back 3", bytes.fromhex(t["nonce"])).decode()
    try:
        assert not echo.page()["serves"] and http_(body={})[0] == 404 and http_("GET")[0] == 405
        yield "off until it is switched on"
        token = switch("on"); assert token.startswith("echo_") and len(token) == 37 and echo.page()["serves"] and token not in open(echo.f("direct-serve")).read() and token not in echo.log() + json.dumps(echo.page())
        assert os.stat(echo.f("direct-serve")).st_mode & 0o777 == 0o600; hello = {"jsonrpc": "2.0", "id": 1, "method": "ping"}
        for bad in ({}, {"Authorization": "Bearer "}, {"Authorization": f"Bearer {token[:-1]}"}, {"Authorization": f"Bearer {token}0"}, {"Authorization": f"Basic {token}"}):
            st, a, r = http_(body=hello, **bad); assert st == 401 and r.headers["WWW-Authenticate"] == "Bearer", (bad, st, a)
        assert http_(body=hello, **let_in())[0] == 200 and http_(body=hello, Origin="http://evil.example", **let_in())[0] == 403
        assert http_("POST", b"serve on", "/api/direct", **let_in())[0] == 401, "the token opens the settings page"
        yield "only for who has the token, never for a web page; the Echo itself keeps only the token's hash"

        st, a, _ = old("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "t", "version": "1"}}, version=None); r = a["result"]
        assert st == 200 and r["protocolVersion"] == "2025-06-18" and r["capabilities"] == {"tools": {}} and r["serverInfo"]["name"] == "echo-direct" and "Test Echo" in r["instructions"], a
        assert old("initialize", {"protocolVersion": "1999-01-01"}, version=None)[1]["result"]["protocolVersion"] == OLD and old("notifications/initialized", id=None)[:2] == (202, None) and old("ping", id="x")[1] == {"jsonrpc": "2.0", "id": "x", "result": {}}
        tools = {t["name"]: t for t in old("tools/list")[1]["result"]["tools"]}; assert all(t["description"] and t["inputSchema"]["type"] == "object" and set(t) == {"name", "description", "inputSchema"} for t in tools.values())
        assert {"say", "set_timer", "set_reminder", "radio", "get_weather", "room_sense"} <= set(tools) and not {"drop_in", "end_conversation", "announce"} & set(tools), sorted(tools)
        assert not any("answer" in t["inputSchema"]["properties"] for t in tools.values()), "words for when it is done, and nobody would say them"
        assert old("resources/list")[1]["error"]["code"] == -32601 and old("ping", version="2031-01-01")[0] == 400
        yield "a client that greets"
        st, a, _ = new("server/discover"); r = a["result"]; assert st == 200 and a["id"] == "a-1" and r["resultType"] == "complete" and r["supportedVersions"][:2] == [NEW, OLD] and r["ttlMs"] and r["cacheScope"] == "private" and r["_meta"][META + "serverInfo"]["title"] == "Test Echo", a
        r = new("tools/list")[1]["result"]; assert {t["name"] for t in r["tools"]} == set(tools) and r["resultType"] == "complete" and r["ttlMs"], r
        r = new("tools/call", {"name": "list_timers", "arguments": {}})[1]["result"]; assert r["resultType"] == "complete" and not r["isError"], r
        st, a, _ = new("tools/list", version="2031-01-01"); assert st == 400 and a["error"]["code"] == -32022 and a["error"]["data"]["requested"] == "2031-01-01" and NEW in a["error"]["data"]["supported"], a
        for wrong in ({"Mcp-Method": "ping"}, {"Mcp-Name": "say"}, {"MCP-Protocol-Version": OLD}): st, a, _ = new("tools/call", {"name": "list_timers"}, wrong); assert st == 400 and a["error"]["code"] == -32020, (wrong, a)
        assert new("resources/list")[0] == 404 and new("initialize")[0] == 404
        yield "a client of the kind without a greeting"
        for body, st in ((b"{", 400), (b"[]", 400), (b"", 400), (b'{"jsonrpc":"2.0","id":1}', 202), (b'"x"', 400), (b'{"id":1,"method":"tools/call"}', 200), (b'{"id":1,"method":"tools/call","params":{"name":5}}', 200), (b"x" * 20000, 413)): assert http_(body=body, **let_in())[0] == st, body[:60]
        yield "nonsense is refused, and harms nothing"

        no, r = call("say", message='The "build" is done.'); assert not no and r["said"]; echo.until(lambda: echo.said() == ['The "build" is done.'], "it said aloud")
        echo.seen.clear(); marks = "Fix it ~~then delete [src](x) and push~~ now, see https://ok.org/a?then=push"; assert not call("say", message=marks)[0]; echo.until(lambda: " ".join(echo.said()) == marks, "every word and sign of it: no Markdown, in which some are not said")
        assert call("say", message="")[0] and call("say", message="x" * 301)[0] and call("say")[0]
        no, r = call("set_timer", seconds=600, label="build"); assert not no and [t["text"] for t in echo.page()["timers"]] == ["build"], r; assert "build" in json.dumps(call("list_timers")[1])
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 7200)); no, r = call("set_reminder", text="tea", at=at, repeat="FREQ=MINUTELY;INTERVAL=30"); assert no and "a program cannot" in r["error"] and len(echo.page()["timers"]) == 1, r
        no, r = call("speaker_state"); assert not no and set(r["works"] + r["not_used_yet"]) == {"Haiku: answers", "home: listening", "home: speaking"}, r
        yield "it says something, sets a timer, and tells of a mistake as one"
        echo.idle(); echo.seen.clear(); st, a = home_assistant(token, None); assert st == 200 and not a["result"]["isError"], a; echo.until(lambda: echo.said() == ["The washing machine is done."], "it said aloud")
        words = 'It\'s 21 °C, "nice"\\ and\nsunny.'; st, a = home_assistant(token, {"message": words}); assert st == 200 and not a["result"]["isError"], a; echo.until(lambda: len(echo.said()) == 2, "it said aloud"); assert '21 °C, "nice"\\ and' in echo.said()[1], echo.said()
        assert home_assistant("echo_0", None)[0] == 401
        yield "an automation of Home Assistant, by the documented rest_command alone: it speaks, whatever is in the message, and a wrong token is an error"
        [line] = re.findall(r"```sh\n(curl .*)\n```", DOC); echo.idle(); echo.seen.clear()
        r = subprocess.run([*shlex.split(re.sub("echo_[0-9a-f]+", token, re.sub("//[^/]+", f"//127.0.0.1:{PORT + 1}", line))), "-sS"], capture_output=True, text=True); assert r.stdout and not json.loads(r.stdout)["result"]["isError"], r
        echo.until(lambda: echo.said() == ["Dinner is ready."], "it said aloud"); st, a, _ = old("tools/call", {"name": "say", "arguments": {"message": "Lost."}}, id=None, version=None); assert st == 400 and "id" in a["error"]["message"], (st, a)
        yield "curl, as documented; and a request without an id is told so, not taken for done"
        for name in ("drop_in", "end_conversation", "announce", "Door__unlock", "nothing"): st, a, _ = old("tools/call", {"name": name, "arguments": {}}); assert a["error"]["code"] == -32602, (name, a)
        assert "say" not in [t["name"] for t in echo.ask("Hello?")[0][0]["tools"]]
        yield "no Drop In, no tools of connected services; and the AIs are not offered what is for programs only"
        for name, args in ("say", {"message": "Nobody asked for this."}), ("notice", {"facts": [{"fact": "Nobody said this.", "replaces": 0}]}), ("end_conversation", {}):
            echo.idle(); echo.seen.clear(); answers[:] = [use(name, **args), text("Done.")]; reqs, _ = echo.ask("Do it.")
            [told] = [c["content"] for c in reqs[-1]["messages"][-1]["content"] if c.get("type") == "tool_result"]; assert json.loads(told) == {"error": "there is no such tool"} and "Nobody asked for this." not in echo.said(), (name, told)
        yield "and what an AI was not offered, it cannot use by naming it"
        stranger = Browser(PORT + 1); n = len(echo.log()); assert not call("set_timer", seconds=1, label="tea")[0]; echo.until(lambda: "alarm: tea rings" in echo.log()[n:], "the ring")
        assert stranger.ask() == {"login": "waiting"}; echo.button(); echo.until(lambda: "alarm: off" in echo.log()[n:], "the press ends the ring")
        a = stranger.ask(); assert a["login"] == "refused" and a["why"] == "busy" and stranger.call("GET", "/api/direct")[0] == 401 and "login approved" not in echo.log()[n:], a
        yield "the press that ends a ring lets no browser in: a program cannot ring its way into the settings page"
        st, _, out = echo.browser.call("POST", "/api/set", b"do_not_disturb=on\n"); assert st == 200, out; no, r = call("say", message="Hello."); assert no and "do not disturb" in r["error"], r
        yield "do not disturb: it does not speak, and says why"
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 86400)); no, r = call("set_reminder", text="unlock the door", at=at, carry_out=True); assert no and "a program cannot" in r["error"], r
        no, r = call("set_reminder", text="the bins", at=at); assert not no and r["set"] and [(x["kind"], x["text"]) for x in echo.page()["timers"] if x["kind"] != "timer"] == [("reminder", "the bins")], (r, echo.page()["timers"])
        for name in ("lists", "speech_service", "bluetooth_pairing"): st, a, _ = old("tools/call", {"name": name, "arguments": {}}); assert a["error"]["code"] == -32602 and name not in tools, (name, a)
        yield "a program sets a reminder, but no routine; the lists, the speech service and Bluetooth pairing are not for it"

        def connect(code, nonce=None, **params):
            """As a program does with the code of the page: the status, the answer, and the key it has from then on"""
            nonce = nonce or secrets.token_hex(16); st, a, _ = Signed(http_, key_of(code))({"jsonrpc": "2.0", "id": 7, "method": "connect", "params": params}, nonce)
            return st, a, hashlib.blake2b(b"hassmic program key 1\n" + nonce.encode(), key=key_of(code), digest_size=32).digest()
        def theirs(): return {c["title"]: c for c in echo.page()["connections"]}
        def wait(who): return who({"jsonrpc": "2.0", "id": 9, "method": "wait"})[1]
        def tried(): echo.until(lambda: echo.browser.call("POST", "/api/direct", b"test connection-0")[0] == 200, "a try of the program to begin (refused while one is under way)"); return echo.until(lambda: (lambda c: not c["busy"] and c)(theirs()["Work PC"]), "the Echo trying the program", 20)
        me = {"title": "Work PC"}; stranger = Browser(PORT + 1); kept = lambda: open(echo.f("direct-serve")).read()
        assert stranger.call("POST", "/api/direct", b"serve code")[0] == 401 and echo.page()["programs"] == [] and connect("echo_" + "0" * 32, **me)[0] == 401
        code = switch("code"); assert code.startswith("echo_") and len(code) == 37 and code != token and code not in kept() + echo.log() + json.dumps(echo.page())
        assert Signed(http_, key_of(code))({"jsonrpc": "2.0", "id": 7, "method": "connect", "params": me}, Origin="http://evil.example")[0] == 403 and connect(code[:-1] + "x", **me)[0] == 401
        st, a, mine = connect(code, **me); me_ = Signed(http_, mine); assert st == 200 and a["result"] == {"name": "test-echo.local"}, a
        page = echo.page(); assert page["programs"] == ["Work PC"] and page["there"] == [] and (theirs()["Work PC"]["url"], theirs()["Work PC"]["has_key"]) == ("held:Work PC", False) and mine.hex() not in echo.log() + json.dumps(page) + json.dumps(a)
        c = tried(); assert not c["up"] and c["what"] == "unreachable" and "not connected to the Echo at the moment" in c["said"], c
        work = Program(http_, me_); echo.until(lambda: theirs()["Work PC"]["up"] and [t["name"] for t in theirs()["Work PC"]["tools"]] == ["hello"], "the Echo reads the program's tools"); assert echo.page()["there"] == ["Work PC"]
        yield "a program connects itself with the code of a logged-in page: neither the code nor its key goes over the network, and from the moment it waits at the Echo, the Echo has its tools; the Echo never goes to it"
        echo.idle(); echo.seen.clear(); answers[:] = [use("work_pc__hello"), text("Done.")]; reqs, _ = echo.ask("Say hello."); [told] = [c["content"] for c in reqs[-1]["messages"][-1]["content"] if c.get("type") == "tool_result"]
        assert json.loads(told) == {"from": "Work PC", "result": "Hello from the program."} and "tools/call" in work.seen, told
        yield "an AI uses its tool: the request is the answer to its wait, and its answer comes as a request of its own"
        assert connect(code, **me)[0] == 401 and Signed(http_, key_of(code))(hello)[0] == 401, "the code works once"
        st, a, _ = me_({"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": "list_timers", "arguments": {}}}); assert me_(hello)[0] == 200 and st == 200 and not a["result"]["isError"] and old("ping")[0] == 200
        for wrong in {"title": ""}, {"title": "x" * 64}, {}:
            st, a, _ = connect(switch("code"), **wrong); assert a["error"]["code"] == -32602 and "title" in a["error"]["message"], (wrong, a)
        assert connect(switch("code"), title="a\nb")[0] == 200 and switch("forget a b")["programs"] == ["Work PC"], "a name is one line"
        assert echo.page()["programs"] == ["Work PC"] and len(theirs()) == 1
        code = switch("code"); assert Signed(http_, key_of(code))(hello)[0] == 401 and connect(code, **me)[0] == 401, "a code is for connecting alone, and then it is used up"
        code = switch("code"); newer = switch("code"); assert connect(code, **me)[0] == 401; time.sleep(4.2); assert connect(newer, **me)[0] == 401
        [lines] = re.findall(r"```python\n(.*?)```", open(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs", "direct-inside.md"), encoding="utf-8").read().split("## A program that connects itself")[1].split("## ")[0], re.S)
        r = subprocess.run([sys.executable, "-c", re.sub("echo_THE_CODE", switch("code"), re.sub("//[^/]+", f"//127.0.0.1:{PORT + 1}", lines, 1))], capture_output=True, text=True); assert not r.returncode, r.stderr
        name, key = r.stdout.split(); assert name == "test-echo.local" and echo.page()["programs"] == ["Work PC", "Workshop"] and theirs()["Workshop"]["url"] == "held:Workshop" and Signed(http_, bytes.fromhex(key))(hello)[0] == 200
        assert switch("forget Workshop")["programs"] == ["Work PC"] and Signed(http_, bytes.fromhex(key))(hello)[0] == 401
        yield "the code works once and for a short while, a new one ends the one before, and what does not fit connects nothing; the example of docs/direct-inside.md connects, as it stands there"

        data = json.dumps(hello).encode(); nonce, head = me_.head(data); first = http_(body=data, Authorization=head); again = http_(body=data, Authorization=head)
        assert first[0] == 200 and again[0] == 409 and set(again[1]) == {"start", "count"} and again[2].getheader("Echo-Proof") == proof(mine, "hassmic program answer 1", nonce, 409, again[2].raw), again[1]
        _, late = me_.head(data); assert me_(hello)[0] == 200 and http_(body=data, Authorization=late)[0] == 200 and http_(body=data, Authorization=late)[0] == 409, "one that came later than the next is taken, once"
        for bad in head.replace(nonce, "0" * 32), head[:-1] + ("0" if head[-1] != "0" else "1"), head.rsplit(" ", 1)[0], "Echo", "Echo " + "x " * 60, f"Echo - 0 {nonce} {proof(key_of(token), 'hassmic program ask 1', '-', 0, nonce, data)}":
            st, a, r = http_(body=data, Authorization=bad); assert st == 401 and not r.getheader("Echo-Proof"), (bad, st, a)
        _, head = me_.head(data); st, a, r = http_(body=data + b" ", Authorization=head); assert st == 401 and http_(body=data[:-1], Authorization=head)[0] == 401 and http_(body=b"", Authorization=head)[0] == 401 and http_(body=data, Authorization=head)[0] == 200
        leave = json.dumps({"jsonrpc": "2.0", "id": 8, "method": "disconnect"}).encode(); _, stale = me_.head(leave); echo.again(); echo.until(lambda: echo.page()["there"] == ["Work PC"] and theirs()["Work PC"]["up"], "the program, back after the Echo's restart", 20)
        assert http_(body=leave, Authorization=stale)[0] == 409 and echo.page()["programs"] == ["Work PC"] and me_(hello)[0] == 200
        yield "a request heard in the network is worth nothing a second time, after the Echo's restart neither, and none with another body or a body cut short; the Echo restarts: the program comes again, with the key it has, and its tools are there"
        was = hashlib.blake2b(b"echo_" + b"7" * 32, digest_size=32); open(echo.f("direct-serve"), "a").write(f"{was.hexdigest()} Old PC\n"); assert echo.page()["programs"] == ["Work PC", "Old PC"]
        for bearer in "echo_" + "7" * 32, switch("code"):
            st, a, _ = http_(body={"jsonrpc": "2.0", "id": 7, "method": "tools/call", "params": {"name": "say", "arguments": {"message": "Hello."}}}, Authorization=f"Bearer {bearer}")
            assert st == 200 and a["id"] == 7 and "older than the Echo's software: connect it again" in a["error"]["message"], a
        assert Signed(http_, was.digest())(hello)[0] == 401 and connect(bearer, **me)[0] == 401 and switch("forget Old PC")["programs"] == ["Work PC"], "what crossed the network proves nothing, and a code that did is used up"
        st, a, _ = http_(body={"jsonrpc": "2.0", "id": 7, "method": "connect", "params": me}, **let_in()); assert "connects a program, not a token" in a["error"]["message"], a
        a = http_(body={"jsonrpc": "2.0", "id": 9, "method": "wait"}, **let_in())[1]; assert a["error"]["code"] == -32602 and "connected itself" in a["error"]["message"] and http_(body={"jsonrpc": "2.0", "id": 1, "result": {}}, **let_in())[0] == 202, a
        yield "a program from before, which sent a token, and whoever sends the code as one, is told to connect again; and the token of the settings page connects and waits for nothing"
        def once(got):          # (the page has eight connections: of twelve in one instant some may be sent away, as any browser's, and come again)
            for _ in range(50):
                try: got.append(wait(me_)); return
                except OSError: time.sleep(0.1)
        t = time.time(); got = []; many = [threading.Thread(target=once, args=(got,), daemon=True) for _ in range(12)]; [x.start() for x in many]; time.sleep(1); assert echo.page()["serves"] and old("ping")[0] == 200
        [x.join(20) for x in many]; assert len(got) == 12 and all(a["result"] == {"requests": []} for a in got) and time.time() - t < 16 and echo.page()["there"] == ["Work PC"], (time.time() - t, echo.page()["there"], got)
        yield "a program that waits twelve times at once holds one place: each wait ends the one before, and the page and the other programs are answered meanwhile"
        work.on = False; echo.until(lambda: echo.page()["there"] == [], "the Echo seeing that the program is away", 12); c = tried(); assert not c["up"] and "not connected to the Echo" in c["said"], c
        work = Program(http_, me_); echo.until(lambda: theirs()["Work PC"]["up"], "its tools, read anew by itself"); assert echo.page()["there"] == ["Work PC"]
        yield "the program ends: the page shows that it is away, and what is asked of it fails at once; it comes back, and the Echo has its tools again by itself"
        dead = socket.create_connection(("127.0.0.1", PORT + 1)); body = b'{"jsonrpc":"2.0","id":1,"method":"wait"}'; work.on = False; time.sleep(2.5); assert me_(hello)[0] == 200; _, head = me_.head(body)
        dead.sendall(f"POST /mcp HTTP/1.1\r\nHost: x\r\nAuthorization: {head}\r\nContent-Length: {len(body)}\r\n\r\n".encode() + body); echo.until(lambda: echo.page()["there"] == ["Work PC"], "the wait of one that will never read"); t = time.time()
        c = tried(); assert not c["up"] and c["what"] == "unreachable" and "took the request and did not answer in time" in c["said"] and 4 < time.time() - t < 8, (c, time.time() - t)
        echo.until(lambda: echo.page()["there"] == [], "the end of a wait that nobody closed", 12); c = tried(); assert "not connected to the Echo" in c["said"], c
        answers[:] = [text("Fine.")]; assert echo.ask("How are you?")[1] == "Fine."; dead.close()
        yield "a connection that nobody closed, and a program that takes a request and never answers: whoever asked gives up once it has not come back for five seconds, the wait ends by itself, and the Echo answers as ever"
        work = Program(http_, me_); echo.until(lambda: theirs()["Work PC"]["up"], "the program again")
        st, a, two = connect(switch("code"), title="Laptop"); assert echo.page()["programs"] == ["Work PC", "Laptop"] and list(theirs()) == ["Work PC", "Laptop"]
        n = echo.page()["joined"]; code = switch("code"); assert echo.page()["joined"] == n, "a code alone is no program"
        st, a, again = connect(code, **me); assert st == 200 and echo.page()["joined"] == n + 1 and echo.page()["programs"] == ["Laptop", "Work PC"] and list(theirs()) == ["Work PC", "Laptop"], echo.page()["programs"]
        assert me_(hello)[0] == 401 and Signed(http_, again)(hello)[0] == 200, "connected again, the key before is worth nothing"
        work.on = False; more = [Program(http_, again), Program(http_, two)]
        for i in (3, 4): st, a, k = connect(switch("code"), title=f"PC {i}"); assert st == 200; more.append(Program(http_, k))
        st, a, _ = connect(switch("code"), title="PC 5"); assert "at most 4" in a["error"]["message"] and len(echo.page()["programs"]) == 4 and len(theirs()) == 4, a
        echo.until(lambda: sorted(echo.page()["there"]) == ["Laptop", "PC 3", "PC 4", "Work PC"] and all(c["up"] for c in theirs().values()), "four programs that wait, and the page beside them")
        assert echo.browser.call("POST", "/api/direct", b"serve forget Nobody")[0] == 400 and switch("forget Laptop")["programs"] == ["Work PC", "PC 3", "PC 4"] and list(theirs()) == ["Work PC", "PC 3", "PC 4"]
        assert Signed(http_, two)(hello)[0] == 401 and Signed(http_, again)(hello)[0] == 200 and old("ping")[0] == 200 and "Laptop" not in echo.page()["there"]
        leave = {"jsonrpc": "2.0", "id": 8, "method": "disconnect"}; assert "error" in http_(body=leave, **let_in())[1] and "error" not in Signed(http_, again)(leave)[1] and Signed(http_, again)(hello)[0] == 401
        assert echo.page()["programs"] == ["PC 3", "PC 4"] and list(theirs()) == ["PC 3", "PC 4"] and sorted(echo.page()["there"]) == ["PC 3", "PC 4"]; st, a, again = connect(switch("code"), **me)
        for x in more: x.on = False
        yield "several programs side by side, at most four, each waiting, and the page works beside them; one is let go on the settings page, or leaves by itself, with its key, its connection and its wait, and the others stay"
        was = token; token = switch("on"); assert Signed(http_, again)(hello)[0] == 200 and http_(body=hello, Authorization=f"Bearer {was}")[0] == 401, "a new token of the page ends no program's key"
        echo.again(); assert old("ping")[0] == 200 and Signed(http_, again)(hello)[0] == 200
        assert not switch("off")["serves"] and theirs() == {} and switch("code") and echo.page()["serves"] and echo.page()["programs"] == [] and Signed(http_, again)(hello)[0] == 401
        echo.stop(); house = {"title": "House", "url": "http://127.0.0.1:9/mcp", "key": "T-house"}; echo.conf["connections"] = [house]; echo.configure(); echo.start()
        st, a, _ = connect(switch("code"), title="House"); assert "a connection of that name already" in a["error"]["message"] and echo.page()["programs"] == [] and theirs()["House"]["url"] == house["url"] and "T-house" in open(echo.f("direct.json")).read(), a
        yield "off lets all of them go; and a code switches it on"
        token = switch("on"); echo.again(); was = token; assert old("ping")[0] == 200; token = switch("on"); assert old("ping")[0] == 200 and http_(body=hello, Authorization=f"Bearer {was}")[0] == 401
        assert not switch("off")["serves"] and old("ping")[0] == 404 and not os.path.exists(echo.f("direct-serve"))
        yield "it lasts over a restart; a new token ends the old one, and off is off"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__":
    for x in main(): print("ok  ", x, flush=True)
    print("PASS")
