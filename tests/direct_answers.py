#!/usr/bin/env python3
"""Two builds of hassmic asked the same: every kind of request of the settings page (POST /api/direct), good and bad, without a
session, from a browser nobody approved and logged in, in direct mode, with Home Assistant and where nothing can be saved.  For a
change that is to change no answer: the status code, the answer, what the log says of it and the files it leaves must be the same.

  tests/direct_answers.py <hassmic-host before> <hassmic-host after>       (both run at once; -v: each request and its answers)

What is new with each build or run is made the same first (its version, times, a secret's nonce); a secret is opened and must be one."""
import datetime, http.server, ipaddress, json, os, re, ssl, subprocess, sys, tempfile, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import Browser, req, wait_port
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OFF = "http://127.0.0.1:9/v1"                   # nobody answers there
AI = {"title": "Haiku", "names": [], "api": "anthropic", "url": OFF, "key": "K-claude", "model": "m"}
CONF = {"listen": {"url": OFF, "backup": {"url": OFF + "/2", "key": "K-stt"}}, "speak": {"url": OFF, "key": "K-tts"}, "routes": [AI]}
PIN = "ab" * 32                                 # of no certificate


class Calendar(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        out = b"BEGIN:VCALENDAR\r\nVERSION:2.0\r\nEND:VCALENDAR\r\n" if self.path == "/x.ics" else b"<!doctype html>"
        self.send_response(200); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)


def nas(folder):
    """a server at home with a certificate it made itself: where it is, the certificate's fingerprint"""
    key = ec.generate_private_key(ec.SECP256R1()); name = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, "nas")]); now = datetime.datetime.now(datetime.timezone.utc); day = datetime.timedelta(1); pem = os.path.join(folder, "nas.pem")
    cert = x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(key.public_key()).serial_number(1).not_valid_before(now - day).not_valid_after(now + 9 * day).add_extension(
        x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address("127.0.0.1"))]), False).sign(key, hashes.SHA256())
    with open(pem, "wb") as g: g.write(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()) + cert.public_bytes(serialization.Encoding.PEM))
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); tls.load_cert_chain(pem); server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Calendar); server.handle_error = lambda *a: None
    server.socket = tls.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False); threading.Thread(target=server.serve_forever, daemon=True).start()
    return f"127.0.0.1:{server.server_port}", cert.fingerprint(hashes.SHA256()).hex()


class Sealed:
    """WORDS and TEXT sealed for the request it goes with; SPOIL: what becomes of the hex"""
    def __init__(self, words, text, spoil=lambda h: h): self.words, self.text, self.spoil = words, text, spoil
    def body(self, b, ctr, rev): return self.words + self.spoil(b.seal2(ctr, self.text.replace(b"<rev>", rev.encode())).hex()).encode()
    def __repr__(self): return f"{self.words.decode()}<{self.text.decode()[:60]}>"


