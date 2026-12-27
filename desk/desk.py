#!/usr/bin/env python3
"""desk: your coding agents and the Echo in the room.

    agent --asks, is done-->  desk  --"say"-->  the speaker         (the speaker is an MCP server: Echo Direct's "Other programs")
    agent <--allow, a task--  desk  <--tools--  the speaker's AI    (desk is an MCP server: a "Connection" there)

    python desk.py setup      finds the Echo, writes the hooks into your coding tool's settings after asking, and runs
    python desk.py            runs
    python desk.py work DIR   lets a voice hand tasks to the agent of that project (off until then); "work off" ends it
    python desk.py remove     takes the hooks out again

The speaker knows no coding tool, and desk knows of the speaker only its tool "say".  A coding tool is one entry in TOOLS.

A voice has no name on it.  So nothing is allowed and no task starts without the number that the speaker said aloud a moment before:
it is made anew each time and no AI is ever given it, so neither a text that an AI read nor a TV in the next room has it.  What a voice may allow is the
user's own short list (voice_may_allow), matched against the whole command.  A task goes only to a project the user listed, said back
first, and the agent then runs with the user's own permission settings: desk passes nothing that widens them, and forbids the mode that
asks nothing.  What an agent wrote never goes to the speaker's AI: the speaker reads a sentence or two of it aloud itself.

Many agents work at once.  So the room hears of a project, which is a repository with its worktrees, and not of each agent: one question
at a time, and "done" once, when nothing has worked there for a short while.

Python 3.8 or later, nothing to install.  docs/wiki/Coding-agents.md"""
import argparse, json, os, re, secrets, select, shutil, signal, socket, subprocess, sys, threading, time, urllib.request
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HOME = os.path.join(os.path.expanduser("~"), ".echo-desk")
DEFAULTS = {"port": 28940, "wait_s": 90, "lock_s": 600, "away_after_s": 60, "settle_s": 30, "silent_s": 1800, "work": False, "projects": {}, "read_back": True, "tools": {},
            "voice_may_allow": ["npm test", "npm run (test|lint|build)", "pytest", "make( test| check)?", "cargo (test|build|check)", "git (status|diff|log)"]}
CONF = {}
lock = threading.Lock()
waiting, finished, runs, sessions, heard = {}, {}, {}, {}, {}      # waiting: by the number of each.  finished: how each project's agent ended last, the newest last.  runs, sessions, heard: by project
working, rested, at_screen, asked = {}, {}, set(), []                # working: the sessions that work or pause, by (project, session): when each was last heard of, and where it writes.  rested: by project, who finished
                                                                    # since "done" was said there, and when the project was last heard of.  at_screen: (project, session, agent) that the room was told of, and
                                                                    # that wait at a screen.  asked: the questions for the room, the one that is said and those behind it
room = threading.Lock()                                             # one question in the room at a time
state = {"wrong": 0, "locked": 0, "last": None, "nobody": 0}        # wrong numbers in a row; until when a voice may allow nothing; whose words were kept last; when a question last went unanswered


def log(*words): sys.stderr.write(" ".join([time.strftime("%H:%M:%S"), "desk:", *map(str, words)]) + "\n"); sys.stderr.flush()


def load(path):
    CONF.clear(); CONF.update(json.loads(json.dumps(DEFAULTS)), file=path); CONF.update(json.load(open(path, encoding="utf-8")))
    for name, p in list(CONF["projects"].items()):
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 _.-]{0,39}", name): sys.exit(f"desk: a project's name is letters and digits, at most 40: {name!r}")
        CONF["projects"][name] = {"tool": "claude", **(p if isinstance(p, dict) else {"path": p})}
        if CONF["projects"][name]["tool"] not in TOOLS: sys.exit(f"desk: {name}: no such tool, there are {', '.join(TOOLS)}")


