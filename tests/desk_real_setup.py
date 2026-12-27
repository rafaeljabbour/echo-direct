#!/usr/bin/env python3
"""The desk's setup for real on this computer (desk/connect.sh, desk/connect.ps1, `desk connect`): the line of the Echo's page, pasted as it
stands; what starts the desk with the computer; the desk's own update when the Echo has a newer one; `desk work` while it runs; `desk remove`.

Real: the line, through the system's own shell; the download, from this checkout, which stands here in GitHub's place; what starts programs
with the computer (Windows: the Run key; Linux: the user's systemd, or autostart); the desk in the background.  Pretend: the Echo, a few
lines here (the code, the keys and their proofs, "say", and it has the desk's tools told when the desk comes for what is asked, as the Echo does), and the coding tool, of which the setup needs only
its name on PATH.  tests/fake_direct_desk.py has the real Echo program.

    python tests/desk_real_setup.py                  Windows or Linux (macOS: written, never tried)
    python tests/desk_real_setup.py --fetch-python   the same on a PATH without Python: uv and a Python come from GitHub (about 60 MB)

Nothing of yours is changed.  The coding tool's settings are in a temp folder, and what starts the desk has a name of its own (echo-desk-test),
taken out at the end.  On Windows the home folder is a temp folder too.  On
Linux it is your own, because the user's systemd reads its units there: ~/.echo-desk must not exist yet, and is deleted at the end."""
import functools, hashlib, hmac, http.server, json, os, re, secrets, shutil, socket, subprocess, sys, tempfile, threading, time, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); WINDOWS = os.name == "nt"
ECHO, DESK, SOURCE, NAME = 27471, 27472, 27473, "echo-desk-test"
T0 = time.time()
def log(*words): print(f"{time.time() - T0:6.1f}s ", *words, flush=True)


def proof(key, *parts): return hashlib.blake2b(b"\n".join(p if isinstance(p, bytes) else str(p).encode() for p in parts), key=key, digest_size=16).hexdigest()


class Echo(http.server.BaseHTTPRequestHandler):
    """The Echo's door for programs (src/hassmic/direct_serve.c, direct_held.c), as far as the desk uses it: nobody sends a secret, each side proves its key"""
    code, keys, tools, asks, answers, calls, said = None, {}, {}, {}, {}, [], []      # keys: each program's.  tools: each program's, as it told them.  asks: what each is asked at its next wait.  answers: by the request's id.  calls: (who, method, what it sent)
    offer = {}                                              # {"desk": the release and the checksum of the desk that belongs to this Echo}
    LIST = {"jsonrpc": "2.0", "id": 1, "method": "tools/list"}; lock = threading.Lock(); START = secrets.token_hex(8); counts = set()      # START, counts: this run's word, and the requests that came in it
    @staticmethod
    def ask(who, method, params, timeout=20):
        """METHOD asked of the program WHO, as the Echo does it for its AI: the result"""
        n = "ask-" + secrets.token_hex(4)
        with Echo.lock: Echo.asks.setdefault(who, []).append({"jsonrpc": "2.0", "id": n, "method": method, "params": params})
        return until(lambda: Echo.answers.pop(n, None), f"the answer to {method}", timeout)
    def log_message(self, *a): pass
    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"])); j = json.loads(body); method, p = j.get("method"), j.get("params") or {}; who = key = r = None; status = 0
        start, count, nonce, sent = (self.headers.get("Authorization", "").split()[1:] + [""] * 4)[:4] if self.headers.get("Authorization", "").startswith("Echo ") else [""] * 4
        for name, k in [*Echo.keys.items(), ("", hashlib.blake2b((Echo.code or "").encode(), digest_size=32).digest())]:
            if (name or Echo.code) and hmac.compare_digest(sent, proof(k, "hassmic program ask 1", start, count, nonce, body)): who, key = name, k
        if key and not who:
            if method == "connect": Echo.code = None; who = p["title"]; Echo.keys[who] = hashlib.blake2b(b"hassmic program key 1\n" + nonce.encode(), key=key, digest_size=32).digest(); Echo.asks[who] = [Echo.LIST]; r = {"name": "", **Echo.offer}
        elif who and (start != Echo.START or (who, count) in Echo.counts): status, out = 409, json.dumps({"start": Echo.START, "count": max([int(c) for w, c in Echo.counts if w == who] or [0])}).encode()
        elif who and Echo.counts.add((who, count)): pass
        elif who and method == "wait":                      # what is asked of it, or nothing after a while
            until = time.time() + 2
            while not Echo.asks.get(who) and time.time() < until: time.sleep(0.05)
            with Echo.lock: r = {"requests": Echo.asks.pop(who, []), **Echo.offer}
        elif who and method == "notifications/tools/list_changed": Echo.asks[who] = [Echo.LIST]
        elif who and method is None and "result" in j:      # its answer, as a request of its own
            if "tools" in j["result"]: Echo.tools[who] = sorted(t["name"] for t in j["result"]["tools"])
            Echo.answers[j.get("id")] = j["result"]
        elif who and method == "ping": r = {}
        elif who and method == "disconnect": Echo.keys.pop(who); r = {}
        elif who and method == "tools/call": Echo.said.append(p["arguments"]["message"]); log("THE ECHO SAYS:", repr(Echo.said[-1])); r = {"content": [{"type": "text", "text": "{\"said\":true}"}], "isError": False}
        if method not in (None, "wait") and status != 409: Echo.calls.append((who, method, p))
        if not status: out = json.dumps({"jsonrpc": "2.0", "id": j.get("id"), "result": r}).encode() if r is not None else b""; status = 200 if r is not None else 202 if who else 401
        try:
            self.send_response(status); self.send_header("Content-Length", str(len(out)))
            if key: self.send_header("Echo-Proof", proof(key, "hassmic program answer 1", nonce, status, out))
            self.end_headers(); self.wfile.write(out)
        except OSError: pass                                # (the desk ended while it waited)