def requests(ics, nas, pin, at, words):
    """(kind, request) in order; a request may lean on those before it"""
    save = lambda **kw: Sealed(b"save ", json.dumps({**CONF, "rev": "<rev>", **kw}).encode())
    cal = lambda title, url: Sealed(b"calendar add ", json.dumps({"title": title, "url": url}).encode())
    plan = lambda **kw: b"plan " + json.dumps({"text": "news", "at": at, "repeat": [], **kw}).encode()
    cut, odd, no_hex = lambda h: h[:-8], lambda h: h[:-1], lambda h: "zz" + h[2:]
    all_ = [
        ("save", [save(), save(place="Bern"), save(rev="old"), Sealed(b"save ", b"{"), Sealed(b"save ", b"[]"), Sealed(b"save ", b""), save(routes=[{**AI, "url": "ftp://x"}]), save(routes=[{**AI, "title": ""}]),
                  Sealed(b"save ", b"{}", cut), Sealed(b"save ", b"{}", odd), Sealed(b"save ", b"{}", no_hex), b"save", b"save ", b"save 00", b"save  00", b"SAVE 00"]),
        ("test", [b"test listen", b"test speak", b"test listen-backup", b"test speak-backup", b"test 0", b"test 9", b"test live-0", b"test connection-0", b"test calendar-0", b"test nobody", b"test", b"test ", b"testlisten",
                  b"test  9", b"test\n9", b"test 9 and more", b"test " + b"x" * 40]),
        ("speech", [b"speech home", b"speech cloud", b"speech saved", b"speech moon", b"speech", b"speech ", b"speechhome", b"speech  cloud x", b"speech " + b"home" * 9]),
        ("plan", [plan(), plan(carry_out=True, repeat=["mon"]), plan(alarm=True, text=""), plan(text=""), plan(at="soon"), plan(at="2021-01-01T10:00"), plan(number=99, kind="reminder"), b"plan", b"plan ", b"plan {", b"plan [1]"]),
        ("ring", [b"ring stop", b"ring snooze", b"ring", b"ring ", b"ring stop ", b"ring stops", b"ring sing"]),
        ("cancel", [b"cancel 1", b"cancel 1", b"cancel 99", b"cancel 0", b"cancel 0", b"cancel", b"cancel ", b"cancel -1", b"cancel 1 2", b"cancel 0x1", b"cancel all", b"cancel 123456789", b"cancel 1234567890", b"cancel  1"]),
        ("remember", [b"remember Tea, not coffee.", "remember  Hei\u00dft \"Rex\"".encode(), b"remember " + b"x" * 201, b"remember ", b"remember", b"rememberx"]),
        ("forget", [b"forget 1", b"forget 1", b"forget2", b"forget 0", b"forget 0", b"forget", b"forget ", b"forget x", b"forget -1", b"forget  9 x", b"forget 12345678901"]),
        ("list", [b'list {"do":"add","list":"shopping","items":["milk","tea"]}', b'list {"do":"add","list":"shopping","items":["milk"]}', b'list {"do":"remove","marks":["00"]}', b'list {"do":"dance"}', b"list {", b"list []", b"list ", b"list"]),
        ("learn", [b"learn on", b"learn off", b"learn on ", b"learn", b"learn maybe"]),
        ("past", [b"past on", b"past forget", b"past off", b"past", b"past forgets", b"past "]),
        ("calendar add", [cal("Family", ics + "/x.ics"), cal("family", ics + "/x.ics"), cal("", ics + "/x.ics"), cal("Page", ics + "/page"), cal("Off", "http://127.0.0.1:9/x"), cal("File", "file:///etc/passwd"),
                          Sealed(b"calendar add ", b"{"), Sealed(b"calendar add ", b"{}", odd), Sealed(b"calendar add ", b"{}", no_hex), b"calendar add 00", b"calendar add ", b"calendar add", b"test calendar-0", b"test calendar-7"]),
        ("calendar remove", [b"calendar remove Nobody", b"calendar remove Family", b"calendar remove Family", b"calendar remove ", b"calendar remove", b"calendar"]),
        ("trust", [save(listen={"url": f"https://{nas}/v1"}), b"test listen", f"trust {nas} {PIN}".encode(), f"trust {nas} {pin} ".encode(), f"trust {nas} {pin}".encode(), b"trust 10.0.0.9:8123 " + PIN.encode(), b"trust 10.0.0.9:8123", b"trust 10.0.0.9:8123 abc", b"trust 10.0.0.9:8123 " + b"zz" * 32, b"trust ", b"trust", b"trust " + b"h" * 300 + b" " + PIN.encode()]),
        ("untrust", [f"untrust {nas}".encode(), b"untrust 10.0.0.9:8123", b"untrust 10.0.0.9:8123 ", b"untrust ", b"untrust", b"untrust " + b"h" * 300]),
        ("update", [b"update look", b"update install", b"update", b"update looks", b"update "]),
        ("copy", [b"copy", b"copy ", b"copyx"]),
        ("disconnect", [b"disconnect", b"disconnect ", b"disconnects"]),
        ("pairing", [b"pairing", b"pairing ", b"pair"]),
        ("serve", [b"serve on", b"serve on", b"serve off", b"serve off", b"serve", b"serve on ", b"serve maybe"]),
        ("wake", [b"wake " + w.encode() for w in words] + [b"wake nobody", b"wake ", b"wake", b"wake ../x", b"wake " + b"x" * 900]),
        ("connect", [b"connect", b"connect ", b"connect both", b"connect direct ", b"connected"]),
        ("nothing of ours", [b"", b" ", b"dance", b"save\n", b" save 00", b"\xff\xfe", b"x" * 5000])]
    return [(kind, r) for kind, rs in all_ for r in rs]


