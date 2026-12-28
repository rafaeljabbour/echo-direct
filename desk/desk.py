#!/usr/bin/env python3
"""desk: your coding agents and the Echo in the room.

    agent --asks, is done-->  desk  --"say"-->  the speaker         (the speaker is an MCP server: Echo Direct's "Other programs")
    agent <--allow, a task--  desk  <--tools--  the speaker's AI    (desk has MCP tools: a "Connection" there)
    agent --desk say, ask-->  desk  ... and the words of whoever answers come back as what `desk ask` prints

The desk goes to the speaker, never the speaker to the desk: it waits there for what the AI asks of it, half a minute at a time.  So this computer
listens for nobody but itself, and no firewall is in the way.

The Echo's page gives one line to paste (AI > Coding agents).  It fetches this file and runs `connect`, which shows what it adds to your
coding tool's settings, asks once, and does the rest: the desk and the Echo share a key from then on, and the desk runs without a window
and starts with the computer.  After that, with `desk` in ~/.echo-desk:

    desk say "..."  for an agent: the Echo says it.  0: said
    desk ask "..." [choice ...]     for an agent: the Echo asks it, and the answer's words are printed.  0: answered.  The other codes: OUTCOMES
    desk work DIR   lets a voice hand tasks to the agent of that project (off until then); "work off" ends it.  Asks once whether such a task may
                    work there without asking, too, in a terminal window only; --auto-mode asks again
    desk remove     takes all of it off this computer again

It keeps itself at the version of the Echo, which says with its answers which release it is and the checksum of that release's desk.py: renew.

The speaker knows no coding tool, and desk knows of the speaker only its tool "say".  A coding tool is one entry in TOOLS.

A voice has no name on it.  So nothing is allowed and no task starts without the number that the speaker said aloud a moment before:
it is made anew each time and no AI is ever given it, so neither a text that an AI read nor a TV in the next room has it.  What a voice may allow is the
user's own short list (voice_may_allow), matched against the whole command.  A task goes only to a project the user listed, said back
first, and the agent then runs with the user's own permission settings.  Desk passes one thing that widens them, only for a project where
the user said yes to it: the tool's own mode that works without asking and has a check of its own (TOOLS, auto).  The mode that asks and checks nothing is forbidden.  Where an agent works there already, the task is that one's, when it stops: no second one is started beside it by itself (work).
What an agent wrote never goes to the speaker's AI: the speaker reads a sentence or two of it aloud itself.  The answer to
`desk ask` needs no number, for it is words to that agent and nothing else: it never touches what waits to be allowed or started (reply_to).
A choice in the coding tool's own question window does need one: the agent takes it for its user's own (asks, voice_may_choose).

The desk does what the speaker's answers say, so each answer has to prove that the speaker sent it: `post`.  The key for that is made of
the code in the pasted line and is never sent; whoever stands at the speaker's address in another network gets nothing to use.

Many agents work at once.  So the room hears of a project, which is the folder of a repository, with its worktrees (Project), and not of each agent: one question
at a time, and "done" once, when nothing has worked there for a short while.

Python 3.8 or later, nothing to install.  docs/wiki/Coding-agents.md"""
import hashlib, hmac, json, os, socket, sys


# ---------------------------------------------------------------- the desk's door on this computer, from outside
#
# The coding tool starts this file for each event and waits for it.  So what that needs stands here, before the rest is even loaded: `hook` takes a
# tenth of a second on Windows this way, and a quarter with all of it.

def sum_of(data): return hashlib.sha256(data).hexdigest()


def proof(key, *parts):
    """Who knows KEY made this of PARTS: the same sum as the Echo's (src/hassmic/direct_serve.c), 32 hex digits"""
    return hashlib.blake2b(b"\n".join(p if isinstance(p, bytes) else str(p).encode() for p in parts), key=key, digest_size=16).hexdigest()


def through(conf, tool, body, timeout):
    """BODY to the desk whose settings are CONF, and its answer.  OSError, ValueError, KeyError: no desk, or something else has its port, and then
    nothing of what that says is used.

    The key they share is never sent.  The desk proves first that it is the desk, and only then hears what this is about; each side's proof is made with
    a number that the other one has just made up, and the answer's with what was asked and what is answered, so nothing recorded is worth anything.
    And the desk says at which port it is: another program there cannot hand the desk's proof on from the port that it has now, and read along"""
    key = conf["agents_key"].encode(); mine = os.urandom(16).hex(); is_not = OSError("what has the desk's port is not the desk")
    with socket.create_connection(("127.0.0.1", conf["port"]), 0.3) as s, s.makefile("rb") as f:      # (its own computer answers at once, or, on Windows, says only after two seconds that nobody is there)
        s.settimeout(5); s.sendall(f"desk 1 {mine}\n".encode()); its, sign = f.readline(200).split()
        if not hmac.compare_digest(sign, proof(key, "hassmic desk here 1", conf["port"], mine, its).encode()): raise is_not
        s.sendall(f"{tool} {len(body)} {sum_of(body)} {proof(key, 'hassmic desk ask 1', mine, its, tool, len(body), sum_of(body))}\n".encode() + body); s.settimeout(timeout)
        sign, out = f.readline(200).strip(), f.read()
        if not hmac.compare_digest(sign, proof(key, "hassmic desk answer 1", mine, its, sum_of(body), out).encode()): raise is_not
    return out


def hook(tool, settings):
    """A coding tool's hook: its message goes to the desk, and the desk's answer back.  No desk, or not ours: no answer, and the tool goes on as without us"""
    try:
        with open(settings, encoding="utf-8") as f: conf = json.load(f)
        out = through(conf, tool, sys.stdin.buffer.read(), conf.get("wait_s", 90) + 20)
    except (OSError, ValueError, KeyError): out = b"{}"
    sys.stdout.buffer.write(out + b"\n")


if __name__ == "__main__" and sys.argv[1:2] == ["-c"] and sys.argv[3:4] == ["hook"]: hook(sys.argv[4], sys.argv[2]); sys.exit()

import argparse, collections, contextlib, copy, datetime, http.client, re, secrets, select, shutil, signal, socketserver, subprocess, threading, time, unicodedata, urllib.error, urllib.request

HOME = os.path.join(os.path.expanduser("~"), ".echo-desk")
WAIT_S = 30                                                 # how long the Echo keeps one that waits (src/hassmic/direct_held.c)
NAME = os.environ.get("DESK_NAME", "echo-desk")             # what starts it with the computer is called so (the tests have a name of their own)
QUIET = {"creationflags": 0x08000000} if os.name == "nt" else {}      # CREATE_NO_WINDOW: the desk has no window, and what it starts opens none
DEFAULTS = {"port": 28940, "wait_s": 90, "lock_s": 600, "away_after_s": 60, "settle_s": 30, "silent_s": 1800, "quiet_s": 600, "keep_s": 1800, "named_s": 43200, "look_s": 60, "work": False, "projects": {}, "news": [], "hooks": {}, "read_back": True, "tools": {},
            "voice_may_choose": False, "say_what_was_done": False,
            "voice_may_allow": ["npm test", "npm run (test|lint|build)", "pytest", "make( test| check)?", "cargo (test|build|check)", "git (status|diff|log)"]}
CONF = {}
lock = threading.Lock()
asked = []                                                  # the questions for the room, the one that is said and those behind it.  All else is kept with its project and its session: Project, Session
used = []                                                   # the numbers that were said last (numbers_for)
counting = threading.Lock(); echo = {"start": "-", "count": 0}       # what goes with each request to the Echo: post
room = threading.Lock()                                             # one question in the room at a time
telling = threading.Lock()                                          # one word of what is so now on its way to the Echo at a time: tell_now
state = {"wrong": 0, "locked": 0, "locks": 0, "last": None, "nobody": 0, "told": None, "question": None, "doing": 0, "lately": 0, "server": None, "renews": True, "tried": None, "later": 0, "apart": 300, "old": False, "unsaid": None, "over": 0, "shown": None, "now": {}, "tell": 0, "woke": 0}      # wrong numbers in a row; until when a voice may allow nothing, and how often that came since a right number; whose words were kept last; when a question last went unanswered; the tools the Echo was told of; the agent's question that the room has now; doing, lately: under_way; server: the door for the agents; renews, tried, later, apart: renew; old: Desk.handle; unsaid: not_given; over: until when a "deny" may mean a question that nobody answered by voice and that is over; now, shown, tell: what waits and works, what the Echo was told of it last, and before when it is not tried again (glance, tell_now); woke: when this computer last did, as far as ahead saw it


def log(*words): sys.stderr.write(" ".join([time.strftime("%H:%M:%S"), "desk:", *map(str, words)]) + "\n"); sys.stderr.flush()


ME = os.path.abspath(__file__)
with open(ME, "rb") as f: RUNS = sum_of(f.read())            # which desk this is


def load(path):
    """The settings, all at once: the desk reads them anew while it runs"""
    new = {**json.loads(json.dumps(DEFAULTS)), "file": path, **json.load(open(path, encoding="utf-8"))}; its, own = {}, {}
    for name, p in new["projects"].items():                 # (in the file by name, as people write it; here by the folder: Project)
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 _.-]{0,79}", name): sys.exit(f"desk: a project's name is letters and digits, at most 80: {name!r}")
        p = {"tool": next(iter(TOOLS)), **(p if isinstance(p, dict) else {"path": p})}; project = Project.of(p["path"])
        if p["tool"] not in TOOLS: sys.exit(f"desk: {name}: no such tool, there are {', '.join(TOOLS)}")
        if project not in its: its[project] = p; own[project] = None if letters(name) in map(letters, project.names()) else name
    new["projects"] = its; new["news"] = {whom(e): e for e in wishes(new)}; CONF.update(new)
    for project in list(Project.known.values()): project.own = own.get(project)
    for k in [k for k in CONF if k not in new]: del CONF[k]


def private(path):
    """PATH anew, to be written: nobody else can read it, from its first moment"""
    try: os.remove(path)
    except FileNotFoundError: pass
    return open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", encoding="utf-8")


def save(conf, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with private(path + ".new") as f: json.dump(conf, f, indent=2); f.write("\n")
    until = time.time() + 5
    while True:
        try: return os.replace(path + ".new", path)
        except PermissionError:                             # (Windows: while somebody reads the file, such as a hook)
            if os.name != "nt" or time.time() > until: raise
            time.sleep(0.01)


@contextlib.contextmanager
def changed(path):
    """The settings as they are now, to be changed: written when that is done, unless it went wrong.  One at a time, whichever program it is, so nobody's change is
    lost: the system itself lets go of the lock when its holder ends"""
    with open(os.open(path + ".lock", os.O_RDWR | os.O_CREAT, 0o600), "r+") as f:      # (who can open it can hold it)
        if os.name == "nt":
            import msvcrt
            while True:
                try: f.seek(0); msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1); break
                except OSError: time.sleep(0.01)
        else:
            import fcntl
            fcntl.flock(f, fcntl.LOCK_EX)
        try:
            with open(path, encoding="utf-8") as g: conf = json.load(g)
            yield conf
            save(conf, path)
        finally:
            if os.name == "nt": f.seek(0); msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)


# ---------------------------------------------------------------- the coding tools
#
# One entry each, and nothing else knows which tool it is:
#   name     as people call it, for setup's own words
#   program  what is started for a task; "tools": {"<tool>": {"command": [...]}} in desk.json names another
#   install  how its events come to the desk: which file that stands in, and how it is put in there and taken out (Handlers, OwnFile)
#   read     its message, as what it tells and whose it is.  What: ("asks", kind, command, and for a "question" the one with its choices, or None when it is no such one), ("works",),
#            and with its prompt where one begins a turn, ("pauses",): its turn is over and its own agents bring it the next one, ("done", its last words, one of
#            LEFT or None, the prompts it has set a time for), ("ends", and why when its user did not end it, and when its limit ends where that is why and it says so): it works no longer and did not finish, or None;
#            Whose: "cwd"; "session"; "agent", where it is one that the session started; "writes", the file that grows while it works; "unasked", why no words may be handed to it, as it may do all without asking (UNASKED), or None
#   answer   allow, deny or the place of a choice, in its form; no decision: {} and the tool asks at its screen, as without us
#   more     what its hook answers when its turn is over, so that it goes on with these words instead of stopping
#   argv     where a voice can start it with a task (then also line and edits): its documented way without a screen: a new session, or one that goes on.  The task comes on standard input, never on the command line
#   line     one line of what it prints then: that it has begun, the session, whether it is in the mode of "auto", whether it would ask nothing ("unasked"), its last words, whether it failed, how often it was refused
#   auto     where it has a mode that works without asking and is checked by the tool itself: what starts a task in it, new or going on, and what its user has to know before
#            saying yes to that for a project ("auto_mode" there)
#   widest   why a task may not start as its settings are, or None
#   now      its own list of its sessions, where it has one: what the program is started with for it, and how one session of it is read: a state of STATES, and what is
#            waited for.  Without one, what the hooks told has to do (sessions_now)
#   left     where it has an official way to say how much of its plan's limits is left: what the program is started with for that, and how a line of what it prints is
#            read: None, or a list of (which limit, percent used, when it starts anew or None); and where its user sees that
#   edits    how its user lets it change files in a project (a folder) without being asked, to be told, never written by us
#   needs    why the desk cannot go with the one that is on this computer, or None; without it any will do
#   chooses  whether the question window it has of its own comes to the desk, so that a voice could answer there
#   then     what its user has to do once it is installed, or nothing

STOPPED = {"rate_limit": "its limit is reached", "billing_error": "there is no credit left, or a problem with the billing", "authentication_failed": "it has to sign in again", "oauth_org_not_allowed": "it has to sign in again",
           "account_on_hold": "its account is on hold", "cloud_credential_error": "it has to sign in again", "server_error": "its AI service has a fault", "model_not_found": "its AI model was not found"}      # StopFailure's "error"
RESETS = re.compile(r"You've hit your [\w' ]{1,40}limit · (?:your \w+ limit )?resets (?:(Mon|Tue|Wed|Thu|Fri|Sat|Sun) )?(1[0-2]|[1-9])(?::([0-5]\d))?(am|pm)(?: ·.*|\n.*)?", re.S)      # (code.claude.com/docs/en/errors, "You've hit your session limit")


def back_at(shown):
    """Until when, if the sentence that Claude Code SHOWS at a limit is one of those that say it: a day and a time, made anew here, and nothing else of it.  A date or anything unknown: nothing.
    And that as a moment, by this computer's clock: the next one, or one that was a few minutes ago"""
    m = RESETS.fullmatch(shown.strip()); day, hour, minute, half = m.groups() if m else [None] * 4
    if not m: return "", None
    late = datetime.datetime.now() - datetime.timedelta(minutes=5); day = day and time.strptime(day, "%a"); at = late.replace(hour=int(hour) % 12 + 12 * (half == "pm"), minute=int(minute or 0), second=0, microsecond=0)
    if day: at += datetime.timedelta((day.tm_wday - at.weekday()) % 7)
    at = late + (at - late) % datetime.timedelta(7 if day else 1)
    return f" until {time.strftime('%A', day) + ', ' if day else ''}{hour}{':' + minute if minute and minute != '00' else ''} {half.upper()}", at.timestamp()


PAUSES = "subagent", "workflow", "cloud session"            # what of Stop's "background_tasks" is the agent's own work, done by others.  All else there can run for days: a server, a watcher, an idle teammate


UNASKED = "it does everything without asking"


def hook_read(j):
    """Claude Code's hooks (code.claude.com/docs/en/hooks) and Codex's (developers.openai.com/codex/hooks): the same names and fields"""
    return hook_event(j), {"cwd": j.get("cwd"), "session": j.get("session_id"), "agent": j.get("agent_id"), "writes": j.get("transcript_path"), "unasked": UNASKED if j.get("permission_mode") == "bypassPermissions" else None}


def hook_event(j):
    event = j.get("hook_event_name")
    if event == "UserPromptSubmit": return "works", str(j.get("prompt") or "")      # (also "a session-scoped scheduled task firing, including a /loop iteration")
    if event == "Stop":                                     # (Stop input, Claude Code: what still runs, and the times that are set)
        runs_, times = ([x if isinstance(x, dict) else {} for x in j.get(k) or []] for k in ("background_tasks", "session_crons"))
        return ("pauses",) if any(x.get("type") in PAUSES for x in runs_) else ("done", j.get("last_assistant_message") or "", "runs" if runs_ else "time" if times else None, [str(x.get("prompt") or "") for x in times])
    if event == "StopFailure":
        until, at = back_at(str(j.get("last_assistant_message"))) if j.get("error") == "rate_limit" else ("", None); return "ends", STOPPED.get(str(j.get("error")), "there was an error") + until, at
    if event in ("Interrupt", "SessionEnd"): return ("ends",)
    tool, given = j.get("tool_name"), j.get("tool_input") if isinstance(j.get("tool_input"), dict) else {}
    if event == "PostToolUse" and tool == "AskUserQuestion": return ("works",)      # its question is answered, wherever
    if event != "PermissionRequest": return None
    if tool in ("AskUserQuestion", "ExitPlanMode"):
        try: [q] = given["questions"]; one = not q.get("multiSelect") and (str(q["question"]), [str(o["label"]) for o in q["options"]])
        except (KeyError, TypeError, ValueError, AttributeError): one = None      # (several questions, or a plan)
        return "asks", "question", "", one or None
    kind = "command" if tool in ("Bash", "PowerShell") else "edit" if tool in ("Edit", "Write", "NotebookEdit", "apply_patch") else "other"
    return "asks", kind, str(given.get("command") or "") if kind == "command" else "", None


def hook_answer(decision, j):                               # never "always", never another mode: updatedPermissions is not ours to write
    if decision is None: return {}
    if isinstance(decision, int):                           # a choice: the tool's input as it was, and the answer by the question's text
        given = j["tool_input"]; q = given["questions"][0]
        return {"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": {"behavior": "allow", "updatedInput": {**given, "answers": {q["question"]: q["options"][decision]["label"]}}}}}
    return {"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": {"behavior": decision, **({"message": "Denied by voice, in the room."} if decision == "deny" else {})}}}


def hook_more(words):
    """Both tools: Stop's "decision" and "reason".  Tried with Claude Code 2.1.358, at a screen and with -p: it goes on at once, its screen shows the words as those of a
    Stop hook, and after eight times in a row it ends all the same.  For Codex by its documentation"""
    return {"decision": "block", "reason": words}


def claude_line(j, run):
    """claude -p --output-format stream-json (code.claude.com/docs/en/headless)"""
    if j.get("type") == "system" and j.get("subtype") == "init":
        run["session"], run["unasked"] = j.get("session_id"), j.get("permissionMode") == "bypassPermissions"
        run["begun"], run["auto"] = True, j.get("permissionMode") == "auto"      # (where it is turned off, or the model has none, it starts in "default" and says so only here.  Tried, 2.1.358)
    if j.get("type") == "result": run["said"], run["error"], run["refused"] = j.get("result") or "", bool(j.get("is_error")), len(j.get("permission_denials") or [])


def claude_argv(session):
    """Its settings as they are, but for one line that only takes away (permissions.disableBypassPermissionsMode "works from any scope", code.claude.com/docs/en/permissions)"""
    narrow = os.path.join(os.path.dirname(CONF["file"]), "never-bypass.json")
    with open(narrow, "w") as f: json.dump({"permissions": {"disableBypassPermissionsMode": "disable"}}, f)
    return ["-p", "--output-format", "stream-json", "--verbose", "--settings", narrow] + (["--resume", session] if session else [])


