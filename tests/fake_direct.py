#!/usr/bin/env python3
"""Direct mode (src/hassmic/proto_direct.c) on build/hassmic-host against stand-ins of the cloud services: which AI a
request goes to, what each is sent, the reply on the speaker, what is said when one fails, what never leaves the Echo,
and the settings page's side of it (/api/direct)."""
import array, collections, json, math, os, signal, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Script, counts_now, without_dropped
from webclient import Browser, as_said, microphone, req, wait, wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT, WEB = 26155, 26156
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(12000))).tobytes()     # 0.5 s at 24 kHz
seen, said, delay, long_speech = [], [""], [0], [False]
for_last = []                                               # what the AIs were asked for the question that was asked last
fail = {}                                                   # service: (status, body) it answers with instead
calendar = [None]                                           # what a GET is answered; None: 404
script = collections.defaultdict(lambda: Script(False))      # service: answers it gives first (fake_direct_faults.py Script)


class Cloud(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def do_GET(self):
        if not self.path.startswith("/cal/"): return self.send_error(501)
        seen.append((*self.path[1:].partition("/")[::2], dict(self.headers), b"")); out = (calendar[0] or "gone").encode()
        self.send_response(200 if calendar[0] else 404); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)

    def do_POST(self):
        body = as_said(self.rfile.read(int(self.headers["Content-Length"])))
        service, _, path = self.path[1:].partition("/")
        seen.append((service, path, dict(self.headers), body))
        code, out = 200, b""
        if path == "audio/transcriptions": out = json.dumps({"text": said[0]}).encode()
        elif path == "messages":
            time.sleep(delay[0])
            out = json.dumps({"content": [{"type": "thinking", "thinking": ""}, {"type": "text", "text": 'It is "4".\nEasy.'}], "stop_reason": "end_turn"}).encode()
        elif path == "chat/completions": out = json.dumps({"choices": [{"message": {"role": "assistant", "content": "Gemini here."}}]}).encode()
        elif path == "audio/speech": out = SPEECH * (40 if long_speech[0] else 1)
        if service in script and (step := script[service](service, json.loads(body))): out = json.dumps(step).encode()
        if service == "gemini" and "gemini-tools" in fail and json.loads(body).get("reasoning_effort") != "none": code, out = 400, json.dumps({"error": {"message": fail["gemini-tools"]}}).encode()
        if service == "gemini" and "gemini-none" in fail and "tools" in json.loads(body): code, out = 400, json.dumps({"error": {"message": fail["gemini-none"]}}).encode()
        if service in fail: code, out = fail[service]; out = (out if type(out) is str else json.dumps(out)).encode()
        try:
            self.send_response(code); self.send_header("Content-Length", str(len(out))); self.end_headers()
            for i in range(0, len(out), 4097): self.wfile.write(out[i:i + 4097])            # odd pieces: samples cut in two
        except OSError: pass


def until(pred, what, timeout=8):
    return wait(pred, what, timeout, lambda: f"asked: {[s[:2] for s in seen]}")


def paths(): return [s[1] for s in seen]