def same(text):
    """without what is new with each run"""
    text = re.sub(r"\b1[789]\d{8}\b", "<time>", text)
    text = re.sub(r'("(?:left_s|looked|ms|ago_s|at_s)":)\d+', r"\1<n>", text)
    text = re.sub(r"127\.0\.0\.1:\d{5}\b", "<here>", text)
    text = re.sub(r'"failed":"[^"]*"', '"failed":<later>', text)
    text = re.sub(r'"tried":\{[^{}]*\}', '"tried":<later>', text)
    text = re.sub(r"\b\d{4}\.\d\d\.\d\d\.\d{6}(\+[\w-]+)?", "<version>", text)
    text = re.sub(r"/tmp/tmp\w+", "<state>", re.sub(r'("rev": ?)"[^"]+"', r'\1"<rev>"', text))
    return re.sub(r"SP:0\S+", "<token>", re.sub(r"direct mode \[\d+\]|\bpid \d+", "", text))


def apart(x, y):
    """both from a little before where they part"""
    at = max(0, len(os.path.commonprefix([x, y])) - 60); return x[at:at + 200], y[at:at + 200]


class Echo:
    def __init__(self, program, port, *homes):
        self.program, self.port, self.homes, self.out, self.proc = program, port, homes, [], None

    def start(self, mode, conf=CONF, timers=()):
        self.state = tempfile.mkdtemp(); f = self.f = lambda n: os.path.join(self.state, n)
        for name, text in (("config", "wake_sound=off\n"), ("clock-from", "ha"), ("direct.json", json.dumps(conf)), ("direct-timers.json", json.dumps(list(timers)))):
            with open(f(name), "w") as g: g.write(text)
        self.log = tempfile.mktemp()
        self.run(mode); self.b = Browser(self.port); assert self.b.login_with_button(self.proc), "no login"

    def run(self, mode):
        self.proc = subprocess.Popen([self.program, "-P", mode, "-p", str(self.port + 1), "-n", "Test Echo", "-B", "-W", str(self.port), "-z", str(self.port + 2), "-a", "0", "-o", "0"],
            env=dict(os.environ, HASSMIC_STATE=self.state, HASSMIC_PLAY="/dev/null", HASSMIC_CAP="/dev/zero", HASSMIC_CLOCK_FROM=self.f("clock-from"), HASSMIC_CATALOG="http://127.0.0.1:9/",
                     HASSMIC_UPDATE_API="http://127.0.0.1:9/repos/o/r", HASSMIC_UPDATE_DOWNLOAD="http://127.0.0.1:9/dl"), stderr=open(self.log, "a"), start_new_session=True)
        wait_port(self.port)

    def stop(self): self.proc.kill(); self.proc.wait()

    def note(self, part, kind, asked, answer): self.out.append((part, kind, asked, answer))

    def secret(self, ctr, text):
        """a secret opened, and its length in its place"""
        d = json.loads(text); name = next(iter(d), ""); v = d[name]
        if name not in ("pairing", "token") or not isinstance(v, dict): return text
        plain = self.b.seal2(ctr, bytes.fromhex(v["sealed"]), b"hassmic seal back 3", bytes.fromhex(v["nonce"])).decode()
        assert len(v["nonce"]) == 32 and set(v) == {"nonce", "sealed"} and re.fullmatch(r"[\x21-\x7e]{20,}", plain), "the secret does not open"
        return f"{{{name}: {len(plain)} letters, {plain[:3] if name == 'pairing' else ''}}}"

    def ask(self, part, kind, r, settle=True):
        shown = same(repr(r))[:90]; plain = r if type(r) is bytes else r.words + b"00"
        self.note(part, kind, shown + "  [no session]", req(self.port, "POST", "/api/direct", plain)[::2])
        stranger = Browser(self.port); self.note(part, kind, shown + "  [not approved]", req(self.port, "POST", "/api/direct", plain, stranger.headers("POST", "/api/direct", plain))[::2])
        size = os.path.getsize(self.log); rev = json.loads(self.b.call("GET", "/api/direct")[2])["rev"] if type(r) is not bytes else ""
        st, h, out = self.b.call("POST", "/api/direct", r if type(r) is bytes else lambda c: r.body(self.b, c, rev))
        self.note(part, kind, shown, (st, h.get("Content-Type"), same(self.secret(self.b.ctr, out.decode()))))
        if st == 200 and settle: self.settled(part, kind, shown + "  [then]")
        with open(self.log, errors="replace") as g: g.seek(size); self.note(part, kind, shown + "  [log]", [same(x.split("web: ", 1)[1]) for x in g if "web: " in x and "login" not in x and "web_clients" not in x])       # (who is logged in is written every few seconds)

    def settled(self, part, kind, shown):
        """GET, once no test runs any more"""
        for _ in range(200):
            raw = self.b.call("GET", "/api/direct")[2].decode()
            if '"trying"' not in raw and '"busy":true' not in raw and ("update look" not in shown or '"failed":"could' in raw): break
            time.sleep(0.02)
        self.note(part, kind, shown, sorted(re.findall(r'"tried":\{"what":"[^"]*"|"failed":"[^"]*"', raw)) + [same(raw)])

    def files(self, part):
        for name in sorted(os.listdir(self.state)):
            if not os.path.isfile(self.f(name)) or re.search(r"serve|peer|web|sendspin|noise|key", name): continue     # (keys, new each time)
            with open(self.f(name), errors="replace") as g: self.note(part, "files", name, same(re.sub(r"\b\d{10}\b", "<time>", g.read())))

    def all(self):
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 86400)); first = None
        for mode in ("direct", "esphome"):
            self.start(mode); first = first or [w["id"] for w in json.loads(self.b.call("GET", "/api/direct")[2])["wake"]][:3]
            self.note(mode, "GET", "GET  [no session]", req(self.port, "GET", "/api/direct")[::2]); self.settled(mode, "GET", "GET")
            for kind, r in requests(*self.homes, at, first): self.ask(mode, kind, r)
            self.files(mode); self.stop()
        # nothing can be saved
        self.start("direct"); os.chmod(self.state, 0o500)
        for kind, r in requests(*self.homes, at, first):
            if kind not in ("pairing", "update", "test") and (type(r) is not bytes or b" " in r): self.ask("not saved", kind, r, False)
        os.chmod(self.state, 0o700); self.stop()
        # an alarm that rings; the word of live conversations; online updates off
        live = {**CONF, "routes": [{**AI, "api": "openai", "live": {"model": "m", "voice": "v", "wake": first[-1]}}]}
        for word in (b"ring snooze", b"ring stop"):
            self.start("direct", live, [{"number": 1, "reminder": 3, "repeat": 0, "total": 0, "due": int(time.time()) + 1, "text": "work"}])
            for _ in range(300):
                if '"rings":true' in self.b.call("GET", "/api/direct")[2].decode(): break
                time.sleep(0.02)
            else: raise AssertionError("no ring")
            self.ask("rings", "ring", word)
            if word == b"ring stop": break
            self.stop()
        self.ask("live", "wake", b"wake " + first[-1].encode()); self.b.set(online_updates="off")
        for r in (b"update look", b"update install"): self.ask("updates off", "update", r)
        self.stop()
        # how it answers: it starts again
        for r, conf in ((b"connect direct", {**CONF, "routes": []}), (b"connect direct", CONF), (b"connect ha", CONF)):
            self.start("direct", conf); self.ask("connect", "connect", r, False); self.files("connect"); self.stop()