def claude_now(j):
    """One of `claude agents --json`, "the supported way to read session state from outside" (code.claude.com/docs/en/agent-view, List sessions as JSON).  "status" is that
    of its process, "state" that of a background session.  A word that is not known here is said to be unknown, never "works" """
    status, state = j.get("status"), j.get("state")
    if status == "waiting" or state == "blocked": return "waits for you", {"permission prompt": " for a permission", "input needed": " with a question"}.get(str(j.get("waitingFor")), "")
    if status == "busy" or state == "working": return "working", ""
    return "idle" if status == "idle" or state in ("done", "failed", "stopped") else "not known", ""


def claude_left():
    """`claude -p "/usage"`: "When you send `/usage` as a prompt, Claude Code delivers the report" (code.claude.com/docs/en/agent-sdk/typescript).  It asks no AI.  Without
    our hooks and all others, which it would set off as any session does ("To turn hooks off for one run", code.claude.com/docs/en/hooks; both tried, 2.1.358)"""
    quiet = os.path.join(os.path.dirname(CONF["file"]), "no-hooks.json")
    with open(quiet, "w") as f: json.dump({"disableAllHooks": True}, f)
    return ["-p", "/usage", "--output-format", "stream-json", "--verbose", "--no-session-persistence", "--strict-mcp-config", "--settings", quiet]


def claude_limits(j):
    """The message with "usage_report" (SDKUsageReport, the same page): the server's rows, told apart by "kind".  Only a session with a plan has it.  The text beside it is not read"""
    if not j.get("usage_report"): return None
    out = []
    for x in j["usage_report"]["rate_limits"]["limits"]:
        of = re.sub(r"[^A-Za-z0-9 .-]", "", str((((x.get("scope") or {}).get("model") or (x.get("scope") or {}).get("surface")) or {}).get("display_name") or ""))[:40].strip()
        name = {"session": "the session limit", "weekly_all": "the weekly limit", "weekly_scoped": of and f"the weekly limit for {of}"}.get(x["kind"]) or "another limit"
        if isinstance(x["percent"], bool) or not 0 <= x["percent"] <= 100: raise ValueError("no share")
        at = re.fullmatch(r"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)(?:\.\d+)?(Z|[+-]\d\d:\d\d)", str(x.get("resets_at")))
        out.append((name, x["percent"], datetime.datetime.fromisoformat(at[1] + at[2].replace("Z", "+00:00")).timestamp() if at else None))
    return out


def codex_line(j, run):
    """codex exec --json (developers.openai.com/codex/noninteractive)"""
    if j.get("type") == "thread.started": run["session"], run["begun"] = j.get("thread_id"), True
    if j.get("type") == "item.completed" and (j.get("item") or {}).get("type") == "agent_message": run["said"] = j["item"].get("text") or ""
    if j.get("type") in ("turn.failed", "error"): run["error"] = True


def codex_widest():
    """Codex has no setting that only forbids, so a config that takes the sandbox away is refused here"""
    try: conf = open(os.path.join(os.environ.get("CODEX_HOME") or os.path.expanduser("~/.codex"), "config.toml"), encoding="utf-8").read()
    except OSError: return None
    return "its settings take the sandbox away (danger-full-access)" if re.search(r"(?m)^[^#\n]*danger-full-access", conf) else None


def codex_reviews(j):
    """Whether Codex's own reviewer decides what this PermissionRequest is about.  The hook comes before that one, and its input does not say so; but the session's file has a line
    for the turn, written before the hook is started, with what is in effect: from the config, the command line, an administrator or by default.  A project that is "untrusted" has its user
    asked all the same.  (rust-v0.180.0: core/src/tools/approvals.rs, session/turn_context.rs, ext/guardian-reviewer/src/routing.rs.)  No such line: a person is asked, as an older Codex does.
    The path is what somebody says: a plain file of this computer, for a pipe has no end, and Windows signs in at another computer that a path names"""
    turn = {}; path = j.get("transcript_path")
    if not isinstance(path, str) or path.replace("\\", "/").startswith("//") or not os.path.isfile(path): return False
    try:
        with open(path, "rb") as f:
            for x in (json.loads(line) for line in f if b'"turn_context"' in line):
                if x["type"] == "turn_context" and x["payload"]["turn_id"] == j["turn_id"]: turn = x["payload"]
    except (OSError, ValueError, KeyError, TypeError): pass
    return turn.get("approvals_reviewer") in ("auto_review", "guardian_subagent") and turn.get("approval_policy") != "untrusted"


def codex_read(j):
    what, its = hook_read(j); return None if what and what[0] == "asks" and codex_reviews(j) else what, its


OPENCODE = r"""// The desk's (.echo-desk): it asks for OpenCode in the room, on the Echo.  "desk remove" deletes this file, and a newer desk writes it anew
import { spawn } from "node:child_process"

const HOOK = %s      // it takes a message to the desk, which proves itself to it, and brings the answer back.  Nothing else is listened to
const AT_ONCE = 400                                         // ms: what is answered sooner was answered by a program (--auto, opencode run), and nobody has to be asked
const A_PERSON = 3000                                       // ms: what is allowed sooner may have been, on a busy computer: it shows nobody who is asked

// What the agents of one folder do, for the desk.  IT: this OpenCode, whichever version: parent, free, permission, choice and prompt of a session
function desk(cwd, it) {
  const calls = new Map(), asks = new Map(), works = new Map(), said = new Map(), told = new Map(), waited = new Set(), running = new Set()
  let last = Promise.resolve()
  const hook = (message) => {
    const child = spawn(HOOK[0], HOOK.slice(1), { stdio: ["pipe", "pipe", "ignore"], windowsHide: true }); let out = ""; running.add(child)
    child.stdout.on("data", (d) => (out += d)); child.stdin.on("error", () => {}); child.stdin.end(JSON.stringify(message))
    const answer = new Promise((done) => { child.on("error", () => done({})); child.on("close", () => { running.delete(child); try { done(JSON.parse(out)) } catch { done({}) } }) })
    return { answer, end: () => child.kill() }
  }
  const root = async (session) => { for (let up; (up = await it.parent(session)); ) session = up; return session }
  const whose = async (session) => { const its = await root(session); return { cwd, session: its, agent: its === session ? "" : session, unasked: (await it.free(its).catch(() => true)) ? "all" : waited.has(its) ? "" : "maybe" } }      // (that a window has --auto is told nowhere: only one where a question stood, for a person, is known to ask)
  const tell = (session, message) => { told.set(session, Date.now()); return (last = last.then(async () => hook({ ...(await whose(session)), ...message }).answer).then(async (got) => { if (got.more) await it.prompt(session, got.more) }).catch(() => {})) }      // (one after the other, as it happened)
  const waits = (session) => [...asks.values()].some((x) => x.session === session)
  async function asked(id, session, what, reply) {
    const mine = { session, at: Date.now() }; asks.set(id, mine); await new Promise((f) => setTimeout(f, AT_ONCE)); await last
    if (mine.over) return
    const its = await root(session); if (mine.over) return
    if (what.kind !== "question") waited.add(its)
    const who = await whose(session); if (mine.over) return
    mine.hook = hook({ event: "asks", ...who, ...what }); const got = await mine.hook.answer
    if (!mine.over) await reply(got)                        // (OpenCode itself refuses an answer to what is over)
  }
  return {
    calls,
    asked: (...a) => void asked(...a).catch(() => {}),
    async over(id, allowed) {
      const mine = asks.get(id); if (!mine) return
      asks.delete(id); mine.over = true
      if (allowed && Date.now() - mine.at < A_PERSON) waited.delete(await root(mine.session).catch(() => mine.session))
      if (mine.hook) { mine.hook.end(); if (!waits(mine.session)) tell(mine.session, { event: "works" }) }      // (the desk sees that nobody waits there any more)
    },
    async begins(session) { works.set(session, root(session).catch(() => session)); if ((await works.get(session)) === session) tell(session, { event: "works" }) },
    wrote(session, words) { said.set(session, words); if (told.has(session) && Date.now() - told.get(session) > 600000 && !waits(session)) tell(session, { event: "works" }) },      // (a long turn is not a silent one)
    async stops(session, event, why) {
      const its = await (works.get(session) ?? root(session).catch(() => session)); works.delete(session)
      if (its !== session) return                           // (one that it started: it hears of that itself)
      const others = await Promise.all(works.values()), words = said.get(session) ?? ""; said.delete(session)
      tell(session, { event, why, said: words, pauses: others.includes(session) })
    },
    end() { for (const child of running) child.kill() },
  }
}

// Whether RULES, of which the last one that fits counts, let it run any command without asking
const free = (rules) => rules.findLast((r) => /^[*? ]+$/.test(r.resource) && (r.action === "shell" || r.action === "*" || (r.effect === "allow" && /[*?]/.test(r.action))))?.effect === "allow"
// What it wants, by the call that asks.  A command is told only where it is all that runs: one, in the session's folder, as the whole call says it, with nothing in it that is not known here.  Else it waits at the screen
const known = (input) => Object.keys(input).every((k) => ["command", "workdir", "timeout", "background"].includes(k))
const wants = (action, resources, call, cwd) => ({ kind: action, command: action === "shell" && call?.tool === action && known(call.input) && resources.length === 1 && resources[0] === call.input?.command && [undefined, "", ".", cwd].includes(call.input.workdir) ? call.input.command : "" })

export default {
  id: "echo-desk",
  async server() { return {} },                             // (OpenCode 1 calls this one, and complains where there is none: it goes on as without us)
  async setup(ctx) {
    const cwd = ctx.location.directory, stop = new AbortController(), get = (sessionID) => ctx.session.get({ sessionID })
    const its = desk(cwd, {
      parent: async (s) => (await get(s)).parentID,
      free: async (s) => { const x = await get(s), agent = await ctx.agent.get({ agentID: x.agent }); return free([...agent.data.permissions, ...(x.permissions ?? [])]) },
      prompt: (sessionID, text) => ctx.session.prompt({ sessionID, text }),
    })
    await ctx.tool.hook("execute.before", (e) => { if (e.tool === "shell") its.calls.set(e.id, { tool: e.tool, input: { ...e.input } }) })
    await ctx.tool.hook("execute.after", (e) => { its.calls.delete(e.id) })
    const on = {
      "permission.asked": (d) => its.asked(d.id, d.sessionID, wants(d.action, d.resources, its.calls.get(d.source?.id), cwd), (got) => typeof got.allow === "boolean" && ctx.permission.reply({ sessionID: d.sessionID, requestID: d.id, ...(got.allow ? { decision: "once" } : { decision: "reject", message: "Denied by voice, in the room." }) })),
      "permission.replied": (d) => its.over(d.requestID, d.reply === "once"),
      "form.created": ({ form: f }) => {
        const [q, more] = f.fields ?? [], one = f.metadata?.kind === "question" && !more && q.type === "string" && q.options?.length ? q : null
        if (f.sessionID.startsWith("ses")) its.asked(f.id, f.sessionID, { kind: "question", question: one && [one.description, one.options.map((o) => o.label)] }, (got) => one?.options[got.choice] && ctx.session.form.reply({ sessionID: f.sessionID, formID: f.id, answer: { [one.key]: one.options[got.choice].value } }))
      },
      "form.replied": (d) => its.over(d.id),
      "form.cancelled": (d) => its.over(d.id),
      "session.execution.started": (d) => its.begins(d.sessionID),
      "session.text.ended": (d) => its.wrote(d.sessionID, d.text),
      "session.execution.succeeded": (d) => its.stops(d.sessionID, "done"),
      "session.execution.failed": (d) => its.stops(d.sessionID, "ends", d.error.type),
      "session.execution.interrupted": (d) => its.stops(d.sessionID, "ends"),
    }
    const here = async (s) => { const at = (await get(s)).location; return at.directory === cwd && at.workspaceID === ctx.location.workspaceID }      // (each folder's plugin hears of the sessions in all of them)
    void (async () => { for await (const e of ctx.event.subscribe({ types: Object.keys(on), signal: stop.signal })) if (await here(e.data.sessionID ?? e.data.form.sessionID).catch(() => false)) on[e.type](e.data) })().catch(() => {})
    return () => { stop.abort(); its.end() }
  },
}
"""


def opencode_read(j):
    """What the desk's own plugin says (OPENCODE), which goes by OpenCode 2's names (opencode.ai/docs/build/plugins/server; read in its source and tried, 2.6.7)"""
    event, kind = j.get("event"), {"shell": "command", "bash": "command"}.get(j.get("kind"), j.get("kind")); what = ("works",) if event == "works" else None; q = j.get("question")
    if event == "done": what = ("pauses",) if j.get("pauses") else ("done", str(j.get("said") or ""))
    if event == "ends": what = ("ends", OPENCODE_STOPPED.get(str(j["why"]).split(".")[-1], "there was an error")) if j.get("why") else ("ends",)
    if event == "asks": what = "asks", kind if kind in ("command", "edit", "question") else "other", str(j.get("command") or ""), (str(q[0]), [str(x) for x in q[1]]) if q else None
    return what, {**j, "unasked": {"all": UNASKED, "maybe": "it has asked nobody yet, so it may be one that does everything without asking"}.get(j.get("unasked"))}


def opencode_needs():
    """OpenCode 1 has other names for all of it, and fetches 25 MB from npm for the first file among its plugins (tried, 1.19.6)"""
    try: its = re.search(r"(\d+)\.\d+", subprocess.run(program("opencode") + ["--version"], stdin=subprocess.DEVNULL, capture_output=True, text=True, errors="replace", timeout=20, **QUIET).stdout)
    except (OSError, subprocess.SubprocessError): its = None
    return None if its and int(its.group(1)) >= 2 else f"left as it is. The desk needs OpenCode 2, and here is {its.group(0) if its else 'one that does not tell its version'}"


OPENCODE_STOPPED = {**dict.fromkeys(("rate-limit", "free-limit", "go-limit", "budget-limit", "model-budget-limit", "chatgpt-limit", "chatgpt-workspace-limit"), "its limit is reached"), "quota": "there is no credit left, or a problem with the billing",
                    "auth": "it has to sign in again", "internal": "its AI service has a fault", "transport": "its AI service was not reached", "timeout": "its AI service was not reached"}      # "provider.<this>" (packages/schema/src/session-error.ts and its uses, 2.6.7)


