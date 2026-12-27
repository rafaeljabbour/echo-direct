#!/usr/bin/env python3
"""desk/desk.py with Claude Code itself: a task handed over "by voice", what it asks, what it may not, "what did it say?", stop, and
three sessions at once of which one pauses for a command in the background.

Real: desk.py with its own setup, and Claude Code, headless, started by the desk as it would be at home.  Pretend: the speaker (a few
lines here that take "say"), and the Echo's AI: this script uses the desk's tools as that AI would, with the numbers it "heard".
tests/fake_direct_desk.py has the real Echo program and pretend agents instead.

    python tests/desk_real_claude.py        Windows, Mac or Linux; Python, git and Claude Code, signed in; a few cents (Haiku)

It works in a temp folder of its own.  Claude Code is started without your own settings (--setting-sources project,local), so nothing
of yours is read or changed; the sessions it saves for that folder are deleted at the end."""
import json, os, re, shutil, subprocess, sys, tempfile, threading, time, urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); DESK_PY = os.path.join(ROOT, "desk", "desk.py")
SPEAKER, DESK, TOKEN = 27471, 27472, "echo_" + "5" * 32
said = []
T0 = time.time()
def log(*words): print(f"{time.time() - T0:6.1f}s ", *words, flush=True)


class Speaker(BaseHTTPRequestHandler):
    """The Echo, as far as the desk knows it: "say" for whoever has the token"""
    def log_message(self, *a): pass
    def do_POST(self):
        j = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); ok = self.headers.get("Authorization") == "Bearer " + TOKEN
        if ok and j.get("method") == "tools/call": said.append(j["params"]["arguments"]["message"]); log("THE SPEAKER SAYS:", repr(said[-1]))
        out = json.dumps({"jsonrpc": "2.0", "id": j.get("id"), "result": {"content": [{"type": "text", "text": "{\"said\":true}"}], "isError": False}}).encode()
        self.send_response(200 if ok else 401); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)


def until(pred, what, timeout=120):
    t = time.time() + timeout
    while time.time() < t:
        r = pred()
        if r: return r
        time.sleep(0.1)
    raise AssertionError(f"timeout: {what}; the speaker said: {said}")