def page(proc, state, at):
    """The settings page's side, with hassmic running: what it shows, what it takes, what it refuses"""
    b = Browser(WEB); path = os.path.join(state, "direct.json"); saved = lambda: json.load(open(path))
    assert req(WEB, "GET", "/api/direct")[0] == 401 and req(WEB, "POST", "/api/direct", b"connect ha")[0] == 401, "unsigned: let in"
    assert b.login_with_button(proc), "no login"
    def post(body):
        st, _, out = b.call("POST", "/api/direct", body); return st, json.loads(out)
    get = lambda: json.loads(b.call("GET", "/api/direct")[2])
    uses = lambda d: {**{str(i): r for i, r in enumerate(d["routes"])}, **{w + e: x for w in ("listen", "speak") for e, x in (("", d[w]), ("-backup", d[w].get("backup"))) if x}}
    how = lambda d: {k: x["tried"] and x["tried"]["what"] for k, x in uses(d).items()}
    def save(conf):
        """...and the tests of what it changed done"""
        out = post(lambda c: b"save " + b.seal2(c, json.dumps({"rev": get()["rev"], **conf}).encode()).hex().encode())
        until(lambda: "trying" not in how(get()).values(), "the tests after a save", 30); return out
    raw = b.call("GET", "/api/direct")[2].decode(); d = json.loads(raw); used = {x["name"]: x["questions"] for x in d["usage"]}
    assert used and set(used) <= {r["title"] for r in d["routes"]} and d["routes"][3]["title"] not in used and not any(x["live_s"] for x in d["usage"]), d["usage"]     # (the last never answered)
    assert "K-" not in raw and d["direct"] is True and [r["has_key"] for r in d["routes"]] == [True, True, True, False] and d["listen"]["has_key"], raw
    assert d["trouble"]["who"] == "Speaking" and d["trouble"]["what"] == "key", d["trouble"]
    assert how(d) == {"0": "none", "1": "none", "2": "key", "3": "unreachable", "listen": "none", "speak": "key"}, how(d)       # as the questions before this went
    print("ok   page: everything but the keys, what went wrong last, and how each service did last, from the questions")
    before = saved()
    keys = lambda: {k["url"]: k["key"] for k in saved()["keys"]}; same = lambda a: {k: v for k, v in a.items() if k != "rev"}
    conf = {"listen": {"url": at("stt"), "language": "en"}, "speak": {"url": at("tts"), "voice": "nova"},
            "routes": [{"title": "Scout", "names": ["scout", "my \"pal\""], "api": "openai", "url": at("gemini"), "model": "g"},
                       {"title": "Haiku", "names": [], "api": "anthropic", "url": at("claude") + "/", "model": "claude-haiku-5-5", "effort": "low"},
                       {"title": "New", "names": ["new"], "api": "openai", "url": at("gemini"), "model": "n"}]}
    st, d = save(conf); s = saved()
    had = {at("gemini"): "K-gemini", at("claude"): "K-claude", at("stt"): "K-stt", at("tts"): "K-tts"}
    assert st == 200 and keys() == had and "K-" not in json.dumps({**s, "keys": 0}) and s["listen"]["language"] == "en" and all(r["has_key"] for r in d["routes"]), (st, d, s)
    assert s["routes"][0]["names"] == ["scout", 'my "pal"'] and os.stat(path).st_mode & 0o777 == 0o600 and d["trouble"] is None, s
    print("ok   page: an older file's keys, one in each entry, are the services' now; the file for hassmic alone")
    new = json.loads(json.dumps(conf)); new["routes"][2]["key"] = "K-new"; st, d = save(new); assert st == 200 and keys() == {**had, at("gemini"): "K-new"}, (st, d)
    new = json.loads(json.dumps(conf)); new["routes"][0]["url"] = new["routes"][2]["url"] = new["speak"]["url"] = "https://elsewhere.example/v1"; st, d = save(new)
    assert st == 200 and keys() == {at("claude"): "K-claude", at("stt"): "K-stt"} and [r["has_key"] for r in d["routes"]] == [False, True, False] and not d["speak"]["has_key"], (st, d)
    new = json.loads(json.dumps(conf)); new["routes"][0]["key"], new["speak"]["key"] = "K-gemini", "K-tts"; assert save(new)[0] == 200 and keys() == had and same(saved()) == same(s); s = saved()
    print("ok   page: a key typed once is for all that goes to its service, goes to no other address, and is forgotten with the last that used it")
    new["routes"][0]["voices"], new["routes"][1]["voices"] = {at("tts"): "echo"}, {}; st, d = save(new); assert st == 200 and d["routes"][0]["voices"] == saved()["routes"][0]["voices"] == {at("tts"): "echo"} and "voices" not in saved()["routes"][1], d
    assert save(conf)[0] == 200; s = saved(); assert "voices" not in json.dumps(s)
    print("ok   page: a voice for one AI alone")
    def refused(change, words):
        c = json.loads(json.dumps(conf)); change(c); st, d = save(c)
        assert st == 400 and words in d["error"] and saved() == s and "K-" not in json.dumps(d), (words, st, d)
    refused(lambda c: c["routes"][0].update(url="file:///etc/passwd"), "must start with")
    refused(lambda c: c["routes"][0].update(url="http://ai.example.com/v1"), "outside your home network must start with https://")      # (the key would go there for all to read)
    refused(lambda c: c["routes"][2].update(key="a\r\nX: y"), "not a key")
    refused(lambda c: c["routes"][2].update(key="k" * 500), "not a key")
    refused(lambda c: c["routes"][2].update(names=["Scout!"]), "two AIs have the name")
    refused(lambda c: c["routes"][2].update(names=["..."]), "a name must be")
    refused(lambda c: c["routes"][2].update(voices={at("tts"): "two words"}), "not a voice"); refused(lambda c: c["routes"][2].update(voices={at("tts") + str(i): "v" for i in range(5)}), "not a voice")
    refused(lambda c: c["routes"][2].update(model=""), "which model")
    refused(lambda c: c["routes"][2].update(title=""), "needs a title")
    refused(lambda c: c.update(routes=[dict(c["routes"][2], names=[])] * 13), "at most 12")
    st, d = post(b"save zz"); assert st == 400 and saved() == s
    st, d = post(b"save " + json.dumps(conf).encode().hex().encode()); assert st == 400 and saved() == s, "unsealed: taken"
    print("ok   page: bad addresses, keys, names and unsealed settings refused, the old ones kept")
    def tried(what):
        seen.clear(); st, d = post(f"test {what}".encode()); assert st == 200, d
        until(lambda: how(get())[what] != "trying", f"the test of {what}"); return uses(get())[what]["tried"]
    t = tried("0"); assert t["what"] == "none" and t["ms"] >= 0 and len(seen) == 2 and seen[0][2]["Authorization"] == "Bearer K-gemini", t
    assert all(len(json.loads(s[3])["messages"]) == 2 for s in seen), "a test sent the conversation along"
    assert tried("listen")["what"] == "none" and tried("speak")["what"] == "none"
    fail["claude"] = (401, {"error": {"message": "invalid x-api-key"}}); t = tried("1"); fail.clear()
    assert t["what"] == "key" and t["said"] == "invalid x-api-key", t
    assert post(b"test 9")[0] == 400
    print("ok   page: a test of each, and what is wrong with it")
    # what a save changed is tried once, and nothing else; without a change, and where it is known to work, nothing at all
    def spent(conf): seen.clear(); st, d = save(conf); assert st == 200, d; return sorted((s[0], s[1].split("/")[-1]) for s in seen), get()
    assert spent(conf)[0] == [] == spent({**conf, "place": "Bonn"})[0]
    c = json.loads(json.dumps(conf)); c["routes"][1]["title"] = "Other"; asked, d = spent(c); assert asked == [] and how(d)["1"] == "key", (asked, how(d))
    c["routes"][1]["model"] = "claude-next"; asked, d = spent(c); assert asked == [("claude", "messages")] * 2 and how(d)["1"] == "none", (asked, how(d))
    c["routes"][0]["key"] = "K-gemini-2"; fail["gemini"] = (400, {"error": {"message": "API key not valid."}}); asked, d = spent(c); fail.clear()
    assert asked == [("gemini", "completions")] * 2 and how(d) == {"0": "key", "1": "none", "2": "key", "listen": "none", "speak": "none"} and "K-" not in json.dumps(d), (asked, how(d))
    c["speak"]["url"] = "http://127.0.0.1:9/v1"; asked, d = spent(c); assert asked == [] and how(d)["speak"] == "unreachable"
    c["routes"][1].update(url="https://127.0.0.1:9/v1", key=""); c["listen"] = {}; asked, d = spent(c); assert asked == [] and how(d)["listen"] is None and not d["listen"]["has_key"], (asked, how(d))      # nothing to try it with
    print("ok   page: a save tries what it changed, once: a new key for all that uses it, a title or the town for nothing")
    text = open(os.path.join(state, "direct-tried")).read(); assert "K-" not in text and os.stat(os.path.join(state, "direct-tried")).st_mode & 0o777 == 0o600 and len(text.split()) % 2 == 0, text
    keyed = json.loads(json.dumps(conf)); keyed["routes"][0]["key"], keyed["routes"][1]["key"], keyed["speak"]["key"], keyed["listen"]["key"] = "K-gemini", "K-claude", "K-tts", "K-stt"; assert save(keyed)[0] == 200 and keys() == had
    # two accounts at one service: the second AI's key is its own.  First as the older file has them, one in each entry
    work, mine = ({"title": t, "names": [t.lower()], "api": "openai", "url": at("gemini"), "model": "m"} for t in ("Work", "Mine"))
    with open(path, "w") as f: json.dump({"routes": [{**work, "key": "K-WORK-1234567"}, {**mine, "key": "K-MINE-1234567"}]}, f)
    def used():                                                 # the key each of them sends, by its title
        out = {}
        for i, r in enumerate(get()["routes"]): tried(str(i)); out[r["title"]] = seen[0][2]["Authorization"][7:]
        return out
    two_keys = {"Work": "K-WORK-1234567", "Mine": "K-MINE-1234567"}; assert used() == two_keys, used()
    entry = lambda r: {k: r[k] for k in ("title", "names", "api", "url", "model", "own") if k in r}
    d = get(); assert "own" not in d["routes"][0] and d["routes"][1]["own"], d["routes"]; page_a = page_b = {"rev": d["rev"], "routes": [entry(r) for r in d["routes"]]}
    st, d = save({**page_a, "routes": page_a["routes"][::-1]}); assert st == 200 and [r["title"] for r in d["routes"]] == ["Mine", "Work"] and used() == two_keys, (st, d, used())
    now = saved(); st, d = save({**page_b, "place": "Bonn"}); assert st == 409 and "changed on another page" in d["error"] and saved() == now and used() == two_keys, (st, d)
    st, d = save({"routes": page_b["routes"]}); assert st == 200 and used() == two_keys, (st, d)             # (nor by the place in the list, had nobody looked at "rev")
    page_b = {"rev": d["rev"], "routes": [entry(r) for r in d["routes"]]}; more = {**work, "title": "Third", "names": ["third"], "key": "K-THIRD-123456", "own": True}
    st, d = save({"routes": page_b["routes"] + [more]}); assert st == 200 and used() == {**two_keys, "Third": "K-THIRD-123456"} and "K-" not in json.dumps(d), d
    now = saved(); st, _ = save({**page_b, "place": "Bonn"}); assert st == 409 and saved() == now and len(get()["routes"]) == 3, "the AI added on the other page: gone"
    third = entry(get()["routes"][2]); st, d = save({"routes": page_b["routes"] + [{**third, "url": "https://elsewhere.example/v1"}]}); assert st == 400 and "typed again" in d["error"] and saved() == now, d
    st, d = save({"routes": [{**page_b["routes"][0], "key": "K-NEW-12345678"}, page_b["routes"][1], {k: v for k, v in third.items() if k != "own"}]})
    assert st == 200 and used() == {"Work": "K-NEW-12345678", "Mine": "K-MINE-1234567", "Third": "K-NEW-12345678"} and len(saved()["keys"]) == 2, used()
    print("ok   page: two keys for one service stay with their AIs, however they are moved, and a page that is out of date changes nothing")
    # a service that quotes the key: whole, cut off, or written otherwise in JSON
    odd = "sk+odd/key==0123456789"; assert save({"routes": [{**work, "key": odd}]})[0] == 200
    for words, kept in ((f"Incorrect API key provided: {odd}.", True), ("x" * 215 + odd, False), (f"wrong: {odd[:-4]}...", True)):
        fail["gemini"] = (401, {"error": {"message": words}}); t = tried("0"); assert t["what"] == "key" and odd[:12] not in json.dumps(get()) and "***" in t["said"] and (not kept or t["said"].startswith(words[:5])), t
    fail["gemini"] = (401, '{"error": {"message": "wrong: ' + odd.replace("+", "\\u002B").replace("/", "\\/") + '"}}'); t = tried("0"); assert t["said"].startswith("wrong: ***") and "odd" not in t["said"] and "789" not in t["said"], t
    said[0] = "Hello?"; seen.clear(); proc.send_signal(signal.SIGUSR1); until(lambda: get()["trouble"], "a question's trouble"); fail.clear()
    log = open(os.path.join(state, "log")).read(); assert "said: Incorrect API key provided: ****" in log and odd[:12] not in log and odd[:12] not in json.dumps(get()), "the key in clear"
    print("ok   a key the service quotes is struck out: on the page and in the log")
    assert save(keyed)[0] == 200 and keys() == had
    clock = os.path.join(state, "clock-from")
    open(clock, "w").close(); seen.clear(); st, _ = post(b"test 0"); time.sleep(1); assert st == 200 and how(get())["0"] == "trying" and not seen, "asked before the clock was set"
    with open(clock, "w") as f: f.write("ha")
    until(lambda: how(get())["0"] != "trying", "the test once the clock is set"); assert how(get())["0"] == "none"
    print("ok   page: a test waits for the clock, which certificates need")
    word = lambda f: open(os.path.join(state, f)).read()
    more = json.loads(json.dumps(conf)); more["listen"] = {"url": "http://192.168.1.9:8790/v1", "model": "parakeet", "backup": conf["listen"]}
    more.update(zone="Europe/Berlin", place="Köln, Germany", ring={"home": "#00ff40", "cloud": "#0050ff"})
    st, d = save(more); two = saved(); assert st == 200 and keys()[at("stt")] == "K-stt" and len(keys()) == 4 and two["zone"] == "Europe/Berlin" and word("timezone") == "Europe/Berlin\n", (st, d)
    assert d["listen"]["home"] and d["place"] == "Köln, Germany" and d["ring"]["cloud"] == "#0050ff" and d["listen"]["backup"]["has_key"] and not d["wish"] and "K-stt" not in json.dumps(d), d
    for bad in ({"zone": "UTC:/etc/x"}, {"ring": {"home": "green"}}, {"place": "x" * 200}): assert save({**more, **bad})[0] == 400, bad
    assert post(b"speech home")[1]["wish"] == "home" and post(b"speech saved")[1]["wish"] == "" and post(b"speech mars")[0] == 400
    more["listen"] = conf["listen"]; assert save(more)[0] == 200 and keys() == had
    print("ok   page: a second speech service with the first one's key, the ring's colours, the town and the zone")
    st, _ = post(b"connect ha"); assert st == 200 and word("connect") == "home-assistant\n" and word("restart") == "connection\n"
    st, _ = post(b"connect direct"); assert st == 200 and word("connect") == "direct\n"
    one = {"title": "ChatGPT", "names": [], "api": "openai", "model": "m", "key": "K-one"}; st, d = save({"routes": [one]})
    assert st == 200 and d["listen"]["has_key"] and d["speak"]["has_key"] and keys() == {"https://api.openai.com/v1": "K-one"} and "K-" not in json.dumps(d), d
    print("ok   page: one OpenAI key, typed once, is for listening and speaking too")
    assert save({"routes": []})[0] == 200
    st, d = post(b"connect direct"); assert st == 400 and "add an AI" in d["error"], d
    with open(path, "w") as f: json.dump(before, f)
    print("ok   page: direct or Home Assistant, from the next start; not direct without an AI")


