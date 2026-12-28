#!/usr/bin/env python3
"""desk/desk.py with OpenCode itself, in real windows: it asks, a voice allows and denies, it is answered at the screen, a message reaches it, it is done,
two windows at once, --auto, and no desk at all.

Real: desk.py, connected by its own `connect` and running in the background, and OpenCode with its terminal windows (in tmux).  Pretend: the Echo (the few
lines of tests/desk_real_setup.py), its AI (this script uses the desk's tools as that AI would) and OpenCode's AI (Model, below): so it costs nothing and needs no login.

    python tests/desk_real_opencode.py [path to opencode]        Linux or macOS; Python, tmux and OpenCode 2; about a minute

Everything is in a temp folder that is the home folder for all of it: nothing of yours is read or changed."""
import json, os, re, shutil, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from desk_real_setup import Echo, NAME, log, until

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); DESK_PY = os.path.join(ROOT, "desk", "desk.py")
ECHO, DESK, MODEL = 27481, 27482, 27483
said = Echo.said


class Model(BaseHTTPRequestHandler):
    """In the place of OpenCode's AI (chat completions, streamed).  The last user's words say what it does: "run: X" the command X, "ask me" a question with two choices, "write" a file, "fail" the limit; "slowly" takes a while"""
    got = []                                                # the last message of each request that has tools
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def sends(self, status, kind, out): out = out.encode(); self.send_response(status); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
    def do_GET(self): self.sends(200, "application/json", '{"object": "list", "data": []}')
    def do_POST(self):
        j = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); tools = [t["function"]["name"] for t in j.get("tools", [])]
        text = lambda m: m["content"] if isinstance(m["content"], str) else " ".join(c.get("text", "") for c in m["content"] or []); last = j["messages"][-1]; words = text(last); call = None; say = "All good, the work is finished."
        if not tools: return self.reply("A title", None)    # (it names the session)
        Model.got.append((last["role"], words))
        if last["role"] == "user" and "fail" in words: return self.sends(400, "application/json", '{"error": {"message": "No.", "type": "authentication_error"}}')
        if last["role"] == "user" and "slowly" in words: time.sleep(5)
        if last["role"] == "user" and "While you worked" not in words:
            shell = next(t for t in ("shell", "bash") if t in tools)
            if "run: " in words: call = shell, {"command": words.split("run: ")[1].split("\n")[0].strip(), **({"description": "It runs."} if shell == "bash" else {})}
            elif "send one" in words: call = "subagent", {"agent": "general", "description": "Another one", "prompt": "run: " + words.split("send one to ")[1]}
            elif "ask me" in words: call = "question", {"questions": [{"question": "Which database?", "header": "Database", "options": [{"label": "Postgres", "description": "big"}, {"label": "SQLite", "description": "small"}]}]}
            elif "write" in words: call = "write", {next(k for k in ("path", "filePath") if k in next(t for t in j["tools"] if t["function"]["name"] == "write")["function"]["parameters"]["properties"]): os.path.join(Model.folder, "note.txt"), "content": "hello"}
        self.reply(say, call)
    def reply(self, say, call):
        delta = {"role": "assistant", "content": say} if not call else {"role": "assistant", "tool_calls": [{"index": 0, "id": f"call_{time.time_ns()}", "type": "function", "function": {"name": call[0], "arguments": json.dumps(call[1])}}]}
        chunk = lambda delta, end, **more: "data: " + json.dumps({"id": "x", "object": "chat.completion.chunk", "model": "m", "choices": [{"index": 0, "delta": delta, "finish_reason": end}], **more}) + "\n\n"
        self.sends(200, "text/event-stream", chunk(delta, None) + chunk({}, "tool_calls" if call else "stop", usage={"prompt_tokens": 1, "completion_tokens": 1, "total_tokens": 2}) + "data: [DONE]\n\n")