def main():
    claude = shutil.which("claude"); assert claude, "Claude Code is not installed"
    tmp = os.path.realpath(tempfile.mkdtemp(prefix="desk-real-")); shop = os.path.join(tmp, "shop"); conf = os.path.join(tmp, "desk", "desk.json"); settings = os.path.join(shop, ".claude", "settings.json")
    os.makedirs(os.path.dirname(settings)); json.dump({"scripts": {"test": "node -e \"console.log('3 tests pass')\""}}, open(os.path.join(shop, "package.json"), "w"))
    speaker = ThreadingHTTPServer(("127.0.0.1", SPEAKER), Speaker); speaker.daemon_threads = True; threading.Thread(target=speaker.serve_forever, daemon=True).start()
    os.makedirs(os.path.dirname(conf)); json.dump({"port": DESK, "listen": "127.0.0.1"}, open(conf, "w"))      # (only this computer: no question from a firewall); desk = None
    env = dict(os.environ, PYTHONUNBUFFERED="1"); run = lambda *a, **k: subprocess.run([sys.executable, DESK_PY, "-c", conf, *a], env=env, capture_output=True, text=True, timeout=60, **k)
    def start(*a, feed=""):
        p = subprocess.Popen([sys.executable, DESK_PY, "-c", conf, *a], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=open(os.path.join(tmp, "desk.log"), "a"), text=True)
        p.lines = []; threading.Thread(target=lambda: [p.lines.append(l) for l in p.stdout], daemon=True).start(); p.stdin.write(feed); p.stdin.flush(); return p
    def tool(name, **args):
        """A tool of the desk, used as the Echo's AI would: what it is told"""
        body = {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": name, "arguments": args}}
        r = urllib.request.Request(f"http://127.0.0.1:{DESK}/mcp", json.dumps(body).encode(), {"Authorization": "Bearer " + json.load(open(conf))["token"], "Content-Type": "application/json"})
        out = json.load(urllib.request.urlopen(r, timeout=20))["result"]; log(f"   the AI uses {name}{args or ''} and is told:", repr(out["content"][0]["text"])); return out["content"][0]["text"]
    heard = lambda what, since=0, timeout=120: until(lambda: [s for s in said[since:] if what in s], f"the speaker saying {what!r}", timeout)[-1]
    def task(words, **more):
        """A task by voice: said back, and started with the number that was said"""
        n = len(said); tool("work", project="shop", task=words, **more); q = heard("I understood", n); log(f'THE USER SAYS: "Alexa, start {re.search(r"start (\d+)", q).group(1)}."')
        return q, tool("answer", decision="allow", number=int(re.search(r"start (\d+)", q).group(1))), n
    sessions = lambda: [d for d in os.listdir(os.path.join(os.path.expanduser("~"), ".claude", "projects")) if re.sub(r"[^a-z0-9]", "-", os.path.basename(tmp).lower()) in d.lower()] if os.path.isdir(os.path.join(os.path.expanduser("~"), ".claude", "projects")) else []
    try:
        version = subprocess.run([claude, "--version"], capture_output=True, text=True).stdout.strip(); log("Claude Code", version)
        desk = start("setup", "--echo", f"127.0.0.1:{SPEAKER}", "--hooks", f"claude={settings}", "--wait", "30", feed=f"{TOKEN}\ny\n")
        until(lambda: any("Token:" in l for l in desk.lines), "the setup", 30); until(lambda: json.load(open(conf)).get("token"), "its settings")
        list(map(lambda m: urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{DESK}/mcp", json.dumps({"jsonrpc": "2.0", "id": 1, "method": m}).encode(), {"Authorization": "Bearer " + json.load(open(conf))["token"], "Content-Type": "application/json"}), timeout=10).read(), ["initialize", "tools/list"]))
        heard("Your coding agents can reach you here now", 0, 30); hooks = json.load(open(settings))["hooks"]; assert set(hooks) == {"PermissionRequest", "UserPromptSubmit", "Stop", "StopFailure", "Interrupt", "SessionEnd"} and hooks["Stop"][0]["hooks"][0]["type"] == "http", hooks
        yield "setup: the hooks are written into the project's settings, and the speaker says its sentence"

        desk.kill(); desk.wait(); c = json.load(open(conf))
        c["tools"] = {"claude": {"command": [claude, "--setting-sources", "project,local", "--strict-mcp-config", "--model", "haiku"]}}      # (nothing of the user's own settings: this is a test)
        c.update(away_after_s=None, settle_s=3); json.dump(c, open(conf, "w"))      # (the room is asked whoever sits at this keyboard)
        out = run("work", shop).stdout; assert "Work by voice is on" in out, out; desk = start(); time.sleep(1.5)
        q, told, n = task("run npm test and tell me in one short sentence whether it passed"); assert q.startswith("For a new agent in shop, I understood: run npm test and tell me") and told.startswith("Started"), (q, told)
        q = heard("wants to run npm test", n); number = int(re.search(r"allow (\d+)", q).group(1)); assert "not the number" in tool("answer", decision="allow", number=number + 1 if number < 99 else 10)
        log(f'THE USER SAYS: "Alexa, allow {number}."'); assert tool("answer", decision="allow", number=number).startswith("Allowed, this once"); words = heard("The agent in shop", n + 2)
        assert words == "The agent in shop is done.", words; n = len(said); tool("said"); read = heard("The agent in shop", n); assert read.startswith("The agent in shop said: ") and len(read) > 30, read
        yield "Claude Code itself, started by voice: its task came by the number, its permission request was said in the room, the number allowed it, and its last words were read aloud"

        q, told, n = task("now create a file named note.txt that says hello"); assert q.startswith("For the agent in shop, I understood"), q
        words = heard("The agent in shop is done", n); assert "refused" in words and not os.path.exists(os.path.join(shop, "note.txt")) and len([s for s in said[n:] if "wants to" in s]) == 0, (words, said[n:])
        yield "the next task went on in the same session; an edit, which a voice may not allow and the user's settings do not, was refused, and not asked about"
        json.dump({"permissions": {"allow": ["Write", "Edit"]}}, open(os.path.join(shop, ".claude", "settings.local.json"), "w"))
        q, told, n = task("with your tool for writing files, create the file note.txt that says hello", fresh=True); words = heard("The agent in shop is done", n); edits = lambda: open(os.path.join(tmp, "desk.log")).read().count("asks: shop, edit")
        assert os.path.exists(os.path.join(shop, "note.txt")) and "hello" in open(os.path.join(shop, "note.txt")).read().lower() and edits() == 1, (words, os.listdir(shop), edits())
        yield "once the user's own settings allow edits there, the same task changes the file: the desk adds nothing and takes nothing"

        q, told, n = task("write an essay of eight hundred words about the sea", fresh=True); assert q.startswith("For a new agent in shop"), q
        time.sleep(4); told = tool("agents"); assert "works on a task given by voice" in told and "The agent in shop works." not in told and tool("stop", project="shop") == "Stopped: the agent in shop."
        until(lambda: "was stopped" in tool("agents"), "its end", 20); assert not [s for s in said[n:] if "is done" in s]
        yield "\"stop the agent in shop\" ended it"

        # three sessions that no voice started, as from terminals or an orchestrator: one of them in a worktree, one pauses for a command in the background
        git = lambda *a: subprocess.run(["git", "-c", "user.name=desk", "-c", "user.email=desk@example.invalid", *a], cwd=shop, check=True, capture_output=True)
        two = os.path.join(tmp, "shop-2"); git("init", "-q"); git("commit", "-q", "--allow-empty", "-m", "first"); git("worktree", "add", "-q", two); os.makedirs(os.path.join(two, ".claude")); shutil.copy(settings, os.path.join(two, ".claude"))
        local = os.path.join(shop, ".claude", "settings.local.json"); json.dump({"permissions": {"allow": ["Bash(sleep:*)"]}}, open(local, "w")); n = len(said); desk_log = lambda: open(os.path.join(tmp, "desk.log")).read()
        pause = "With the Bash tool and run_in_background set to true, start the command: sleep 8. Do not wait for it. Then say only: started."
        ps = [subprocess.Popen(c["tools"]["claude"]["command"] + ["-p", words], cwd=d, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) for words, d in (("Say only: hello", shop), ("Say only: hello", two), (pause, shop))]
        until(lambda: "shop: one pauses" in desk_log(), "the one that pauses", 60); time.sleep(5); assert not said[n:], said[n:]; log("   two are done and one pauses for its command: nothing was said for five seconds")
        [p.wait(120) for p in ps]; words = heard("done", n, 60); time.sleep(5)
        assert words == "The 3 agents in shop are done." and len(said) == n + 1 and "The 3 agents in shop finished" in tool("agents"), said[n:]
        yield "three sessions of Claude Code at once, one in a worktree: nothing is said while one pauses for its command in the background, and then one sentence for the three"

        desk.kill(); desk.wait(); c = json.load(open(conf)); c["tools"]["claude"]["command"] += ["--dangerously-skip-permissions"]; json.dump(c, open(conf, "w")); os.remove(os.path.join(shop, ".claude", "settings.local.json")); desk = start(); time.sleep(1.5)
        q, told, n = task("create a file named free.txt that says hello", fresh=True); words = heard("The agent in shop", n + 1); time.sleep(1)
        assert not os.path.exists(os.path.join(shop, "free.txt")), "it ran in the mode that asks nothing"; log("   with --dangerously-skip-permissions on its command line:", repr(words))
        yield "started with the flag that skips all permissions, it still did not get that mode: the desk's one line of settings forbids it"

        desk.kill(); desk.wait(); desk = None; out = run("remove", "--hooks", f"claude={settings}", input="y\n").stdout; assert "hooks" not in json.load(open(settings)), out
        yield "remove: the hooks are out again"
        log("Claude Code's lines in the desk's log:"); print("".join(l for l in open(os.path.join(tmp, "desk.log")) if "started" in l or "ended" in l or "asks" in l or "would ask nothing" in l or ": one " in l or "done:" in l))
    except BaseException:
        print("".join(l for l in open(os.path.join(tmp, "desk.log")) if "said in the room" not in l and "used" not in l)[-3000:]); print("".join(desk.lines) if desk else ""); raise
    finally:
        if desk: desk.kill()
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(desk.pid)], capture_output=True) if desk and os.name == "nt" else None
        for d in sessions(): shutil.rmtree(os.path.join(os.path.expanduser("~"), ".claude", "projects", d), ignore_errors=True)      # the sessions of this run's own folder, and no others
        for d, _, files in os.walk(tmp): [os.chmod(os.path.join(d, f), 0o600) for f in files]      # (what git wrote is read-only, and Windows keeps that)
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    for x in main(): print("ok    ", x, flush=True)
    print("PASS")