def tools(request, proc, log, state, conf, at):
    """The AI uses its tools, both kinds of API; timers, a reminder, the second speech service"""
    def turn(kind, name, args):
        if kind == "claude": return {"content": [{"type": "thinking", "thinking": "", "signature": "s\u00e9"}, {"type": "tool_use", "id": "t1", "name": name, "input": args}], "stop_reason": "tool_use"}
        return {"choices": [{"message": {"content": None, "tool_calls": [{"id": "c1", "type": "function", "function": {"name": name, "arguments": json.dumps(args)}, "extra": {"sig": "x"}}]}}]}
    def told(kind, words, name, args):
        script[kind][:] = [turn(kind, name, args)]; request(words, kind, 2)
        two = [json.loads(s[3]) for s in for_last if s[0] == kind]; assert len(two) == 2, paths()
        m = two[1]["messages"]
        if kind == "claude":
            assert m[-2]["content"][0]["signature"] == "s\u00e9" and m[-1]["content"][0]["tool_use_id"] == "t1" and two[0]["tools"][0]["input_schema"], m
            return json.loads(m[-1]["content"][0]["content"])
        assert m[-2]["tool_calls"][0]["extra"] == {"sig": "x"} and m[-1]["role"] == "tool" and m[-1]["tool_call_id"] == "c1" and two[0]["tools"][0]["type"] == "function", m
        return json.loads(m[-1]["content"])
    text = lambda: open(log).read(); clean = lambda: request("What now?", "claude")
    a = told("claude", "Set a tea timer.", "set_timer", {"seconds": 6, "label": "tea"}); assert a["started"] and a["number"] == 1, a
    sent = json.loads([s for s in seen if s[0] == "claude"][0][3]); assert time.strftime("%A, %d %B %Y") in sent["system"] and "Springfield" in sent["system"], sent["system"]
    until(lambda: "alarm: tea rings" in text(), "the timer's ring", 15); proc.send_signal(signal.SIGUSR2); until(lambda: "alarm: off" in text() and text().rindex("state: speaking -> idle") > text().rindex("alarm: tea rings"), "the button ends it, and its name")
    print("ok   tools: the time is known, a timer set by Claude rings, the button stops it")
    def recalled(words, kind):                              # what a later question is sent of the timer: from its question to its answer
        m = request(words, kind)[1]["messages"]; i = next(i for i, x in enumerate(m) if x["content"] == "Set a tea timer."); return m[i + 1:next(k for k in range(i + 1, len(m)) if m[k]["role"] == "assistant" and type(m[k]["content"]) is str) + 1]
    use, got, answer = recalled("What did I set?", "claude"); [u], [r] = use["content"], got["content"]
    assert (u["type"], u["name"], u["input"]) == ("tool_use", "set_timer", {"seconds": 6, "label": "tea"}) and r["type"] == "tool_result" and r["tool_use_id"] == u["id"] and json.loads(r["content"]) == a and answer["content"].startswith("It is"), (use, got, answer)
    use, got, answer = recalled("Scout, what did I set?", "gemini"); [c] = use["tool_calls"]
    assert c["function"]["name"] == "set_timer" and json.loads(c["function"]["arguments"]) == {"seconds": 6, "label": "tea"} and got["role"] == "tool" and got["tool_call_id"] == c["id"] and json.loads(got["content"]) == a, (use, got)
    print("ok   tools: what was done for an answer is remembered with it, for an AI of the other kind too")
    when = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 86400))
    sat = time.time() + 86400 * ((5 - time.localtime().tm_wday) % 7 or 7); day = lambda t: time.strftime("%Y-%m-%d", time.localtime(t))
    a = told("gemini", "Scout, every weekday.", "set_reminder", {"text": "vitamins", "at": day(sat) + "T12:00", "repeat": "FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR"}); assert day(sat + 2 * 86400) + " 12:00" in a["at"], a
    a = told("gemini", "Scout, forget it.", "cancel_timer", {"number": 0})
    a = told("gemini", "Scout, remind me tomorrow.", "set_reminder", {"text": "buy \"milk\"", "at": when, "repeat": "FREQ=DAILY"}); assert a["set"] and a["at"].endswith(when.replace("T", " ")), a
    a = told("gemini", "Scout, what is set?", "list_timers", {})["here"]["timers_and_reminders"]; assert [(x["kind"], x["text"], x["repeat"]) for x in a] == [("reminder", 'buy "milk"', "FREQ=DAILY")], a
    for name, args, words in (("set_timer", {"seconds": 0}, "between"), ("set_reminder", {"text": "x", "at": "2021-01-01T10:00"}, "over already"), ("set_reminder", {"text": "x", "at": "soon"}, "YYYY"), ("set_reminder", {"text": "x"}, "YYYY"), ("set_reminder", {"text": "x", "seconds": -5}, "from now"),
                              ("cancel_timer", {"number": 77}, "none"), ("nonsense", {}, "no such tool"), ("speech_service", {"use": "cloud"}, "is set up"), ("music", {"do": "pause"}, "no music")):
        assert words in told("claude", "Try it.", name, args)["error"], name
    a = told("claude", "Remember that my sister is called Anna.", "remember", {"text": "The user's sister is called\nAnna."}); assert a == {"remembered": True}, a
    assert told("gemini", "Scout, remember tea.", "remember", {"text": "The user likes tea."})["remembered"] and told("claude", "Tea!", "remember", {"text": "the user likes TEA."})["remembered"] and "too long" in told("claude", "A lot.", "remember", {"text": "x" * 201})["error"]
    def knows(): request("What now?", "claude"); return json.loads([s for s in seen if s[0] == "claude"][-1][3])["system"]
    assert "(1) The user's sister is called Anna. (2) The user likes tea." in knows() and "none" in told("claude", "Forget.", "forget", {"number": 9})["error"]
    assert told("claude", "Forget my sister.", "forget", {"number": 1}) == {"forgotten": 1} and "Anna" not in knows() and "(2) The user likes tea." in knows()
    print("ok   tools: what the user wants remembered goes along with every question, to every AI, until it is forgotten")
    ics = lambda t: time.strftime("%Y%m%dT%H%M%SZ", time.gmtime(t)); noon = time.mktime((*time.localtime(time.time() + 86400)[:3], 12, 0, 0, 0, 0, -1)); d1 = day(noon); asked = lambda: sum(s[0] == "cal" for s in seen)
    a = told("claude", "What is on?", "calendar", {}); assert "events" not in a and a["trouble"][0]["calendar"] == "Family" and "404" in a["trouble"][0]["not_read"], a
    calendar[0] = "BEGIN:VCALENDAR\r\n" + "".join(f"BEGIN:VEVENT\r\nUID:{n}\r\nSUMMARY:{w}\r\n{x}\r\nEND:VEVENT\r\n" for n, (w, x) in enumerate((
        ("Dentist\\, Dr. No", f"LOCATION:Main St\r\nDTSTART:{ics(noon)}\r\nDTEND:{ics(noon + 1800)}"), ("Garbage day", f"DTSTART;VALUE=DATE:{d1.replace('-', '')}\r\nRRULE:FREQ=WEEKLY"), ("Old", "DTSTART:20200101T100000Z")))) + "END:VCALENDAR\r\n"
    a = told("claude", "And tomorrow?", "calendar", {"from": d1, "days": 1}); long = time.strftime("%A ", time.localtime(noon)) + d1
    assert a == {"events": [{"what": "Garbage day", "all_day": long}, {"what": "Dentist, Dr. No", "start": f"{long} 12:00", "end": "12:30", "where": "Main St"}]}, a
    assert asked() == 1; a = told("gemini", "Scout, when is the dentist?", "calendar", {"search": "DENTIST", "days": 1}); assert [x["what"] for x in a["events"]] == ["Dentist, Dr. No"] and not asked(), "read again so soon"
    a = told("claude", "The garbage?", "calendar", {"search": "garbage"}); assert len(a["events"]) == 40 and "first" in a["note"] and "YYYY" in told("claude", "Soon?", "calendar", {"from": "soon"})["error"] and "a year" in told("claude", "In 2040?", "calendar", {"from": "2040-01-01"})["error"], a
    assert "/cal/" not in text() and "K-cal" not in text(), "a calendar's address in the log"
    print("ok   tools: the user's calendar, read when it is asked for and then kept a while; one that is not there: the AI is told")
    a = told("claude", "Louder.", "set_volume", {"how": "up_by", "amount": 7, "scale": "percent"}); assert 0 < a["volume"] <= 100, a
    assert told("claude", "Volume two.", "set_volume", {"how": "to", "amount": 2, "scale": "0 to 10"})["volume"] == 2 and told("claude", "A bit louder.", "set_volume", {"how": "up_by", "amount": 1, "scale": "0 to 10"}) == {"volume": 3, "scale": "0 to 10", "was": 2}
    told("claude", "45 percent.", "set_volume", {"how": "to", "amount": 45, "scale": "percent"}); assert told("claude", "Mute.", "set_volume", {"how": "to", "amount": 0, "scale": "0 to 10"}) == {"volume": 0, "scale": "0 to 10", "was": 4.5, "microphone": "on"}
    a = told("claude", "Unmute.", "speaker_state", {}); assert (a["volume"], a["scale"], a["was"]) == (0, "0 to 10", 4.5), a
    assert told("claude", "Unmute.", "set_volume", {"how": "to", "amount": 4.5, "scale": "0 to 10"})["volume"] == 4.5 and told("claude", "In percent?", "set_volume", {"how": "up_by", "amount": 0, "scale": "percent"}) == {"volume": 45, "scale": "percent", "was": 45}
    assert "how is" in told("claude", "Volume.", "set_volume", {"how": "to"})["error"] and "how is" in told("claude", "Volume.", "set_volume", {"how": "to", "amount": -2**63, "scale": "0 to 10"})["error"]
    f = os.path.join(state, "direct-timers.json"); saved = json.load(open(f)); assert os.stat(f).st_mode & 0o777 == 0o600 and saved[0]["days"] == 127, saved
    print("ok   tools: a reminder by the OpenAI kind of API, listed, kept in state; what makes no sense is refused in words")
    fail["gemini-tools"] = "Function tools conflict with 'reasoning_effort'"; request("Scout, hello.", "gemini", 2); fail.pop("gemini-tools")
    last = json.loads([s for s in seen if s[0] == "gemini"][-1][3]); assert last["reasoning_effort"] == "none" and last["tools"], last
    print("ok   tools: a model that takes them only without reasoning")
    fail["gemini-none"] = "this model does not support tools"; request("Scout, hello again.", "gemini", 2); fail.pop("gemini-none")
    last = json.loads([s for s in seen if s[0] == "gemini"][-1][3]); assert "tools" not in last and not any("tool_calls" in m or m["role"] == "tool" for m in last["messages"]) and len(last["messages"]) > 4, last
    print("ok   tools: a model that takes none gets the questions and answers alone")
    c = json.loads(json.dumps(conf)); c["listen"] = {"url": "http://127.0.0.1:9", "backup": conf["listen"]}; c["speak"] = {"url": "http://127.0.0.1:9", "backup": conf["speak"]}
    with open(os.path.join(state, "direct.json"), "w") as g: json.dump(c, g)
    clean(); clean(); assert text().count("its service does not answer") == 1 and "the other service instead" not in text(), "a service that is down is asked first"
    print("ok   speech: the second service stands in for one that is down, and no question waits for it")
    with open(os.path.join(state, "direct.json"), "w") as g: json.dump(conf, g)