def main():
    opencode = os.path.abspath(sys.argv[1]) if sys.argv[1:] else shutil.which("opencode"); assert opencode and shutil.which("tmux"), "OpenCode or tmux is not installed"
    tmp = os.path.realpath(tempfile.mkdtemp(prefix="desk-opencode-")); at = lambda *p: os.path.join(tmp, *p); conf = at("desk", "desk.json"); plugin = at(".config", "opencode", "plugins", "echo-desk.js"); shop, blog = at("shop"), at("blog"); Model.folder = shop
    for d in "bin", "desk", os.path.join(".config", "opencode"), os.path.join("shop", ".git"), os.path.join("blog", ".git"): os.makedirs(at(d))
    os.symlink(opencode, at("bin", "opencode")); json.dump({"port": DESK}, open(conf, "w"))
    open(at("shop", "Makefile"), "w").write("test:\n\t@echo ran >> ran.txt\n")
    env = {k: v for k, v in os.environ.items() if not re.match(r"OPENCODE|XDG_|DBUS_|TMUX|CLAUDE|CODEX|WSL_", k)}; env.update(HOME=tmp, PATH=os.pathsep.join([at("bin"), "/usr/bin", "/bin"]), DESK_NAME=NAME, PYTHONUNBUFFERED="1", TERM="xterm-256color", OPENCODE_DISABLE_AUTOUPDATE="1", SHELL="/bin/bash")
    version = subprocess.run([opencode, "--version"], env=env, capture_output=True, text=True).stdout.strip(); log("OpenCode", version)
    ask_first = [{"action": "shell", "resource": "*", "effect": "ask"}, {"action": "edit", "resource": "*", "effect": "ask"}]
    settings = lambda **more: json.dump({"$schema": "https://opencode.ai/config.json", "autoupdate": False, "model": "stand/m", "permissions": ask_first,
                                         "providers": {"stand": {"name": "Stand-in", "package": "@opencode/ai/providers/openai-compatible", "settings": {"baseURL": f"http://127.0.0.1:{MODEL}/v1", "apiKey": "none"}, "models": {"m": {"name": "M"}}}}, **more}, open(at(".config", "opencode", "opencode.json"), "w"))
    settings()
    for port, handler in (ECHO, Echo), (MODEL, Model): s = ThreadingHTTPServer(("127.0.0.1", port), handler); s.daemon_threads = True; threading.Thread(target=s.serve_forever, daemon=True).start()
    run = lambda *a, **k: subprocess.run([sys.executable, DESK_PY, "-c", conf, *a], env=env, cwd=tmp, capture_output=True, text=True, timeout=90, **k)
    desk_log = lambda: open(at("desk", "desk.log"), encoding="utf-8", errors="replace").read()
    tmux = lambda *a: subprocess.run(["tmux", "-L", NAME, "-f", "/dev/null", *a], env=env, capture_output=True, text=True).stdout
    screen = lambda w: tmux("capture-pane", "-p", "-t", w)
    def tool(name, **args):
        out = Echo.ask(next(iter(Echo.keys)), "tools/call", {"name": name, "arguments": args}); log(f"   the AI uses {name}{args or ''} and is told:", repr(out["content"][0]["text"])); return out["content"][0]["text"]
    heard = lambda what, since, timeout=20: until(lambda: [s for s in said[since:] if what in s], f"the speaker saying {what!r}; it said {said[since:]}", timeout)[-1]
    allows = lambda words, **more: tool("answer", decision="allow", number=int(re.search(r"(?:allow|start|take) (\d+)", words).group(1)), **more)
    def window(w, folder, *args):
        """A terminal window with OpenCode in FOLDER"""
        tmux("new-session", "-d", "-s", w, "-x", "150", "-y", "45", "-c", folder, opencode, *args); until(lambda: "Stand-in" in screen(w), f"the window {w}: {screen(w)}", 30); time.sleep(1)
    def types(w, words): n = len(said); tmux("send-keys", "-t", w, "-l", words); time.sleep(0.4); tmux("send-keys", "-t", w, "Enter"); log(f"   typed in {w}: {words}"); return n
    ran = lambda: open(at("shop", "ran.txt")).read().count("ran") if os.path.exists(at("shop", "ran.txt")) else 0
    asks_there = lambda w: until(lambda: re.search(r"(?i)allow once", screen(w)), f"the question in {w}: {screen(w)}")
    try:
        Echo.code = "echo_" + "c" * 32; r = run("connect", f"127.0.0.1:{ECHO}", Echo.code, input="y\n"); assert "Connected." in r.stdout and f"OpenCode: this file is added, and it loads that by itself: {plugin}" in r.stdout and "Claude" not in r.stdout and os.path.exists(plugin), r.stdout + r.stderr
        c = json.load(open(conf)); c.update(away_after_s=None, settle_s=1, wait_s=15, voice_may_choose=True, voice_may_allow=["make( test)?"], projects={"shop": shop, "blog": blog, "free": at("free")}, work=True); json.dump(c, open(conf, "w")); until(lambda: "the settings were read anew" in desk_log(), "the desk reading its settings")
        assert c["agents_key"] not in open(plugin).read()
        yield "connect: OpenCode is found, one file is shown and added, and no key stands in it"

        window("one", shop); n = types("one", "run: make test"); q = heard("wants to run make test", n); assert q.startswith("The agent in shop wants to run make test. Say: allow ") and not ran(), q
        assert "shop waits" in tool("agents") or "The agent in shop waits" in tool("agents"); assert allows(q).startswith("Allowed, this once"); assert heard("done", n) == "The agent in shop is done." and ran() == 1
        n = len(said); tool("said"); assert heard("said:", n) == "The agent in shop said: All good, the work is finished."
        yield "it asks: the number that was said allows it, once; it runs; it is done, and its last words are read aloud"
        n = types("one", "run: make test"); heard("wants to run make test", n); tool("answer", decision="deny"); until(lambda: Model.got[-1][0] == "tool" and "Denied by voice" in Model.got[-1][1], f"the denial at its AI: {Model.got[-1]}"); heard("is done", n); assert ran() == 1
        yield "deny: it does not run, and the agent is told so"
        n = types("one", "run: make test"); q = heard("wants to run make test", n); asks_there("one"); tmux("send-keys", "-t", "one", "Enter"); until(lambda: ran() == 2, "the command that was allowed at the screen"); time.sleep(1); assert "Nothing waits" in allows(q); heard("is done", n); assert ran() == 2
        yield "answered at the screen: the question in the room is over, and its number allows nothing any more"

        for command in "make test > out.txt", "make test && make", "FOO=1 make test", "make test $(touch bad.txt)": n = types("one", "run: " + command); assert heard("wants to", n) == "The agent in shop wants to run a command. That waits at your screen.", said[n:]; asks_there("one"); tmux("send-keys", "-t", "one", "Escape"); until(lambda: "works" not in (tool("agents")) and "waits" not in tool("agents"), "its end"); time.sleep(1.5)
        assert ran() == 2 and not os.path.exists(at("shop", "bad.txt"))
        n = types("one", "write it"); assert heard("wants to", n).startswith("The agent in shop wants to change a file. That waits"); asks_there("one"); tmux("send-keys", "-t", "one", "Escape"); time.sleep(1.5)
        yield "a command that is more than the one on the list, and a file, wait at the screen: a voice cannot allow them"
        n = types("one", "ask me"); q = heard("Which database", n); m = re.search(r"For SQLite: take (\d+)", q); assert m, q; tool("answer", decision="allow", number=int(m.group(1))); until(lambda: Model.got[-1][0] == "tool" and "SQLite" in Model.got[-1][1], f"the choice at its AI: {Model.got[-1]}"); heard("is done", n)
        yield "its question window: the choice whose number was said is the one it gets"

        n = types("one", "slowly now"); until(lambda: "works" in tool("agents"), "that it works"); tool("work", project="shop", task="also update the README"); q = heard("When the agent in shop stops, it gets: also update the README", n); assert "gets it when it stops" in allows(q)
        until(lambda: Model.got[-1][0] == "user" and "said this aloud in the room" in Model.got[-1][1] and "also update the README" in Model.got[-1][1], f"the message at its AI: {Model.got[-1]}"); heard("is done", n)
        yield "a message given while it works reaches it when it stops, and it goes on with that"
        n = types("one", "send one to make test"); q = heard("wants to run make test", n); time.sleep(1.5); assert not [s for s in said[n:] if "done" in s], said[n:]; allows(q); until(lambda: ran() == 3, "the command of its subagent"); heard("is done", n); time.sleep(2); assert len(said) == n + 2, said[n:]
        yield "its subagent asks and is allowed, and the project is done once, when both are"
        n = types("one", "fail please"); log("   ", heard("stopped", n, 40))
        yield "its AI refuses: the room hears that it stopped"

        window("two", shop); window("three", blog); n = types("two", "run: make test"); q = heard("wants to run make test", n); n2 = types("three", "run: make"); time.sleep(2); assert len([s for s in said[n:] if "wants to" in s]) == 1, said[n:]
        allows(q); q = heard("The agent in blog wants to run make", n2); allows(q); until(lambda: ran() == 4, "the command of the second window"); heard("The agent in blog is done", n); heard("The agent in shop is done", n); time.sleep(2); assert ran() == 4 and len([s for s in said[n:] if "wants to" in s]) == 2 and len([s for s in said[n:] if "done" in s]) <= 2, said[n:]
        yield "three windows, two of them in one project: each question is said once, one after the other, and each answer is for the one that asked"

        window("auto", blog, "--auto"); n = types("auto", "slowly now"); until(lambda: "The agent in blog works" in tool("agents"), "that it works"); assert "it has asked nobody yet" in tool("work", project="blog", task="also update the README"); heard("done", n)
        n = types("auto", "run: make"); assert heard("done", n) == "The agent in blog is done." and not [s for s in said[n:] if "wants" in s], said[n:]
        types("auto", "slowly now"); until(lambda: "The agent in blog works" in tool("agents"), "that it works"); assert "it has asked nobody yet" in tool("work", project="blog", task="also update the README")
        os.makedirs(at("free", ".git")); os.mkdir(at("free", ".opencode")); json.dump({"permissions": [{"action": "shell", "resource": "*", "effect": "allow"}]}, open(at("free", ".opencode", "opencode.json"), "w")); window("free", at("free")); types("free", "slowly now")
        until(lambda: "The agent in free works" in tool("agents"), "that it works"); assert "it does everything without asking" in tool("work", project="free", task="also update the README"); heard("The agent in free is done", n)
        yield "started with --auto it asks nobody, and nothing is asked in the room; nor does a voice tell anything to one that runs all commands without asking"

        run_ = lambda: (lambda t: (subprocess.run([opencode, "run", "hello"], cwd=blog, env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=40).stdout.count("the work is finished"), time.time() - t))(time.time())
        pid = subprocess.run(["pgrep", "-f", f"{conf} run$"], capture_output=True, text=True).stdout.split(); assert pid, "the desk's process"; [os.kill(int(p), 9) for p in pid]; time.sleep(0.5)
        n = types("two", "run: make test"); asks_there("two"); time.sleep(1); assert re.search(r"(?i)allow once", screen("two")); tmux("send-keys", "-t", "two", "Enter"); until(lambda: ran() == 5, "the command, allowed at the screen without a desk"); assert not said[n:]
        times = [run_() for _ in range(3)]; os.rename(plugin, plugin + ".off"); time.sleep(1.5); without = [run_() for _ in range(3)]; os.rename(plugin + ".off", plugin); log(f"   `opencode run hello`: {min(times)[1]:.2f} s with the plugin and no desk, {min(without)[1]:.2f} s without the plugin")
        assert min(times)[1] < min(without)[1] + 0.3 and all(ok for ok, _ in times + without), (times, without)
        yield "the desk does not run: OpenCode asks at its screen as without it, and is not slower"
        out = run("remove", input="y\n").stdout; assert not os.path.exists(plugin) and f"OpenCode: this file is deleted: {plugin}" in out and os.listdir(os.path.dirname(plugin)) == [], out
        yield "remove: the file is gone, and nothing is left beside it"
    except BaseException:
        print(desk_log()[-2500:] if os.path.exists(at("desk", "desk.log")) else ""); [print(f"--- {w}\n{screen(w)}") for w in tmux("list-sessions", "-F", "#S").split()]; print(said[-12:], Model.got[-3:]); raise
    finally:
        tmux("kill-server"); subprocess.run([opencode, "service", "stop"], env=env, stdin=subprocess.DEVNULL, capture_output=True, timeout=30); subprocess.run(["pkill", "-f", tmp]); time.sleep(0.5); shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    for x in main(): print("ok    ", x, flush=True)
    print("PASS")