def save(conf, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(os.open(path + ".new", os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf-8") as f: json.dump(conf, f, indent=2); f.write("\n")
    os.replace(path + ".new", path)


# ---------------------------------------------------------------- the coding tools
#
# One entry each, and nothing else knows which tool it is:
#   name     as people call it, for setup's own words
#   program  what is started for a task; "tools": {"<tool>": {"command": [...]}} in desk.json names another
#   hooks    its settings file with the hooks, and the handler that sends an event to the desk
#   read     its hook message as ("asks", kind, command), ("works",), ("pauses",): its turn is over and it goes on by itself, ("done", its last words),
#            ("ends",): it works no longer and did not finish, or None; the rest is read the same way for all (cwd, session_id, agent_id, transcript_path)
#   lacks    the events of EVENTS that it does not have
#   answer   allow or deny in its form; no decision: {} and the tool asks at its screen, as without us
#   argv     its documented way without a screen: a new session, or one that goes on.  The task comes on standard input, never on the command line
#   line     one line of what it prints then: the session, the mode, its last words, whether it failed, how often it was refused
#   widest   why a task may not start as its settings are, or None

def hook_read(j):
    """Claude Code's hooks (code.claude.com/docs/en/hooks) and Codex's (developers.openai.com/codex/hooks): the same names and fields"""
    event = j.get("hook_event_name")
    if event == "UserPromptSubmit": return ("works",)
    if event == "Stop":                                     # "paused waiting for background work to wake it back up" (Stop input, Claude Code): a subagent or a command in the background, a time that is set
        return ("pauses",) if j.get("background_tasks") or j.get("session_crons") else ("done", j.get("last_assistant_message") or "")
    if event in ("Interrupt", "StopFailure", "SessionEnd"): return ("ends",)
    if event != "PermissionRequest": return None
    tool, given = j.get("tool_name"), j.get("tool_input")
    kind = "command" if tool in ("Bash", "PowerShell") else "edit" if tool in ("Edit", "Write", "NotebookEdit", "apply_patch") else "other"
    return "asks", kind, str(given.get("command") or "") if kind == "command" and isinstance(given, dict) else ""


def hook_answer(decision):                                  # never "always", never another mode: updatedPermissions is not ours to write
    if not decision: return {}
    return {"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": {"behavior": decision, **({"message": "Denied by voice, in the room."} if decision == "deny" else {})}}}


def claude_line(j, run):
    """claude -p --output-format stream-json (code.claude.com/docs/en/headless)"""
    if j.get("type") == "system" and j.get("subtype") == "init": run["session"], run["mode"] = j.get("session_id"), j.get("permissionMode")
    if j.get("type") == "result": run["said"], run["error"], run["refused"] = j.get("result") or "", bool(j.get("is_error")), len(j.get("permission_denials") or [])


def claude_argv(session):
    """Its settings as they are, but for one line that only takes away (permissions.disableBypassPermissionsMode "works from any scope", code.claude.com/docs/en/permissions)"""
    narrow = os.path.join(os.path.dirname(CONF["file"]), "never-bypass.json")
    with open(narrow, "w") as f: json.dump({"permissions": {"disableBypassPermissionsMode": "disable"}}, f)
    return ["-p", "--output-format", "stream-json", "--verbose", "--settings", narrow] + (["--resume", session] if session else [])


def codex_line(j, run):
    """codex exec --json (developers.openai.com/codex/noninteractive)"""
    if j.get("type") == "thread.started": run["session"] = j.get("thread_id")
    if j.get("type") == "item.completed" and (j.get("item") or {}).get("type") == "agent_message": run["said"] = j["item"].get("text") or ""
    if j.get("type") in ("turn.failed", "error"): run["error"] = True


def codex_widest():
    """Codex has no setting that only forbids, so a config that takes the sandbox away is refused here"""
    try: conf = open(os.path.join(os.environ.get("CODEX_HOME") or os.path.expanduser("~/.codex"), "config.toml"), encoding="utf-8").read()
    except OSError: return None
    return "its settings take the sandbox away (danger-full-access)" if re.search(r"(?m)^[^#\n]*danger-full-access", conf) else None


TOOLS = {
    "claude": {"name": "Claude Code", "program": "claude", "read": hook_read, "answer": hook_answer, "argv": claude_argv, "line": claude_line, "widest": lambda: None,
               "hooks": lambda: os.path.join(os.environ.get("CLAUDE_CONFIG_DIR") or os.path.expanduser("~/.claude"), "settings.json"),
               "handler": lambda seconds: {"type": "http", "url": f"http://127.0.0.1:{CONF['port']}/hook/claude/{CONF['hook_key']}", "timeout": seconds},
               "ours": lambda h: re.match(r"http://127\.0\.0\.1:\d+/hook/claude/", str(h.get("url", ""))), "then": ""},
    "codex": {"name": "Codex", "program": "codex", "read": hook_read, "answer": hook_answer, "line": codex_line, "widest": codex_widest,
              "argv": lambda session: ["exec", "--json"] + (["resume", session] if session else []) + ["-"],
              "hooks": lambda: os.path.join(os.environ.get("CODEX_HOME") or os.path.expanduser("~/.codex"), "hooks.json"),
              "handler": lambda seconds: {"type": "command", "command": f'"{sys.executable}" "{os.path.abspath(__file__)}" -c "{CONF["file"]}" hook codex', "timeout": seconds},
              "ours": lambda h: str(h.get("command", "")).endswith(" hook codex"), "lacks": ("StopFailure",), "then": "Codex runs a new hook only once you trust it: open /hooks there."},
}
EVENTS = {"PermissionRequest": lambda: CONF["wait_s"] + 30, "UserPromptSubmit": lambda: 5, "Stop": lambda: 10, "StopFailure": lambda: 5, "Interrupt": lambda: 3, "SessionEnd": lambda: 3}      # (seconds the tool waits for us)


def program(tool):
    """What starts it.  On Windows a tool is often a .cmd, which only its whole path starts"""
    given = CONF["tools"].get(tool, {}).get("command")
    return list(given) if given else [shutil.which(TOOLS[tool]["program"]) or TOOLS[tool]["program"]]


# ---------------------------------------------------------------- the room

def say(message):
    """True: the speaker took it.  False: it is off, cannot be reached, or on do not disturb, and then nobody is asked by voice"""
    s = CONF["speaker"]; body = {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": "say", "arguments": {"message": message[:300]}}}
    try:
        with urllib.request.urlopen(urllib.request.Request(s["url"], json.dumps(body).encode(), {"Authorization": "Bearer " + s["token"], "Content-Type": "application/json"}), timeout=5) as r: out = json.load(r)["result"]
        why = out["content"][0]["text"] if out["isError"] else ""
    except (OSError, KeyError, ValueError) as e: why = repr(e)
    log("the speaker did not say it:", why) if why else log("said in the room")
    return not why


def away():
    """Nobody at the keyboard?  Only then the room is asked for an agent at the screen.  Where the computer cannot tell (Linux): always"""
    least = CONF["away_after_s"]
    try:
        if least is None: return True
        if os.name == "nt":
            import ctypes
            class Last(ctypes.Structure): _fields_ = [("size", ctypes.c_uint), ("tick", ctypes.c_uint)]
            last = Last(ctypes.sizeof(Last), 0); ctypes.windll.user32.GetLastInputInfo(ctypes.byref(last))
            return ((ctypes.windll.kernel32.GetTickCount() - last.tick) & 0xFFFFFFFF) / 1000 >= least
        if sys.platform == "darwin": return int(re.search(r'"HIDIdleTime" = (\d+)', subprocess.run(["ioreg", "-c", "IOHIDSystem"], capture_output=True, text=True, timeout=3).stdout).group(1)) / 1e9 >= least
    except Exception: pass
    return True


SECRET = re.compile(r"(?i)-----BEGIN|\b(sk|pk|rk|ghp|gho|ghs|ghu|github_pat|xox[abprs]|glpat|hf|npm|echo|desk)[-_][a-z0-9_-]{8,}|\b(akia|aiza|ya29\.|eyJ)[\w-]{10,}|[\w+/-]{28,}|\b[0-9a-f]{20,}\b"
                    r"|\b(pass(word|phrase|code)|secret|token|credential|api[ _-]?key|private key)s?\b")
PATH = re.compile(r"(?<![\w.])(?:[A-Za-z]:[\\/]|~[\\/]|\.{0,2}[\\/])[^\s,;:)]+|[\w.-]+(?:[\\/][\w.-]+){2,}|[\w.-]+[\\/][\w-]+\.\w+")


def for_the_ear(written, room=220):
    """A sentence or two of what an agent WROTE, for a voice: "a file" for a path, "some code" for code, and a sentence that looks like code or has
    something like a secret in it is left out whole"""
    t = re.sub(r"(?s)```.*?(```|$)", "\n", written); t = re.sub(r"(?m)^\s*\|.*$", "", t)
    t = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", t); t = re.sub(r"\bhttps?://\S+", "a link", t)
    t = re.sub(r"`([^`\n]*)`", lambda m: "a file" if PATH.fullmatch(m.group(1)) else m.group(1) if re.fullmatch(r"[A-Za-z][\w .-]{0,40}", m.group(1)) else "some code", t)
    t = re.sub(r"(?m)^\s*#.*$", "", t); t = re.sub(r"(?m)^\s*([-*+>]|\d+[.)])\s+", "", t); t = re.sub(r"\*\*|__|(?<!\w)[*_]|[*_](?!\w)", "", t)
    kept, more = [], False
    for s in re.split(r"(?<=[.!?])\s+|\n+", t):
        s = PATH.sub("a file", " ".join(s.split()))
        if not re.search(r"[^\W\d_]{2}", s): continue
        more = True
        if SECRET.search(s) or re.search(r"[{}\[\]<>|=$\\^~`]", s): continue
        if len(kept) == 2 or sum(map(len, kept)) + len(s) > room:
            if not kept: kept.append(s[:room].rsplit(" ", 1)[0] + " ...")
            break
        kept.append(s if s[-1] in ".!?" else s.rstrip(":") + "."); more = False
    return " ".join(kept) + (" There is more on your screen." if kept and more else "")


def keep(project, written):
    """What the agent in PROJECT wrote last, as it may be said; the text itself is not kept, and never logged"""
    if CONF["read_back"]: heard[project] = for_the_ear(written); state["last"] = project


def plain(folder): return str(folder).replace("\\", "/").rstrip("/").casefold()


def root_of(folder, known={}):
    """The repository that FOLDER is in, and for a worktree the repository it belongs to: agents in the worktrees of one project are that project's.  Else the folder"""
    if folder not in known:
        d = known[folder] = folder
        while os.path.isabs(d):
            git = os.path.join(d, ".git")
            try:
                if os.path.isfile(git):
                    of = re.match(r"gitdir: (.+?)[\\/]\.git[\\/]worktrees[\\/]", open(git, encoding="utf-8", errors="replace").read(1000)); d = os.path.normpath(os.path.join(d, of.group(1))) if of else d
                if os.path.exists(git): known[folder] = d; break
            except OSError: break
            if os.path.dirname(d) == d: break
            d = os.path.dirname(d)
    return known[folder]


def project_of(cwd):
    """The name that is said for a folder: the user's own for a listed project, else its repository's, letters and digits only"""
    root = root_of(cwd)
    for name, p in CONF["projects"].items():
        if any(x == plain(p["path"]) or x.startswith(plain(p["path"]) + "/") for x in (plain(cwd), plain(root))): return name
    return re.sub(r"[^A-Za-z0-9 _.-]", "", os.path.basename(root.replace("\\", "/").rstrip("/")))[:40] or "a project"


def locked(): return time.time() < state["locked"]


def gone(sock):
    """The one who asked hung up: answered at the screen, or stopped"""
    try: return bool(select.select([sock], [], [], 0)[0]) and sock.recv(1, socket.MSG_PEEK) == b""
    except OSError: return True


def number_for(w):
    with lock:
        n = next(n for n in iter(lambda: 10 + secrets.randbelow(90), None) if n not in waiting); waiting[n] = w
    return n


def asks(project, kind, command, by_voice_only, sock, who):
    """An agent wants something.  "allow", "deny", or None: nobody answered in the room, and the tool does what it does without us.
    BY_VOICE_ONLY: it was started by voice and has no screen, so what a voice may not allow is refused by the tool itself, quietly.
    The room hears one question at a time, the same one of several agents of a project once, and none after one that nobody answered"""
    command = command.strip(); by_voice = kind == "command" and not locked() and any(re.fullmatch(p, command) for p in CONF["voice_may_allow"])
    wants = f"run {command}" if by_voice else {"command": "run a command", "edit": "change a file"}.get(kind, "use a tool")      # only what is on the list is said word for word
    log(f"asks: {project}, {kind}, a voice may {'allow' if by_voice else 'not allow'} it")
    with lock: at_screen.discard(who)                       # (what it waited for before is answered: it asks anew)
    if not by_voice_only and not away(): return None
    if not by_voice:
        with lock: first = not by_voice_only and not any(x[0] == project for x in at_screen); by_voice_only or at_screen.add(who)
        if first: say(f"The agent in {project} wants to {wants}. That waits at your screen.")      # once: while that waits, the others of the project add nothing to it
        return None
    with lock:
        w = next((x for x in asked if (x["project"], x["wants"]) == (project, wants)), None); mine = not w
        if mine: w = {"kind": "asks", "project": project, "who": who[:2], "wants": wants, "since": time.time(), "until": time.time() + CONF["wait_s"], "answered": threading.Event(), "decision": None}; asked.append(w)
    if not mine:                                            # the same question waits already: its answer is this one's too
        while not w["answered"].wait(0.5) and not gone(sock): pass
        return w["decision"]
    number = None
    try:
        with room:
            if time.time() < w["until"] - CONF["wait_s"] / 3 and state["nobody"] < w["since"] and not locked() and not gone(sock):      # (nobody answered the one before: nobody is there)
                number = number_for(w)
                if say(f"The agent in {project} wants to {wants}. Say: allow {number}, or deny."):
                    while not w["answered"].wait(0.5) and time.time() < w["until"] and not gone(sock): pass
                    if not w["answered"].is_set() and not gone(sock):
                        with lock: state["nobody"] = time.time(); by_voice_only or at_screen.add(who)
    finally:
        with lock: waiting.pop(number, None); asked.remove(w)
        w["answered"].set()
    log(f"answer for {project}: {w['decision'] or 'none, left to the screen'}")
    return w["decision"]


def ended(project, how, n=1):
    """(lock held)"""
    finished.pop(project, None); finished[project] = f"The {'agent' if n == 1 else str(n) + ' agents'} in {project} {how} at {time.strftime('%H:%M')}."
    for old in list(finished)[:-5]: del finished[old]


def told(project, tool, session, cwd, what, writes):
    """What a session at a screen told of itself: it works, pauses, is done, or ended.  (lock held)"""
    kind = what[0]; busy = kind not in ("done", "ends"); own = CONF["projects"].get(project)
    if kind != "asks": log(f"{project}: one {kind}"); [at_screen.discard(x) for x in list(at_screen) if x[:2] == (project, session)]
    if busy: working[project, session] = {"at": time.time(), "writes": writes}; rested.get(project, {"who": set()})["who"].discard(session)
    else: working.pop((project, session), None)
    if kind == "done": keep(project, what[1]); rested.setdefault(project, {"who": set()})["who"].add(session)
    if project in rested: rested[project]["at"] = time.time()
    if own and session and plain(cwd) == plain(own["path"]):     # the one that a task by voice goes on in: the last that finished in the project's own folder, while it rests
        if kind == "done": sessions[project] = {"id": session, "tool": tool, "idle": True}
        elif busy and sessions.get(project, {}).get("id") == session: sessions[project]["idle"] = False


def written(path):
    try: return os.path.getmtime(os.path.expanduser(path))
    except (OSError, TypeError, ValueError): return 0


def settle():
    """ "Done" is said of a project, not of each agent: once nothing has worked there for a short while, in one sentence for all that finished.
    One that pauses until its subagents report is not done, and one of which nothing was heard and that wrote nothing for long holds nobody up"""
    while True:
        time.sleep(0.5); now = time.time(); due = []
        with lock:
            for k, a in list(working.items()):
                if now - a["at"] > CONF["silent_s"] and now - written(a["writes"]) > CONF["silent_s"]: del working[k]; [at_screen.discard(x) for x in list(at_screen) if x[:2] == k]; log(f"{k[0]}: one is silent for long")
            for p, r in list(rested.items()):
                if now - r["at"] < CONF["settle_s"] or any(k[0] == p for k in working): continue
                del rested[p]; n = len(r["who"])
                if n: ended(p, "finished", n); due.append(f"The agent in {p} is done." if n == 1 else f"The {n} agents in {p} are done.")
        if due: log(f"done: {len(due)} project(s)"); away() and say(" ".join(due))


# ---------------------------------------------------------------- work by voice

def start(project, task, session):
    """The agent of PROJECT gets TASK, in its own way without a screen.  Why not, or None"""
    p = CONF["projects"][project]; tool = TOOLS[p["tool"]]; why = tool["widest"]()
    if why: return why
    try:
        proc = subprocess.Popen(program(p["tool"]) + tool["argv"](session), cwd=p["path"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, encoding="utf-8", errors="replace",
                                **({"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP} if os.name == "nt" else {"start_new_session": True}))
    except OSError as e: log(f"could not start the agent in {project}: {e}"); return "its program could not be started on the computer"
    run = runs[project] = {"project": project, "tool": p["tool"], "proc": proc, "session": session, "since": time.strftime("%H:%M"), "said": "", "error": False, "refused": 0, "stopped": False}
    sessions[project] = {"id": session, "tool": p["tool"], "idle": False}
    try: proc.stdin.write(task); proc.stdin.close()
    except OSError: pass
    threading.Thread(target=follow, args=(run,), daemon=True).start(); log(f"started: {project}, {'going on in its session' if session else 'a new session'}")


def follow(run):
    tool = TOOLS[run["tool"]]
    for line in run["proc"].stdout:
        try: j = json.loads(line)
        except ValueError: continue
        if isinstance(j, dict): tool["line"](j, run)
        if run.get("mode") == "bypassPermissions" and not run["error"]: log(f"{run['project']}: it would ask nothing, so it is ended"); run["error"] = True; halt(run)
    code = run["proc"].wait(); project = run["project"]; bad = run["error"] or code != 0
    with lock:
        if runs.get(project) is run: del runs[project]
        sessions[project] = {"id": run["session"], "tool": run["tool"], "idle": True}; keep(project, run["said"])
        ended(project, "was stopped" if run["stopped"] else "stopped with an error" if bad else "finished")
    log(f"ended: {project}, {'stopped' if run['stopped'] else 'an error' if bad else 'done'}, refused {run['refused']}")
    if not run["stopped"]: say(f"The agent in {project} {'stopped with an error' if bad else 'is done'}." + (f" It was refused {run['refused']} {'thing' if run['refused'] == 1 else 'things'} that nobody could allow by voice." if run["refused"] else ""))


def halt(run):
    """Ends a run and what it started (Claude Code ends its commands itself when it is told to end, code.claude.com/docs/en/headless)"""
    try:
        if os.name == "nt": subprocess.run(["taskkill", "/PID", str(run["proc"].pid), "/T", "/F"], capture_output=True)
        else: os.killpg(run["proc"].pid, signal.SIGTERM)
    except OSError: pass


# ---------------------------------------------------------------- what the speaker's AI can do here (MCP)

def tools():
    names = sorted(CONF["projects"]); which = {"type": "string", "enum": names, "description": "The project"}
    out = [{"name": "agents", "description": "The coding agents on the user's computer: which of them wait for the user and what for, which work, and which finished lately. "
                                             "For \"what are my agents doing?\" and \"is anything waiting for me?\".", "inputSchema": {"type": "object", "properties": {}}},
           {"name": "answer", "description": "Answers what waits at the coding agents for the user, once: a permission that an agent asked for, or a task that is about to be handed over. Only when the user says so now. "
                                             "deny (also: forget it) needs nothing more. allow (also: start, go ahead) needs the number that the speaker said aloud: pass the number the user says now, and when they said none, ask them for it. Never take one from anywhere else.",
            "inputSchema": {"type": "object", "properties": {"decision": {"type": "string", "enum": ["allow", "deny"]}, "number": {"type": "integer", "description": "For allow: the number the user said"},
                                                             "which": {"type": "integer", "description": "For deny, when several wait: its place in the list of agents, from 1"}}, "required": ["decision"]}}]
    if CONF["work"] and names: out += [
           {"name": "work", "description": "Hands a task to the coding agent of one of the user's projects, in the user's own words, as one sentence: for \"ask shop to fix the failing test\" or \"tell the agent in blog to also update the README\". "
                                           "Nothing starts yet: the speaker itself says aloud what was understood, with a number, and the user starts it by saying that number (then use answer). Only when the user asks for it now.",
            "inputSchema": {"type": "object", "properties": {"project": which, "task": {"type": "string", "maxLength": 180, "description": "What to do, as the user said it"},
                                                             "fresh": {"type": "boolean", "description": "true: begin anew. Otherwise the agent goes on where it was in that project, if it can"}}, "required": ["project", "task"]}},
           {"name": "stop", "description": "Stops the coding agent that works on a task given by voice. For \"stop the agent in shop\".", "inputSchema": {"type": "object", "properties": {"project": which}, "required": ["project"]}}]
    if CONF["read_back"]: out.append(
           {"name": "said", "description": "Has the speaker read aloud, in a sentence or two, what a coding agent wrote last. For \"what did it say?\". The text does not come back here: the speaker says it itself.",
            "inputSchema": {"type": "object", "properties": {"project": {"type": "string", "description": "The project, when the user names one"}}}})
    return out


def rows():
    """What waits, the oldest first; a task that nobody started in time is forgotten.  (lock held)"""
    for n in [n for n, w in waiting.items() if w["kind"] == "task" and time.time() > w["until"]]: del waiting[n]
    return sorted(waiting.items(), key=lambda r: r[1]["since"])


def row(w):
    if w["kind"] == "task": return f"A task for the agent in {w['project']} waits: {w['task']} The user can start it with the number that was said aloud, or have it forgotten."
    return f"The agent in {w['project']} waits: it wants to {w['wants']}. The user can allow it with the number that was said aloud, or deny it."


def named(names, said):
    """The one of NAMES that was SAID, whatever its capitals"""
    return next((n for n in names if n.casefold() == str(said).casefold()), None)


def call(name, a):
    """What the AI is told, and whether that is an error.  Every word of it is ours or the user's own: nothing an agent wrote goes through here"""
    if name == "agents":
        with lock:
            lines = [f"{i + 1}. {row(w)}" for i, (_, w) in enumerate(rows())]
            lines += [f"The agent in {p} works on a task given by voice, since {r['since']}." for p, r in runs.items()]
            busy = [k[0] for k in working if k not in [w.get("who") for w in waiting.values()]]
            lines += [f"The agent in {p} works." if busy.count(p) == 1 else f"{busy.count(p)} agents work in {p}." for p in dict.fromkeys(busy)]
            return "\n".join(lines + [f + (" The user can ask what it said." if heard.get(p) else "") for p, f in finished.items() if p not in runs and p not in busy]) or "No agent waits or works, and none finished lately.", False
    if name == "answer" and a.get("decision") in ("allow", "deny"): return answer(a)
    if name == "work" and CONF["work"]: return work(a)
    if name == "stop" and CONF["work"]:
        with lock: run = runs.get(named(runs, a.get("project")))
        if not run: return "No agent works there on a task given by voice. One at the screen is stopped at the screen.", True
        run["stopped"] = True; halt(run); return f"Stopped: the agent in {run['project']}.", False
    if name == "said" and CONF["read_back"]:
        with lock: p = named(heard, a.get("project") or state["last"]); words = heard.get(p)
        if p is None: return "No agent has finished anything here yet." if not a.get("project") else "Nothing is known of an agent there. There are: " + (", ".join(heard) or "none"), True
        if not say(f"The agent in {p} said: {words}" if words else f"The agent in {p} wrote nothing that I read aloud. It is on your screen."): return "The speaker cannot say it now: it is on do not disturb, or off.", True
        return "The speaker reads it aloud itself now. Add nothing.", False
    return "No such tool, or no decision.", True


def answer(a):
    with lock:
        waits = rows()
        if not waits: return "Nothing waits for an answer.", True
        if a["decision"] == "deny":
            which = a.get("which") if len(waits) > 1 else 1
            if not isinstance(which, int) or not 1 <= which <= len(waits): return "Several wait. Ask the user which one, and pass its place as which:\n" + "\n".join(f"{i + 1}. {w['project']}: {w.get('wants') or 'a task'}" for i, (_, w) in enumerate(waits)), True
            number, w = waits[which - 1]
            if w["kind"] == "task": del waiting[number]; return f"Forgotten: the task for the agent in {w['project']}.", False
        else:
            if locked(): return "Wrong numbers were said three times: for a while nothing can be allowed or started by voice.", True
            number = a.get("number"); w = waiting.get(number) if isinstance(number, int) else None
            if not w:
                state["wrong"] += 1
                if state["wrong"] < 3: return "That is not the number that was said aloud. Ask the user for the number they heard.", True
                state["wrong"], state["locked"] = 0, time.time() + CONF["lock_s"]
                for n, x in waits:                          # three wrong numbers: all that waits is the screen's, and nothing new is asked by voice for a while
                    if x["kind"] == "task": del waiting[n]
                    else: x["answered"].set()
                return "That was the third wrong number: for a while nothing can be allowed or started by voice. What waited is left to the screen.", True
            state["wrong"] = 0
            if w["kind"] == "task":
                del waiting[number]
                if w["project"] in runs: return f"The agent in {w['project']} works already.", True
                why = start(w["project"], w["task"], w["session"])
                return (f"Not started: {why}.", True) if why else (f"Started: the agent in {w['project']}. The speaker says when it is done.", False)
        w["decision"] = a["decision"]; w["answered"].set()
        return f"{'Allowed, this once' if a['decision'] == 'allow' else 'Denied'}: the agent in {w['project']}, to {w['wants']}.", False


def work(a):
    """A task is said back with a number, and waits for it"""
    project = named(CONF["projects"], a.get("project")); task = " ".join(str(a.get("task") or "").split())
    if not project: return "No such project. The user listed: " + ", ".join(sorted(CONF["projects"])), True
    if not 3 <= len(task) <= 180 or not task.isprintable(): return "A task is one plain sentence of at most 180 letters. Ask the user to say it shorter.", True
    if locked(): return "Wrong numbers were said three times: for a while nothing can be allowed or started by voice.", True
    with lock:
        if project in runs: return f"The agent in {project} works already. The user can wait until it is done, or have it stopped.", True
        s = sessions.get(project); session = s["id"] if s and s["idle"] and s["id"] and s["tool"] == CONF["projects"][project]["tool"] and not a.get("fresh") else None
        for n in [n for n, w in waiting.items() if w["kind"] == "task" and w["project"] == project]: del waiting[n]
    w = {"kind": "task", "project": project, "task": task, "session": session, "since": time.time(), "until": time.time() + CONF["wait_s"]}; number = number_for(w)
    log(f"a task for {project}: {len(task)} letters, said back")
    if say(f"For {'the' if session else 'a new'} agent in {project}, I understood: {task}{'' if task[-1] in '.!?' else '.'} Say: start {number}, or forget it."):
        return "The speaker itself now says aloud what it understood, and a number. Nothing has started. When the user says the number, use answer with allow and that number. Do not repeat the task, and do not guess a number.", False
    with lock: waiting.pop(number, None)
    return "The speaker cannot say it back now: it is on do not disturb, or off. So nothing can be started by voice.", True


def mcp(m):
    method, p = m.get("method"), m.get("params") or {}
    if "id" not in m: return 202, None
    if method == "initialize": r = {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}}, "serverInfo": {"name": "desk", "version": "1"}}
    elif method == "tools/list": r = {"tools": tools()}; state["read"] = True
    elif method == "tools/call": text, bad = call(p.get("name"), p.get("arguments") or {}); log(f"the speaker's AI used {p.get('name')}"); r = {"content": [{"type": "text", "text": text}], "isError": bad}
    elif method == "ping": r = {}
    else: return 200, {"jsonrpc": "2.0", "id": m["id"], "error": {"code": -32601, "message": "Method not found"}}
    return 200, {"jsonrpc": "2.0", "id": m["id"], "result": r}


class Desk(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"; timeout = 120            # (a connection that says nothing for so long)
    def log_message(self, *a): pass

    def give(self, code, out):
        out = b"" if out is None else json.dumps(out).encode()
        self.send_response(code); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)

    def refuse(self, code): self.close_connection = True; self.give(code, {})      # (what it sent is not read)

    def do_POST(self):
        """Who it is comes first: of a stranger nothing is read but the head"""
        _, _, tool, key = (self.path.split("/") + [""] * 4)[:4]      # the agents, from this computer only: /hook/<tool>/<key>
        if "Origin" in self.headers: return self.refuse(403)         # a web page in a browser is nobody we know
        if self.path == "/mcp":                             # the speaker, from the home network: by its token, and from its address
            if not secrets.compare_digest(self.headers.get("Authorization", "").encode(), ("Bearer " + CONF["token"]).encode()): return self.refuse(401)
            if CONF["from"] not in ("*", self.client_address[0]): log(f"refused: {self.client_address[0]} has the token and is not the speaker ({CONF['from']})"); return self.refuse(403)
        elif not self.path.startswith("/hook/") or tool not in TOOLS or self.client_address[0] != "127.0.0.1" or not secrets.compare_digest(key.encode(), CONF["hook_key"].encode()): return self.refuse(404)
        try: j = json.loads(self.rfile.read(max(0, int(self.headers.get("Content-Length") or 0))) or b"{}")
        except ValueError: return self.refuse(400)
        if not isinstance(j, dict): return self.give(403, {})
        if self.path == "/mcp": return self.give(*mcp(j))
        what = TOOLS[tool]["read"](j); cwd = str(j.get("cwd") or ""); project = project_of(cwd); session = str(j.get("session_id") or "")
        if not re.fullmatch(r"\w[\w-]{0,99}", session): session = None      # (it is an argument of a program later)
        with lock:
            run = runs.get(project)                         # one that we started tells of its end itself.  Its own prompt may be heard of here before its first line is read: that is its session
            if run and not run["session"] and what == ("works",) and plain(cwd) == plain(CONF["projects"][project]["path"]): run["session"] = session
            ours = bool(run and session and run["session"] == session)
            if what and not ours: told(project, tool, session, cwd, what, j.get("transcript_path"))
        if what and what[0] == "asks": return self.give(200, TOOLS[tool]["answer"](asks(project, what[1], what[2], ours, self.connection, (project, session, str(j.get("agent_id") or "")))))
        self.give(200, {})


def serve():
    host = re.sub(r"^\w+://|[:/].*$", "", CONF["speaker"]["url"])
    try: CONF.setdefault("from", socket.gethostbyname(host))
    except OSError: sys.exit(f"desk: I cannot find the Echo by its name, {host}. Run setup again, or put its address into {CONF['file']}")
    server = ThreadingHTTPServer((CONF.get("listen", "0.0.0.0"), CONF["port"]), Desk); server.daemon_threads = True; server.handle_error = lambda *a: None      # (a tool that hangs up is no news)
    threading.Thread(target=server.serve_forever, daemon=True).start(); threading.Thread(target=settle, daemon=True).start()
    log(f"listening on {CONF['port']}: the agents of {', '.join(TOOLS)} from this computer, the speaker from {CONF['from']}; work by voice: {', '.join(CONF['projects']) if CONF['work'] and CONF['projects'] else 'off'}")
    return server


def forever():
    try:
        while True: time.sleep(3600)
    except KeyboardInterrupt: pass
    finally:
        for run in list(runs.values()): run["stopped"] = True; halt(run)      # what was started by voice does not go on without the desk


# ---------------------------------------------------------------- setup

def hooked(settings, tool, on):
    """SETTINGS of a coding tool without the desk's hooks, and with them when ON; the lines that are the desk's"""
    t = TOOLS[tool]; hooks = dict(settings.get("hooks") or {}); lines = []
    for event in list(hooks):
        groups = [{**g, "hooks": [h for h in g.get("hooks", []) if not t["ours"](h)]} if isinstance(g, dict) else g for g in hooks[event]]
        hooks[event] = [g for g in groups if not isinstance(g, dict) or g["hooks"]]
        if not hooks[event]: del hooks[event]
    for event, seconds in ((e, s) for e, s in EVENTS.items() if on and e not in t.get("lacks", ())):
        group = {"hooks": [t["handler"](seconds())]}; hooks[event] = hooks.get(event, []) + [group]; lines.append(f'    "{event}": {json.dumps(group)}')
    out = {**settings, "hooks": hooks}
    if not hooks: del out["hooks"]
    return out, lines


def rewrite(tool, path, on, ask):
    """The desk's hooks into the settings file at PATH, or out of it: shown first, and a copy of the file as it was is kept beside it"""
    name = TOOLS[tool]["name"]
    try: old = json.load(open(path, encoding="utf-8")) if os.path.exists(path) else {}
    except ValueError: print(f"  {name}: {path} is not valid JSON, so I leave it alone."); return False
    new, lines = hooked(old, tool, on)
    if new == old: print(f"  {name}: {'the hooks are there already' if on else 'no hooks of the desk'} in {path}"); return on
    if on: print(f"  {name}: these lines would be added to \"hooks\" in {path}\n" + "\n".join(lines))
    else: print(f"  {name}: the desk's hooks would be taken out of {path}")
    if os.path.exists(path): print(f"  A copy of the file as it is now: {path}.before-desk")
    if not ask(f"  Change the file? [y/N] ").strip().lower().startswith("y"): print("  Left as it is."); return False
    if os.path.exists(path): shutil.copyfile(path, path + ".before-desk")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".new", "w", encoding="utf-8") as f: json.dump(new, f, indent=2); f.write("\n")
    os.replace(path + ".new", path); print(f"  Written. {TOOLS[tool]['then'] if on else ''}"); return True


def find_echos():
    """The Echos on this network: (address, name).  Each address of the computer's own network is asked for the page's greeting, which needs no login"""
    net = os.environ.get("DESK_NET")                        # another network to look in, for the tests
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        try: net or s.connect(("192.0.2.1", 9)); net = net or s.getsockname()[0].rsplit(".", 1)[0]      # (sends nothing: it only tells which of our addresses leads out)
        except OSError: return []
    def hello(i):
        try:
            with urllib.request.urlopen(f"http://{net}.{i}:28931/api/hello", timeout=0.7) as r: j = json.load(r)
            return f"{net}.{i}", " ".join(str(j.get(k) or "") for k in ("note", "name") if j.get(k)) if "pub" in j else None
        except (OSError, ValueError, AttributeError): return None
    with ThreadPoolExecutor(64) as pool: return [e for e in pool.map(hello, range(1, 255)) if e and e[1]]


def speaker_takes(url, token):
    """Whether the Echo's door for programs is open for TOKEN: "" or why not"""
    try: urllib.request.urlopen(urllib.request.Request(url, b'{"jsonrpc":"2.0","id":1,"method":"ping"}', {"Authorization": "Bearer " + token, "Content-Type": "application/json"}), timeout=5).read(); return ""
    except urllib.error.HTTPError as e: return {404: "Other programs is not switched on there yet", 401: "it does not take this token"}.get(e.code, f"it answers {e.code}")
    except OSError as e: return f"I cannot reach it ({e})"


def setup(args, ask=input):
    path = args.config; old = json.load(open(path, encoding="utf-8")) if os.path.exists(path) else {}
    print("1. The Echo")
    at = args.echo
    if not at:
        print("  Looking for it on this network...", flush=True); found = find_echos()
        for i, (a, name) in enumerate(found): print(f"  {i + 1}. {name} at {a}")
        at = found[0][0] if len(found) == 1 else found[int(ask("  Which one? ") or 1) - 1][0] if found else ask("  I found none. Its address (as in the address of its settings page): ").strip()
    at = re.sub(r"^\w+://|/.*$", "", at); at = at if ":" in at else at + ":28931"; url = f"http://{at}/mcp"
    print(f"  Open its page: http://{at}/#/ai\n  Switch 1 of 2: AI > Other programs > Switch on...  Copy the token: it starts with echo_")
    token = (old.get("speaker") or {}).get("token") if (old.get("speaker") or {}).get("url") == url else None
    while not token or speaker_takes(url, token):
        if token: print(f"  Not yet: {speaker_takes(url, token)}.")
        token = ask("  Paste the token here: ").strip()
    print("  The Echo takes it.")
    conf = {"port": DEFAULTS["port"], "token": "desk_" + secrets.token_hex(16), "hook_key": secrets.token_hex(16), **old, "speaker": {"url": url, "token": token}}
    for k in ("wait_s", "away_after_s", "voice_may_allow", "read_back", "work", "projects"): conf.setdefault(k, DEFAULTS[k])
    save(conf, path); load(path); print(f"  Its settings, and the list of what a voice may allow: {path}")
    print("2. Your coding tools")
    files = dict(h.split("=", 1) for h in args.hooks) or {t: TOOLS[t]["hooks"]() for t in TOOLS if shutil.which(TOOLS[t]["program"])}
    if not files: print("  I found none of " + ", ".join(t["name"] for t in TOOLS.values()) + ". Install one and run this again.")
    for tool, file in files.items(): rewrite(tool, file, True, ask)
    serve()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s: s.connect((at.split(":")[0], 9)); mine = s.getsockname()[0]
    print(f"3. The Echo, once more\n  Switch 2 of 2: AI > Connections > Add another service...\n    Title:    Agents\n    Address:  http://{mine}:{CONF['port']}/mcp\n    Token:    {CONF['token']}")
    print("  I wait until the Echo has connected (it is there already: press Test at it). If your computer asks whether Python may be reached from the network: allow it for private networks.", flush=True)
    until = time.time() + args.wait
    while not state.get("read") and time.time() < until: time.sleep(0.2)
    print("  The Echo has the desk's tools." if state.get("read") else "  It did not connect yet. The desk runs on: add it when you like, and press Test there.")
    words = "Your coding agents can reach you here now. Ask me what they are doing."
    print(f"4. The Echo says: {words}" if say(words) else "4. The Echo did not say its sentence: is do not disturb on?")
    print(f"\nThe desk runs. Leave this window open; next time: python {os.path.basename(__file__)}\nTo hand over tasks by voice: python {os.path.basename(__file__)} work <the project's folder>", flush=True)


def remove(args, ask=input):
    for tool in TOOLS:
        file = dict(h.split("=", 1) for h in args.hooks).get(tool) or TOOLS[tool]["hooks"]()
        if os.path.exists(file): rewrite(tool, file, False, ask)
    print(f"On the Echo: remove the connection, and switch Other programs off if nothing else uses it.\nThe desk's own settings stay in {args.config}; delete the file to forget its tokens.")


def work_setting(args):
    """Which projects a voice may hand tasks to: folders are added and it is on; "off" switches it off; nothing shows it"""
    conf = json.load(open(args.config, encoding="utf-8"))
    for folder in args.what:
        if folder == "off": conf["work"] = False; continue
        folder = os.path.realpath(folder); name = re.sub(r"[^A-Za-z0-9 _.-]", "", os.path.basename(folder))[:40]
        if not os.path.isdir(folder) or not name: sys.exit(f"desk: {folder} is no folder with a name I can say")
        conf.setdefault("projects", {})[name] = {"path": folder, "tool": args.tool}; conf["work"] = True
    if args.what: save(conf, args.config); print("Start the desk again, and press Test at the connection on the Echo's page, so that it reads the tools anew.")
    print(f"Work by voice is {'on' if conf.get('work') and conf.get('projects') else 'off'}." + "".join(f"\n  {n}: {p['path'] if isinstance(p, dict) else p}" for n, p in (conf.get("projects") or {}).items()))


def hook(tool):
    """For a tool whose hooks are commands: its message goes to the desk, and the desk's answer back.  No desk: no answer, and the tool goes on as without us"""
    try:
        r = urllib.request.Request(f"http://127.0.0.1:{CONF['port']}/hook/{tool}/{CONF['hook_key']}", sys.stdin.buffer.read(), {"Content-Type": "application/json"})
        print(urllib.request.urlopen(r, timeout=CONF["wait_s"] + 20).read().decode())
    except (OSError, ValueError): print("{}")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="Your coding agents and the Echo in the room. docs/wiki/Coding-agents.md")
    ap.add_argument("-c", "--config", default=os.path.join(HOME, "desk.json"), help="the desk's settings (default: %(default)s)")
    ap.add_argument("command", nargs="?", default="run", choices=["run", "setup", "remove", "work", "hook"])
    ap.add_argument("what", nargs="*", help="work: the folders of projects, or off. hook: the tool")
    ap.add_argument("--echo", help="setup: the Echo's address, if you know it")
    ap.add_argument("--hooks", action="append", default=[], metavar="TOOL=FILE", help="setup, remove: another settings file for a tool's hooks, such as one project's")
    ap.add_argument("--tool", default="claude", choices=list(TOOLS), help="work: whose agent works there (default: %(default)s)")
    ap.add_argument("--wait", type=int, default=600, help=argparse.SUPPRESS)
    args = ap.parse_intermixed_args(); args.config = os.path.abspath(args.config)
    if args.command == "setup": setup(args); forever()
    elif args.command == "remove": remove(args)
    elif not os.path.exists(args.config): sys.exit(f"desk: no settings yet. Run: python {os.path.basename(__file__)} setup")
    elif args.command == "work": work_setting(args)
    else:
        load(args.config)
        if args.command == "hook": hook(args.what[0])
        else: serve(); forever()