def main():
    chatty = "-v" in sys.argv; programs = [a for a in sys.argv[1:] if a != "-v"]
    if len(programs) != 2: sys.exit(__doc__)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Calendar); threading.Thread(target=server.serve_forever, daemon=True).start()
    home = nas(tempfile.mkdtemp()); echos = [Echo(os.path.abspath(p), 26610 + 10 * i, f"http://127.0.0.1:{server.server_port}", *home) for i, p in enumerate(programs)]; failed = []
    def go(e):
        try: e.all()
        except BaseException as x: failed.append((e.program, repr(x))); raise
        finally:
            if e.proc: e.proc.kill()
    threads = [threading.Thread(target=go, args=(e,)) for e in echos]
    for t in threads: t.start()
    for t in threads: t.join()
    if failed: sys.exit(f"did not run to its end: {failed}")
    a, b = (e.out for e in echos); other = 0; table = {}
    for x, y in zip(a, b):
        if chatty: print(f"{x[0]:11} {x[1]:16} {x[2]}\n             {str(x[3])[:150]}")
        if x != y: other += 1; print("NOT THE SAME  {}, {}\n  before  {}\n  after   {}".format(x[0], x[2], *apart(str(x[3]), str(y[3] if x[:3] == y[:3] else y))))
        if x[1] not in ("files", "GET") and type(x[3]) is tuple: table.setdefault(x[1], {}).setdefault(x[3][0], [0])[0] += 1
    print("\n".join(f"{kind:16} " + "  ".join(f"{st}: {n[0]}" for st, n in sorted(codes.items())) for kind, codes in table.items()))
    asked = sum(n[0] for c in table.values() for n in c.values())
    print(f"{asked} requests of {len(table)} kinds to each, {len(a)} things compared: " + (f"{other} NOT THE SAME" if other or len(a) != len(b) else "all the same"))
    sys.exit(bool(other or len(a) != len(b)))


main()
