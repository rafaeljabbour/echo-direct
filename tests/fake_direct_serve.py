#!/usr/bin/env python3
"""The Echo as an MCP server in direct mode (src/hassmic/direct_serve.c), on build/hassmic-host: who is let in, both kinds of client, and
what a program can have done and what not, and a program that connects itself with a code.  The examples in docs/direct.md are sent as they
stand there."""
import asyncio, http.client, http.server, json, os, re, shlex, subprocess, sys, threading, time
import aiohttp, jinja2, yaml
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Echo, text, use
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


class Program(http.server.BaseHTTPRequestHandler):
    """A program with one tool, as the Echo's connections see it; what it was asked, by whom, is in `seen`"""
    seen = []
    def log_message(self, *a): pass
    def do_POST(self):
        j = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); Program.seen.append((self.server.server_port, self.path, self.headers.get("Authorization"), j.get("method")))
        r = {"initialize": {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}}, "serverInfo": {"name": "p", "version": "1"}},
             "tools/list": {"tools": [{"name": "hello", "description": "Says hello.", "inputSchema": {"type": "object", "properties": {}}}]}}.get(j.get("method"))
        out = b"" if "id" not in j else json.dumps({"jsonrpc": "2.0", "id": j["id"], **({"result": r} if r else {"error": {"code": -32601, "message": "Method not found"}})}).encode()
        self.send_response(200 if out else 202); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)


