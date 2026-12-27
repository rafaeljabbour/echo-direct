#!/usr/bin/env python3
"""Somebody in the home network who means harm, on build/hassmic-host in direct mode: every path that web.c and direct_page.c know without a login, requests that are
none, lengths that lie and lines that never end at every port the Echo listens on.  Nobody gets anything, nothing is written, and the Echo still answers a
question after each.  The paths are read from those two, the bodies are the fuzzer's inputs (tests/unit/direct_fuzz), so a new one of either is in here too."""
import glob, itertools, json, os, random, re, socket, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Echo, text
from webclient import SLOW, req

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 26830; WEB = PORT + 1
OPEN = {"/api/hello"}                                   # what anybody may ask: the Echo's name and key, for the login page
OWN = {"direct-usage", "direct-tried", "direct-past"}      # what the Echo writes by itself: its questions counted, which service answered, and what was asked and said
PLACES = 8                                              # as many connections web.c serves at a time


def paths():
    """What a request's path is compared with: a pattern (sscanf) and a beginning (strncmp) filled in with something"""
    said = set(p for f in ("web.c", "direct_page.c") for p in re.findall(r'"(/(?:api/|mcp)[^"]*)"', open(f"{ROOT}/src/hassmic/{f}", encoding="utf-8").read()))
    fill = lambda p: re.sub(r"%\d*(?:l?d|s|\[(?:[^\]]+)\])", lambda m: "1" if m[0].endswith("d") else "a", p.replace("%n", ""))
    out = sorted({fill(p) for p in said} | {fill(p) + "1" for p in said if p.endswith("/")})
    assert len(out) > 80 and {"/mcp", "/api/state", "/api/direct", "/api/direct-peer", "/api/sense", "/api/mww/file/a/a"} <= set(out) and not any("%" in p for p in out), out
    return out


def doors(pid):
    """the TCP ports that the Echo listens on"""
    mine = {os.readlink(f) for f in glob.glob(f"/proc/{pid}/fd/*") if os.path.lexists(f)}
    lines = [l.split() for kind in ("tcp", "tcp6") for l in open(f"/proc/{pid}/net/{kind}").readlines()[1:]]
    return sorted({int(l[1].rsplit(":", 1)[1], 16) for l in lines if l[3] == "0A" and f"socket:[{l[9]}]" in mine})


def throw(port, data, secs=0.5):
    """DATA to PORT: what comes back until the Echo closes or says nothing for SECS"""
    out = b""
    with socket.create_connection(("127.0.0.1", port), 10) as s:
        s.settimeout(secs)
        try:
            s.sendall(data)
            while (d := s.recv(65536)): out += d
        except OSError: pass
    return out


HEAD = b"POST /api/direct HTTP/1.1\r\nHost: echo\r\n"
BROKEN = {
    "no request": b"\r\n\r\n", "a word alone": b"GET\r\n\r\n", "no method": b" /api/state HTTP/1.1\r\n\r\n", "zeros": bytes(9000), "zeros in the head": b"GET /api/state\0 HTTP/1.1\r\nX: \0\r\n\r\n",
    "a method without end": b"G" * 9000 + b" / HTTP/1.1\r\n\r\n", "a path without end": b"GET /" + b"a" * 7000 + b" HTTP/1.1\r\n\r\n", "a path out of the folder": b"GET /../../../../etc/passwd HTTP/1.1\r\n\r\n",
    "a head without end": b"GET / HTTP/1.1\r\n" + b"X: " + b"a" * 60000, "a thousand headers": b"GET /api/state HTTP/1.1\r\n" + b"X: 1\r\n" * 1300 + b"\r\n", "headers without names": b"GET /api/state HTTP/1.1\r\n:\r\n: :\r\n:::\r\n\r\n",
    "every header we read, long": HEAD + b"".join(k + b": " + b"f" * 600 + b"\r\n" for k in (b"X-HM-Pub", b"X-HM-Ctr", b"X-HM-Ticket", b"X-HM-Mac", b"Origin", b"Mcp-Method", b"Mcp-Name", b"Authorization: Bearer", b"Authorization: Echo")) + b"\r\n",
    "formats": HEAD + b"X-HM-Pub: %s%n%s%n\r\nX-HM-Ctr: %n\r\nContent-Length: 4\r\n\r\n%n%s", "pieces": HEAD + b"Transfer-Encoding: chunked\r\n\r\nFFFFFFFFFFFFFFFF\r\nx\r\n0\r\n\r\n",
    "two requests in one": b"GET /api/hello HTTP/1.1\r\n\r\nGET /api/state HTTP/1.1\r\n\r\n",
    **{f"a length of {n.decode()}": HEAD + b"Content-Length: " + n + b"\r\n\r\nx" for n in (b"-1", b"-9223372036854775808", b"2147483648", b"4294967297", b"9223372036854775807", b"99999999999999999999999", b"1048576", b"0x10", b"")},
}