class Files(http.server.SimpleHTTPRequestHandler):
    """GitHub's raw files of one project: this checkout at any commit (/r/<commit>/...), and a release's desk.py by its tag.  fetched: the tags that were asked for"""
    tags, fetched = {}, []
    def log_message(self, *a): pass
    def do_GET(self):
        tag = re.fullmatch(r"/r/refs/tags/([^/]+)/desk/desk\.py", self.path)
        if not tag: self.path = re.sub(r"^/r/\w+/", "/", self.path); return super().do_GET()
        Files.fetched.append(tag.group(1)); out = Files.tags.get(tag.group(1))
        self.send_response(404 if out is None else 200); self.send_header("Content-Length", str(len(out or b""))); self.end_headers(); self.wfile.write(out or b"")


def released(version, end="", but="", old=b'{"read": bool', new=None):
    """A desk that is released as VERSION: this checkout's, which says its version when it is asked, or with BUT, code that it begins with.  What the Echo says of it"""
    out = open(os.path.join(ROOT, "desk", "desk.py"), "rb").read(); assert old in out
    out = out.replace(b"\nimport argparse", b"\n" + but.encode() + b"\nimport argparse", 1).replace(old, new or b'{"is": "' + version.encode() + b'", "read": bool')
    Files.tags["v" + version + end] = out; return {"version": version, "sha256": hashlib.sha256(out).hexdigest()}


def until(pred, what, timeout=30):
    t = time.time() + timeout
    while time.time() < t:
        r = pred()
        if r: return r
        time.sleep(0.2)
    raise AssertionError(f"timeout: {what}")


def pasted(line, keys, env):
    """LINE as somebody pastes it into a terminal, who then types KEYS when asked: what the terminal showed"""
    if WINDOWS: r = subprocess.run(line, shell=True, input=keys, capture_output=True, text=True, env=env, timeout=900); return r.stdout + r.stderr
    import pty, select
    pid, fd = pty.fork()
    if not pid: os.execve("/bin/sh", ["sh", "-c", line], env)
    shown = b""; end = time.time() + 900
    while time.time() < end:
        if not select.select([fd], [], [], 0.5)[0]: continue
        try: more = os.read(fd, 4096)
        except OSError: break
        if not more: break
        shown += more
        if keys and b"[y/N]" in shown: os.write(fd, keys.encode()); keys = None
    os.waitpid(pid, 0); os.close(fd); return shown.decode().replace("\r\n", "\n")