def main():
    answers = []; echo = Echo(PORT, lambda service, j: answers.pop(0) if answers else text("Fine."), HASSMIC_LOGIN_MS="60000:1000", HASSMIC_SERVE_CODE_MS="4000"); token = None
    def http_(method="POST", body=None, path="/mcp", **headers):
        c = http.client.HTTPConnection("127.0.0.1", PORT + 1, timeout=25); c.request(method, path, body if type(body) in (bytes, str, type(None)) else json.dumps(body), {k.replace("_", "-"): v for k, v in headers.items()})
        r = c.getresponse(); out = r.read(); return r.status, json.loads(out) if out else None, r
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
        assert call("say", message="")[0] and call("say", message="x" * 301)[0] and call("say")[0]
        no, r = call("set_timer", seconds=600, label="build"); assert not no and [t["text"] for t in echo.page()["timers"]] == ["build"], r; assert "build" in json.dumps(call("list_timers")[1])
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

        for port in (PORT + 70, PORT + 71): threading.Thread(target=http.server.ThreadingHTTPServer(("127.0.0.1", port), Program).serve_forever, daemon=True).start()
        def connect(bearer, **params): st, a, _ = http_(body={"jsonrpc": "2.0", "id": 7, "method": "connect", "params": params}, Authorization=f"Bearer {bearer}"); return st, a
        def theirs(): return {c["title"]: c for c in echo.page()["connections"]}
        me = {"title": "Work PC", "port": PORT + 70, "key": "K-desk"}; stranger = Browser(PORT + 1)
        assert stranger.call("POST", "/api/direct", b"serve code")[0] == 401 and echo.page()["programs"] == [] and connect("echo_" + "0" * 32, **me)[0] == 401
        code = switch("code"); assert code.startswith("echo_") and len(code) == 37 and code != token and code not in open(echo.f("direct-serve")).read() + echo.log() + json.dumps(echo.page())
        assert http_(body={"jsonrpc": "2.0", "id": 7, "method": "connect", "params": me}, Authorization=f"Bearer {code}", Origin="http://evil.example")[0] == 403 and connect(code[:-1] + "x", **me)[0] == 401
        st, a = connect(code, **me); mine = a["result"]["token"]; assert st == 200 and a["result"]["url"] == f"http://127.0.0.1:{PORT + 70}/mcp" and mine.startswith("echo_") and mine not in (code, token), a
        assert echo.page()["programs"] == ["Work PC"] and theirs()["Work PC"]["url"] == a["result"]["url"] and theirs()["Work PC"]["has_key"] and mine not in open(echo.f("direct-serve")).read() + echo.log() + json.dumps(echo.page())
        echo.until(lambda: theirs()["Work PC"]["up"] and [t["name"] for t in theirs()["Work PC"]["tools"]] == ["hello"], "the Echo reads the program's tools")
        assert {(p, path, key) for p, path, key, _ in Program.seen} == {(PORT + 70, "/mcp", "Bearer K-desk")}, Program.seen
        yield "a program connects itself with the code of a logged-in page: it has a token of its own, and the Echo uses its tools at the address it came from, with its key"
        assert connect(code, **me)[0] == 401 and http_(body=hello, Authorization=f"Bearer {code}")[0] == 401, "the code works once"
        token, was = mine, token; assert old("ping")[0] == 200 and not call("list_timers")[0]; token = was; assert old("ping")[0] == 200
        for wrong, why in ({**me, "title": ""}, "title"), ({**me, "title": "x" * 64}, "title"), ({**me, "key": ""}, "key"), ({**me, "port": 0}, "port"), ({**me, "port": 70000}, "port"), ({**me, "path": "mcp"}, "path"):
            st, a = connect(switch("code"), **wrong); assert a["error"]["code"] == -32602 and why in a["error"]["message"], (wrong, a)
        assert connect(switch("code"), **{**me, "title": "a\nb"})[0] == 200 and switch("forget a b")["programs"] == ["Work PC"], "a name is one line"
        assert echo.page()["programs"] == ["Work PC"] and len(theirs()) == 1
        code = switch("code"); assert http_(body=hello, Authorization=f"Bearer {code}")[0] == 401 and connect(code, **me)[0] == 401, "a code is for connecting alone, and then it is used up"
        code = switch("code"); newer = switch("code"); assert connect(code, **me)[0] == 401; time.sleep(4.2); assert connect(newer, **me)[0] == 401
        [line] = re.findall(r"```sh\n(curl (?:.|\\\n)*?)\n```", open(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs", "direct-inside.md"), encoding="utf-8").read().split("## A program that connects itself")[1].split("## ")[0])
        r = subprocess.run(re.sub("echo_THE_CODE", switch("code"), re.sub("//[^/]+", f"//127.0.0.1:{PORT + 1}", line)) + " -sS", shell=True, capture_output=True, text=True); a = json.loads(r.stdout)["result"]
        assert a["url"] == "http://127.0.0.1:8000/mcp" and a["token"].startswith("echo_") and echo.page()["programs"] == ["Work PC", "Workshop"] and switch("forget Workshop")["programs"] == ["Work PC"], a
        yield "the code works once and for a short while, a new one ends the one before, and what does not fit connects nothing; the example of docs/direct.md connects, as it stands there"
        Program.seen.clear(); st, a = connect(mine, port=PORT + 71, path="/here", title="Another", key="other"); assert st == 200 and a["result"] == {"url": f"http://127.0.0.1:{PORT + 71}/here"}, a
        echo.until(lambda: any(m == "tools/list" for *_, m in Program.seen), "the Echo reads the tools at the new address"); assert {(p, path, key) for p, path, key, _ in Program.seen} == {(PORT + 71, "/here", "Bearer K-desk")}, Program.seen
        assert list(theirs()) == ["Work PC"] and echo.page()["programs"] == ["Work PC"]
        st, a = connect(token, port=PORT + 71); assert a["error"]["code"] == -32602 and "code" in a["error"]["message"] and theirs()["Work PC"]["url"].endswith("/here"), a
        rev = echo.page()["rev"]; Program.seen.clear(); assert connect(mine, port=PORT + 71, path="/here")[0] == 200; echo.until(lambda: any(m == "tools/list" for *_, m in Program.seen), "the Echo reads the tools again")
        assert echo.page()["rev"] == rev, "where it is already, nothing is written"
        yield "with its token it says that it has moved: its own connection alone, and the key stays; the token of the settings page moves nothing"
        st, a = connect(switch("code"), title="Laptop", port=PORT + 70, key="K-2"); two = a["result"]["token"]; assert echo.page()["programs"] == ["Work PC", "Laptop"] and list(theirs()) == ["Work PC", "Laptop"]
        n = echo.page()["joined"]; code = switch("code"); assert echo.page()["joined"] == n, "a code alone is no program"
        st, a = connect(code, **{**me, "key": "K-new"}); again = a["result"]["token"]; assert st == 200 and echo.page()["joined"] == n + 1 and echo.page()["programs"] == ["Laptop", "Work PC"] and list(theirs()) == ["Work PC", "Laptop"], echo.page()["programs"]
        assert http_(body=hello, Authorization=f"Bearer {mine}")[0] == 401 and http_(body=hello, Authorization=f"Bearer {again}")[0] == 200, "connected again, the token before is worth nothing"
        for i in (3, 4): assert connect(switch("code"), title=f"PC {i}", port=PORT + 70, key="K")[0] == 200
        st, a = connect(switch("code"), title="PC 5", port=PORT + 70, key="K"); assert "at most 4" in a["error"]["message"] and len(echo.page()["programs"]) == 4 and len(theirs()) == 4, a
        assert echo.browser.call("POST", "/api/direct", b"serve forget Nobody")[0] == 400 and switch("forget Laptop")["programs"] == ["Work PC", "PC 3", "PC 4"] and list(theirs()) == ["Work PC", "PC 3", "PC 4"]
        assert http_(body=hello, Authorization=f"Bearer {two}")[0] == 401 and http_(body=hello, Authorization=f"Bearer {again}")[0] == 200 and old("ping")[0] == 200
        leave = {"jsonrpc": "2.0", "id": 8, "method": "disconnect"}; assert "error" in http_(body=leave, **let_in())[1] and "error" not in http_(body=leave, Authorization=f"Bearer {again}")[1] and http_(body=hello, Authorization=f"Bearer {again}")[0] == 401
        assert echo.page()["programs"] == ["PC 3", "PC 4"] and list(theirs()) == ["PC 3", "PC 4"]; st, a = connect(switch("code"), **me); again = a["result"]["token"]
        yield "several programs side by side, at most four; one is let go on the settings page, or leaves by itself, with its token and its connection, and the others stay"
        was = token; token = switch("on"); assert http_(body=hello, Authorization=f"Bearer {again}")[0] == 200 and http_(body=hello, Authorization=f"Bearer {was}")[0] == 401, "a new token of the page ends no program's"
        echo.again(); assert old("ping")[0] == 200 and http_(body=hello, Authorization=f"Bearer {again}")[0] == 200
        assert not switch("off")["serves"] and theirs() == {} and switch("code") and echo.page()["serves"] and echo.page()["programs"] == [] and http_(body=hello, Authorization=f"Bearer {again}")[0] == 401
        yield "off lets all of them go; and a code switches it on"
        token = switch("on"); echo.again(); was = token; assert old("ping")[0] == 200; token = switch("on"); assert old("ping")[0] == 200 and http_(body=hello, Authorization=f"Bearer {was}")[0] == 401
        assert not switch("off")["serves"] and old("ping")[0] == 404 and not os.path.exists(echo.f("direct-serve"))
        yield "it lasts over a restart; a new token ends the old one, and off is off"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__":
    for x in main(): print("ok  ", x, flush=True)
    print("PASS")