def main():
    echo = Echo(PORT, lambda service, j: text("Fine."))
    keys = [b"K-stt", b"K-tts", b"K-claude"]; kept = lambda: {n: open(echo.f(n), "rb").read() for n in sorted(os.listdir(echo.state)) if ".tmp" not in n and (n in was or n.startswith(("direct", "config", "web", "arb_key")))}      # (.tmp: a file on its way into place)
    was = {n: 0 for n in ("direct.json", "config", "web_key", "web_clients")}; was = kept()
    fds = lambda: len(os.listdir(f"/proc/{echo.proc.pid}/fd"))
    def alive(what):
        assert echo.proc.poll() is None, f"{what}: the Echo died"
        st, _, body = req(WEB, "GET", "/api/hello"); assert st == 200 and json.loads(body)["name"], (what, st)
        assert "Fine." in echo.ask()[1], what
        now = kept(); same = {n for n in was if n not in OWN and now.get(n) != was[n]}; assert not same, f"{what}: written: {same}"
    try:
        assert "Fine." in echo.ask()[1]; was = kept(); before = fds()
        ports = doors(echo.proc.pid); assert WEB in ports and len(ports) > 1, ports

        seeds = itertools.cycle([open(f, "rb").read()[:16000] for f in sorted(glob.glob(f"{ROOT}/tests/unit/direct_fuzz/*"))]); all_ = paths(); told = {}
        for p in all_:
            for method, body in (("GET", b""), ("POST", b""), ("POST", next(seeds)), ("PUT", next(seeds)), ("DELETE", b"")):
                st, _, out = req(WEB, method, p, body); a = json.loads(out)
                if p in OPEN: assert st == 200 and not any(k in out for k in keys), (method, p, st, out); continue
                assert 400 <= st < 500 and set(a) <= {"error"}, f"{method} {p} without a login: {st} {out[:300]}"; told[st] = told.get(st, 0) + 1
        alive("every path without a login")
        yield f"{len(all_)} paths without a login: nothing but refusals ({', '.join(f'{n} times {st}' for st, n in sorted(told.items()))})"

        dice = random.Random(1); good = [b"GET /api/hello HTTP/1.1\r\nHost: echo\r\n\r\n", HEAD + b"Content-Length: 8\r\n\r\ncancel 0"]
        for what, data in BROKEN.items():
            for port in ports:
                out = throw(port, data); assert echo.proc.poll() is None, f"{what}, at {port}: the Echo died"
                assert not any(k in out for k in keys) and b"root:" not in out and (port != WEB or not out or re.match(rb"HTTP/1\.1 (4\d\d|200 OK\r\nContent-Type: application/json\r\nContent-Length: \d+\r\n.*\"pub\")", out, re.S)), (what, port, out[:300])
        for i in range(400):
            data = bytearray(dice.choice(good))
            for _ in range(dice.randint(1, 6)): k = dice.randrange(len(data)); data[k:k + dice.randint(0, 3)] = dice.randbytes(dice.randint(0, 4))
            throw(ports[i % len(ports)], bytes(data), 0.02)
        alive("broken requests")
        yield f"{len(BROKEN)} broken requests at each of its {len(ports)} ports, and 400 garbled ones: no key, no file, no crash"

        slow = []
        for port in ports:
            for i in range(3 * PLACES):
                s = socket.create_connection(("127.0.0.1", port), 10); slow.append(s)
                try: s.sendall([b"", b"GET / HTTP/1.1\r\nX: ", HEAD + b"Content-Length: 8000\r\n\r\n"][i % 3])
                except OSError: pass
        alive(f"{len(slow)} connections that say nothing more")
        for s in slow: s.close()
        yield f"{len(slow)} slow connections: the page and a question are answered beside them"
        echo.until(lambda: fds() <= before + 4, "its connections closed again", 20 * SLOW)
        yield "nothing of it stays open"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__":
    for x in main(): print("ok  ", x, flush=True)
    print("PASS")