def main(fetch_python):
    tmp = os.path.realpath(tempfile.mkdtemp(prefix="desk-setup-")); at = lambda *p: os.path.join(tmp, *p); home = at("home") if WINDOWS else os.path.expanduser("~"); own = os.path.join(home, ".echo-desk"); conf = os.path.join(own, "desk.json")
    assert not os.path.exists(own), f"{own} is there already: this test does not touch a desk that is set up"
    for d in ("bin", "claude", "shop"): os.makedirs(at(d))
    if WINDOWS: os.makedirs(own); json.dump({"port": DESK}, open(conf, "w")); open(at("bin", "claude.cmd"), "w").write("@exit /b 0\n")
    else: open(at("bin", "claude"), "w").write("#!/bin/sh\n"); os.chmod(at("bin", "claude"), 0o755)
    mine = {"model": "m"}; json.dump(mine, open(at("claude", "settings.json"), "w")); name = socket.gethostname().split(".")[0]
    bare = [os.path.join(os.environ["SystemRoot"], "System32"), os.path.join(os.environ["SystemRoot"], "System32", "WindowsPowerShell", "v1.0")] if WINDOWS else [at("bare")]
    path = os.pathsep.join([at("bin")] + (bare if fetch_python else [os.environ["PATH"]]))
    if fetch_python and not WINDOWS:
        os.mkdir(at("bare")); [os.symlink(shutil.which(d), at("bare", d)) for d in ("curl", "sh", "uname", "mkdir", "chmod", "mv", "rm", "cut", "tar", "sha256sum", "gzip", "systemctl")]
    env = dict(os.environ, PATH=path, CLAUDE_CONFIG_DIR=at("claude"), CODEX_HOME=at("codex"), DESK_NAME=NAME, UV_CACHE_DIR=at("uv-cache"), **({"USERPROFILE": home} if WINDOWS else {}))
    for port, handler in ((ECHO, Echo), (SOURCE, functools.partial(Files, directory=ROOT))):
        s = http.server.ThreadingHTTPServer(("127.0.0.1", port), handler); s.daemon_threads = True; threading.Thread(target=s.serve_forever, daemon=True).start()
    src = f"http://127.0.0.1:{SOURCE}/r/0123abc"; launcher = os.path.join(own, "desk.cmd" if WINDOWS else "desk")
    def line():                                             # (web/direct_connect.js agentLines)
        Echo.code = "echo_" + secrets.token_hex(16)
        return f'powershell -NoProfile -c "& ([scriptblock]::Create((irm {src}/desk/connect.ps1))) {src} 127.0.0.1:{ECHO} {Echo.code}"' if WINDOWS else f"curl -fsSL {src}/desk/connect.sh | sh -s -- {src} 127.0.0.1:{ECHO} {Echo.code}"
    def desk(what):
        try: c = json.load(open(conf)); return json.load(urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{c['port']}/hook/desk/{c['hook_key']}", json.dumps(what).encode()), timeout=3))
        except (OSError, ValueError, KeyError): return None
    def starts():
        """What starts the desk with the computer: the command, or None"""
        if WINDOWS:
            import winreg
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Microsoft\Windows\CurrentVersion\Run") as k:
                try: return winreg.QueryValueEx(k, NAME)[0]
                except OSError: return None
        for f in (f"~/.config/systemd/user/{NAME}.service", f"~/.config/autostart/{NAME}.desktop"):
            if os.path.exists(os.path.expanduser(f)): return re.search(r"(?m)^Exec(?:Start)?=(.*)$", open(os.path.expanduser(f)).read()).group(1)
    systemd = not WINDOWS and subprocess.run(["systemctl", "--user", "show-environment"], capture_output=True).returncode == 0
    try:
        log("the line:", line()); shown = pasted(line(), "n\n", env); assert "Nothing was changed." in shown and not Echo.calls and not starts() and json.load(open(at("claude", "settings.json"))) == mine, shown
        yield "pasted, and answered with no: nothing is changed"
        shown = pasted(line(), "y\n", env); log("what the terminal showed:\n" + shown); c = json.load(open(conf)); s = json.load(open(at("claude", "settings.json")))
        assert shown.count("[y/N]") == 1 and f"Connected. The Echo's page shows it: {name}." in shown and "has not reached" not in shown and "Traceback" not in shown, shown
        assert ("no Python here" in shown) == fetch_python and bytes.fromhex(c["speaker"]["key"]) == Echo.keys[name] and set(c["speaker"]) == {"url", "key", "name"} and Echo.calls[0] == (name, "connect", {"title": name}) and "token" not in c and "listen" not in c, Echo.calls
        assert s["model"] == "m" and s["hooks"]["Stop"][0]["hooks"][0]["url"] == f"http://127.0.0.1:{c['port']}/hook/claude/{c['hook_key']}" and json.load(open(at("claude", "settings.json.before-desk"))) == mine, s
        assert until(lambda: Echo.tools.get(name) == ["agents", "answer", "reply", "said"], "the Echo reading the desk's tools") and "Your coding agents can reach you here now." in Echo.said and desk({}) == {"read": True}
        assert Echo.ask(name, "tools/call", {"name": "agents", "arguments": {}})["content"][0]["text"] == "No agent waits or works, and none finished lately."
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as u: u.connect(("192.0.2.1", 9)); out = u.getsockname()[0]      # (sends nothing: the address this computer has towards the world)
        lan = sorted(a for a in {out, *(i[4][0] for i in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET))} if not a.startswith("127.")); log("this computer's addresses in its networks:", len(lan))
        assert not socket.socket().connect_ex(("127.0.0.1", c["port"])) and all(socket.socket().connect_ex((a, c["port"])) for a in lan), "the desk listens for the network"
        yield "pasted, and answered with yes: the desk is fetched, the hooks are written, the desk goes to the Echo, which has its tools and says so; the desk listens for this computer alone" + (", with a Python that was fetched for it" if fetch_python else "")
        how = starts(); log("what starts it with the computer:", how); assert how and "desk.py" in how and how.rstrip('"').endswith("run") and os.path.join(own, "desk.py") in how, how
        if fetch_python: assert os.path.join(own, "python") in how, how
        if WINDOWS:
            assert "pythonw.exe" in how, how; desk({"stop": True}); until(lambda: desk({}) is None, "the desk's end"); subprocess.Popen(how); until(lambda: desk({}), "the desk, started as Windows starts it")
            shows = lambda: subprocess.run(["powershell", "-NoProfile", "-c", f"Get-CimInstance Win32_Process | Where-Object {{ $_.CommandLine -like '*{own}*desk.py*run*' -and $_.Name -ne 'powershell.exe' }} | ForEach-Object {{ $_.Name }}"], capture_output=True, text=True).stdout.split()
            assert shows() == ["pythonw.exe"], shows()
        elif systemd:
            st = lambda *a: subprocess.run(["systemctl", "--user", *a, NAME], capture_output=True, text=True).stdout.strip()
            assert (st("is-enabled"), st("is-active")) == ("enabled", "active"), (st("is-enabled"), st("is-active")); st("restart"); until(lambda: desk({}), "the desk, started again by systemd")
        else: desk({"stop": True}); until(lambda: desk({}) is None, "the desk's end"); subprocess.Popen(how, shell=True, start_new_session=True); until(lambda: desk({}), "the desk, started as the desktop starts it")
        assert "listening on 127.0.0.1:" in open(os.path.join(own, "desk.log")).read()
        yield "it runs without a window or a terminal, and what starts it with the computer starts it: " + ("the Run key, with pythonw" if WINDOWS else "the user's systemd" if systemd else "autostart")
        assert c["program"]["source"] == f"http://127.0.0.1:{SOURCE}/r" and c["program"]["sha256"] == hashlib.sha256(open(os.path.join(own, "desk.py"), "rb").read()).hexdigest(), c["program"]
        c = json.load(open(conf)); c.update(quiet_s=0, settle_s=1); json.dump(c, open(conf, "w")); logged = lambda what: what in open(os.path.join(own, "desk.log"), encoding="utf-8").read()
        Echo.offer = {"desk": released("2027.01.01.000001", but="raise SystemExit('no good')")}; until(lambda: logged("it does not work on this computer: no good"), "the broken desk being tried"); assert desk({}) == {"read": True}
        Echo.offer = {"desk": released("2027.01.01.000002")}; until(lambda: (desk({}) or {}).get("is") == "2027.01.01.000002" and desk({})["read"], "the newer desk at the Echo"); assert logged("and starts anew")
        assert sorted(f for f in os.listdir(own) if f.startswith("desk.py")) == ["desk.py", "desk.py.before"] and starts() == how and json.load(open(conf))["program"]["version"] == "2027.01.01.000002", os.listdir(own)
        if WINDOWS: assert shows() == ["pythonw.exe"], shows()
        elif systemd: assert st("is-active") == "active"
        yield "the Echo has a newer desk: one that does not work here is not taken and the old one goes on; the next one is, by itself, in the background as before"
        n = len(Echo.calls); out = subprocess.run([launcher, "work", at("shop")], capture_output=True, text=True, env=env, timeout=60).stdout; assert "Work by voice is on" in out, out
        until(lambda: Echo.tools.get(name) == ["agents", "answer", "reply", "said", "stop", "work"], "the Echo reading the desk's tools anew", 30); assert (name, "notifications/tools/list_changed", {}) in Echo.calls[n:], Echo.calls[n:]
        away = json.load(open(conf)); away["away_after_s"] = None; json.dump(away, open(conf, "w")); time.sleep(4)      # (whoever sits at this keyboard)
        shell = [r"C:\Program Files\Git\bin\bash.exe"] if WINDOWS else ["sh"]
        if os.path.exists(shell[0]) or not WINDOWS:
            r = subprocess.run([*shell, "-c", f"'{launcher.replace('.cmd', '.sh').replace(os.sep, '/')}' say 'It is 100% done & dusted, for \"the café\"'"], cwd=at("shop"), capture_output=True, text=True, env=env, timeout=60); assert r.returncode == 0 and Echo.said[-1] == 'The agent in shop says: It is 100% done & dusted, for "the café".', (r, Echo.said)
        yield "a project for work by voice, added while it runs: the desk reads its settings anew and has the Echo read its tools again; and an agent's own shell says something with the desk"
        r = subprocess.run([launcher, "remove"], input="y\n", capture_output=True, text=True, env=env, timeout=60); out = r.stdout + r.stderr; assert out.count("[y/N]") == 1 and "Done." in out, out
        assert json.load(open(at("claude", "settings.json"))) == mine and starts() is None and (name, "disconnect", {}) in Echo.calls and not Echo.keys and until(lambda: desk({}) is None, "the desk's end")
        yield "remove: asked once; the hooks are out, the desk has ended and starts no more, and the Echo has let it go"
    finally:
        desk({"stop": True})
        if WINDOWS: subprocess.run(["reg", "delete", r"HKCU\Software\Microsoft\Windows\CurrentVersion\Run", "/v", NAME, "/f"], capture_output=True)
        else:
            subprocess.run(["systemctl", "--user", "disable", "--now", NAME], capture_output=True)
            for f in (f"~/.config/systemd/user/{NAME}.service", f"~/.config/autostart/{NAME}.desktop"): os.path.exists(os.path.expanduser(f)) and os.remove(os.path.expanduser(f))
            shutil.rmtree(own, ignore_errors=True)
        time.sleep(1); shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    for x in main("--fetch-python" in sys.argv): print("ok    ", x, flush=True)
    print("PASS")
