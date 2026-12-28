#!/usr/bin/env python3
"""What the settings page shows of direct mode (src/hassmic/direct_page.c), on build/hassmic-host: the
timers and reminders and their cancelling, the wake word, where speech goes now, the one flag the page decides by, and
that Home Assistant mode keeps its own answers."""
import glob, gzip, http.server, json, os, re, shutil, subprocess, sys, tempfile, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import Browser, req, wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT, WEB, MUSIC = 26158, 26159, 26157
HOME, CLOUD = "http://127.0.0.1:9/v1", "https://cloud.example/v1"       # (nothing here asks them anything)


class Calendars(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        out = {"/S3cret.ics": b"BEGIN:VCALENDAR\r\nVERSION:2.0\r\nEND:VCALENDAR\r\n", "/page": b"<!doctype html><title>Calendar</title>"}.get(self.path)
        if self.path == "/moved": self.send_response(302); self.send_header("Location", "/S3cret.ics")
        else: self.send_response(200 if out else 404)
        self.send_header("Content-Length", str(len(out or b""))); self.end_headers(); self.wfile.write(out or b"")


# Every setting that the AI page's save has, with a value.  every_setting() finds in the code what the Echo reads, and says which one is missing here
AT = "http://127.0.0.1:9"
SETTINGS = {
    "zone": "Europe/Berlin", "language": "de", "place": "K\u00f6ln, Germany", "prompt": "Be \"kind\".", "ring": {"home": "#00ff40", "cloud": "#0050ff"},
    "listen": {"api": "openai", "url": f"{AT}/a", "model": "hears", "language": "de", "backup": {"api": "openai", "url": f"{AT}/b", "model": "hears2", "language": "fr"}},
    "speak": {"api": "openai", "url": f"{AT}/c", "model": "says", "voice": "ada", "backup": {"api": "openai", "url": f"{AT}/d", "model": "says2", "voice": "ben"}},
    "routes": [{"title": "One", "names": ["one", "uno"], "api": "openai", "url": f"{AT}/e", "model": "m", "effort": "low", "voices": {f"{AT}/c": "cleo"},
                "live": {"on": True, "always": True, "service": "openai", "model": "talks", "voice": "dan", "wake": "a_word"}},
               {"title": "Two", "names": [], "api": "openai", "url": f"{AT}/f", "model": "m", "own": True, "key": "K-own"}],
    "connections": [{"title": "House", "on": False, "url": f"{AT}/g", "off": ["x"]}]}
# What web/direct.js sends when nothing was changed on the page, which knows the settings only from the Echo's answer
SENDS = """const x = require('vm').createContext({ navigator: { language: 'de-DE' }, Intl, window: { addEventListener() {} }, document: { addEventListener() {} }, d: JSON.parse(require('fs').readFileSync(0)) });
process.stdout.write(require('vm').runInContext(require('fs').readFileSync(process.argv[1]) + ';JSON.stringify(dirConfig(d))', x));"""


def every_setting(b, state, get):
    """saved, shown, sent back by the page with something else, and still there; and each one cleared"""
    if not shutil.which("node"): assert not os.environ.get("CI"), "node missing"; print("skip every setting: node missing"); return
    code = "".join(open(p).read() for p in glob.glob(f"{ROOT}/src/hassmic/*.c")); keys = lambda x: set(x) | {k for v in x.values() for k in keys(v)} if type(x) is dict else {k for v in x for k in keys(v)} if type(x) is list else set()
    reads = set(re.findall(r'(?:\b(?:conf_str|live_flag)\(|json_get\(&conf, |conf_take\(&?j, )[^;"]*?"(\w+)"', code)); assert len(reads) > 20, reads
    assert reads - keys(SETTINGS) == {"rev", "browser", "keep"}, f"SETTINGS above has no value for {reads - keys(SETTINGS)}"         # (these three are no settings)
    f = lambda n: open(os.path.join(state, n)).read(); ids = lambda: {x.split()[0] for x in f("direct-tried").splitlines()}
    def page(): p = subprocess.run(["node", "-e", SENDS, f"{ROOT}/web/direct.js"], input=json.dumps(get()), capture_output=True, text=True, env={**os.environ, "TZ": SETTINGS["zone"]}); assert not p.returncode, p.stderr; return json.loads(p.stdout)
    send = lambda c: b.call("POST", "/api/direct", lambda n: b"save " + b.seal2(n, json.dumps(c).encode()).hex().encode())
    def save(c):
        st, _, out = send(c); assert st == 200, (c, out)
        for _ in range(200):
            if '"trying"' not in json.dumps(get()): break
            time.sleep(0.05)
        return json.loads(f("direct.json"))
    same = lambda c: {k: v for k, v in c.items() if k != "rev"}
    def lost(a, b, at=""):                                    # what of A is not in B
        if type(a) is dict and type(b) is dict: return [x for k in a for x in lost(a[k], b.get(k), f"{at}.{k}")]
        if type(a) is list and type(b) is list and len(a) == len(b): return [x for i in range(len(a)) for x in lost(a[i], b[i], f"{at}.{i}")]
        return [] if a == b else [f"{at}: {a!r} is {b!r}"]
    want = json.loads(json.dumps(SETTINGS)); del want["routes"][1]["own"], want["routes"][1]["key"]
    s = save({"rev": get()["rev"], **SETTINGS}); assert not lost(want, s) and s["routes"][1]["own"] and {k["key"] for k in s["keys"]} == {"K-own"}, lost(want, s)
    # each one alone is given another value, then none (""), by a page that knows it from GET.  All the others stay
    def change(path, value, tried=False):
        c, new, at, had = page(), json.loads(f("direct.json")), path[-1], ids()
        for whole in c, new:
            x = whole
            for k in path[:-1]: x = x[k]
            if value != "": x[at] = value
            elif x is not c: del x[at]
            else: c[at] = None if at == "ring" else ""         # (what is the Echo's own the page sends empty)
        s = save(c); assert same(s) == same(new), (path, value, lost(same(new), same(s)) + lost(same(s), same(new))); assert not tried or ids() - had, f"{path}: the service has not been tried with another one"
    entries = [("listen",), ("speak",), ("listen", "backup"), ("speak", "backup"), ("routes", 0), ("routes", 0, "live")]
    for path in entries:
        e = SETTINGS
        for k in path: e = e[k]
        for k, v in e.items():
            if type(v) is not str or k in ("api", "service"): continue
            change((*path, k), v + "2", k not in ("title", "wake"))
            if k not in ("title", "url") and (k != "model" or path != ("routes", 0)): change((*path, k), "")
    change(("place",), "Bern"); change(("prompt",), "Be brief."); change(("ring",), {"v": 1, "home": "#112233"}); change(("language",), "fr"); change(("routes", 0, "names"), ["eins"])
    for path in ("routes", 0, "live"), ("routes", 0, "voices"), ("listen", "backup"), ("speak", "backup"), ("place",), ("prompt",), ("ring",): change(path, "")
    print("ok   every setting that the code reads: saved, shown, still there when the page saves something else, and cleared")
    # a page that does not know a setting keeps it, and an older one has all of it, so what it leaves out is cleared
    new = {**json.loads(json.dumps(SETTINGS)), "later": {"x": [1]}}; new["routes"].pop(); open(os.path.join(state, "direct.json"), "w").write(json.dumps(new))
    c = page(); old = {k: v for k, v in c.items() if k != "partial"}; own = ("place", "prompt", "ring"); assert c["partial"] and all(k in c for k in own), c
    s = save({k: v for k, v in c.items() if k not in own}); assert not lost(new, s), lost(new, s)
    s = save({k: v for k, v in {**old, "rev": s["rev"]}.items() if k != "place"}); assert "place" not in s and "later" not in s and not lost({k: v for k, v in new.items() if k not in ("place", "later")}, s), s
    s = save({"rev": s["rev"], "partial": True, "place": "Bern"}); assert s["place"] == "Bern" and not lost({k: v for k, v in new.items() if k not in ("place", "later")}, s), s
    for some in ({"routes": c["routes"]}, {"listen": c["listen"]}): r = send({"rev": s["rev"], "partial": True, **some}); assert r[0] == 400 and b"come together" in r[2], r
    print("ok   a page that does not know a setting keeps it; an older one still clears what it leaves out")


def main():
    state = tempfile.mkdtemp(); f = lambda n: os.path.join(state, n); log = f("log"); now = int(time.time()); proc = None
    word = lambda n: open(f(n)).read()
    def write(n, t):
        with open(f(n), "w") as g: g.write(t)
    def run(mode):
        p = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", mode, "-p", str(PORT), "-n", "Test Echo", "-B", "-W", str(WEB), "-z", str(MUSIC), "-a", "0", "-o", "0"],
                             env=dict(os.environ, HASSMIC_STATE=state, HASSMIC_PLAY="/dev/null", HASSMIC_CAP="/dev/zero", HASSMIC_CLOCK_FROM=f("clock-from")), stderr=open(log, "a"), start_new_session=True)
        wait_port(WEB); return p
    # the name main.sh makes the Echo's host name of (avahi_start's own sed): the page opens at http://<node>.local too
    sed = re.search(r"sed -n '([^']*)' \$AVAHI_SVC", open(f"{ROOT}/scripts/system/main.sh").read()).group(1)
    out = subprocess.run([f"{ROOT}/build/hassmic-host", "-P", "direct", "-n", "Test Echo", "-W", str(WEB), "-S"], env=dict(os.environ, HASSMIC_STATE=state), capture_output=True, text=True).stdout
    assert subprocess.run(["sed", "-n", sed], input=out, capture_output=True, text=True).stdout == "test-echo\n", out
    print("ok   a host name of its own in the network")
    write("config", "wake_sound=off\n"); write("clock-from", "ha")
    write("direct.json", json.dumps({"listen": {"url": HOME, "backup": {"url": CLOUD, "key": "K-stt"}}, "speak": {"url": CLOUD, "key": "K-tts"},
                                     "routes": [{"title": "Haiku", "names": [], "api": "anthropic", "url": CLOUD, "key": "K-claude", "model": "m"}]}))
    item = lambda n, text, due, **kw: {"number": n, "reminder": 0, "repeat": 0, "total": 0, "due": now + due, "text": text, **kw}
    write("direct-timers.json", json.dumps([item(1, "pasta", 500, total=540), item(2, 'the "bins" <b>\nout', 50000, reminder=1, repeat=1), item(3, "", 900, total=900), item(4, "call", 7000, reminder=1)]))
    write("direct-usage", "2020-01\n9 0 Haiku\n")
    try:
        proc = run("direct"); b = Browser(WEB); kept = lambda: [x["number"] for x in json.loads(word("direct-timers.json"))]
        for body in (b"cancel 1", b"cancel 0", b"pairing"): assert req(WEB, "POST", "/api/direct", body)[0] == 401
        assert req(WEB, "POST", "/api/wake/use", b"alexa")[0] == 401
        assert req(WEB, "GET", "/api/direct")[0] == 401 and kept() == [1, 2, 3, 4], "unsigned: let in"
        stranger = b.headers("POST", "/api/direct", b"cancel 1"); assert req(WEB, "POST", "/api/direct", b"cancel 1", stranger)[0] == 401 and kept() == [1, 2, 3, 4], "a browser nobody approved: let in"
        # every path of direct mode, read from its table: whoever adds one cannot forget the login
        src = open(f"{ROOT}/src/hassmic/direct_page.c").read(); src = src[src.index("struct direct_row rows[]"):]; paths = re.findall(r'\{ "(/[^"]+)"', src[:src.index("\n};")]); peer = "/api/direct-peer"
        assert len(paths) >= 7 and {"/api/direct", "/api/phone", peer} <= set(paths), paths
        for path in paths:
            for how, body in (("GET", b""), ("POST", b""), ("POST", b"test"), ("PUT", b"test")):
                for who in ({}, b.headers(how, path, body)): st, _, out = req(WEB, how, path, body, who); assert st == (403 if path == peer else 401) and set(json.loads(out)) == {"error"}, (how, path, body, bool(who), st, out)
            assert req(WEB, "POST", path, b"", {"Content-Length": str((65536 if path == peer else 16384) + 1)})[0] == 413, f"{path}: more than it takes"
        assert b.login_with_button(proc), "no login"
        for path in paths:
            if path != peer: st, _, out = b.call("GET", path); assert st == 200 and json.loads(out) is not None, (path, st, out)
        print(f"ok   nobody sees or cancels a timer without the login, nor gets anything at any of the {len(paths)} paths")
        raw = lambda: b.call("GET", "/api/direct")[2].decode(); get = lambda: json.loads(raw())
        def post(body): st, _, out = b.call("POST", "/api/direct", body); return st, json.loads(out)
        d = get(); t = {x["number"]: x for x in d["timers"]}
        assert [(x["kind"], x["repeat"], x["text"]) for x in d["timers"]] == [("timer", t[1]["repeat"], "pasta"), ("reminder", "FREQ=DAILY", t[2]["text"]), ("timer", t[1]["repeat"], ""), ("reminder", t[1]["repeat"], "call")], d["timers"]
        assert t[2]["text"].startswith('the "bins" <b>') and t[1]["total_s"] == 540 and 480 < t[1]["left_s"] <= 500 and 49900 < t[2]["left_s"] <= 50000, d["timers"]
        assert "K-" not in raw(), "a key"
        print("ok   timers and reminders: what for, how long still, how often; no key among it")
        for body in (b"cancel 9", b"cancel", b"cancel ", b"cancel -1", b"cancel 1 2", b"cancel 0x1", b"cancel all", b"cancel 99999999999999999999"):
            st, a = post(body); assert st == 400 and a["error"] and kept() == [1, 2, 3, 4], (body, st, a)
        st, a = post(b"cancel 1"); assert st == 200 and [x["number"] for x in a["timers"]] == [2, 3, 4] == kept(), (st, a)
        hd = b.headers("POST", "/api/direct", b"cancel 2"); assert req(WEB, "POST", "/api/direct", b"cancel 2", hd)[0] == 200 and kept() == [3, 4]
        assert req(WEB, "POST", "/api/direct", b"cancel 2", hd)[0] == 401, "the same request again: taken"
        st, a = post(b"cancel 1"); assert st == 400 and "over already" in a["error"], a
        st, a = post(b"cancel 0"); assert st == 200 and a["timers"] == [] == kept() and post(b"cancel 0")[0] == 400, a
        print("ok   cancelled: one, then all, on the disk too; a wrong number changes nothing")
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(now + 7200)); day = "FREQ=WEEKLY;BYDAY=" + "MO TU WE TH FR SA SU".split()[time.localtime(now + 7200).tm_wday]; plan = lambda **x: b"plan " + json.dumps({"text": 'the "news"', "at": at, "repeat": day, "carry_out": True, **x}).encode()
        st, a = post(plan()); assert st == 200 and [(x["kind"], x["repeat"], x["text"]) for x in a["timers"]] == [("routine", day, 'the "news"')] and kept() == [1], a
        st, a = post(plan(carry_out=False, repeat="once")); assert st == 200 and [x["kind"] for x in a["timers"]] == ["routine", "reminder"], a
        for bad, why in ((plan(text=" "), "what should be said"), (plan(at="soon"), "YYYY"), (plan(at="2021-01-01T10:00", repeat="once"), "over already"), (b"plan ", "bad request"), (b"plan [1]", "bad request"), (b"plan {", "bad request")):
            st, a = post(bad); assert st == 400 and why in a["error"] and kept() == [1, 2], (bad, a)
        st, a = post(plan(alarm=True, text="", repeat="once")); assert st == 200 and [(x["kind"], x["repeat"], x["text"]) for x in a["timers"]][2:] == [("alarm", "once", "")] and post(b"ring stop")[0] == post(b"ring snooze")[0] == 400, a
        print("ok   an alarm, a routine and a reminder planned on the page; what makes no sense is refused in words")
        assert (d["hears"], d["speaks"]) == ("home", "cloud"), d
        a = post(b"speech cloud")[1]; assert (a["hears"], a["speaks"], a["wish"]) == ("cloud", "cloud", "cloud"), a
        a = post(b"speech home")[1]; assert (a["hears"], a["speaks"]) == ("home", "cloud"), a
        print("ok   where speech goes now: as set, and after another wish")
        w = d["wake"]; assert w and all(x["id"] and x["name"] for x in w) and sum(x["on"] for x in w) == 1, w
        def use(word): st, _, out = b.call("POST", "/api/wake/use", word); return st, json.loads(out)      # the page's choice for every mode (web.c wake_api, tests/fake_web_wake.py)
        other = next((x["id"] for x in w if not x["on"]), w[0]["id"]); st, a = use(other.encode()); assert st == 200 and [x["id"] for x in get()["wake"] if x["on"]] == [other], a
        for bad in (b"", b"nobody", b"../x", b"x" * 900): st, a = use(bad); assert st == 400 and a["error"] and [x["id"] for x in get()["wake"] if x["on"]] == [other], (bad, a)
        assert post(b"wake " + other.encode())[0] == 400, "a second way to pick the wake word"
        print(f"ok   the wake word picked on the Wake word page ({len(w)} to pick from) is the one here; an unknown one is refused")
        st, a = post(b"pairing"); sealed, nonce = bytes.fromhex(a["pairing"]["sealed"]), bytes.fromhex(a["pairing"]["nonce"])
        token = b.seal2(b.ctr, sealed, b"hassmic seal back 3", nonce).decode(); logged = re.search(r"pairing token (SP:0\S+)", word("log"))[1]
        assert st == 200 and token == logged and token not in json.dumps(a) and b"SP:0" not in sealed, "not the token, or in clear"
        assert post(b"pairing")[1]["pairing"]["nonce"] != nonce.hex() and token not in raw() and token not in json.dumps(b.state()), "one nonce twice, or the token in the status"
        print("ok   Music Assistant's pairing token: sealed for this browser, only when asked for")
        s = b.state(); assert s["direct"] is True and not any("only Alexa" in x or "whisper" in x.lower() for x in s["warnings"]), s["warnings"]
        plain = lambda r: gzip.decompress(r[2]) if r[2][:2] == b"\x1f\x8b" else r[2]
        html = plain(req(WEB, "GET", "/")).decode()
        for js in sorted(x for x in os.listdir(f"{ROOT}/web") if re.fullmatch(r"direct.*\.js", x)):
            st, h, body = req(WEB, "GET", "/" + js); assert st == 200 and len(body) > 200, (js, st)
            assert re.search(rf'src="/?{re.escape(js)}', html), f"{js}: not in index.html"
        print("ok   the page knows the mode by one flag, and every script of it is served")
        assert get()["routes"][0]["tried"] is None, "nobody asked it yet"; here = json.loads(word("direct.json")); here["routes"][0]["url"] = HOME
        write("direct.json", json.dumps(here)); assert post(b"test 0")[0] == 200
        for _ in range(100):
            if get()["routes"][0]["tried"]["what"] != "trying": break
            time.sleep(0.1)
        st, a = post("remember  Mein Hund hei\u00dft \"Rex\".".encode()); assert st == 200 and a["notes"] == [{"number": 1, "text": 'Mein Hund hei\u00dft "Rex".', "noticed": False}], a
        for bad in (b"remember ", b"remember " + b"x" * 201, b"forget 9", b"forget x"): st, a = post(bad); assert st == 400 and a["error"] and len(get()["notes"]) == 1, (bad, a)
        assert [x["number"] for x in post(b"remember Tea, not coffee.")[1]["notes"]] == [1, 2] and [x["number"] for x in post(b"forget 1")[1]["notes"]] == [2] and os.stat(f("direct-notes")).st_mode & 0o777 == 0o600
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Calendars); threading.Thread(target=server.serve_forever, daemon=True).start(); at_ = f"http://127.0.0.1:{server.server_port}"
        add = lambda title, url, more=b"": post(lambda c: b"calendar add " + b.seal2(c, json.dumps({"title": title, "url": url}).encode() + more).hex().encode()); names = lambda: [x["title"] for x in get()["calendars"]]
        st, a = add("Family", at_ + "/S3cret.ics"); assert st == 200 and a["calendars"] == [{"title": "Family", "host": "127.0.0.1", "goes_to": at_, "said": ""}], a
        for t, u, why in (("family", at_ + "/moved", "already"), ("", at_ + "/moved", "title"), ("x" * 61, at_ + "/moved", "title"), ("Page", at_ + "/page", "not a calendar"), ("Gone", at_ + "/gone", "404"), ("Off", "http://127.0.0.1:9/x", "reached"),
                          ("Plain", "http://cal.example/x.ics", "https"), ("File", "file:///etc/passwd", "address"), ("Two", at_ + "/moved x", "address"), ("Who", "https://me:pw@cal.example/x", "address")):
            st, a = add(t, u); assert st == 400 and why in a["error"] and names() == ["Family"], (t, a)
        assert add("Bad", at_ + "/moved", b"}")[0] == post(b"calendar add 00")[0] == post(b"calendar remove Nobody")[0] == 400 and add("K\u00fcche \"2\"", at_ + "/moved")[0] == 200 and names() == ["Family", "K\u00fcche \"2\""]
        assert os.stat(f("direct-calendars")).st_mode & 0o777 == 0o600 and "S3cret" in word("direct-calendars") and "S3cret" not in raw() + word("log")
        assert [x["title"] for x in post("calendar remove K\u00fcche \"2\"".encode())[1]["calendars"]] == ["Family"]; print("ok   calendars: read before they are kept, their address never shown or logged; what is none is refused in words")
        month = time.strftime("%Y-%m"); assert get()["usage"] == [] and get()["month"]["questions"] == 0, "last month's, or before"
        write("direct-usage", f"{month}\n9 95 Two words\n4 0 Haiku\nnonsense\n"); proc.terminate(); proc.wait(5); proc = run("direct"); b = Browser(WEB, b.sk); assert b.login() == "approved"
        assert get()["usage"] == [{"name": "Two words", "questions": 9, "live_s": 95}, {"name": "Haiku", "questions": 4, "live_s": 0}], get()["usage"]
        assert get()["notes"] == [{"number": 2, "text": "Tea, not coffee.", "noticed": False}] and post(b"forget 0")[1]["notes"] == [] and names() == ["Family"] and post(b"calendar remove Family")[1]["calendars"] == []; print("ok   what the AIs remember: added and forgotten here, kept over a restart")
        print("ok   how much each AI was used this month: kept over a restart, an earlier month's gone")
        proc.terminate(); proc.wait(5); proc = run("esphome"); b = Browser(WEB, b.sk); assert b.login() == "approved", "the browser forgotten"
        assert json.loads(b.call("GET", "/api/direct")[2])["routes"][0]["tried"]["what"] == "unreachable", "how it did last, forgotten in a restart"
        s = b.state(); d = json.loads(b.call("GET", "/api/direct")[2]); assert s["direct"] is False and d["direct"] is False, (s["direct"], d["direct"])
        assert post(b"pairing")[0] == 404, "the token in Home Assistant mode"
        print("ok   Home Assistant mode: the flag is off, and the token is Home Assistant's to hand over")
        proc.terminate(); proc.wait(5); proc = run("direct"); b = Browser(WEB, b.sk); assert b.login() == "approved"; every_setting(b, state, get)
        text = word("log"); assert not any(k in text for k in ("K-stt", "K-tts", "K-claude", "K-own")), "a key in the log"
        print("PASS")
    except BaseException:
        print("".join(open(log).readlines()[-30:]), file=sys.stderr); raise
    finally:
        if proc: proc.kill()


main()