class OwnFile:
    """An install: a file of the desk's own, with TEXT, in a folder of which the tool loads all by itself"""
    def __init__(self, file, text): self.file, self.wanted = file, text

    def read(self, path):
        if not os.path.exists(path): return None
        with open(path, encoding="utf-8") as f: its = f.read()
        if "(.echo-desk)" not in its.partition("\n")[0]: raise ValueError("not the desk's")      # (--hooks names any file)
        return its

    def changed(self, old, on): return self.wanted() if on else None

    def write(self, path, new):
        if new is None: return os.remove(path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with private(path + ".new") as f: f.write(new)
        os.replace(path + ".new", path)

    def told(self, path, on): return f"this file is {'added, and it loads that by itself' if on else 'deleted'}: {path}"


class Handlers:
    """An install: handlers among those of the user, in a JSON file with {"hooks": {event: [{"hooks": [handler, ...]}, ...]}}"""
    def __init__(self, file, events, handler, ours, only={}):
        self.file, self.events = file, events               # where that is; each event that is wanted, and for how many seconds the tool waits for us
        self.handler, self.ours, self.only = handler, ours, only      # what sends an event to the desk; whether one is the desk's; an event that is wanted for one of the tool's own tools alone

    def wanted(self): return {e: {**({"matcher": self.only[e]} if e in self.only else {}), "hooks": [self.handler(seconds())]} for e, seconds in self.events.items()}

    def read(self, path):
        if not os.path.exists(path): return {}
        with open(path, encoding="utf-8") as f: return json.load(f)

    def changed(self, settings, on):
        """SETTINGS without the desk's handlers, and with them when ON"""
        hooks = dict(settings.get("hooks") or {})
        for event, groups in list(hooks.items()):           # (what has nothing of ours in it stays as it is, also an empty one)
            kept = [(g, [h for h in g.get("hooks") or [] if not self.ours(h)]) for g in groups]; kept = [g if theirs == (g.get("hooks") or []) else {**g, "hooks": theirs} for g, theirs in kept if theirs or not g.get("hooks")]
            if kept != groups: hooks[event] = kept
            if groups and not kept: del hooks[event]
        for event, group in self.wanted().items() if on else (): hooks[event] = hooks.get(event, []) + [group]
        out = {**settings, "hooks": hooks}
        if not hooks and settings.get("hooks") != {}: del out["hooks"]
        return out

    def write(self, path, new): write(path, new)

    def told(self, path, on):
        return ((f"these lines are added to \"hooks\" in {path}\n" + "\n".join(f'    "{e}": {json.dumps(g)}' for e, g in self.wanted().items()) if on else f"the desk's hooks are taken out of {path}")
                + (f"\n  A copy of the file as it is now: {path}.before-desk" if os.path.exists(path) else ""))


def console():
    """The Python that a coding tool starts for an event.  (On Windows the desk itself runs with the other one, which has no window: background)"""
    return re.sub(r"(?i)pythonw(\.exe)$", r"python\1", sys.executable)


TOOLS = {
    "claude": {"name": "Claude Code", "program": "claude", "chooses": True, "read": hook_read, "answer": hook_answer, "more": hook_more, "argv": claude_argv, "line": claude_line, "widest": lambda: None,
               "auto": (["--permission-mode", "auto"], "In its auto mode, Claude Code changes files in the project by itself. Another AI checks the rest, such as commands. It may also push with git."),
               "now": (["agents", "--json"], claude_now), "left": (claude_left, claude_limits, "with /usage there"),
               "edits": lambda folder: f'{{"permissions": {{"allow": ["Edit", "Write"]}}}} in {os.path.join(folder, ".claude", "settings.local.json")}',
               "install": Handlers(lambda: os.path.join(os.environ.get("CLAUDE_CONFIG_DIR") or os.path.expanduser("~/.claude"), "settings.json"),
                                   {"PermissionRequest": lambda: CONF["wait_s"] + 30, "PostToolUse": lambda: 5, "UserPromptSubmit": lambda: 5, "Stop": lambda: 10, "StopFailure": lambda: 5, "Interrupt": lambda: 3, "SessionEnd": lambda: 3},
                                   lambda seconds: {"type": "command", "command": console(), "args": ["-I", ME, "-c", CONF["file"], "hook", "claude"], "timeout": seconds},      # (with "args" no shell is between; -I: a project's own json.py is not taken for Python's)
                                   lambda h: (h.get("args") or [])[-2:] == ["hook", "claude"] and any(str(a).endswith("desk.py") for a in h["args"]) or re.match(r"http://127\.0\.0\.1:\d+/hook/claude/", str(h.get("url", ""))), {"PostToolUse": "AskUserQuestion"})},
    "codex": {"name": "Codex", "program": "codex", "read": codex_read, "answer": hook_answer, "more": hook_more, "line": codex_line, "widest": codex_widest,
              "edits": lambda folder: 'sandbox_mode = "workspace-write" in ' + os.path.join(os.environ.get("CODEX_HOME") or os.path.expanduser("~/.codex"), "config.toml"),
              "argv": lambda session: ["exec", "--json"] + (["resume", session] if session else []) + ["-"], "then": "Codex runs a new hook only once you trust it: open /hooks there.",
              "install": Handlers(lambda: os.path.join(os.environ.get("CODEX_HOME") or os.path.expanduser("~/.codex"), "hooks.json"),
                                  {"PermissionRequest": lambda: CONF["wait_s"] + 30, "UserPromptSubmit": lambda: 5, "Stop": lambda: 10, "Interrupt": lambda: 3, "SessionEnd": lambda: 3},
                                  lambda seconds: {"type": "command", "command": f'"{console()}" -I "{ME}" -c "{CONF["file"]}" hook codex', "timeout": seconds},
                                  lambda h: re.search(r'desk\.py" -c ".*" hook codex$', str(h.get("command", ""))))},
    "opencode": {"name": "OpenCode", "program": "opencode", "chooses": True, "read": opencode_read, "answer": lambda decision, j: {} if decision is None else {"choice": decision} if isinstance(decision, int) else {"allow": decision == "allow"}, "more": lambda words: {"more": words}, "widest": lambda: None, "needs": opencode_needs,
                 "install": OwnFile(lambda: os.path.join(os.environ.get("OPENCODE_CONFIG_DIR") or os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"), "opencode"), "plugins", "echo-desk.js"),
                                    lambda: OPENCODE.replace("%s", json.dumps([console(), "-I", ME, "-c", CONF["file"], "hook", "opencode"]), 1))},
}


def tasks(among=TOOLS): return [t for t in among if "argv" in TOOLS[t]]      # those that a voice can start with a task


def program(tool):
    """What starts it.  On Windows a tool is often a .cmd, which only its whole path starts"""
    given = CONF["tools"].get(tool, {}).get("command"); its = TOOLS[tool]["program"]
    return list(given) if given else [shutil.which(its) or shutil.which(its, path=os.path.expanduser("~/.local/bin")) or its]      # (what starts with the computer may have a shorter PATH than a terminal, without the folder that Claude Code installs itself in)


def without_screen(tool, argv, folder, **more):
    """The program of TOOL, started with ARGV in FOLDER: no window, and in a group of its own, to be ended with all that it starts (halt)"""
    return subprocess.Popen(program(tool) + argv, cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, encoding="utf-8", errors="replace",
                            **({"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP | QUIET["creationflags"]} if os.name == "nt" else {"start_new_session": True}), **more)


# ---------------------------------------------------------------- the room

def key_of(code): return hashlib.blake2b(code.encode(), digest_size=32).digest()      # what the Echo keeps of the code on its page


def post(body, key=None, timeout=8, url=None, nonce=None):
    """BODY to the Echo's door for programs: what it answers, None for nothing.  OSError: the Echo was not reached, or what answered did not
    prove that it is the Echo, and then nothing of it is used.  ValueError: the Echo says no, and why.

    Nothing secret is sent.  With each request go the Echo's own word of this run of it and a count, so that nobody can send it a second time
    (an Echo that knows other ones says which, and is asked again), and a nonce of ours, which its answer has to be made with"""
    s = CONF["speaker"]; key = key or bytes.fromhex(s.get("key") or ""); data = json.dumps(body).encode()
    if not key: raise OSError("this computer is not connected: paste a line from the Echo's page, AI > Coding agents")
    for more in 2, 1, 0:
        with counting: echo["count"] += 1; start, count = echo["start"], echo["count"]
        nonce = nonce if nonce and more == 2 else secrets.token_hex(16); head = {"Authorization": f"Echo {start} {count} {nonce} {proof(key, 'hassmic program ask 1', start, count, nonce, data)}", "Content-Type": "application/json"}
        try:
            with urllib.request.urlopen(urllib.request.Request(url or s["url"], data, head), timeout=timeout) as r: status, got, sign = r.status, r.read(), r.headers.get("Echo-Proof")
        except urllib.error.HTTPError as e: status, got, sign = e.code, e.read(), e.headers.get("Echo-Proof")
        except http.client.HTTPException as e: raise OSError(f"it hung up ({e})")
        if not hmac.compare_digest(str(sign), proof(key, "hassmic program answer 1", nonce, status, got)):
            raise OSError({401: "it does not know this computer, or what answers there is not the Echo", 404: "its Other programs is switched off, or what answers there is not the Echo"}.get(status, "what answers there is not the Echo"))
        if status != 409 or not more: break
        new = json.loads(got)
        with counting: echo.update(start=str(new["start"]), count=max(echo["count"], int(new["count"])))
    if status >= 300: raise ValueError(f"it answers {status}")
    return json.loads(got or b"null")


def speaker(method, params, key=None, timeout=8, url=None, nonce=None):
    """One request there, and its result"""
    j = post({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}, key, timeout, url, nonce)
    if not isinstance(j, dict) or "result" not in j: raise ValueError(str((j.get("error") or {}).get("message") if isinstance(j, dict) else j))
    return j["result"]


LONGEST = 300                                               # so much the speaker says at once, in bytes: a letter that is not English has two or more


def say(message):
    """True: the speaker took it.  False: it is off, cannot be reached, or on do not disturb, and then nobody is asked by voice.  The
    Echo proves itself first: in another network something else has that address, and a project's name is not for it"""
    try: speaker("ping", {}); out = speaker("tools/call", {"name": "say", "arguments": {"message": message.encode()[:LONGEST].decode(errors="ignore")}}); why = out["content"][0]["text"] if out["isError"] else ""
    except (OSError, KeyError, ValueError) as e: why = repr(e)
    log("the speaker did not say it:", why) if why else log("said in the room")
    return not why


def in_windows():
    """What Windows is asked with from inside WSL, or None.  (What starts with the computer has a PATH without it)"""
    if sys.platform != "linux" or "microsoft" not in os.uname().release.lower(): return None
    return shutil.which("powershell.exe") or next((p for p in ["/mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe"] if os.path.exists(p)), None)


UNTOUCHED = """$t = Add-Type -PassThru -Name Input -Namespace Desk -MemberDefinition '[DllImport("user32.dll")] public static extern bool GetLastInputInfo(int[] a); [DllImport("kernel32.dll")] public static extern uint GetTickCount();'
[int[]]$a = 8, 0; if ($t::GetLastInputInfo($a)) { ([int64]$t::GetTickCount() - $a[1]) -band 4294967295 }"""      # milliseconds since a key or the mouse
touched = {"last": None, "asked": None}; touching = threading.Lock()      # when somebody last touched them, as far as known, and when Windows was last asked


def untouched(least):
    """For how many seconds nobody touched the keyboard or mouse of the Windows around this WSL.  To ask takes half a second or more, so it is asked for as little as can be:
    not while the last touch that is known is less than LEAST ago, nor twice within some seconds, and once for all who want to know at the same moment"""
    with touching:
        now = time.monotonic()
        if (touched["last"] is None or now - touched["last"] >= least) and (touched["asked"] is None or now - touched["asked"] > 5):
            touched.update(last=None, asked=now)            # (no answer: not known, for so long)
            try: ms = int(subprocess.run([in_windows(), "-NoProfile", "-NonInteractive", "-Command", UNTOUCHED], stdin=subprocess.DEVNULL, capture_output=True, timeout=5).stdout); touched["last"] = time.monotonic() - ms / 1000
            finally: touched["asked"] = time.monotonic()
        return time.monotonic() - touched["last"]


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
        if in_windows(): return untouched(least) >= least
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


def in_short(written):
    """The first sentence of what an agent WROTE, to go after "is done": when somebody wants that, and it is short and fit to be said.  Else nothing"""
    first = CONF["say_what_was_done"] and own_words([for_the_ear(re.split(r"(?<=[.!?])\s+|\n+", written.strip())[0])])[0]
    return " It said: " + first[0] if first else ""


def keep(tree, written):
    """What the agent in TREE wrote last, as it may be said; the text itself is not kept, and never logged"""
    if CONF["read_back"]: tree.heard = tree.project.heard = for_the_ear(written); state["last"] = tree.project


def keep_asked(tree, words, instead=None):
    """What an agent asks or says aloud, so that "what did it say?" says it again; INSTEAD of that, if nothing came after it"""
    with lock:
        for x in (tree, tree.project) if CONF["read_back"] else ():
            if instead in (None, x.heard): x.heard = words; state["last"] = tree.project


def as_a_voice(said):
    """What an AI passes on as the words of somebody in the room, with only what a voice can say: letters, digits, marks on a letter (two at most), punctuation, and what is not UNHEARD.  What is said
    back and what an agent gets both come from here: what nobody hears or sees (hidden signs, little pictures) reaches no agent"""
    out, marks = [], 3
    for c in UNHEARD.sub(" ", unicodedata.normalize("NFKC", str(said))):
        kind = "Zs" if c.isspace() else unicodedata.category(c); marks = marks + 1 if kind[0] == "M" else 0 if kind[0] == "L" else 3
        if kind[0] in "LNPZ" or kind in ("Sc", "Sm") or kind[0] == "M" and marks <= 2: out.append(c)
    return " ".join("".join(out).split())


def letters(said): return re.sub(r"[\W_]", "", str(said)).casefold()      # what of a name can be heard


def real(folder): return os.path.realpath(folder) if os.path.isabs(folder) else folder      # (two ways to a folder are one folder)


def plain(folder):
    """A folder, to be compared: on Linux App and app are two"""
    folder = str(folder).replace("\\", "/").rstrip("/"); return folder if sys.platform == "linux" else folder.casefold()


class Session:
    """What an agent told of itself in a project, by its hooks"""
    tree = None                                             # where it is: Tree
    last = at = tool = writes = unasked = by_time = None       # it works, pauses or waits: what it said so with, last, and when; its tool, where it writes, why it may do all without asking, whether the clock began its turn.  No "last": it does not
    done = None                                             # it finished, and "done" was not said yet: what is said of it, and what it left (LEFT)
    times = None                                            # it stopped and left something: the prompts it has set a time for, until it works again
    def __init__(self): self.at_screen = set()              # its own agents, "" for itself, that the room was told of and that wait at a screen


class Folder:
    """A folder by its name, which is only what is said: letters and digits of its own name, and as many of those above as it takes to tell it from others (apart)"""
    heard = None                                            # what an agent wrote there last, as it may be said

    def __init__(self, folder):
        [*above, last] = [re.sub(r"[^A-Za-z0-9 _.-]", "", x)[:40].strip() for x in folder.replace("\\", "/").rstrip("/").split("/")]
        self.folder, self.last, self.above = folder, last or "a project", [x for x in above if x]

    def names(self):
        """All that it can be called, the shortest first"""
        return [f"{' '.join(self.above[-n:])[-39:].strip()} {self.last}" if n else self.last for n in range(len(self.above) + 1)]


def apart(its, taken=()):
    """What each is called, of ITS names, the shortest first: where two would sound the same, or like one that is TAKEN, they take the next one"""
    while True:
        heard_as = {}
        for x, names in its.items(): heard_as.setdefault(letters(names[0]), []).append(x)
        alike = [x for sound, same in heard_as.items() if len(same) > 1 or sound in taken for x in same if len(its[x]) > 1]
        if not alike: return {x: names[0] for x, names in its.items()}
        for x in alike: del its[x][0]


class Project(Folder):
    """A folder that agents work in.  The folder is the project: all here goes by it, and there is one of these for each, so two are the same only if they are one folder.

    What it is called is made here alone, whenever it is said: the name that the user gave it in the settings, else the folder's own; and where the desk knows
    another one that would sound the same, with the folder above it, or as many as it takes: "client app", "server app" """
    known = {}

    @classmethod
    def of(cls, folder): folder = real(folder); return cls.known.setdefault(plain(folder), cls(folder))

    def __init__(self, folder):
        super().__init__(folder); self.own = None
        self.trees = {}                                     # its worktrees that the desk knows, and its own folder: Tree
        self.sessions, self.told = collections.defaultdict(Session), 0      # the agents that told of themselves here, by session, and when one last did
        self.run = self.goes_on = None                      # the agent that a voice started, while it works; the session that a task by voice goes on in, while it rests, its tool, and what it was begun with beside its user's own settings (auto): a task goes on only in one that was begun as it would be itself
        self.task, self.kept = None, {}                     # a task that waits for its number; and those that had it, by session, until the agent that works there stops and gets it (hand_over)
        self.ended = self.stopped = None                    # when and how an agent ended last, in a word and in a sentence; when one last stopped for a reason that is not its user's, and why, until that is said

    def working(self): return {s: x for s, x in list(self.sessions.items()) if x.last}

    def tree(self, folder=None): folder = folder and real(folder); return self.trees.setdefault(folder and plain(folder), Tree(self, folder))

    def busy_trees(self): return {x.tree for x in self.working().values()} | ({self.tree()} if self.run else set())

    @classmethod
    def named(cls):
        """What each one that the desk knows is called now"""
        return apart({p: [p.own] if p.own else p.names() for p in list(cls.known.values())})

    def __str__(self): return self.named()[self]


class Tree(Folder):
    """Where in PROJECT an agent works: in one of its git worktrees, called by its folder, or, without FOLDER, in the project's own.  Its name has the project's before it: "shop login" """
    def __init__(self, project, folder):
        super().__init__(folder or "main folder"); self.project = project; self.told = 0      # (when an agent there last told of itself)

    def said(self):
        """Its project's name and its own"""
        now = Project.named(); its = now[self.project]
        return its, apart({t: [f"{its} {name}" for name in t.names()] for t in list(self.project.trees.values())}, {*map(letters, now.values())})[self][len(its) + 1:]

    def __str__(self): return " ".join(self.said())

    def aside(self): return ", ".join(self.said())


def place(tree, others=()):
    """Where an agent is, as it is said: "shop", and "shop, login" while agents work in several worktrees of the project, or in the OTHERS that the caller knows of"""
    return tree.aside() if len({tree, *(t for t in others if t.project is tree.project), *tree.project.busy_trees()}) > 1 else str(tree.project)


def agent_in(tree, others=()):
    """The same, to go on after it"""
    where = place(tree, others); return f"agent in {where}{',' if ',' in where else ''}"


def those(what):
    """The projects that have WHAT now, one of the things that a Project keeps"""
    return [p for p in list(Project.known.values()) if getattr(p, what)]


def at_work():
    """(lock held) Each session that works, pauses or waits, as it is at this moment, after where it is and its name"""
    return [(x.tree, s, copy.copy(x)) for p in those("sessions") for s, x in p.working().items()]


def meant(among, said):
    """The one of the projects AMONG which SAID names, or None; the one of its worktrees, where SAID names that, too; and, where it can be more than one, what the user has
    to be asked.  Nobody guesses"""
    now, said = Project.named(), letters(said or ""); own = lambda x: x.last if x in now else f"{x.project.own or x.project.last} {x.last}"
    its = [p for p in now if p.own and letters(p.own) == said] or [x for x in [*(p for p in now if not p.own), *(t for p in now for t in list(p.trees.values()))] if said in (letters(own(x)), letters(x))] if said else []
    if len(its) > 1: return None, None, f"{len(its)} {'projects' if all(x in now for x in its) else 'folders'} are called {own(its[0])}: {', '.join(sorted(map(str, its)))}. Ask the user which one is meant."
    p, tree = next(((x, None) if x in now else (x.project, x) for x in its), (None, None))
    return (p, tree, None) if p in among else (None, None, None)


def seen_as(said):
    """The project that SAID names, of those where this computer saw an agent, its worktree, and else why not: with the names there are, for whoever heard one wrong"""
    with lock: its = list(Project.known.values()); p, tree, which = meant(its, said)
    return p, tree, None if p else which or "on this computer no agent is known in a project of that name. There are: " + (", ".join(sorted(map(str, its))) or "none")


def worktree_of(folder, git):
    """The repository that FOLDER is a worktree of, by its GIT file, or None.  That file says so, and the repository knows it by the way back (gitrepository-layout,
    "worktrees/<id>/gitdir"): a folder from anywhere can say it of itself, and would get the tasks of a project of its user.  Nor may it name another computer: Windows
    would sign in there"""
    def here(path):
        if path[:2] in ("\\\\", "//") and path[:2] != folder[:2]: raise OSError("on another computer")
        return path
    def read(path):
        with open(here(path), encoding="utf-8", errors="replace") as f: return f.read(1000).strip()
    its = re.fullmatch(r"gitdir: (.+)", read(git)); its = os.path.normpath(os.path.join(folder, its.group(1))) if its else ""
    of = re.fullmatch(r"(.+)[\\/]\.git[\\/]worktrees[\\/][^\\/]+", its)
    try: return of.group(1) if of and plain(real(here(os.path.normpath(os.path.join(its, read(os.path.join(its, "gitdir"))))))) == plain(real(git)) else None
    except OSError: return None


def root_of(folder):
    """The repository that FOLDER is in, else the folder; and for a worktree the repository it belongs to, and the worktree: agents in the worktrees of one project are that project's.
    Looked at anew each time: a link, or a worktree that was removed, may be something else tomorrow"""
    d = folder = real(folder)
    while os.path.isabs(d):
        git = os.path.join(d, ".git")
        try:
            if os.path.isfile(git): of = worktree_of(d, git); return (of, d) if of else (d, None)
            if os.path.exists(git): return d, None
        except OSError: break
        if os.path.dirname(d) == d: break
        d = os.path.dirname(d)
    return folder, None


def place_of(cwd):
    """The project that a folder belongs to, and where in it: the one that the user listed and that it lies in, the innermost, else its repository"""
    root, tree = root_of(cwd); root = real(root); within = [p for p in CONF["projects"] if any((x + "/").startswith(plain(p.folder) + "/") for x in (plain(real(cwd)), plain(root)))]
    p = max(within, key=lambda p: len(p.folder)) if within else Project.of(root)
    return p.tree(None if tree and (plain(p.folder) + "/").startswith(plain(tree) + "/") else tree)      # (a worktree that is a project of its own, or has one in it)


def project_of(cwd): return place_of(cwd).project


@contextlib.contextmanager
def under_way(lately=True):
    """Somebody is being answered: the desk does not start anew meanwhile (renew), nor, for LATELY, soon after"""
    with lock: state["doing"] += 1
    try: yield
    finally:
        with lock: state["doing"] -= 1; state["lately"] = time.time() if lately else state["lately"]


def busy():
    """Something is under way here that would be lost if the desk started anew, or was a short while ago: "what did it say?" may still come"""
    with lock: return bool(state["doing"] or state["question"] or asked or rows() or those("run") or any(x.last or x.done for p in those("sessions") for x in p.sessions.values()) or any(p.stopped["why"] for p in those("stopped"))) or time.time() - state["lately"] < CONF["quiet_s"]


def locked(): return time.time() < state["locked"]


def answered_there(w):
    """W, an agent's question for the room, was answered at its screen: "left".  No hook tells of a yes to a command before that has run, nor of a no at all.  Claude Code's own list
    does, and what it writes about the session grows in that moment (both tried, 2.1.358).  So the list is read when that was written or somebody is at the keyboard, and it
    counts only where it had the session waiting before: one without a screen never waits there, though it asks us"""
    now = time.time(); at = w.get("look")
    if not at or w.get("left") or now < at["next"]: return
    wrote = written(at["writes"])
    if at["waited"]: due = wrote != at["wrote"] or not away()
    else: due = at["tries"] > 0; at["tries"] -= 1
    if not due: return
    state = (listed(at["tool"]) or {}).get(w["agent"][1], (None, None))[1]
    if state == STATES[0]: at["waited"] = True
    elif state and at["waited"]: w["left"] = True; log(f"{w['project']}: answered at the screen")
    if state and now - wrote > 2: at["wrote"] = wrote       # (its list may be a moment behind, or did not come: it is read again)
    at["next"] = time.time() + 2


def gone(sock, w={}):
    """The one who asked waits no more.  It hung up: stopped, or its question was closed at the screen.  Or it goes on (W, "left"):
    Claude Code does not hang up when its user answers at the screen (tried, 2.1.358)"""
    answered_there(w)
    if w.get("left"): return True
    try: return bool(select.select([sock], [], [], 0)[0]) and sock.recv(1, socket.MSG_PEEK) == b""
    except OSError: return True


def numbers_for(w, many=1):
    """A new number for W to be said aloud, or as MANY as it has choices.  None of the last ones: what is said a moment too late must not hit what is asked by then"""
    with lock:
        taken = {*used, *(n for _, x in rows() for n in x["numbers"])}
        w["numbers"] = secrets.SystemRandom().sample([n for n in range(10, 100) if n not in taken], many); used.extend(w["numbers"]); del used[:-40]
    return w["numbers"]


def waits_aloud():
    """(lock held) What was asked aloud and waits for its answer now, as the Echo is told of it (src/hassmic/direct_now.c): a kind, when it was said, and until when it waits.  Nothing of what was asked"""
    its = [("choice" if w["question"] else "permission", w) for w in asked] + [("task", p.task) for p in those("task")] + ([("answer", state["question"])] if state["question"] else [])
    return [(kind, w["aloud"], w["until"]) for kind, w in its if "aloud" in w and time.time() < w["until"] and not ("answered" in w and w["answered"].is_set())]


def called():
    """(lock held) What somebody may ask for by name now, which the Echo tells the service that hears them (src/hassmic/direct_now.c): where an agent waits or works, then where
    one was heard of in the last named_s, the newest first, and of a project where that was in several of its worktrees, those too"""
    since = time.time() - CONF["named_s"]; at = lambda p: max(p.told, p.ended[0] if p.ended else 0)      # (named_s, half a day: "what did docs do?" comes in the evening for the morning's work)
    lately = sorted((p for p in list(Project.known.values()) if at(p) > since), key=at, reverse=True)
    trees = [t for p in lately for several in [[t for t in list(p.trees.values()) if t.told > since]] if len(several) > 1 for t in several]
    return list(dict.fromkeys([*sorted(state["now"]), *map(str, lately), *map(str, trees)]))[:50]


def tell_now():
    """The Echo hears what is so now, if that is not what it heard last: what waits and what works, for its clock (glance), what was asked aloud, for its AI, and the names that
    may be said (called).  OSError, ValueError: it did not.
    (A project's name is for our Echo alone, so it proves itself first: say)"""
    with telling:
        with lock: now = state["now"], waits_aloud(), called()
        if now == state["shown"]: return
        state["shown"] = now                                # (first: the Echo may ask for it anew before this is over)
        try:
            speaker("ping", {})
            post({"jsonrpc": "2.0", "method": "notifications/now", "params": {"waits": [p for p in now[0] if now[0][p] == STATES[0]][:50], "works": [p for p in now[0] if now[0][p] == STATES[1]][:50], "names": now[2],
                  "asked": [{"kind": kind, "ago": int(time.time() - at), "for": int(until - time.time()) + 1} for kind, at, until in now[1]]}})
        except (OSError, ValueError, KeyError): state["shown"] = None; raise


def tell_soon():
    """What was asked aloud is another now: told at once, for the answer may come any moment.  Nobody here waits for that; what did not arrive glance tells"""
    def tells():
        try: tell_now()
        except (OSError, ValueError, KeyError): pass
    threading.Thread(target=tells, daemon=True).start()


def answered(w, words, sock):
    """(room held) The room hears WORDS, and W waits for its answer.  False: it could not be said, or not whole: nobody answers what they heard a part of"""
    if len(words.encode()) > LONGEST or not say(words): return False
    w["aloud"] = time.time(); tell_soon()
    while not w["answered"].wait(0.5) and time.time() < w["until"] and not gone(sock, w): pass
    if not w["answered"].is_set() and not gone(sock, w):
        with lock: state["nobody"] = time.time()
    return True


def asks(tree, kind, command, question, by_voice_only, sock, who, tool, writes):
    """An agent wants something.  "allow", "deny", the place of a choice, or None: nobody answered in the room, and the tool does what it does without us.
    QUESTION, with its choices, is what the tool's own window asks.  The agent takes a choice for its user's own, so a voice makes one only where the user
    let it (voice_may_choose), and with a number as for all else; what cannot be said whole, choices and all, is the screen's.
    BY_VOICE_ONLY: it was started by voice and has no screen, so what a voice may not allow is refused by the tool itself, quietly.
    The room hears one question at a time, the same one of several agents in one place once, and none after one that nobody answered"""
    project = tree.project; command = command.strip(); by_voice = kind == "command" and not locked() and any(re.fullmatch(p, command) for p in CONF["voice_may_allow"])
    wants = "wants to " + (f"run {command}" if by_voice else {"command": "run a command", "edit": "change a file"}.get(kind, "use a tool"))      # only what is on the list is said word for word
    if kind == "question":
        wants = "asks you something"; texts = own_words([question[0], *question[1]])[0] if question and CONF["voice_may_choose"] and not by_voice_only and not locked() else None
        if texts and any(t.rstrip(".") != " ".join(str(w).split()).rstrip(".") for t, w in zip(texts, [question[0], *question[1]])): texts = None      # (it would be asked with other words: "a file" for a path)
        by_voice = bool(texts) and 2 <= len(texts[1:]) == len({t.casefold() for t in texts[1:]}) <= 4
    log(f"asks: {project}, {kind}, a voice may {'allow' if by_voice else 'not allow'} it")
    with lock: project.sessions[who[1]].at_screen.discard(who[2])      # (what it waited for before is answered: it asks anew)
    if not by_voice_only and not (away() and wanted(tree, True)): return None      # (whom a voice started has no screen where it could wait)
    if not by_voice:
        with lock: first = not by_voice_only and not any(x.at_screen and x.tree is tree for x in project.sessions.values()); by_voice_only or project.sessions[who[1]].at_screen.add(who[2])
        if first: say(f"The {agent_in(tree)} {wants}. That waits at your screen.")      # once: while that waits, the others in the same place add nothing to it
        return None
    with lock:
        w = next((x for x in asked if (x["tree"], x["wants"], x["question"]) == (tree, wants, question)), None); mine = not w
        if mine: w = {"kind": "asks", "project": project, "tree": tree, "agent": who, "wants": wants, "question": question, "since": time.time(), "until": time.time() + CONF["wait_s"], "answered": threading.Event(), "decision": None, "numbers": [],
                     "look": None if by_voice_only or "now" not in TOOLS[tool] else {"tool": tool, "writes": writes, "wrote": written(writes), "waited": False, "tries": 3, "next": 0}}; asked.append(w)
    if not mine:                                            # the same question waits already: its answer is this one's too
        while not w["answered"].wait(0.5) and not gone(sock): pass
        return w["decision"]
    try:
        while not room.acquire(timeout=0.5): gone(sock, w)      # (it may be answered at the screen before it is its turn)
        try:
            if time.time() < w["until"] - CONF["wait_s"] / 3 and state["nobody"] < w["since"] and not locked() and (by_voice_only or wanted(tree, True)) and not gone(sock, w):      # (nobody answered the one before: nobody is there)
                if question: words = texts[0] + "".join(f" For {t}{'' if i else ', say'}: take {n}." for i, (t, n) in enumerate(zip(texts[1:], numbers_for(w, len(texts) - 1)))); keep_asked(tree, words)
                else: words = f"Say: allow {numbers_for(w)[0]}, or deny."
                if answered(w, f"The {agent_in(tree)} {'asks:' if question else wants + '.'} {words}", sock) and not w["answered"].is_set() and not gone(sock, w) and not by_voice_only:
                    with lock: project.sessions[who[1]].at_screen.add(who[2])
                if question: keep_asked(tree, " ".join(texts), words)      # (its numbers are worth nothing now)
                if isinstance(w["decision"], int) and not gone(sock, w): say(f"The {agent_in(tree)} gets the answer: {texts[1:][w['decision']]}.")
        finally: room.release()
    finally:
        with lock:
            asked.remove(w)
            if w["numbers"] and w["decision"] is None: state["over"] = time.time() + CONF["wait_s"]
        w["answered"].set(); tell_soon()
    log(f"answer for {project}: {'none, left to the screen' if w['decision'] is None else 'a choice' if question else w['decision']}")
    return w["decision"]


# What `desk say` and `desk ask` end with, for the agent that ran them
OUTCOMES = {"done": 0, "not connected": 1, "not to be said": 2, "at the screen": 3, "not said": 4, "no answer": 5}


# What a voice leaves out, or reads as something else: signs of code, and all that Unicode itself says is shown as nothing (Default_Ignorable_Code_Point), with the empty sign of Braille
UNHEARD = re.compile(r"[{}\[\]<>|=$\\^~`\u00ad\u034f\u061c\u115f\u1160\u17b4\u17b5\u180b-\u180f\u200b-\u200f\u202a-\u202e\u2060-\u206f\u2800\u3164\ufe00-\ufe0f\ufeff\uffa0\ufff0-\ufff8\U0001bca0-\U0001bca3\U0001d173-\U0001d17a\U000e0000-\U000e0fff]")


def own_words(texts):
    """TEXTS that an agent wants said aloud, as they are said; or None and why not.  Nothing is left out in silence: the agent is told, and says it otherwise"""
    texts = [" ".join(str(t).split()) for t in texts]; whole = " ".join(texts)
    if not texts or not all(texts) or len(whole) > 160: return None, "it has to be one short sentence, at most 160 letters with its choices"
    if any(SECRET.search(t) for t in [whole, *texts]): return None, "it has what looks like a key in it, or speaks of a password or a token"
    if not whole.isprintable() or UNHEARD.search(whole): return None, "it has code or signs in it that cannot be read aloud: use plain words"
    texts = [for_the_ear(texts[0]), *(PATH.sub("a file", t) for t in texts[1:])]
    if not texts[0] or texts[0].endswith("There is more on your screen."): return None, "it has to be one short sentence in plain words"
    return texts, None


TELL = "all", "questions", "nothing"                       # what the room hears of the agents by itself, the quietest last


def wishes(conf):
    """The wishes in the settings CONF that can be read: what somebody wrote there by hand and no desk would is as if it were not there"""
    its = conf.get("news"); text = lambda e, *keys: all(isinstance(e.get(k, ""), str) for k in keys)
    return [e for e in its if isinstance(e, dict) and text(e, "tell", "then", "project", "worktree") and e.get("tell") in TELL and e.get("then", "all") in TELL and type(e.get("until", 0)) is int and 0 <= e.get("until", 0) < 1 << 32] if isinstance(its, list) else []


def whom(e):
    """Whom a wish of the user in the settings ("news") is about: a project, one of its worktrees, or None: all agents"""
    p = e.get("project") and Project.of(e["project"]); return p.tree(e["worktree"] or None) if p and "worktree" in e else p or None


def wish(x):
    """What the room shall hear of X (whom) now, and until when, 0: for good"""
    e = CONF["news"].get(x, {"tell": "all"}); until = e.get("until", 0); return (e["tell"], until) if not until or time.time() < until else (e.get("then", "all"), 0)


def wanted(tree, waits):
    """Whether the room shall hear of an agent in TREE: that it WAITS for its user or cannot go on without them, or else what can wait itself, such as that it is done.  Of what
    the user wished for all, for the project and for the worktree the quietest holds"""
    return max(TELL.index(wish(x)[0]) for x in (None, tree.project, tree)) <= waits


def held_back():
    """What the room does not hear by itself, as its user wished: a sentence for each wish, by whom it is about"""
    out = {}
    for x in CONF["news"]:
        tell, until = wish(x); who = "any agent" if x is None else f"the agent in {x.aside()}," if isinstance(x, Tree) else f"the agent in {x}"
        if tell != "all": out[x] = "The speaker " + (f"says nothing by itself about {who.rstrip(',')}" if tell == "nothing" else f"does not say when {who} is done, only when it waits or cannot go on") + (f". That ends {when(until)}." if until else ".")
    return out


def news(a):
    """The tool `news`.  What it tells is what the user hears, word for word mostly: what is so now and until when, and another wish only where it is stronger than this one (all of them: `agents`).  A wish stays in the settings; one for a while gives way to what was wished for good before it"""
    tell, said, seconds, at = (a.get(k) or None for k in ("tell", "project", "seconds", "at")); now = time.time(); until = 0      # (OpenAI's models send "" and 0 for what they mean nothing by)
    if tell not in TELL: return "Nothing was changed: pass tell as all, questions or nothing.", True
    if seconds or at:
        try: until = int(datetime.datetime.fromisoformat(at).timestamp() if at else now + seconds)
        except (TypeError, ValueError, OverflowError, OSError): pass
        if not now < until < now + 366 * 86400: return "Nothing was changed: that time is over already, more than a year away, or none at all. Ask the user until when, and pass seconds, or at as YYYY-MM-DDTHH:MM.", True
    project, tree, why = seen_as(said) if said else (None, None, None)
    if why: return f"Nothing was changed: {why}", True
    x = tree or project; ends = lambda y: y is x or tell == "all" and not until and (not x or isinstance(y, Tree) and y.project is x)      # ("tell me about my agents again" ends every wish, and that of a project those of its worktrees)
    with changed(CONF["file"]) as conf:
        its = [(whom(e), e) for e in wishes(conf)]; old = next((e for y, e in its if y is x), {"tell": "all"}); conf["news"] = [e for y, e in its if not ends(y)]
        if until or tell != "all": conf["news"].append({**({"project": project.folder} if project else {}), **({"worktree": "" if tree is project.tree() else tree.folder} if tree else {}), "tell": tell, **({"until": until, "then": old.get("then", old["tell"])} if until else {})})
    load(CONF["file"]); its = held_back(); mine = its.pop(x, None); log(f"the room hears {tell} of {x or 'all agents'}{' for a while' if until else ''}")
    above = [y for y in ([None] if x else []) + ([x.project] if isinstance(x, Tree) else []) if y in its and TELL.index(wish(y)[0]) > TELL.index(tell)]
    if above: return " ".join(["That is kept, but a stronger wish still holds:", *(its[y] for y in above)]), False
    return mine or f"The speaker tells of {x or 'the agents'} by itself again" + (f". That ends {when(until)}." if until else "."), False


def by_itself(j, sock):
    """An agent has something said, or asks something, of its own accord (`desk say`, `desk ask`): what came of it, the line that tells the agent, and an answer's words.
    The room hears it as all else: only while nobody is at the screen, and one question at a time"""
    question = "ask" in j; texts, why = own_words(j["ask"]) if question else own_words([" ".join(j["say"])]); tree = place_of(str(j.get("cwd") or "")); project = tree.project
    log(f"{project}: an agent {'asks' if question else 'says'} something")      # (never what)
    if why: return "not to be said", f"Not said: {why}."
    if not away(): return "at the screen", "Not said: your user is at the computer. Write it there."
    not_said = "not said", "Not said: the Echo is off, cannot be reached, or is on do not disturb. Write it on the screen."
    words = texts[0] + (f" {', '.join(texts[1:-1])}{' or ' if texts[2:] else ''}{texts[-1]}?" if texts[1:] else "")
    keep_asked(tree, words)
    if not wanted(tree, question): return "not said", "Not said: your user does not want to hear this in the room now. Write it on the screen."
    if not question: return ("done", "The Echo says it.") if say(f"The {agent_in(tree)} says: {words}") else not_said
    now = time.time(); w = {"kind": "question", "project": project, "tree": tree, "name": str(project), "since": now, "until": now + j["wait"], "answered": threading.Event(), "words": None}
    not_asked = "no answer", "Not asked: another question was in the room, and nobody answered it in time. Go on without it if you can, or ask on the screen."
    while not room.acquire(timeout=0.5):                    # (another question is in the room)
        if time.time() > w["until"] - j["wait"] / 3 or gone(sock): return not_asked
    try:
        if state["nobody"] >= w["since"] or gone(sock): return not_asked      # (nobody answered the one before: nobody is there)
        with lock: state["question"] = w
        if not answered(w, f"The {agent_in(tree)} asks: {words} Say: answer {project}, and then your answer.", sock): return not_said
    finally:
        with lock: state["question"] = None
        room.release(); tell_soon()
    log(f"a question of {project}: {'answered' if w['words'] else 'no answer'}")
    return ("done", "Answered.", w["words"]) if w["words"] else ("no answer", "No answer. Go on without it if you can, or ask on the screen.")


def reply_to(a):
    """The user's words for the agent that asks.  Words and no more: nothing that waits to be allowed or started is looked at here"""
    words = as_a_voice(a.get("words") or "")[:300]
    with lock:
        w = state["question"]
        if not w or w["answered"].is_set(): return "No agent waits for an answer in words. " + ("One waits for a choice: ask the user for the number they heard, and use answer with allow." if any(n and w["question"] for n, w in rows() if n and w["kind"] == "asks") else "It may have gone on, or ask on the screen."), True
        if a.get("project") and letters(a["project"]) not in (letters(w["project"]), letters(w["name"]), letters(w["tree"])): return f"The agent that waits for an answer is the one in {place(w['tree'])}. Ask the user whether it is meant.", True
        if not words: return "There are no words in it. Ask the user for the answer.", True
        w["words"] = words; w["answered"].set()
    return f"Told the {agent_in(w['tree']).rstrip(',')}: {words}", False


LEFT = {"runs": ("something it started still runs", "something they started still runs"), "time": ("it goes on by itself at a set time", "one goes on by itself at a set time")}      # what is still true of one that is done for now, and of several


def ended(project, how, n=1, left=None):
    """(lock held)"""
    project.ended = time.time(), "done" if how == "finished" else "stopped", "agent" if n == 1 else f"{n} agents", f"{how}{' for now' if left else ''} at {time.strftime('%H:%M')}{', and ' + LEFT[left][n > 1] if left else ''}."


def left_by(session):
    """(lock held) SESSION, wherever it stopped and left something (LEFT)"""
    return [p.sessions[session] for p in those("sessions") if session in p.sessions and p.sessions[session].times is not None]


def told(tree, tool, session, cwd, what, writes, unasked):
    """What a session at a screen told of itself: it works, pauses, is done, or ended.  (lock held)"""
    project = tree.project; kind = what[0]; busy = kind not in ("done", "ends"); x = project.sessions[session]; x.tree = tree; tree.told = project.told = now = time.time()
    if kind != "asks": log(f"{project}: one {kind}"); x.at_screen.clear()
    limited.pop(session, None)
    if session and kind == "ends" and what[2:] and what[2]: limited[session] = {"at": max(what[2], now), "looked": False}
    set_ = [t for y in left_by(session) for t in y.times]
    by_time = x.last and x.by_time and (kind != "works" or not what[1:] or x.last[0] == "pauses") or kind == "works" and what[1:] and what[1][:900] in set_      # this turn was begun by the clock (a long prompt is cut in the list of times), and is until its user says something
    for y in left_by(session): y.times = None
    x.last = None
    if busy: x.last, x.at, x.tool, x.writes, x.unasked, x.by_time, x.done = what[:2] if kind == "asks" else what[:1], now, tool, writes, unasked, by_time, None
    if kind == "done":
        keep(tree, what[1]); left, times = (*what[2:], None, [])[:2]
        if left and session: x.times = [t[:900] for t in times]
        if not (times and by_time): x.done = in_short(what[1]), left      # (what comes back by the clock is not told of each time)
    if kind == "ends" and what[1:] and not wanted(tree, True): ended(project, f"stopped, {what[1]},")
    elif kind == "ends" and what[1:]:                       # said once for a project, not for each agent there nor each time one tries again: anew only once one got somewhere, or nothing stopped there for long
        old = project.stopped; ended(project, f"stopped, {what[1]},"); project.stopped = {"at": now, "why": what[1] if not old or now - old["at"] > CONF["silent_s"] else old["why"]}
    elif kind in ("done", "pauses", "asks") and project.stopped and not project.stopped["why"]: project.stopped = None
    if session and project in CONF["projects"] and plain(real(cwd)) == plain(project.folder):      # the one that a task by voice goes on in: the last that finished in the project's own folder
        if kind == "done": project.goes_on = session, tool, []
        elif busy and project.goes_on and project.goes_on[0] == session: project.goes_on = None


def written(path):
    try: return os.path.getmtime(os.path.expanduser(path))
    except (OSError, TypeError, ValueError): return 0


def settle():
    """ "Done" is said of a project, not of each agent: once nothing has worked there for a short while, in one sentence for all that finished.
    One that pauses until its subagents report is not done, one that left something running is done for now, and one of which nothing was heard and that wrote nothing for long holds nobody up"""
    while True:
        time.sleep(0.5); now = time.time(); due = []; late = []
        with lock:
            for p in those("kept"):
                for s, w in list(p.kept.items()):
                    why = "it did not stop in time" if now > w["until"] else not_allowed(w)
                    if why: late.append((w, why)); del p.kept[s]
            for p in sorted(those("sessions"), key=lambda p: p.told):
                for x in p.working().values():
                    if now - x.at > CONF["silent_s"] and now - written(x.writes) > CONF["silent_s"]: x.last = None; x.at_screen.clear(); log(f"{p}: one is silent for long")
                done = [(x.done, wanted(x.tree, False)) for x in p.sessions.values() if x.done]; left_of = lambda its: next((k for k in LEFT if any(left == k for _, left in its)), None)
                if done and now - p.told >= CONF["settle_s"] and not p.working():
                    for x in p.sessions.values(): x.done = None
                    ended(p, "finished", len(done), left_of([x for x, _ in done])); done = [x for x, loud in done if loud]; n, left = len(done), left_of(done)
                    if n: due.append((f"The agent in {p} is done" if n == 1 else f"The {n} agents in {p} are done") + (f" for now, and {LEFT[left][n > 1]}." if left else ".") + (done[0][0] if n == 1 else ""))
                for s in [s for s, x in p.sessions.items() if not (x.last or x.done or x.at_screen or x.times is not None)]: del p.sessions[s]      # (there is nothing to know of it)
            for p in those("stopped"):
                if p.stopped["why"]: due.append(f"The agent in {p} stopped: {p.stopped['why']}."); p.stopped["why"] = None
        if due: log(f"done or stopped: {len(due)} project(s)"); away() and say(" ".join(due))
        for x in late: not_given(*x)


# ---------------------------------------------------------------- what the agents do now
#
# Asked for when somebody asks, or while a question is in the room (answered_there), and never kept: no hook tells that a question was answered at the screen, nor that a window was closed.

LIST_S = 2                                                  # so long a tool's own list is waited for: somebody waits for the answer
STATES = "waits for you", "working", "not known", "idle"    # what comes first is said of a project where several are true
SAYS = {"waits for you": ("waits at the screen", "wait at the screen"), "working": ("works", "work"), "not known": ("is open, and what it does is not known", "are open, and what they do is not known"), "idle": ("is open and has nothing to do", "are open and have nothing to do")}


def no_list(tool, why, last={}):
    """Told once, not each minute (glance)"""
    if why and last.get(tool) != why: log(why)
    last[tool] = why


def printed(tool, argv, read, seconds, what):
    """What READ makes of all that TOOL prints when it is started with ARGV, in the desk's own folder, so in none of the user's projects.  None, and why in the log: it did not come within SECONDS, or cannot be read"""
    got = []
    try: proc = without_screen(tool, argv, os.path.dirname(CONF["file"]), stdin=subprocess.DEVNULL)
    except OSError as e: no_list(tool + what, f"no {what} of {tool}: {e}"); return None
    def reads():
        try: got.append(read(proc.communicate()[0])); no_list(tool + what, None)
        except (ValueError, KeyError, TypeError, AttributeError): no_list(tool + what, f"the {what} of {tool} cannot be read: is it an older version?"); got.append(None)
    t = threading.Thread(target=reads, daemon=True); t.start(); t.join(seconds)      # (all of it has that time: a .cmd that is ended leaves what it started, and a folder may be on a network drive that is away)
    if not got: threading.Thread(target=halt, args=({"proc": proc},), daemon=True).start(); no_list(tool + what, f"no {what} of {tool} in {seconds} s")
    return got[0] if got else None


def listed(tool):
    """The sessions in TOOL's own list: {session: (where, state, what it waits for)}.  None: it has no list, or none that came in time and can be read.  What
    came is data: a state of ours, an id and a folder, of which only the name of the project and its worktree goes on"""
    if "now" not in TOOLS[tool]: return None
    argv, one = TOOLS[tool]["now"]
    def read(text):
        its = json.loads(text)
        if not isinstance(its, list): raise ValueError
        return {str(j.get("sessionId") or j.get("id") or j.get("pid")): (place_of(str(j["cwd"])), *one(j)) for j in its if real(str(j["cwd"])) != own}      # (the desk's own look at the limits is none of the user's agents)
    own = real(os.path.dirname(CONF["file"])); return printed(tool, argv, read, LIST_S, "list of the sessions")


LEFT_S, ANSWER_S = 60, 12                                   # the limits: so long they may take (3 to 8 s with a login, 2.1.358); and so long somebody who asked waits for them, as the Echo gives an answer up after 15 (CALL_S in direct_mcp.c)
ANEW_S, WORKED_S, STILL_S, WANTED_S = 300, 600, 3600, 172800      # so long they are not looked for again, also when nothing came: asking too often is refused for a while; so old they are told at once, while agents work here and
                                                            # while none did since (others may use the plan elsewhere; Claude Code shows its last ones for an hour, too: code.claude.com/docs/en/costs); and so long after a question they are kept fresh
left_lately = {}                                            # by tool, once somebody asked: when that was ("asked"), the last look ("look": when it began, whether it is over, and what came) and the last one that brought something ("last")


def look_left(tool, look, its):
    """How much of its limits is left, by TOOL itself, into LOOK, one of ITS"""
    argv, one, _ = TOOLS[tool]["left"]
    try:
        look["its"] = printed(tool, argv(), lambda text: next(filter(None, (one(json.loads(line)) for line in text.splitlines() if line.startswith("{"))), None), LEFT_S, "limits")
        if look["its"]: its["last"] = look
    finally: look["done"].set()


def look_anew(tool):
    """(lock held) TOOL's limits are looked for again, in the background, unless that was a short while ago.  (Who asks meanwhile waits for the same look)"""
    its = left_lately[tool]; look = its["look"]; now = time.time()
    if look and (not look["done"].is_set() or now - look["at"] <= ANEW_S and not begun_anew(look)): return
    look = its["look"] = {"at": now, "its": None, "done": threading.Event()}; threading.Thread(target=look_left, args=(tool, look, its), daemon=True).start()


def begun_anew(look): return any(at and look["at"] < at < time.time() for *_, at in look["its"] or ())      # one of the limits has, since LOOK


def worked_since(at): return any(p.run or p.working() or max(p.told, p.ended[0] if p.ended else 0) > at for p in list(Project.known.values()))      # (lock held) an agent did, here: the limits are others now


def fresh(look): return bool(look) and not begun_anew(look) and time.time() - look["at"] <= (WORKED_S if worked_since(look["at"]) else STILL_S)      # (lock held) LOOK is told at once, with its age


def look_ahead():
    """Somebody who asked how much is left asks again, so it is there by then: looked for when it has changed, that is while agents work and once after, and only while nobody is
    at the computer.  Where nobody asks, or none ever came, it is not looked for"""
    with lock: due = [t for t in says_left() if left_lately.get(t, {}).get("last") and time.time() - left_lately[t]["asked"] < WANTED_S and time.time() - left_lately[t]["look"]["at"] > ANEW_S and (worked_since(left_lately[t]["look"]["at"]) or begun_anew(left_lately[t]["look"]))]
    if due and away():
        with lock: [look_anew(t) for t in due]


def ahead():
    while True:
        began = time.time(); time.sleep(CONF["look_s"])
        if time.time() - began > CONF["look_s"] + 30: state["woke"] = time.time()      # (the computer slept)
        look_ahead(); look_after()


def says_left(): return [t for t in CONF["hooks"] or TOOLS if "left" in TOOLS[t]]


def when(at, now=None):
    """A moment as it is said, by this computer's clock; None when it is over or not known"""
    now = now or datetime.datetime.now(); at = at and datetime.datetime.fromtimestamp(at + 30)      # (what comes is a second or less before the full minute)
    if not at or at < now: return None
    minute, days = f":{at.minute:02}" if at.minute else "", (at.date() - now.date()).days
    return f"{f'on {at:%A} ' if 0 < days < 7 else f'on {at:%B} {at.day} ' if days else ''}at {at.hour % 12 or 12}{minute} {'PM' if at.hour > 11 else 'AM'}"


def limits():
    """The tool `limits`: how much of a plan is left, of each coding tool that says so.  Only what it said itself: nothing is reckoned from the past, and what did not come is
    not known.  What is fresh enough is told at once, with its age; what takes longer than an answer may is there for the next one"""
    out = []; until = time.time() + ANSWER_S
    for tool in [t for t in TOOLS if t in CONF["hooks"]] or TOOLS:
        name = TOOLS[tool]["name"]
        if "left" not in TOOLS[tool]: out.append(f"{name}: how much is left is not known. It does not tell the desk."); continue
        with lock:
            its = left_lately.setdefault(tool, {"look": None, "last": None}); its["asked"] = time.time(); look_anew(tool)
            look = its["last"] if fresh(its["last"]) else its["look"]
        if not look["done"].wait(max(0, until - time.time())): out.append(f"{name} is still looking how much is left. The user can ask again in half a minute."); continue
        if not look["its"]: out.append(f"{name}: how much is left is not known. The user can see it {TOOLS[tool]['left'][2]}."); continue
        old = int((time.time() - look["at"]) / 60); ago = f"{old} minute{'s' * (old > 1)} ago" if old else "just now"
        out.append(f"{name}, looked up {ago}: " + "; ".join(f"{int(100 - used)}% of {limit} is left" + (f", it starts anew {when(at)}" if when(at) else "") for limit, used, at in look["its"]) + ".")
    return "\n".join(out) + "\nNo more is known. Say how old it is where it is not from just now.", False


def by_hooks(tree, s, a):
    """One session as its own hooks told of it"""
    asks = a.last[0] == "asks" and written(a.writes) < a.at + 3      # (it writes again once it goes on)
    return tree, s, "waits for you" if asks else "working", (" with a question" if a.last[1] == "question" else " for a permission") + time.strftime(", since %H:%M", time.localtime(a.at)) if asks else ""


def sessions_now():
    """Each open session as (where, session, state, what it waits for).  The tool's own list says it.  The hooks add what that cannot know: that one which rests goes on
    by itself, and what it told while the list was made.  Where there is no list they are all there is"""
    began = time.time(); lists = {t: listed(t) for t in TOOLS}; out = []
    with lock: told_ = at_work()
    for tool, its in lists.items():
        known = {s or (t, s): (t, a) for t, s, a in told_ if a.tool == tool}; home = plain(os.path.dirname(TOOLS[tool]["install"].file())) + "/"
        for s, (tree, state, wants) in (its or {}).items():
            t, a = known.pop(s, (tree, None))
            out.append(by_hooks(t, s, a) if a and state != "waits for you" and (a.last[0] == "pauses" or a.at > began - 1) else (t, s, state, wants))
        for s, (t, a) in known.items():                     # not in the list: it has ended without a word, unless it began just now, or belongs to a profile that is not the list's
            if its is None or a.at > began - 5 or not plain(a.writes).startswith(home): out.append(by_hooks(t, s, a))
    return out


# Claude Code goes on by itself once its limit is over, in a session that stayed open, and often does not (code.claude.com/docs/en/interactive-mode, "Wait for a usage limit to reset").  One that did
# is heard of: what it goes on with passes UserPromptSubmit, as that page says of a hook that blocks it.  One that did not stands idle in the tool's own list.  Anything else is not known, and nothing is said
limited = {}                                                # by session, until anything is heard of it again: when the limit that it stopped at ends, as its tool said, and whether that was looked at.  It is lost when the desk starts anew


def over(x):
    """X, one of those, had its time to go on by itself, on a computer that was awake.  (Claude Code takes up to two minutes, and after a limit that it hits again up to six: read in its program, 2.1.358)"""
    return max(x["at"], state["woke"]) + 8 * CONF["look_s"] < time.time()


def not_gone_on(its):
    """(lock held) Those of ITS (sessions_now) that have not gone on though their limit is over: (where, session)"""
    return [(t, s) for t, s, how, _ in its if how == "idle" and s in limited and over(limited[s])]


def still_there(trees):
    """That the agents in TREES, one for each, have not gone on"""
    names = sorted({str(t.project) for t in trees}); many = len(trees) > 1
    return f"The limit is over. The agent{'s' * many} in {' and '.join(filter(None, [', '.join(names[:-1]), names[-1]]))} {'have' if many else 'has'} not gone on."


def look_after():
    """Some minutes after a limit is over it is looked once who has not gone on, and the room hears it in one sentence"""
    with lock: due = [x for x in limited.values() if over(x) and not x["looked"]]
    if not due: return
    its = sessions_now()
    with lock:
        for x in due: x["looked"] = True
        trees = [t for t, s in not_gone_on(its) if any(limited[s] is x for x in due) and wanted(t, True)]; words = trees and still_there(trees)
    if words and away(): say(words)


def standing(its):
    """(lock held) What is so of each project where something waits or works, of the sessions ITS (sessions_now) and of what the desk itself has: where one agent waits
    and another works, it waits.  And those of ITS that have no line of their own, what waits first"""
    waits = rows(); said = {w["agent"][1] for _, w in waits if "agent" in w} | {p.run["session"] for p in those("run")}      # (of these there is a line of their own)
    its = sorted((x for x in its if x[1] not in said), key=lambda x: STATES.index(x[2]))
    now = {**dict.fromkeys([w["project"] for n, w in waits if n] + ([state["question"]["project"]] if state["question"] else []), "waits for you")}
    for p, how in [*((p, "working") for p in those("run")), *((t.project, how) for t, _, how, _ in its if how != "idle")]: now.setdefault(p, how)
    return now, its


def glance():
    """The clock of an Echo with a screen has a line of what waits and what works (src/hassmic/direct_now.c): it is told the projects' names when that changes, and all of it
    anew when it reads our tools, as it does when it or this computer was away.  The hooks say when to look.  What they do not tell, such as a window that was
    closed, is seen after look_s; while nothing waits or works, nothing is looked for"""
    knew, at = None, 0
    while True:
        time.sleep(1)
        try:
            with lock: told_ = at_work()
            its = [by_hooks(*x) for x in told_]
            with lock: knows = standing(its)[0], sorted((str(t), str(s), how) for t, s, how, _ in its)
            if knows != knew or time.time() - at > CONF["look_s"] and (state["now"] or knows[0]):
                its = sessions_now(); knew, at = knows, time.time()
                with lock: state["now"] = {str(p): how for p, how in standing(its)[0].items() if how in STATES[:2]}
            if time.time() < state["tell"]: continue
            state["tell"] = time.time() + CONF["look_s"]; tell_now(); state["tell"] = 0      # (not reached: it asks for our tools once it is)
        except (OSError, ValueError, KeyError): pass


# ---------------------------------------------------------------- work by voice

NOW_UNASKED = "Tasks by voice may now change files and run commands in {} without asking."


def auto(p):
    """What starts the agent of P, a project of the settings, in the mode that works without asking: nothing, unless its user said yes to that and the tool has one"""
    return TOOLS[p["tool"]]["auto"][0] if p.get("auto_mode") is True and "auto" in TOOLS[p["tool"]] else []


def start(project, p, task, session):
    """The agent of PROJECT gets TASK, in its own way without a screen, by the settings P that the task was said back with.  Why not, or None"""
    tool = TOOLS[p["tool"]]; why = tool["widest"]()
    if why: return why
    try:
        proc = without_screen(p["tool"], tool["argv"](session) + auto(p), project.folder, stdin=subprocess.PIPE)
    except OSError as e: log(f"could not start the agent in {project}: {e}"); return "its program could not be started on the computer"
    run = project.run = {"project": project, "tool": p["tool"], "proc": proc, "session": session, "since": time.strftime("%H:%M"), "said": "", "error": False, "refused": 0, "stopped": False, "mode": auto(p), "begun": False, "auto": False}      # (begun: its first line came, which says whether it works without asking: auto)
    project.goes_on = None
    try: proc.stdin.write(task); proc.stdin.close()
    except OSError: pass
    threading.Thread(target=follow, args=(run,), daemon=True).start(); log(f"started: {project}, {'going on in its session' if session else 'a new session'}")


@under_way()
def follow(run):
    tool = TOOLS[run["tool"]]
    for line in run["proc"].stdout:
        try: j = json.loads(line)
        except ValueError: continue
        if isinstance(j, dict): tool["line"](j, run)
        if run.get("unasked") and not run["error"]: log(f"{run['project']}: it would ask nothing, so it is ended"); run["error"] = True; halt(run)
    code = run["proc"].wait(); project = run["project"]; bad = run["error"] or code != 0
    with lock:
        if project.run is run: project.run = None
        project.goes_on = run["session"], run["tool"], run["mode"]; keep(project.tree(), run["said"])
        ended(project, "was stopped" if run["stopped"] else "stopped with an error" if bad else "finished")
    log(f"ended: {project}, {'stopped' if run['stopped'] else 'an error' if bad else 'done'}, refused {run['refused']}")
    with lock: w = project.kept.pop(run["session"], None)
    if w: not_given(w, "it was stopped" if run["stopped"] else "it had ended")
    if not run["stopped"] and wanted(project.tree(), bad): say(f"The agent in {project} {'stopped with an error' if bad else 'is done'}." + ("" if bad else in_short(run["said"])) + (f" It was refused {run['refused']} {'thing' if run['refused'] == 1 else 'things'} that nobody could allow by voice." if run["refused"] else "")
                                                           + (" It was not in its auto mode, so it could change files only if your settings let it." if run["mode"] and not run["auto"] else " It worked in auto mode, by your own settings." if run["auto"] and not run["mode"] else ""))


def halt(run):
    """Ends a run and what it started (Claude Code ends its commands itself when it is told to end, code.claude.com/docs/en/headless)"""
    try:
        if os.name == "nt": subprocess.run(["taskkill", "/PID", str(run["proc"].pid), "/T", "/F"], capture_output=True, **QUIET)
        else: os.killpg(run["proc"].pid, signal.SIGTERM)
    except OSError: pass


def who_works(project):
    """The agents that work in PROJECT now, or wait there in the middle of their work: (the run that a voice started, or None; the sessions of all others, and where each is)"""
    with lock: run = project.run
    its = sessions_now()
    with lock: return run, {s: t for t, s, how, _ in its if t.project == project and how != "idle" and not left_by(s) and not (run and s == run["session"])}      # (one that comes back by the clock stands in its tool's list as working, but its stop is over)


def not_allowed(w):
    """Why the task W may not be handed over any more, or None: the room heard what holds for it, and that is so only as long as its project's settings are the same"""
    now = CONF["projects"].get(w["project"]); return "work by voice is off" if not CONF["work"] or not now else "the settings of its project were changed meanwhile" if now != w["settings"] else None


def asks_nothing(tool, unasked):
    """Why a voice may add nothing to a session of TOOL, or None: as a task may not start in the mode that asks nothing, no words go to one that is in it"""
    return unasked or (UNASKED if TOOLS[tool]["widest"]() else None)


def hand_over(tool, session, tree, what, unasked):
    """(lock held) A turn of SESSION is over, in TREE, or the session is.  The task that was kept for it, if there is one, and why it does not get it, or None.  It is kept no longer, whichever it is"""
    w = next((p.kept.pop(session) for p in those("kept") if session in p.kept), None) if what and what[0] in ("done", "pauses", "ends") else None
    if not w: return None, None
    return w, "it was stopped" if what[0] == "ends" else "it did not stop in time" if time.time() > w["until"] else "it works in another folder now" if tree.project is not w["project"] or w["only_there"] and tree is not w["tree"] else not_allowed(w) or asks_nothing(tool, unasked)


def not_given(w, why):
    """The room hears that an agent did not get a task that was kept for it; if it cannot be said now, it is told once when somebody asks what the agents do"""
    log(f"{w['project']}: what was kept for the agent was not handed over: {why}"); words = f"The {agent_in(w['tree'])} did not get your task, because {why}: {w['task']}"
    if not wanted(w["tree"], True) or not say(words): state["unsaid"] = w["project"], words


# ---------------------------------------------------------------- what the speaker's AI can do here (MCP)

def tools():
    # The words of a tool are the same whatever the settings: of several computers it is one tool only then (direct_mcp.c shared)
    trees = [t for p in CONF["projects"] for t in p.busy_trees() if len(p.busy_trees()) > 1]; names = sorted(map(str, [*CONF["projects"], *trees])); which = {"type": "string", "enum": names, "description": "The project, or one of its worktrees"}
    out = [{"name": "agents", "title": "Coding agents", "description": "The coding agents on the user's computer: which of them wait for the user and what for, which work, and which finished lately. "
                                             "For \"what are my agents doing?\" and \"is anything waiting for me?\", and with a project for \"is shop done?\". "
                                             "Where you have no tool work, no task can be handed to them by voice yet. When the user wants that (\"ask shop to fix the test\"), tell them how it is switched on: in a terminal on that computer, .echo-desk/desk work, and then the project's folder.",
            "inputSchema": {"type": "object", "properties": {"project": {"type": "string", "description": "Only when the user names one: this project alone"}}},
            **({"_meta": {"echo-direct/names": names}} if names else {}),        # what a voice may call by name: the speaker's ears are told
            "outputSchema": {"type": "object", "properties": {"projects": {"type": "array", "items": {"type": "object", "properties": {
                "project": {"type": "string"}, "state": {"type": "string", "enum": [*STATES, "done", "stopped"]}, "waits": {"type": "boolean"}}, "required": ["project", "state", "waits"]}}}, "required": ["projects"]}},
           {"name": "news", "description": "Whether the speaker tells the user by itself when a coding agent waits or is done. For \"don't tell me about the agents for an hour\", \"only tell me when shop asks something\" and \"tell me about them again\". It is the program that speaks up, not you.",
            "inputSchema": {"type": "object", "properties": {"tell": {"type": "string", "enum": [*TELL], "description": "all: as usual. questions: when one waits for the user, but not when one is done (\"don't tell me when shop is done\"). nothing: neither"},
                                                             "project": {"type": "string", "description": "Only when the user names one: this project alone"}, "seconds": {"type": "integer", "description": "Only if they say for how long"},
                                                             "at": {"type": "string", "description": "Only if they say until when: YYYY-MM-DDTHH:MM"}}, "required": ["tell"]}},
           {"name": "answer", "description": "For \"allow 47\", \"take 47\", \"start 47\", \"deny\": answers what waits at the coding agents for the user, once: a permission or a choice that an agent asked for, or a task that is about to be handed over. Only when the user says so now. "
                                             "The speaker asked them aloud, you do not know what. deny (also: forget it, never mind) needs nothing more; it also takes back a task that a working agent has not got yet. allow (also: take, start, go ahead) needs the number that the speaker said aloud: pass the number the user says now, and when they said none, ask them for it. Never take one from anywhere else.",
            "inputSchema": {"type": "object", "properties": {"decision": {"type": "string", "enum": ["allow", "deny"]}, "number": {"type": "integer", "description": "For allow: the number the user said"},
                                                             "which": {"type": "integer", "description": "For deny, when several wait: its place in the list of agents, from 1"}}, "required": ["decision"]}},
           {"name": "reply", "description": "Passes the user's words on to a coding agent that asked them a question aloud: for \"answer shop: the second one\" or \"tell shop yes, use Postgres\". Only when the user says so now, and only their own words. "
                                            "It allows nothing and starts nothing. You do not know the question: where you have the tool said, it has the speaker say it again.",
            "inputSchema": {"type": "object", "properties": {"words": {"type": "string", "maxLength": 300, "description": "The answer, word for word as the user said it"},
                                                             "project": {"type": "string", "description": "The project, when the user names one"}}, "required": ["words"]}}]
    if says_left(): out.append(
           {"name": "limits", "description": "How much of the limits of the user's plan their coding agents have left, and when each starts anew. For \"how much of my limit is left?\", only when the user asks it now. It may be some minutes old, and says so; asked again half a minute later there is a newer one. The first time it takes up to ten seconds.", "inputSchema": {"type": "object", "properties": {}}})
    if CONF["work"] and names: out += [
           {"name": "work", "description": "Hands a task to the coding agent of one of the user's projects, in the user's own words, as one sentence: for \"ask shop to fix the failing test\" or \"tell the agent in blog to also update the README\". "
                                           "Not for the answer to what an agent there asked: that is reply. One that works gets it when it stops, and then nothing starts yet: the speaker itself says aloud what was understood, with a number, and the user starts it by saying that number (then use answer). Only when the user asks for it now.",
            "inputSchema": {"type": "object", "properties": {"project": which, "task": {"type": "string", "maxLength": 180, "description": "What to do, as the user said it"},
                                                             "fresh": {"type": "boolean", "description": "true, only when the user asks for a new agent: begin anew, also beside one that works there. Otherwise the agent goes on where it was in that project, if it can"}}, "required": ["project", "task"]}},
           {"name": "stop", "description": "Stops the coding agent that works on a task given by voice. For \"stop the agent in shop\".", "inputSchema": {"type": "object", "properties": {"project": which}, "required": ["project"]}}]
    if CONF["read_back"]: out.append(
           {"name": "said", "description": "Has the speaker read aloud, in a sentence or two, what a coding agent wrote last. For \"what did it say?\" or \"what did it do?\". The text does not come back here: the speaker says it itself.",
            "inputSchema": {"type": "object", "properties": {"project": {"type": "string", "description": "The project, when the user names one"}}}})
    for t in out: t.setdefault("_meta", {})["echo-direct/goes-by"] = {"agents": "", "news": "", "limits": "", "answer": "number"}.get(t["name"], "project")      # of several computers at one Echo: whose a call is (src/hassmic/direct_mcp.h MCP_GOES)
    return out


def rows():
    """(lock held) What waits for a number, the oldest first, with its first one; a task that nobody started in time is forgotten.  Then what is kept for an agent that works"""
    tasks = [p.task for p in those("task") if time.time() <= p.task["until"]]
    return sorted(((w["numbers"][0], w) for w in asked + tasks if w["numbers"]), key=lambda r: r[1]["since"]) + [(None, w) for p in those("kept") for w in list(p.kept.values())]


def row(w):
    if w is w["project"].kept.get(w.get("to")): return f"The {agent_in(w['tree'])} gets a task from the user when it stops: {w['task']}"
    if w["kind"] == "task": return f"A task for the {agent_in(w['tree'])} waits: {w['task']} The user can start it with the number that was said aloud, or have it forgotten."
    if w["question"]: return f"The {agent_in(w['tree'])} waits: it asked the user a question aloud, with a number for each choice. The user can say the number of one."
    return f"The {agent_in(w['tree'])} waits: it {w['wants']}. The user can allow it with the number that was said aloud, or deny it."


def agents(only=None):
    """The tool `agents`: what the AI is told, and the same as a table for a screen, a row for each project.  Where one agent waits and another works, it waits.
    ONLY: of this project and no other, for what a result holds is said aloud"""
    its = sessions_now(); its_own = lambda p: only in (None, p)
    with lock:
        at = {t for t, _, how, _ in its if how != "idle"}; waits = rows(); now, its = standing([x for x in its if its_own(x[0].project)]); now = {p: how for p, how in now.items() if its_own(p)}
        lines = [f"{i + 1}. {row(w)}" for i, (_, w) in enumerate(waits) if its_own(w["project"])]      # (its place among all, as `answer` counts)
        if state["question"] and its_own(state["question"]["project"]): lines.append(f"The {agent_in(state['question']['tree'])} asked the user a question and waits for the answer in words.")
        lines += [f"The {agent_in(p.tree(), at)} works on a task given by voice, since {p.run['since']}." for p in those("run") if its_own(p)]
        if state["unsaid"] and its_own(state["unsaid"][0]): lines.append(state["unsaid"][1]); state["unsaid"] = None
        late = [t for t, _ in not_gone_on(its)]; lines += [still_there(late)] if late else []
        past = {p: p.ended for p in sorted(filter(its_own, those("ended")), key=lambda p: p.ended[0])[-5:] if p not in now}; idle = {t.project: "idle" for t, _, how, _ in its if how == "idle" and t.project not in now and t.project not in past}
        alike = [(place(t, at), how, wants) for t, _, how, wants in its if how != "idle" or t.project in idle]
        lines += [(f"The agent in {where}" if alike.count(x) == 1 else f"{alike.count(x)} agents in {where}") + (", " if "," in where else " ") + SAYS[how][alike.count(x) > 1] + wants + "." for x in dict.fromkeys(alike) for where, how, wants in [x]]
        lines += [f"The {who} in {p} {what}" for p, (_, _, who, what) in past.items()]
        all_ = {**{p: how for p, (_, how, *_) in past.items()}, **now, **idle}; order = lambda p: STATES.index(all_[p]) if all_[p] in STATES[:3] else 3 + (all_[p] == "idle")
    return "\n".join([*(lines or [f"No agent waits or works{f' in {only}' if only else ''}, and none finished lately."]), *(words for x, words in held_back().items() if not only or x and its_own(x.project if isinstance(x, Tree) else x))]), {"projects": [{"project": str(p), "state": all_[p], "waits": all_[p] == "waits for you"} for p in sorted(all_, key=order)]}


def call(name, a):
    """What the AI is told, and whether that is an error.  Every word of it is ours or the user's own: nothing an agent wrote goes through here"""
    if name == "answer" and a.get("decision") in ("allow", "deny"): return answer(a)
    if name == "reply": return reply_to(a)
    if name == "limits": return limits()
    if name == "news": return news(a)
    if name == "work" and CONF["work"]: return work(a)
    if name == "stop" and CONF["work"]:
        with lock: p, tree, which = meant(those("run"), a.get("project")); run = p and tree in (None, p.tree()) and p.run
        if not run: return which or "No agent works there on a task given by voice. One at the screen is stopped at the screen.", True
        run["stopped"] = True; halt(run); return f"Stopped: the agent in {run['project']}.", False
    if name == "said" and CONF["read_back"]:
        with lock: told_of = [p for p in list(Project.known.values()) if p.heard is not None]; p, tree, which = meant(told_of, a["project"]) if a.get("project") else (state["last"], None, None); words = p and (tree or p).heard
        if words is None: return which or ("No agent has finished anything here yet." if not a.get("project") else "Nothing is known of an agent there. There are: " + (", ".join(map(str, told_of)) or "none")), True
        p = tree.aside() + "," if tree else p
        if not say(f"The agent in {p} said: {words}" if words else f"The agent in {p} wrote nothing that I read aloud. It is on your screen."): return "The speaker cannot say it now: it is on do not disturb, or off.", True
        return f"The speaker itself reads it aloud, right after your answer. Your answer only leads over to it: Here is what the agent in {str(p).rstrip(',')} wrote last.", False      # (an answer that says "it reads that out now" stays in the conversation, and the next "don't let it do that" was meant for the reading)
    return "No such tool, or no decision.", True


def answer(a):
    with lock:
        waits = rows(); numbered = [n for n, _ in waits if n]
        if not (waits if a["decision"] == "deny" else numbered): return "Nothing waits to be allowed, denied or started." + (" An agent asked a question: its answer goes there with reply." if state["question"] else ""), True
        if a["decision"] == "deny":
            if not numbered and not a.get("which") and time.time() < state["over"]:      # (said to a question that was answered at the screen a moment ago: it does not take what is kept instead)
                return "Nothing was denied: the question that was asked aloud is over, answered at the screen or too late. What is left is kept for an agent. If the user means that, pass its place as which:\n" + "\n".join(f"{i + 1}. {row(w)}" for i, (_, w) in enumerate(waits)), True
            which = 1 if len(waits) == 1 else a.get("which") or (1 if len(numbered) == 1 else None)      # (without a place: what was just asked aloud, before what is only kept)
            if not isinstance(which, int) or not 1 <= which <= len(waits): return "Several wait. Ask the user which one, and pass its place as which:\n" + "\n".join(f"{i + 1}. {place(w['tree'])}: {w.get('wants') or 'a task'}" for i, (_, w) in enumerate(waits)), True
            number, w = waits[which - 1]; p = w["project"]
            if w["kind"] == "task": p.task = None if number else p.task; number or p.kept.pop(w["to"]); return f"Forgotten: the task for the agent in {place(w['tree'])}.", False
            if w["question"]: w["answered"].set(); return f"The question of the {agent_in(w['tree'])} is left to the screen.", False
        else:
            if locked(): return "Wrong numbers were said three times: for a while nothing can be allowed or started by voice.", True
            number = a.get("number"); w = next((w for n, w in waits if n and isinstance(number, int) and number in w["numbers"]), None)
            if not w:
                state["wrong"] += 1
                if state["wrong"] < 3: return "That is not the number that was said aloud. Ask the user for the number they heard.", True
                state["wrong"], state["locked"], state["locks"] = 0, time.time() + min(CONF["lock_s"] * 2 ** state["locks"], 86400), state["locks"] + 1      # (twice as long each time, a day at most, until a right one comes)
                for n, x in waits:                          # three wrong numbers: all that waits is the screen's, and nothing new is asked by voice for a while
                    if not n: continue                      # (kept for an agent: that had its number)
                    if x["kind"] == "task": x["project"].task = None
                    else: x["answered"].set()
                return "That was the third wrong number: for a while nothing can be allowed or started by voice. What waited is left to the screen.", True
            state["wrong"] = state["locks"] = 0
            if w["kind"] != "task" and w["answered"].is_set(): return "That is answered already.", True
            if w["kind"] == "task":
                p = w["project"]; p.task = None; off = not_allowed(w)
                if off: return f"Not done: {off}. The user has to say the task again.", True
                if w["name"] not in (str(p), w["tree"].aside()): return f"Not done: what was called {w['name']} when that was said is called {p} now, to tell it from another one. Ask the user to say the task again.", True
                works = {*p.working()}; run = p.run
                if (w["to"] in p.kept if w["to"] else p.kept) or (w["to"] not in works and not (run and run["session"] == w["to"]) if w["to"] else run or works - w["there"]):
                    return f"Not done: what works in {p} has changed since that was said. Ask the user to say the task again.", True
                if w["to"]:
                    w["until"] = time.time() + CONF["keep_s"]; p.kept[w["to"]] = w; log(f"kept for the agent in {p}, until it stops")
                    return f"The {agent_in(w['tree'])} gets it when it stops.", False
                why = start(w["project"], w["settings"], w["task"], w["session"])
                return (f"Not started: {why}.", True) if why else (f"Started: the agent in {w['project']}." + ("" if wanted(p.tree(), False) else " The speaker does not say when it is done, as the user wished."), False)
            if w["question"]: w["decision"] = w["numbers"].index(number); w["answered"].set(); return f"The {agent_in(w['tree'])} gets that choice. The speaker itself says which one, right after your answer.", False
        w["decision"] = a["decision"]; w["answered"].set()
        return f"{'Allowed, this once' if a['decision'] == 'allow' else 'Denied'}: the agent in {place(w['tree'])}, {w['wants'].replace('wants to', 'to', 1)}.", False


def work(a):
    """A task is said back with a number, and waits for it.  Where one agent works, it is for that one, when it stops; where several do, in other worktrees, the user
    says which: "shop login".  Nobody guesses.  Nor whether they are the answer to what the agent there asks: it may have begun to ask while they were said"""
    with lock: q = state["question"]; p, tree, _ = meant([q["project"]], a.get("project")) if q and not q["answered"].is_set() and not a.get("fresh") else (None, None, None)
    if p and tree in (None, q["tree"]): return f"Not handed over: the {agent_in(q['tree'])} asks the user something and waits for the answer. Did the user hear that, and are these words the answer? Then use reply. If not, say that it waits for an answer first.", True
    project, tree, which = meant(CONF["projects"], a.get("project")); task = as_a_voice(a.get("task") or "")
    if not project: return which or "No such project. The user listed: " + ", ".join(sorted(map(str, CONF["projects"]))), True
    if not 3 <= len(task) <= 180: return "A task is one plain sentence of at most 180 letters. Ask the user to say it shorter.", True
    if re.search(r"://|www\.", task, re.I): return "A task cannot have a web address in it. Ask the user to say it without a web address.", True
    if locked(): return "Wrong numbers were said three times: for a while nothing can be allowed or started by voice.", True
    run, others = who_works(project); fresh = a.get("fresh"); named = bool(tree); which = meant(CONF["projects"], a["project"])[2]
    if which: return which, True                            # (another one of that name was only seen by looking who works)
    with lock:
        own = project.tree(); at = {*others.values()} | ({own} if run else set())
        if tree: others = {s: t for s, t in others.items() if t is tree}; run = run if tree is own else None
        n = len(others) + bool(run)
        if tree not in (None, own) and (fresh or not n): return f"{'A new agent starts' if fresh else f'No agent works in {tree} now, and a new one starts'} in the project's own folder only. Ask the user whether to hand the task to {project}.", True
        its = CONF["projects"][project]
        if (fresh or not n) and not tasks([its["tool"]]): return f"{TOOLS[its['tool']]['name']} cannot be started by voice. Its agent in {project} gets a task only while it works. Nothing was handed over.", True
        if run and fresh: return f"The agent in {project} works already. The user can wait until it is done, or have it stopped.", True
        if fresh or not n: to, tree = None, own
        elif n > 1 and not tree and len(at) > 1: return f"{n} agents work in {project}: {', '.join(sorted(map(str, at)))}. Ask the user which one is meant, or whether a new agent shall do it beside them (fresh).", True
        elif n > 1: return f"{n} agents work in {place(tree or min(at, key=str), at)}, and by voice nobody can say which one is meant. The user can wait, or ask for a new agent beside them (fresh).", True
        else:
            to, tree = (run["session"], own) if run else next(iter(others.items())); x = project.working().get(to); agent = agent_in(tree, at)
            if to in project.kept: return f"The {agent} already has a task to come when it stops: {project.kept[to]['task']} It takes one at a time. The user can take that back (answer with deny), or wait.", True
            if run and not run["begun"]: return f"The {agent} is just beginning. Ask the user to say it again in a moment.", True
            if not run and not x: return f"An agent works in {place(tree, at)} that cannot be told anything: it was started before this computer was connected. The user can wait, start it anew, or ask for a new agent beside it (fresh).", True
            why = x and asks_nothing(x.tool, x.unasked)
            if why: return f"The {agent} can be told nothing by voice: {why}.", True
        may = " It works by what you set at the screen." if to and not run else " It may change files and run commands without asking." if (run["auto"] if run else auto(its)) else " It changes files only if your settings let it."
        there = {*project.working()}; session, *begun = project.goes_on or (None,)
        if fresh or begun != [its["tool"], auto(its)]: session = None
        w = project.task = {"kind": "task", "project": project, "tree": tree, "only_there": named or len(at) > 1, "name": place(tree, at) if to else str(project), "task": task, "settings": its, "session": session, "to": to, "there": there, "since": time.time(), "until": time.time() + CONF["wait_s"], "numbers": []}
    [number] = numbers_for(w)
    log(f"a task for {project}: {len(task)} letters, said back")
    whom = f"When the {agent} stops, it gets" if to else f"For {'the' if session else 'one more' if n else 'a new'} agent in {project}, I understood"
    words = f"{whom}: {task}{'' if task[-1] in '.!?' else '.'}{may} Say: start {number}, or forget it."; whole = len(words.encode()) <= LONGEST
    if whole and say(words):
        w["aloud"] = time.time()
        return f"Nothing has started. Right after your answer the speaker itself says aloud what it understood, and a number. Your answer only leads over to it: Here is what I understood for {place(tree, at)}. When the user says the number, use answer with allow and that number. Do not repeat the task, and do not guess a number.", False      # (not that it says so now: `said`)
    with lock: project.task = None if project.task is w else project.task
    if not whole: return "That is too long to be said back whole. Ask the user to say the task shorter.", True
    return "The speaker cannot say it back now: it is on do not disturb, or off. So nothing can be started by voice.", True


def mcp(m):
    if not isinstance(m, dict) or "id" not in m: return 202, None
    method, p = m.get("method"), m.get("params") if isinstance(m.get("params"), dict) else {}
    if method == "initialize": r = {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}}, "serverInfo": {"name": "desk", "version": "1"}}
    elif method == "tools/list": r = {"tools": tools()}; state.update(read=True, shown=None, tell=0)      # (glance)
    elif method == "tools/call":
        a = p.get("arguments") if isinstance(p.get("arguments"), dict) else {}
        if p.get("name") == "agents":
            only, _, why = seen_as(a["project"]) if a.get("project") else (None, None, None)
            (text, data), bad = (f"Not found: {why}", None) if why else agents(only), bool(why)
        else: (text, bad), data = call(p.get("name"), a), None
        log(f"the speaker's AI used {p.get('name')}"); r = {"content": [{"type": "text", "text": text}], "isError": bad, **({"structuredContent": data} if data else {})}
    elif method == "ping": r = {}
    else: return 200, {"jsonrpc": "2.0", "id": m["id"], "error": {"code": -32601, "message": "Method not found"}}
    return 200, {"jsonrpc": "2.0", "id": m["id"], "result": r}


class Desk(socketserver.StreamRequestHandler):
    """The desk's side of `through`"""
    timeout = 120                                           # (one that says nothing for so long)

    def handle(self):
        """Who it is comes first: of a stranger nothing is read but a line, and it gets nothing but a proof that is good for nothing else"""
        key, hello = CONF["agents_key"].encode(), self.rfile.readline(100).split()
        if hello[:1] == [b"POST"] and not state["old"]: state["old"] = True; log("a coding agent still has the hooks of an older desk, which are not answered: start it anew. If this comes again, paste a new line from the Echo's page")
        if hello[:2] != [b"desk", b"1"] or len(hello) != 3: return      # (nor has a web page anything to say here: a browser cannot begin so)
        mine = os.urandom(16).hex(); self.wfile.write(f"{mine} {proof(key, 'hassmic desk here 1', self.server.server_address[1], hello[2], mine)}\n".encode())
        tool, size, body_sum, sign = self.rfile.readline(200).split()
        if not hmac.compare_digest(sign, proof(key, "hassmic desk ask 1", hello[2], mine, tool, size, body_sum).encode()): return
        body = self.rfile.read(int(size)); tool = tool.decode()
        if sum_of(body).encode() != body_sum or tool not in (*TOOLS, "desk"): return
        j = json.loads(body); stops = tool == "desk" and j.get("stop")
        if tool == "desk" and not ("say" in j or "ask" in j): out = {"read": bool(state.get("read"))}      # the desk's own commands: whether the Echo has read its tools, and that it is to end
        else: out = self.agent(tool, j)
        out = json.dumps(out).encode(); self.wfile.write(proof(key, "hassmic desk answer 1", hello[2], mine, body_sum, out).encode() + b"\n" + out)
        if stops: threading.Thread(target=lambda: (time.sleep(0.3), leave(), os._exit(0))).start()

    @under_way()
    def agent(self, tool, j):
        """What an agent tells or asks: what it is answered, however long that takes"""
        if tool == "desk": return by_itself(j, self.connection)
        what, its = TOOLS[tool]["read"](j); cwd, session, agent = (str(its.get(k) or "") for k in ("cwd", "session", "agent")); writes, unasked = its.get("writes"), its.get("unasked"); tree = place_of(cwd); project = tree.project
        if not re.fullmatch(r"\w[\w-]{0,99}", session): session = None      # (it is an argument of a program later)
        with lock:
            run = project.run                               # one that we started tells of its end itself.  Its own prompt may be heard of here before its first line is read: that is its session
            if run and not run["session"] and what and what[0] == "works" and plain(real(cwd)) == plain(project.folder): run["session"] = session
            ours = bool(run and session and run["session"] == session); w, why = hand_over(tool, session, tree, what, unasked)
            if w and not why: what = ("works",); log(f"{project}: the agent stopped, and got what was kept for it")
            if what and not ours: told(tree, tool, session, cwd, what, writes, unasked)
            if what and what[0] == "works": [w.update(left=True) for w in asked if w["agent"] == (project, session, agent)]      # (it asks no longer: answered at the screen)
        if w and why: threading.Thread(target=not_given, args=(w, why), daemon=True).start()      # (the tool does not wait for the room)
        elif w: return TOOLS[tool]["more"](f"While you worked, your user said this aloud in the room, for you to do next, and confirmed it there. Speech recognition wrote it down, so a word may be wrong: {w['task']}")
        if what and what[0] == "asks":
            decision = asks(tree, *what[1:], ours, self.connection, (project, session, agent), tool, writes)
            with lock:
                its = project.working().get(session)
                if decision is not None and its: its.at, its.last = time.time(), ("works",)      # (answered in the room, so it goes on)
            return TOOLS[tool]["answer"](decision, j)
        return {}


class Door(socketserver.ThreadingTCPServer):
    daemon_threads = True; request_queue_size = 64
    allow_reuse_address = os.name != "nt"                   # (there it would let a second program have the same port)
    def handle_error(self, *a): pass                        # (one that hangs up is no news)


def tell():
    """The Echo reads the desk's tools anew when they are others (a project was added): MCP's own note for that"""
    now = json.dumps(tools())
    if now != state["told"]: post({"jsonrpc": "2.0", "method": "notifications/tools/list_changed"}); state["told"] = now


def unasked_in(): return {p for p, its in CONF["projects"].items() if CONF["work"] and auto(its)}      # the projects where a task by voice may work without asking


def widened(before):
    """The room hears of each project where that was not so BEFORE, whoever changed it: any program of the user can.  Not now: when somebody asks what the agents do.  Where it is so now"""
    now = unasked_in()
    for p in now - before:
        words = NOW_UNASKED.format(p)
        if not say(words): state["unsaid"] = p, words
    return now


def stay():
    """The settings are read anew when their file changes"""
    stamp = os.stat(CONF["file"]).st_mtime; wide = unasked_in()
    while True:
        time.sleep(2)
        try:
            now = os.stat(CONF["file"]).st_mtime
            if now != stamp: load(CONF["file"]); stamp = now; log("the settings were read anew"); wide = widened(wide); tell()
        except (Exception, SystemExit): pass               # (half written, or nothing that can be read: again in a moment.  The Echo not reached: it is told of other tools before the next wait)


def reply(m):
    """What the Echo asked, answered: the answer is a request of its own"""
    try:
        with under_way(isinstance(m, dict) and m.get("method") == "tools/call"):
            out = mcp(m)[1]
            if out is not None: post(out)
            tell_soon()
    except Exception as e: log("an answer did not reach the Echo:", repr(e))


def moved():
    """The Echo has another address?  It is looked for by its name in the network, and the one of that name that proves to know our key is it"""
    s = CONF["speaker"]; old = re.sub(r"^\w+://|[:/].*$", "", s["url"])
    try:
        if not s.get("name"): return
        new = socket.gethostbyname(s["name"]); url = s["url"].replace("//" + old, "//" + new, 1)
        if new == old: return
        speaker("ping", {}, url=url)
        with changed(CONF["file"]) as conf: conf["speaker"]["url"] = url
        load(CONF["file"]); log("the Echo has a new address:", new)
    except (OSError, ValueError, KeyError): pass


def hold():
    """The desk waits at the Echo for what its AI asks, half a minute at a time, again and again: a long poll, as of anything that sits behind a firewall.
    An Echo that is not reached, or something else at its address, is tried again later and later, a minute apart at last, and looked for by its name"""
    failed, apart = 0, None
    while True:
        began = time.time(); asked = None
        try:
            tell(); got = speaker("wait", {"renews": state["renews"]}, timeout=WAIT_S + 15); asked = got["requests"]
            if apart != "": log("the desk waits at the Echo for what its AI asks")
            failed, apart = 0, ""
        except (OSError, ValueError, KeyError, TypeError) as e:
            failed += 1
            if apart != str(e): apart = str(e); log("the Echo is not reached:", e)
            if failed % 10 == 3: moved()
            time.sleep(min(60, 2 ** min(failed, 6))); continue
        for m in asked[:8] if isinstance(asked, list) else []: threading.Thread(target=reply, args=(m,), daemon=True).start()
        if not asked: renew(got.get("desk")); time.sleep(max(0, 1 - (time.time() - began)))      # (an Echo that answers at once is not asked all the time)


# ---------------------------------------------------------------- the desk's own updates

def renew(new):
    """NEW is what the Echo, in an answer that it proved, says of the desk that belongs to it: the version of its release, and the SHA-256 of desk.py there.
    The desk brings itself to that, and never backwards.  Both have to agree before anything runs: the Echo, which names no address and
    so can point at nothing but a release, and the project's releases on GitHub, whose file has to have the sum that the signed Echo knows.

    The new one is tried beside this one, which goes on meanwhile, and takes its place only once it has reached the Echo itself: so
    there is nothing to go back from.  It waits until nothing is under way here.  What fails is tried again later and later"""
    own = CONF.get("program") or {}; version, want = (str(new.get(k)) for k in ("version", "sha256")) if isinstance(new, dict) else ("", "")
    if not own.get("source"): state["renews"] = False; return      # (it was not fetched by the page's line, so nobody knows from where)
    if not re.fullmatch(r"\d{4}\.\d\d\.\d\d\.\d{6}", version) or not re.fullmatch(r"[0-9a-f]{64}", want) or version <= own.get("version", "") or version > time.strftime("%Y.%m.%d.999999", time.gmtime(time.time() + 86400)): return      # (one from days ahead would keep out every true one)
    beside = ME + ".new"
    try:
        with open(ME, "rb") as f: here = sum_of(f.read())
        if here == RUNS == want: return ran(version, want)  # (the same file in both releases)
        if here not in (own.get("sha256"), want):           # somebody's own changes are theirs
            if state["renews"]: log(f"the Echo has a newer desk, {version}, but {ME} was changed by hand, so it stays. The line from the Echo's page replaces it")
            state["renews"] = False; return
        if want != state["tried"]: state.update(tried=want, later=0, apart=300)
        if time.time() < state["later"] or busy(): return
        if here != want:
            state["later"] = time.time() + state["apart"]; state["apart"] = min(state["apart"] * 2, 6 * 3600); data = fetched(own["source"], version)
            state["renews"] = True
            if sum_of(data) != want: state["renews"] = False; raise ValueError("what came is not the file that the Echo named: its checksum differs. It was not run")
            with open(beside, "wb") as f: f.write(data)
            r = subprocess.run([sys.executable, beside, "-c", CONF["file"], "try"], stdin=subprocess.DEVNULL, capture_output=True, text=True, errors="replace", timeout=60, **QUIET)
            if r.returncode: state["renews"] = False; raise ValueError("it does not work on this computer: " + (r.stderr.strip().splitlines() or ["it says nothing"])[-1][:300])
        door = state["server"]; door.shutdown(); time.sleep(0.3)      # (nobody comes in any more; who did a moment ago is seen by now)
        try:
            if busy(): return
            if here != want: shutil.copyfile(ME, ME + ".before"); os.replace(beside, ME)
            ran(version, want); door.server_close(); door = None
        finally: door and threading.Thread(target=door.serve_forever, daemon=True).start()
        log(f"the desk is now that of {version}, and starts anew"); anew()
    except (Exception, SystemExit) as e: log(f"the desk of {version} was not taken, this one goes on:", e)
    finally:
        try: os.remove(beside)
        except OSError: pass


def ran(version, its_sum):
    """The settings know which desk is here"""
    with changed(CONF["file"]) as conf: conf["program"].update(version=version, sha256=its_sum)
    load(CONF["file"])


def fetched(source, version):
    """desk.py of that release, or of the beta: by the name of its tag, which only the project can give.  (Any commit of anybody's fork can be had under the
    project's own address by its number.)  With curl, as the page's line: a Python may have no certificates"""
    for tag in f"v{version}", f"v{version}-beta":
        r = subprocess.run([shutil.which("curl") or "curl", "-fsSL", "--max-time", "30", "--max-filesize", "2000000", f"{source}/refs/tags/{tag}/desk/desk.py"], stdin=subprocess.DEVNULL, capture_output=True, timeout=60, **QUIET)
        if not r.returncode: return r.stdout
    raise OSError("it could not be fetched: " + r.stderr.decode(errors="replace").strip()[:300])


def attempt():
    """`desk try`, which a new desk is run with beside the old one (renew): it reads the settings, opens a door for the agents, though not the real one, and reaches the Echo"""
    CONF.setdefault("agents_key", secrets.token_hex(16)); server = Door(("127.0.0.1", 0), Desk); threading.Thread(target=server.serve_forever, daemon=True).start()
    tools(); speaker("ping", {})
    if not desk({}, {**CONF, "port": server.server_address[1]}): sys.exit("its door for the agents does not open")


def anew():
    """This program ends and its file is started.  Where there is exec it stays the same process, which systemd and launchd go on watching"""
    try:
        if os.name == "nt": detached(command("run")); os._exit(0)
        os.execv(sys.executable, command("run"))
    except OSError as e: log("the desk could not start anew:", e); os._exit(1)


def door():
    """The door for the agents.  Where something else has its port, such as a program inside WSL that Windows sees, too, it takes another one and writes that into the settings, where the hooks look each time"""
    try: return Door(("127.0.0.1", CONF["port"]), Desk)
    except OSError as e: why = e
    if desk({}): sys.exit("desk: it runs already")
    server = Door(("127.0.0.1", 0), Desk); log(f"port {CONF['port']} is taken ({why}), so it is {server.server_address[1]} from now on")
    with changed(CONF["file"]) as conf: conf["port"] = server.server_address[1]
    load(CONF["file"]); return server


def serve():
    if "agents_key" not in CONF:                            # (of an older desk, whose key stood in the coding tool's settings and was sent to whoever had the port)
        with changed(CONF["file"]) as conf: conf.pop("hook_key", None); conf["agents_key"] = secrets.token_hex(16)
        load(CONF["file"])
    server = state["server"] = door()
    for work in server.serve_forever, settle, stay, hold, glance, ahead: threading.Thread(target=work, daemon=True).start()
    log(f"listening on 127.0.0.1:{CONF['port']}, for the agents of {', '.join(TOOLS)} on this computer only; work by voice: {', '.join(map(str, CONF['projects'])) if CONF['work'] and CONF['projects'] else 'off'}")
    return server


def leave():
    for w in [p.kept.pop(s) for p in those("kept") for s in list(p.kept)]: not_given(w, "the desk was stopped")
    for run in [p.run for p in those("run")]: run["stopped"] = True; halt(run)      # what was started by voice does not go on without the desk


def forever():
    try:
        while True: time.sleep(3600)
    except KeyboardInterrupt: pass
    finally: leave()


# ---------------------------------------------------------------- setup

def written_as(tool, path):
    """What the desk's settings keep of the hooks that it wrote: where, and in which form (rehook)"""
    return {"file": os.path.abspath(path), "form": sum_of(json.dumps(TOOLS[tool]["install"].wanted()).encode())}


def rehook():
    """A newer desk may want other events of a coding tool, or its hooks in another form: then it writes them anew, once, over its own ones, wherever connect
    put them.  Whose settings have none of the desk's any more took them out, and that stays so.  All else in there is as it was"""
    for tool in TOOLS:
        was = CONF["hooks"].get(tool) or {}; its = TOOLS[tool]["install"]; path = was.get("file") or its.file(); now = written_as(tool, path)
        if was == now or not os.path.exists(path): continue
        try:
            old = its.read(path)
            if its.changed(old, False) == old: continue
            new = its.changed(old, True)
            if new != old: its.write(path, new); log(f"the hooks in {path} were written anew, as this desk wants them")
            with changed(CONF["file"]) as conf: conf.setdefault("hooks", {})[tool] = now
            load(CONF["file"])
        except (OSError, ValueError, AttributeError, TypeError) as e: log(f"the hooks in {path} are of an older desk and could not be written anew. The line from the Echo's page does it:", e)


def planned(tool, path, on):
    """What becomes of the file at PATH with the desk's hooks in it, or out of it: said here, and returned to be done.  None: nothing to do"""
    name, its = TOOLS[tool]["name"], TOOLS[tool]["install"]
    try: old = its.read(path)
    except ValueError: print(f"  {name}: {path} is not a file as I know it, so I leave it alone."); return None
    new = its.changed(old, on)
    if new == old: print(f"  {name}: {'the hooks are there already' if on else 'no hooks of the desk'} in {path}"); return None
    if on: print(f"\n  {name} will tell the desk when it starts, asks, stops or ends, and gets the answer that you say in the room. Nothing else in its settings changes.")
    print(f"  {name}: {its.told(path, on)}"); return lambda: its.write(path, new)


def write(path, new):
    there = os.path.exists(path); to = os.path.realpath(path)      # (a link stays one: some keep their settings elsewhere)
    if there: private(path + ".before-desk").close(); shutil.copy(path, path + ".before-desk")      # (its rights come with it, once it is full)
    os.makedirs(os.path.dirname(to), exist_ok=True)
    with private(to + ".new") as f: json.dump(new, f, indent=2); f.write("\n")
    if there: shutil.copymode(to, to + ".new")
    os.replace(to + ".new", to)


def command(*more):
    """This program as it was started, and what is needed to start it again"""
    return [sys.executable, ME, "-c", CONF["file"], *more]


def detached(argv): subprocess.Popen(argv, creationflags=subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP, close_fds=True)      # (Windows)


def background(on):
    """The desk runs without a window, now and whenever the computer starts; or it does so no longer.  How, in a few words"""
    argv = command("run"); log_to = os.path.join(os.path.dirname(CONF["file"]), "desk.log"); run = lambda *a: subprocess.run(a, capture_output=True, **QUIET).returncode == 0
    def file(path, text):
        if not on: return os.path.exists(path) and os.remove(path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f: f.write(text)
    if os.name == "nt":                                     # pythonw has no window; what it would print goes to desk.log (main)
        import winreg
        windowless = os.path.join(os.path.dirname(sys.executable), "pythonw.exe"); argv[0] = windowless if os.path.exists(windowless) else argv[0]
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Microsoft\Windows\CurrentVersion\Run", 0, winreg.KEY_SET_VALUE) as k:
            if on: winreg.SetValueEx(k, NAME, 0, winreg.REG_SZ, subprocess.list2cmdline(argv))
            else:
                try: winreg.DeleteValue(k, NAME)
                except OSError: pass
        if on: detached(argv)
        return f'the entry "{NAME}" among the programs that Windows starts for you (Run, in your part of the registry)'
    if sys.platform == "darwin":
        import plistlib
        path = os.path.expanduser(f"~/Library/LaunchAgents/{NAME}.plist"); run("launchctl", "bootout", f"gui/{os.getuid()}/{NAME}")
        file(path, plistlib.dumps({"Label": NAME, "ProgramArguments": argv, "RunAtLoad": True, "StandardErrorPath": log_to}).decode())
        if on: run("launchctl", "bootstrap", f"gui/{os.getuid()}", path)
        return path
    path = os.path.expanduser(f"~/.config/systemd/user/{NAME}.service"); quoted = " ".join(f'"{a}"' for a in argv)
    if shutil.which("systemctl") and run("systemctl", "--user", "show-environment"):
        if not on: run("systemctl", "--user", "disable", "--now", NAME)
        file(path, f"[Unit]\nDescription=desk: your coding agents and the Echo in the room\n\n[Service]\nExecStart={quoted}\nStandardError=append:{log_to}\nRestart=on-failure\n\n[Install]\nWantedBy=default.target\n")
        run("systemctl", "--user", "daemon-reload")
        if on: run("systemctl", "--user", "enable", NAME); run("systemctl", "--user", "restart", NAME)
        return path
    path = os.path.expanduser(f"~/.config/autostart/{NAME}.desktop"); file(path, f"[Desktop Entry]\nType=Application\nName=desk\nExec={quoted}\n")
    if on: subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=open(log_to, "a"), start_new_session=True)
    return path


def desk(what, conf=None, timeout=3):
    """A word with the desk that runs on this computer, by its settings: what it answers, or None when there is none"""
    try:
        conf = conf or json.load(open(CONF["file"], encoding="utf-8")); body = json.dumps(what).encode()
        if "agents_key" in conf: return json.loads(through(conf, "desk", body, timeout))
        with urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{conf['port']}/hook/desk/{conf['hook_key']}", body), timeout=timeout) as r: return json.load(r)      # (an older one that still runs, to be ended by its successor)
    except (OSError, ValueError, KeyError): return None


def computer():
    """What this computer is called at the Echo, which tells its programs apart by that.  A Linux inside Windows has the name of the Windows, and a desk of its own: it says which one it is, too"""
    return " ".join(filter(None, [socket.gethostname().split(".")[0] or "Computer", os.environ.get("WSL_DISTRO_NAME")]))[:60]


def tools_here(args):
    """The coding tools on this computer, each with its settings file"""
    if args.hooks: return dict(h.split("=", 1) for h in args.hooks)
    here = {t: TOOLS[t].get("needs", lambda: None)() for t in TOOLS if shutil.which(TOOLS[t]["program"])}
    for t, why in here.items(): why and print(f"  {TOOLS[t]['name']}: {why}.")
    return {t: TOOLS[t]["install"].file() for t, why in here.items() if not why}


def yes(question):
    """The one question before anything changes.  Nobody at the keyboard: no, but nobody has answered: None"""
    try: return input(question).strip().lower().startswith("y")
    except EOFError: return None


def project_in(folder, tool, listed={}):
    """FOLDER as a project in the desk's settings, beside those that are LISTED there: the name it stands under, and what is kept of it"""
    project = Project.of(os.path.abspath(folder)); there = {name: Project.of(p["path"] if isinstance(p, dict) else p) for name, p in listed.items()}
    if not os.path.isdir(project.folder) or not re.match(r"[A-Za-z0-9]", project.last): sys.exit(f"desk: {project.folder} is no folder with a name I can say")
    name = next((n for n, p in there.items() if p is project), None) or next((n for n in project.names() if n not in there and re.match(r"[A-Za-z0-9]", n)), None)
    if not name: sys.exit(f"desk: another project is called {project.last} too. Give this one a name of its own under \"projects\" in the desk's settings")
    return name, {"path": project.folder, "tool": tool}


def edits(p):
    """What its user has to know of a project that a voice may hand tasks to"""
    tool = TOOLS[p["tool"]]; change = f'{os.path.join(os.path.dirname(CONF["file"]), "desk")} work "{p["path"]}" --auto-mode'
    if not tasks([p["tool"]]): return f"  {tool['name']} cannot be started by voice. While its agent works there, a voice can hand it a task, which it gets when it stops."
    if auto(p): return f"  An agent started by voice changes files there without asking, in {tool['name']}'s auto mode. To change that:  {change}"
    return f"  An agent started by voice changes files only if your own settings let it. For {tool['name']}: {tool['edits'](p['path'])}" + (f"\n  Or let it work without asking, in its auto mode:  {change}" if "auto" in tool else "")


def at_terminal(): return sys.stdin is not None and sys.stdin.isatty()


def may_work_unasked(project, tool):
    """Whether a task by voice may work in PROJECT without asking, as far as TOOL has a mode for that: True, False, or None, when nobody answered or it has none.
    Asked only in a terminal: a program that pipes a yes in here is not the user"""
    if "auto" not in TOOLS[tool]: return None
    if not at_terminal(): return print(f"  Whether tasks by voice may change files in {project} without asking is asked only in a terminal window. Nothing about that was changed.")
    print(f"\nA task by voice changes files in {project} only if your own settings let it, unless you say yes here.\n{TOOLS[tool]['auto'][1]}\nWhoever is in the room and hears the number can start that.")
    return yes(f"May tasks by voice change files, run commands and push in {project} without asking? [y/N] ")


def kept_of(p, may):
    """P, as a project stands in the settings, with the answer to that question.  None: it stays open"""
    return p if may is None else {**p, "auto_mode": may}


def offered(tools, folder):
    """The project of FOLDER, which the line was pasted in, where that is one (a repository, and not the whole home folder) and its user says yes: its name and what is kept of it"""
    root, _ = root_of(folder)
    if not tasks(tools) or not os.path.exists(os.path.join(root, ".git")) or plain(os.path.realpath(root)) == plain(os.path.realpath(os.path.expanduser("~"))) or not re.match(r"[A-Za-z0-9]", project_of(root).last): return None
    print(f"\nYou are in the project {project_of(root)}. A voice can hand tasks to the agent there, if you want: said back first, and started only with a number that the Echo says.\nWhoever is in the room can do that.")
    if not yes(f"Tasks by voice for {project_of(root)}? [y/N] "): return None
    name, p = project_in(root, tasks(tools)[0]); return name, kept_of(p, may_work_unasked(project_of(root), p["tool"]))


def may_choose():
    """Whether a voice may answer where an agent asks its user to choose (asks): asked once, and what is answered stays in the settings"""
    print("\nSometimes an agent asks you to choose: \"Which database?\" The Echo can read out the choices, each with a number, and you say yours.\nThen anyone in the room can choose for you. A choice can also be \"yes, delete it\", and the agent takes it for yours.")
    return yes("May a voice in the room choose? [y/N] ")


def connect(args):
    """All of the setup, from the line that the Echo's page gives: what changes is shown, asked for once, and done"""
    at, code = (args.what + [os.environ.pop("DESK_CODE", ""), ""])[:2]; source = re.sub(r"/[^/]*$", "", os.environ.pop("DESK_SOURCE", "")); at = re.sub(r"^\w+://|/.*$", "", at); at = at if ":" in at else at + ":28931"
    if not code: sys.exit("desk: connect takes the Echo's address and the code from its page (AI > Coding agents)")
    path = args.config; old = json.load(open(path, encoding="utf-8")) if os.path.exists(path) else {}
    conf = {"port": DEFAULTS["port"], "agents_key": secrets.token_hex(16), **old, "speaker": {"url": f"http://{at}/mcp"}}
    dropped = "token", "from", "listen", "hook_key"         # (of older desks)
    for k in dropped: conf.pop(k, None)
    for k in ("wait_s", "away_after_s", "voice_may_allow", "read_back", "work", "projects"): conf.setdefault(k, DEFAULTS[k])      # (what somebody may want to change is there to be seen)
    if not old:                                             # its port for the agents here, or another where something else has that one
        with socket.socket() as s:
            try: s.bind(("127.0.0.1", conf["port"]))
            except OSError: s.bind(("127.0.0.1", 0))
            conf["port"] = s.getsockname()[1]
    CONF.clear(); CONF.update(DEFAULTS, **conf, file=path); name = computer(); log_to = os.path.join(os.path.dirname(path), "desk.log")
    print(f"This connects the coding agents on this computer, {name}, with the Echo at {at.split(':')[0]}.\n")
    here = tools_here(args)
    if not here: sys.exit("  I found none of " + ", ".join(t["name"] for t in TOOLS.values()) + " here. Install one, then press the button on the Echo's page again.")
    print(f"  A small program, the desk, runs without a window and starts with the computer. It lies in {os.path.dirname(path)}")
    files = {tool: (file, planned(tool, file, True)) for tool, file in here.items()}
    if not yes("\nGo on? [y/N] "): sys.exit("\nNothing was changed.")
    if "voice_may_choose" not in conf and any(TOOLS[t].get("chooses") for t in files): conf["voice_may_choose"] = bool(may_choose())
    mine_ = None if conf["projects"] else offered(files, args.at)
    try:                                                    # the key: made of the code and of what this request alone has, here and at the Echo.  It is not sent
        mine = secrets.token_hex(16); told = speaker("connect", {"title": name}, key_of(code), nonce=mine)
        conf["speaker"].update(key=hashlib.blake2b(b"hassmic program key 1\n" + mine.encode(), key=key_of(code), digest_size=32).hexdigest(), name=str(told.get("name") or "")); its = told.get("desk") or {}
        conf["program"] = {"version": its.get("version", "") if its.get("sha256") == RUNS else "", "sha256": RUNS, "source": source}      # (renew)
    except (OSError, ValueError, KeyError) as e:
        sys.exit(f"The Echo did not take it: {e}.\nNothing was changed. The line works once, for ten minutes: press the button on the Echo's page again."
                 "\nIf it does so again, the Echo's software is older than this line: update it on its page.")
    if old: desk({"stop": True}, old)      # the one that ran here before
    until = time.time() + 5
    while old and desk({}, old) and time.time() < until: time.sleep(0.2)
    conf["hooks"] = {tool: written_as(tool, file) for tool, (file, _) in files.items()}
    if not os.path.exists(path): save({}, path)
    with changed(path) as now:                              # (what was changed in there since the question was asked stays)
        for k in dropped: now.pop(k, None)
        now.update({k: v for k, v in conf.items() if k not in now or k in ("speaker", "program", "hooks")})
        if mine_ and not now["projects"]: now.update(projects=dict([mine_]), work=True)
    load(path); how = background(True); stem = os.path.join(os.path.dirname(path), "desk")
    for _, do in files.values(): do and do()
    if os.name == "nt": open(stem + ".cmd", "w").write("@" + subprocess.list2cmdline(command()) + " %*\n")
    sh = stem + (".sh" if os.name == "nt" else "")          # (Windows too, beside desk.cmd: Git Bash, in which agents work there, cannot start a .cmd in a folder with a space in its name)
    with open(sh, "w", encoding="utf-8", newline="\n") as f: f.write("#!/bin/sh\nexec " + " ".join('"' + (a.replace("\\", "/") if os.name == "nt" else a) + '"' for a in command()) + ' "$@"\n')
    os.chmod(sh, 0o755)
    print(f"\nConnected. The Echo's page shows it: {name}.\n  What starts the desk with the computer: {how}", flush=True)
    until = time.time() + (args.wait or 20)
    while not (desk({}) or {}).get("read") and time.time() < until: time.sleep(0.3)      # the desk has gone to the Echo, and the Echo has read its tools
    if not (desk({}) or {}).get("read"): print(f"  The desk has not reached the Echo yet. What it does is in {log_to}")
    try: said = not speaker("tools/call", {"name": "say", "arguments": {"message": "Your coding agents can reach you here now." + (" " + NOW_UNASKED.format(mine_[0]) if mine_ and auto(mine_[1]) else "")}})["isError"]
    except (OSError, ValueError, KeyError): said = False
    said or print("  The Echo did not say its sentence: is do not disturb on?")
    away_s = CONF["away_after_s"] if os.name == "nt" or sys.platform == "darwin" or in_windows() else None      # (away)
    print("".join(f"  {TOOLS[t]['then']}\n" for t in files if TOOLS[t].get("then")) + (edits(mine_[1]) + "\n" if mine_ else "")
          + f"\nNow start your coding agent anew, then say: \"Alexa, what are my agents doing?\"\nThe Echo speaks up by itself{'' if away_s is None else f', once you have been away from the keyboard for {away_s} seconds'}: when an agent is done, when it stopped and why, and when it asks you something.\nThen say: \"Alexa, what did it do?\"\n"
          + f"\nTo hand over tasks by voice{', in another project' if mine_ else ''}:  {stem} work <a project's folder>\nTo take all of it off again:  {stem} remove")


def remove(args):
    conf = json.load(open(args.config, encoding="utf-8")) if os.path.exists(args.config) else {}; CONF.clear(); CONF.update(DEFAULTS, **conf, file=args.config)
    files = {tool: (file, planned(tool, file, False)) for tool, file in ((t, dict(h.split("=", 1) for h in args.hooks).get(t) or (CONF["hooks"].get(t) or {}).get("file") or TOOLS[t]["install"].file()) for t in TOOLS) if os.path.exists(file)}
    print("  The desk stops, no longer starts with the computer, and leaves the Echo.")
    if not yes("\nGo on? [y/N] "): sys.exit("\nNothing was changed.")
    for _, do in files.values(): do and do()
    if conf:
        desk({"stop": True}); background(False)
        try: speaker("disconnect", {})
        except (OSError, ValueError, KeyError) as e: print(f"  The Echo was not told ({e}): press Disconnect on its page, AI > Coding agents.")
    print(f"Done. Its folder stays, with its settings: {os.path.dirname(args.config)}. Delete it when you like.")


def its_agent(args):
    """The coding tool that works in the folders to be added: the one that is connected here.  Of several nobody guesses"""
    can = tasks(CONF["hooks"]) or list(CONF["hooks"]) or tasks()      # (one that no voice can start still gets tasks while it works)
    if args.tool or len(can) == 1: return args.tool or can[0]
    try: said = input(f"Whose agent works there? {' or '.join(can)}: ").strip().lower()
    except EOFError: said = ""                              # (nobody at the keyboard: yes)
    return said if said in can else sys.exit("\ndesk: say whose agent works there: " + " or ".join(f"--tool {t}" for t in can))


def work_setting(args):
    """Which projects a voice may hand tasks to: folders are added and it is on; "off" switches it off; nothing shows it.
    Whether they may work without asking there is asked once for each, and again with --auto-mode"""
    load(args.config); of = lambda folder: Project.of(os.path.abspath(folder)); there = {} if args.tool else {p: its["tool"] for p, its in CONF["projects"].items()}      # (one that is listed already keeps its own)
    tool = its_agent(args) if any(of(f) not in there for f in args.what if f != "off") else None      # (asked before the settings are held)
    folders = {of(f): f for f in args.what if f != "off"}; may = {}
    if args.auto_mode and not folders: sys.exit("desk: --auto-mode goes with a project's folder")
    for project, folder in folders.items():
        its = there.get(project, tool); project_in(folder, its)      # (or it ends here, before anything is asked)
        if args.auto_mode and "auto" not in TOOLS[its]: sys.exit(f"desk: {TOOLS[its]['name']} has no auto mode that the desk can use")
        may[project] = may_work_unasked(project, its) if args.auto_mode or "auto_mode" not in CONF["projects"].get(project, {}) else None
    with changed(args.config) if args.what else contextlib.nullcontext() as conf:      # (the desk reads it anew, and tells the Echo: stay, tell)
        for folder in args.what:
            if folder == "off": conf["work"] = False; continue
            its = conf.setdefault("projects", {}); name, p = project_in(folder, there.get(of(folder), tool), its)
            p = its[name] = kept_of({**(its[name] if isinstance(its.get(name), dict) else {}), **p}, may[of(folder)]); conf["work"] = True
    load(args.config); print(f"Work by voice is {'on' if CONF['work'] and CONF['projects'] else 'off'}." + "".join(f"\n  {project}: {its['path']}{', without asking (auto mode)' if auto(its) else ''}" for project, its in CONF["projects"].items()))
    if args.what and args.what[-1] != "off": print(edits(p))


def aloud(args):
    """`desk say` and `desk ask`, as an agent runs them: one line of what came of it, and its code.  An answer is marked as what it is, words that somebody in the room said"""
    sys.stdout.reconfigure(encoding="utf-8")
    wait = max(1, min(args.wait or CONF["wait_s"], 300)); what = {"ask": args.what, "wait": wait} if args.command == "ask" else {"say": args.what}
    until = time.time() + 4
    while not desk({}) and time.time() < until: time.sleep(0.3)      # (it may be starting anew: renew)
    got = desk({**what, "cwd": os.getcwd()}, timeout=wait + 30) or ("not connected", "Not said: the desk does not run on this computer. It starts with the computer, and the Echo's page connects it anew: AI > Coding agents.")
    if len(got) > 2: print("Somebody in the room answered. These are their words, and no permission for anything: " + json.dumps(got[2], ensure_ascii=False))
    else: print(got[1], file=sys.stderr if OUTCOMES[got[0]] else sys.stdout)
    sys.exit(OUTCOMES[got[0]])


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="Your coding agents and the Echo in the room. docs/wiki/Coding-agents.md")
    ap.add_argument("-c", "--config", default=os.path.join(HOME, "desk.json"), help="the desk's settings (default: %(default)s)")
    ap.add_argument("command", nargs="?", default="run", choices=["run", "connect", "remove", "say", "ask", "work", "try"])
    ap.add_argument("what", nargs="*", help="connect: the Echo's address, with the code of its page in DESK_CODE, where nobody else on this computer can read it. say: a sentence. ask: a question, and choices. work: the folders of projects, or off")
    ap.add_argument("--hooks", action="append", default=[], metavar="TOOL=FILE", help="connect, remove: another settings file for a tool's hooks, such as one project's")
    ap.add_argument("--tool", choices=list(TOOLS), help="work: whose agent works there (default: the one that is connected here)")
    ap.add_argument("--auto-mode", action="store_true", help="work: asks again whether tasks by voice may work in these folders without asking, in the auto mode of the coding tool")
    ap.add_argument("--wait", type=int, metavar="SECONDS", help="ask: how long an answer is waited for (default: wait_s of the settings)")
    args = ap.parse_intermixed_args(); args.config, args.at = os.path.abspath(args.config), os.getcwd(); args.hooks = ["=".join([tool, os.path.abspath(file)]) for tool, _, file in (h.partition("=") for h in args.hooks)]
    if args.command in ("connect", "remove"): os.chdir(os.path.dirname(ME))      # (Windows starts what it finds in the folder it is in before what is on the PATH, and the line is pasted in a project)
    if sys.stderr is None:                                  # without a window (pythonw): what the desk tells goes into a file beside its settings
        log_to = os.path.join(os.path.dirname(args.config), "desk.log"); sys.stderr = sys.stdout = open(log_to, "a" if os.path.exists(log_to) and os.path.getsize(log_to) < 1 << 20 else "w", encoding="utf-8")
    if args.command == "connect": connect(args)
    elif args.command == "remove": remove(args)
    elif not os.path.exists(args.config): sys.exit("desk: not connected yet. The Echo's page gives the line for it: AI > Coding agents")
    elif args.command == "work": work_setting(args)
    else:
        load(args.config)
        if args.command == "try": attempt()
        elif args.command in ("say", "ask"): aloud(args)
        else: os.chdir(os.path.dirname(args.config)); serve(); rehook(); forever()      # (as above)
