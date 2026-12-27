#!/usr/bin/env python3
"""Texts to the user's phone in direct mode (src/hassmic/direct_phone.c), on build/hassmic-host against a stand-in of ntfy's server that
takes a text as the real one does (server.go of ntfy 2.x): `fake_direct_phone.py [scene ...]`."""
import base64, json, os, sys, threading, time
from email.header import decode_header, make_header
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Echo, play, text, use
from webclient import Browser

TOPIC, TOKEN = "echo-s3cr3t-t0p1c", "tk_s3cr3tt0k3n"


class Ntfy:
    """got: what arrived, (title, text, priority, link).  answer: None it takes it, a status it refuses with, "page" a web page, "hang up" no answer"""
    def __init__(self, token=None):
        self.got, self.answer = [], None; ntfy = self
        class H(BaseHTTPRequestHandler):
            def log_message(self, *a): pass
            def do_POST(self):
                u, body, h = urlsplit(self.path), self.rfile.read(int(self.headers["Content-Length"])), self.headers; code, out, kind = 200, b'{"event":"message"}', "application/json"
                if token:
                    a = parse_qs(u.query).get("auth", [""])[0]
                    if base64.urlsafe_b64decode(a + "=" * (-len(a) % 4)) != f"Bearer {token}".encode(): code = 403
                if ntfy.answer == "hang up": self.connection.close(); self.close_connection = True; return
                if ntfy.answer == "page": out, kind = b"<html>Sign in</html>", "text/html; charset=utf-8"
                elif ntfy.answer: code = ntfy.answer
                elif code == 200:
                    assert u.path == f"/{TOPIC}" and len(body) <= 4096 and all(ord(c) < 127 for v in h.values() for c in v), (u.path, len(body), dict(h))
                    ntfy.got.append((str(make_header(decode_header(h["Title"]))), body.decode(), h["Priority"], h["Click"]))
                self.send_response(code); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(out)))
                if code == 302: self.send_header("Location", "/login")
                self.end_headers(); self.wfile.write(out)
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), H); threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.at = f"http://127.0.0.1:{self.server.server_port}/{TOPIC}"


def setting(echo, at):
    echo.page("/api/phone")
    st, _, out = echo.browser.call("POST", "/api/phone", lambda c: b"save " + echo.browser.seal2(c, json.dumps({"phone": at}).encode()).hex().encode()); assert st == 200, out
    return json.loads(out)
def press(echo, what):
    """a button of the page: how it went"""
    st, _, out = echo.browser.call("POST", "/api/phone", what); assert st == 200, out
    return echo.until(lambda: (lambda l: not l["busy"] and l)(echo.page("/api/phone")["last"]), "the outcome")
def user(script):
    """an AI that does as SCRIPT says, and what it was told by its tool"""
    def do(echo, name="phone", **args):
        script[:] = [use(name, **args), text("Done.")]; asked, _ = echo.ask("To my phone, please.")
        return json.loads(asked[1]["messages"][-1]["content"][0]["content"])
    return do