def main():
    server = ThreadingHTTPServer(("127.0.0.1", 0), Cloud); threading.Thread(target=server.serve_forever, daemon=True).start()
    at = lambda s: f"http://127.0.0.1:{server.server_port}/{s}"
    state = tempfile.mkdtemp(); play = os.path.join(state, "play.raw"); cap = os.path.join(state, "cap.raw"); log = os.path.join(state, "log")
    with open(os.path.join(state, "config"), "w") as f: f.write("even_volume=off\nwake_sound=off\n")
    conf = {"listen": {"url": at("stt"), "key": "K-stt"}, "speak": {"url": at("tts"), "key": "K-tts", "voice": "nova"},
            "place": "Springfield", "routes": [{"title": "Haiku", "names": [], "api": "anthropic", "url": at("claude"), "key": "K-claude", "model": "claude-haiku-5-5"},
                       {"title": "Sonnet", "names": ["smart", "think hard"], "api": "anthropic", "url": at("claude"), "key": "K-claude", "model": "claude-sonnet-5-6"},
                       {"title": "Gemini", "names": ["scout"], "url": at("gemini") + "/", "key": "K-gemini", "model": "gemini-x"},
                       {"title": "the workstation", "names": ["local"], "url": "http://127.0.0.1:9", "model": "qwen"}]}
    with open(os.path.join(state, "direct.json"), "w") as f: json.dump(conf, f)
    with open(os.path.join(state, "clock-from"), "w") as f: f.write("ha")
    with open(os.path.join(state, "direct-calendars"), "w") as f: f.write(f"Family\t{at('cal')}/K-cal.ics\n")

    def talk(speech):                                       # a second of voice every four, or a silent room
        voice = array.array("h", (int(9000 * math.sin(i * 0.15) * (0.6 + 0.4 * math.sin(i * 0.002))) if speech and i < 24000 else 0 for i in range(64000)))
        with open(cap, "wb") as f: f.write(microphone(voice))
    talk(True)
    def run():
        p = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(PORT), "-n", "Test Echo", "-B", "-W", str(WEB), "-z", "0"],
                             env=dict(os.environ, HASSMIC_STATE=state, HASSMIC_PLAY=play, HASSMIC_CAP=cap, HASSMIC_CLOCK_FROM=os.path.join(state, "clock-from")), stderr=open(log, "a"), start_new_session=True)
        wait_port(PORT, secs=20); time.sleep(0.3)
        return p
    proc = run()

    def request(words, service, times=1):
        seen.clear(); said[0] = words; open(play, "wb").close(); since = len(open(log).read())
        proc.send_signal(signal.SIGUSR1)
        until(lambda: "audio/speech" in paths() and counts_now(open(log).read()[since:]), f"an answer to {words!r}", 14)
        until(lambda: os.path.getsize(play) >= len(SPEECH), "the reply on the speaker")
        time.sleep(0.4)
        got = for_last[:] = without_dropped([s for s in seen if s[1] in ("messages", "chat/completions")], open(log).read()[since:], lambda s: json.loads(s[3]))
        assert len(got) == times and got[0][0] == service, [s[:2] for s in seen]
        spoken = json.loads(next(s for s in seen if s[1] == "audio/speech")[3])
        return got[0][2], json.loads(got[0][3]), spoken
    try:
        assert os.path.exists(os.path.join(state, "adopted")), "still in its setup"
        print("ok   set up without Home Assistant")
        h, b, s = request("Alexa, what is two plus two?", "claude")
        assert b["model"] == "claude-haiku-5-5" and h["x-api-key"] == "K-claude" and h["anthropic-version"] == "2026-10-21", (h, b)
        assert b["output_config"] == {"effort": "low"} and b["messages"][-1] == {"role": "user", "content": "what is two plus two?"}, b
        assert s["input"] == 'It is "4". Easy.' and s["voice"] == "nova" and s["response_format"] == "pcm", s
        stt = seen[0]; wav = stt[3][stt[3].index(b"RIFF"):]
        assert stt[2]["Authorization"] == "Bearer K-stt" and wav[8:12] == b"WAVE" and int.from_bytes(wav[24:28], "little") == 16000
        assert 1.0 < int.from_bytes(wav[40:44], "little") / 32000 < 6, "the end of the request was not heard"
        assert SPEECH in open(play, "rb").read(), "the reply is not intact"
        print("ok   no name: Haiku, the wake word taken off, its key and headers, the reply spoken intact")
        _, b, _ = request("Smart, why is the sky blue?", "claude")
        assert b["model"] == "claude-sonnet-5-6" and b["messages"][-1]["content"] == "why is the sky blue?", b
        assert [m["role"] for m in b["messages"]] == ["user", "assistant", "user"], b
        print("ok   'smart': Sonnet, the name taken off, the last question sent along")
        _, b, _ = request("smartphones are what?", "claude")
        assert b["model"] == "claude-haiku-5-5", b
        _, b, _ = request("Alexa, think hard: is seven prime", "claude")
        assert b["model"] == "claude-sonnet-5-6" and b["messages"][-1]["content"] == "is seven prime", b
        print("ok   'smartphones' is no name; a name of two words is")
        h, b, s = request("Hey Scout, tell me a joke.", "gemini")
        assert h["Authorization"] == "Bearer K-gemini" and "x-api-key" not in h and b["messages"][0]["role"] == "system" and b["messages"][-1]["content"] == "tell me a joke.", (h, b)
        assert s["input"] == "Gemini here.", s
        print("ok   'Scout': Gemini, with its own key only")

        def told(words):                                    # what is said to WORDS where nothing answers them
            seen.clear(); said[0] = words; open(play, "wb").close(); proc.send_signal(signal.SIGUSR1)
            until(lambda: "audio/speech" in paths(), f"something said to {words!r}", 14)
            until(lambda: os.path.getsize(play) >= len(SPEECH), "it on the speaker"); time.sleep(0.4)
            return json.loads(next(s for s in seen if s[1] == "audio/speech")[3])["input"]
        assert told("local what's up") == "Sorry, I can't reach the workstation right now."
        def named(*names):                                  # the usual AI's: asked for by one, no other AI answers in its place
            conf["routes"][0]["names"] = [*names]
            with open(os.path.join(state, "direct.json"), "w") as f: json.dump(conf, f)
        named("haiku")
        for service, status, body, words in (
                ("claude", 401, {"type": "error", "error": {"type": "authentication_error", "message": "invalid x-api-key"}}, "Haiku doesn't accept its key."),
                ("claude", 400, {"type": "error", "error": {"type": "invalid_request_error", "message": "Your credit balance is too low to access the Anthropic API."}}, "Haiku has no credit left"),
                ("claude", 400, {"type": "error", "error": {"type": "invalid_request_error", "message": "You have reached your specified API usage limits."}}, "Haiku has no credit left"),
                ("claude", 404, {"type": "error", "error": {"type": "not_found_error", "message": "model: x"}}, "Haiku doesn't know the model"),
                ("claude", 529, {"type": "error", "error": {"type": "overloaded_error", "message": "Overloaded"}}, "Haiku is having trouble"),
                ("gemini", 429, {"error": {"message": "You exceeded your current quota, please check your plan and billing details.", "code": "insufficient_quota"}}, "Gemini has no credit left"),
                ("gemini", 429, {"error": {"message": "Rate limit reached", "code": "rate_limit_exceeded"}}, "Gemini is getting too many requests."),
                ("gemini", 400, [{"error": {"code": 400, "message": "API key not valid. Please pass a valid API key.", "status": "INVALID_ARGUMENT"}}], "Gemini doesn't accept its key."),
                ("stt", 429, {"error": {"message": "no", "code": "insufficient_quota"}}, "The speech recognition has no credit left")):
            fail[service] = (status, body)
            got = told({"gemini": "scout hello", "claude": "haiku hello"}.get(service, "hello")); fail.clear()
            assert got.startswith(words), (service, status, got)
        told("haiku hello"); named()         # (it works again)
        print("ok   why it cannot answer, said aloud: unreachable, key, credit, model, busy, trouble of its own; speech to text's too")
        fail["tts"] = (401, {"error": {"message": "x" * 3000}}); seen.clear(); said[0] = "hello"; open(play, "wb").close(); proc.send_signal(signal.SIGUSR1)
        until(lambda: "audio/speech" in paths(), "the try to speak", 14); time.sleep(1); fail.clear()
        assert b"xxxx" not in open(play, "rb").read(), "an error's text played as sound"
        print("ok   an error of text to speech is not played as sound")
        page(proc, state, at)
        tools(request, proc, log, state, conf, at)

        seen.clear(); said[0] = "a question"; delay[0] = 2; proc.send_signal(signal.SIGUSR1)
        until(lambda: "messages" in paths(), "the question", 14)
        proc.send_signal(signal.SIGUSR2); time.sleep(2.6); delay[0] = 0
        assert "audio/speech" not in paths(), paths()
        print("ok   the button while it thinks: nothing is said")

        long_speech[0] = True; seen.clear(); open(play, "wb").close(); proc.send_signal(signal.SIGUSR1)
        until(lambda: os.path.getsize(play) > 20000, "a long reply", 14); long_speech[0] = False; seen.clear()
        said[0] = "Scout again"; proc.send_signal(signal.SIGUSR1)
        until(lambda: any(s[0] == "gemini" for s in seen), "the request that cut the reply", 14)
        until(lambda: "audio/speech" in paths(), "its answer"); time.sleep(0.8)
        print("ok   the wake word during a reply: cut, and the next question answered")

        proc.terminate(); proc.wait(5); talk(False); proc = run()
        seen.clear(); proc.send_signal(signal.SIGUSR1); time.sleep(8)
        assert not seen, paths()
        print("ok   nobody speaks: nothing is uploaded")
        proc.terminate(); proc.wait(5); seen.clear()
        with open(os.path.join(state, "direct-timers.json"), "w") as f: json.dump([{"number": 3, "reminder": 1, "repeat": 1, "total": 0, "due": int(time.time()) - 60, "text": "take the \"bins\" out"},
                                                                                  {"number": 4, "reminder": 0, "repeat": 0, "total": 60, "due": int(time.time()) - 90000, "text": "old"}], f)
        proc = run(); until(lambda: "audio/speech" in paths(), "the reminder", 14)
        assert json.loads(seen[-1][3])["input"].startswith("Here's your reminder: take the \"bins\" out.") and not any(s[0] in ("stt", "claude") for s in seen), seen
        saved = lambda: json.load(open(os.path.join(state, "direct-timers.json"))); until(lambda: saved()[0]["due"] > time.time(), "its next day"); left = saved(); assert [x["number"] for x in left] == [3] and 0 < left[0]["due"] - time.time() < 90000, left
        print("ok   a reminder due while the Echo was off: spoken, and set for the next day; a timer of yesterday let go")
        text = open(log).read()
        assert not any(k in text for k in ("K-stt", "K-tts", "K-claude", "K-gemini", "K-new")), "a key in the log"
        print("ok   no key in the log\nPASS")
    except BaseException:
        print("".join(open(log).readlines()[-40:]), file=sys.stderr); raise
    finally:
        proc.kill()


main()