def texts(port):
    """What an AI sends, and which tool it has"""
    script = []; echo = Echo(port, lambda service, j: script.pop(0) if script else text("Fine.")); ntfy = Ntfy(); do = user(script)
    tools = lambda: {t["name"] for t in echo.ask("What now?")[0][0]["tools"]} & {"phone", "phone_setup"}
    try:
        assert tools() == {"phone_setup"}; a = do(echo, "phone_setup"); assert "no phone is set up" in a["error"] and "Your phone" in a["to_set_it_up"], a
        assert do(echo, do="send", text="x") == {"error": "there is no such tool"}             # (it was not offered)
        yield "without a phone the AI can say how to set one up, and has nothing to send with"
        d = setting(echo, ntfy.at); assert d == {"set": True, "goes_to": ntfy.at.rsplit("/", 1)[0], "rings": False, "last": None}, d; assert tools() == {"phone"}
        a = do(echo, do="send", text="2 l Milch\nBrötchen\r\n\"Käse\" 🧀", title="Einkäufe für Zoë", link="https://de.wikipedia.org/wiki/Käse und Brot?a=1&b=%20")
        assert a == {"sent": True} and ntfy.got == [("Einkäufe für Zoë", "2 l Milch\nBrötchen \n\"Käse\" 🧀", "default", "https://de.wikipedia.org/wiki/K%C3%A4se%20und%20Brot?a=1&b=%20")], (a, ntfy.got)
        ntfy.got.clear(); do(echo, do="send", text="x" * 4096, title="=?odd?="); assert ntfy.got == [("=?odd?=", "x" * 4096, "default", None)], ntfy.got
        ntfy.got.clear(); do(echo, do="send", text="Hi", title="a\r\nClick: https://evil.example"); assert ntfy.got == [("a  Click: https://evil.example", "Hi", "default", None)], ntfy.got
        yield "lines, umlauts, a title and a link arrive as they were written; a text as long as ntfy takes one too"
        ntfy.got.clear(); a = do(echo, do="ring"); assert a["sent"] and "muted" in a["note"] and len(ntfy.got) == 1 and ntfy.got[0][2] == "urgent", (a, ntfy.got)
        yield "where is my phone: the loudest that ntfy has, and the AI knows that a muted phone may stay silent"
        setting(echo, ""); assert tools() == {"phone_setup"} and not os.path.exists(echo.f("direct-phone"))
        assert not any(x in echo.log() for x in (TOPIC, "Milch", "Zoë")), "a secret in the log"
        yield "taken away, the tool is gone with it; neither the address nor a text is in the log"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def refused(port):
    """What the Echo itself does not send"""
    script = []; echo = Echo(port, lambda service, j: script.pop(0) if script else text("Fine.")); ntfy = Ntfy(); do = user(script)
    try:
        setting(echo, ntfy.at)
        for args, why in (({"text": "x" * 4097}, "too long"), ({"text": "ü" * 2100}, "too long"), ({"text": " \n "}, "no text"), ({}, "no text"), ({"text": "x", "title": "t" * 201}, "title"), ({"text": "x", "link": "javascript:alert(1)"}, "link"),
                          ({"text": "x", "link": "https://x.example/" + "ü" * 400}, "link")):
            a = do(echo, do="send", **args); assert a["error"].startswith("not sent: ") and why in a["error"], a
        assert "send or ring" in do(echo, do="call")["error"] and not ntfy.got
        yield "what does not fit is not cut but refused, in words"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def truth(port):
    """Nobody hears "sent" when it was not"""
    script = []; echo = Echo(port, lambda service, j: script.pop(0) if script else text("Fine.")); ntfy = Ntfy(); do = user(script)
    try:
        setting(echo, ntfy.at)
        for answer, why in ((401, "token"), (403, "token"), (404, "no such address"), (413, "too long"), (429, "too many"), (507, "trouble"), (302, "somewhere else"), (418, "HTTP 418"), ("page", "web page")):
            ntfy.answer = answer; a = do(echo, do="send", text="Hi"); assert a["error"].startswith("not sent: ") and why in a["error"], (answer, a)
            l = echo.page("/api/phone")["last"]; assert not l["ok"] and why in l["why"], l
        yield "a server that refuses, or a web page in its place: not sent, and why, for the AI and on the page"
        ntfy.answer = "hang up"; a = do(echo, do="ring"); assert "sent" not in a and a["error"].startswith("no answer came, so it may have arrived or not"), a
        yield "a connection that breaks after the text went out: nobody claims to know"
        ntfy.server.shutdown(); ntfy.server.server_close(); a = do(echo, do="ring"); assert a["error"].startswith("not sent: the phone's server could not be reached"), a
        yield "a server that is not there: not sent"
        assert TOPIC not in echo.log() and TOPIC not in json.dumps(echo.page("/api/phone"))
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def page(port):
    """The page's test, its ring, and a topic that wants a token"""
    echo = Echo(port, lambda service, j: text("Fine.")); ntfy = Ntfy(TOKEN); auth = base64.urlsafe_b64encode(f"Bearer {TOKEN}".encode()).decode().rstrip("=")
    try:
        echo.page("/api/phone"); assert echo.browser.call("POST", "/api/phone", b"test")[0] == 400, "a test without a phone"
        d = setting(echo, ntfy.at); l = press(echo, b"test"); assert not l["ok"] and "token" in l["why"] and not ntfy.got, l
        d = setting(echo, f"{ntfy.at}?auth={auth}"); assert d["last"] is None and auth not in json.dumps(d) and TOPIC not in json.dumps(d), d
        l = press(echo, b"test"); assert l["ok"] and "It works" in ntfy.got[0][1] and ntfy.got[0][2] == "default", (l, ntfy.got)
        l = press(echo, b"ring"); assert l["ok"] and ntfy.got[1][2] == "urgent", (l, ntfy.got)
        assert not any(x in echo.log() for x in (TOPIC, TOKEN, auth)), "a secret in the log"
        yield "a test and a ring from the page, each with its outcome; a protected topic takes them with its token alone"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def unstopped(port):
    """An alarm and a timer that nobody stops"""
    echo = Echo(port, lambda service, j: text("Fine.")); ntfy = Ntfy(); echo.write("config", "even_volume=off\nwake_sound=off\ntimer_ring=1\n")
    def plan(*items):       # (kind, seconds from now, its name, more)
        echo.stop(); echo.write("direct-timers.json", json.dumps([{"number": i + 1, "reminder": kind, "total": 300, "due": int(time.time()) + due, "text": words, **more} for i, (kind, due, words, more) in enumerate(items)])); echo.start()
        echo.browser = Browser(port + 1, echo.browser.sk); assert echo.browser.login() == "approved"
    out = lambda: echo.log().count("alarm: off (rang out)"); hour = lambda: {"began": int(time.time()) - 3597}
    try:
        setting(echo, ntfy.at); plan((0, 2, "pasta", {})); echo.until(lambda: out() == 1, "it rang out"); time.sleep(1); assert not ntfy.got, ntfy.got
        yield "off at first: nothing is sent"
        st, _, o = echo.browser.call("POST", "/api/phone", b"rings on"); assert st == 200 and json.loads(o)["rings"], o
        echo.write("note", "Bedroom\n"); plan((0, 2, "pasta", {}), (0, 2, "", {})); echo.until(lambda: ntfy.got, "a text"); time.sleep(0.5); assert ntfy.got == [("Bedroom", "It rang, and nobody stopped it: pasta, 5 min.", "high", None)], ntfy.got
        ntfy.got.clear(); plan((3, 0, "work", hour())); echo.until(lambda: ntfy.got, "a text"); assert ntfy.got[0][1] == "It rang, and nobody stopped it: work.", ntfy.got
        yield "switched on, and kept over a restart: one text for a ring, with the room, the timers' names, and the same for an alarm after its hour"
        ntfy.got.clear(); n = echo.log().count(" rings ("); plan((3, 0, "work", {})); echo.until(lambda: echo.log().count(" rings (") > n, "the ring"); echo.button(); echo.until(lambda: "alarm: off (button)" in echo.log(), "stopped"); time.sleep(1.5); assert not ntfy.got, ntfy.got
        yield "one that somebody stops sends nothing"
        assert not json.loads(echo.browser.call("POST", "/api/phone", b"rings off")[2])["rings"] and "pasta" not in "".join(l for l in echo.log().splitlines() if "phone" in l)
        yield "and off again"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([texts, refused, truth, page, unstopped], 26760)
