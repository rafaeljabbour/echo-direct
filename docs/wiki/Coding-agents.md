# Coding agents

A coding agent such as Claude Code, Codex or OpenCode works for minutes and then waits for you. Connected to the Echo, it tells
you in the room when it is done or stuck, asks you there, and takes a task from you by voice.

## Setting it up

1. On the computer where your coding agent runs, open the Echo's page: **AI** > **Coding agents** > **Connect a coding agent…**
2. Paste the line it shows into a terminal there, and say yes. It asks once whether a voice may [choose](#its-question-window) where an agent asks you to. In the folder of a
   project (a Git repository) it also offers [tasks by voice](#tasks-by-voice) for that project. Just Enter means no.
3. The Echo says *"Your coding agents can reach you here now."*, and its page shows **Connected** with the computer's name.

4. Start your coding agent anew, then say *"Alexa, what are my agents doing?"*

The Echo speaks up by itself once you have been away from the keyboard for a minute. It has to be in [direct
mode](../direct.md) with an AI set up, where the computer can reach it.

The line puts a small program, the desk, into `.echo-desk` in your home folder. It runs without a window and starts with
the computer. It goes to the Echo by itself, so nothing has to be opened on the computer.
**Agents on Windows and inside WSL?** Paste a line in each. The Echo's page shows both, the one in WSL with its Linux's name, such as "MyPC Ubuntu".
`desk remove` in that folder takes all of it off again.

**Installed another coding agent later?** Paste a new line: only then the desk looks which ones are there. It shows what it adds, as the first time.

**It updates itself.** When the Echo has a new version, the desk brings itself to the same one, once no agent has worked or
asked for ten minutes. It never goes back to an older version, and it leaves your settings as they are. In your coding
agent's settings it changes its own lines only, where a new version needs others, and keeps a copy of the file as it was.

## What you can say

<img src="../img/show-agents.png" width="480" alt="The screen of an Echo Show after 'What are my agents doing?': shop waits for you, website is working, api is done, docs stopped">

| The Echo says, or you say | What happens |
|---|---|
| *"The agent in shop is done."* | Nothing works in that project any more. |
| *"The agent in shop is done for now, and something it started still runs."* | Its turn is over, and a server or a build it started goes on. If that ends and the agent goes on with it, you hear "done" again. |
| *"The agent in shop stopped: its limit is reached until 3:45 PM."* | It did not finish. You hear why, once for a project, and until when if Claude Code says so. |
| *"The limit is over. The agents in shop and blog have not gone on."* | Claude Code goes on by itself after a limit, but not always. About eight minutes after the limit ends you hear once who still rests, if you are away. "What are my agents doing?" tells it, too. If the desk started anew meanwhile, it no longer knows. |
| *"The agent in shop asks you something. That waits at your screen."* | Its question window is open, or its plan waits. A voice can answer some of them, [if you let it](#its-question-window). |
| *"The agent in shop asks: Postgres or SQLite? Say: answer shop, and then your answer."* | The agent asked [by itself](#an-agent-that-speaks-by-itself). |
| "Alexa, answer shop: SQLite", or "tell shop to use SQLite" | The agent gets your words and goes on. |
| "Alexa, what did it say?" | The Echo reads a sentence or two of what the agent wrote last. |
| "Alexa, what are my agents doing?" | Which wait and for what, which work, which are open with nothing to do, which finished lately. An Echo Show also has a card with a row for each project. |
| "Alexa, is shop done?" | The same of that project alone. |
| "Alexa, don't tell me about the agents for an hour" | They work on, and the Echo says nothing of them. [More](#quiet-for-a-while) |
| "Alexa, how much of my limit is left?" | What is left of each limit of your Claude plan, and when it starts anew. [More](#what-is-left-of-your-limit) |
| "Alexa, ask shop to fix the failing test" | With [tasks by voice](#tasks-by-voice). The Echo says it back with a number. |
| "Alexa, start 31" | The agent of that project begins. |
| "Alexa, tell shop to also update the README" | While its agent works: it gets that [when it stops](#a-task-for-an-agent-that-works). |
| "Alexa, stop the agent in shop" | It ends, with what it had started. |
| *"The agent in shop wants to run npm test. Say: allow 47, or deny."* | An agent waits for you. The number is new each time. [Claude Code](#claude-code) hardly asks this any more. |
| "Alexa, allow 47" or "Alexa, deny" | It runs, this once. Or it does not, and the agent is told so. In Claude Code you can press Yes or No at the screen instead: then the Echo's question is over within seconds. |
| *"The agent in shop wants to change a file. That waits at your screen."* | A voice may not allow this one. |

- **You are asked in the room only while you are away**: nobody touched the keyboard or mouse for a minute. Inside WSL the
  desk asks Windows. On any other Linux it cannot tell, and always asks.
- **Many agents at once keep the room quiet.** A project is a repository with its worktrees. You hear one question at a
  time, and "done" once for a project, when nothing has worked there for half a minute. An agent that only pauses for
  its subagents is not done. One that set itself a time, such as with `/loop`, is done for now: you hear that once, not each time it wakes.
- **Several agents in worktrees of one project?** Then you also hear which one: *"The agent in shop, login, wants to run npm test"*.
  The second name is the worktree's folder, or "main folder" for the project's own. Your answer counts for that one alone. While
  only one works there, you hear "shop" as ever. "That waits at your screen" is said once for each of them.
- **"What are my agents doing?" also knows the agents you started before you connected the computer.** For Claude Code the
  desk reads `claude agents --json`, Claude Code's own list, when you ask, and once a minute for [the clock](#on-the-clock-of-an-echo-show) while one waits or works. Codex has no such list here: there the desk goes by
  what the agent told it last, and says since when it waits. So it does with [OpenCode](#opencode), with an older Claude Code, or where the list takes
  longer than two seconds.
- **The names are heard right.** The service that hears you is told the names of the projects where an agent waits, works or was
  heard of in the last 12 hours, so "docs" is not taken for "dogs". A project is
  called after its folder, so an agent that you start in your home folder gives away your user name. [What leaves the house](../SECURITY.md#coding-agents).
- **An app that starts Claude Code for you**, such as T3 Code, is heard too. Where it lets the agent do everything without
  asking, you only hear that it is done.

## Quiet for a while

*"Don't tell me when docs is done." "Nothing about the agents until nine." "Tell me about my agents again."*

- **"Not when it is done":** you still hear its questions, and that it stopped at its limit or with an error, since it does not go on without you.
- **"Nothing":** you hear neither. What an agent asks waits at your screen at once. One that you started by voice has no screen, so it still asks out loud.
- **For all of them, one project or one worktree, for good or for a while.** After that it is as before. It stays so when the computer starts again.
- **Where two wishes meet, the quieter one holds.** "Tell me about my agents again" ends all of them.
- **You wonder why you hear nothing?** "What are my agents doing?" says what is held back, and until when.
- **On several computers** it counts on each that is on. A project counts wherever there is one of that name.

[The clock of an Echo Show](#on-the-clock-of-an-echo-show) goes on showing them. **Do not disturb** silences everything else, too.

## What is left of your limit

*"62% of the session limit is left, it starts anew at 3:45 PM."*

- **The first time takes a few seconds, then it is there at once.** The desk starts `claude -p "/usage"`, Claude Code's own report, which uses nothing of the limit
  and takes three to eight seconds. If it takes longer, the Echo says so, and has it when you ask again in half a minute.
- **You hear how old it is**: *"Looked up 7 minutes ago."* It is ten minutes old at most while your agents work, and an hour at most while they rest. Is it older than
  five minutes, a new one is on its way: ask again in half a minute. What you use on another computer or on claude.ai meanwhile is not in it.
- **Never asked, never looked up.** For two days after you asked, the desk looks again by itself, every five minutes at most: only while agents work and once
  after they stop, and only while you are away from the computer. On a Linux that is not inside WSL it cannot tell whether you are away.
- **"Not known"** means that Claude Code did not say: it is signed in with an API key or not at all, it is older than about September 2026, or it was asked
  too often. Nothing is guessed. `/usage` in Claude Code shows it, too.
- **Codex and OpenCode** do not tell the desk.

## Agents on several computers

Paste a line on each: a PC and a laptop, or Windows and WSL. You talk to them as to one.

- **What you say reaches the right computer by itself**: a number the one that said it, an answer the one that asked, a task the one that has the project.
- **Where two could be meant, nothing happens and you are asked which one**, for example when both have a project called "shop", or the Echo spoke for both in
  the last half hour and you say only "deny" or "what did it say?". Say its name as the Echo's page shows it.
- **"What are my agents doing?"** tells of all of them.
- An Echo connects at most four programs and services. An agent on a server outside your home cannot reach the Echo.

## On the clock of an Echo Show

<img src="../img/show-clock-agents.png" width="480" alt="The clock of an Echo Show: the time, the date, and below them an orange dot with 'shop waits for you' and in gray '2 are working'">

The clock of the Echo you connected says at a glance what your agents do. Switch it on under **Screen** > **When idle** >
[**Clock when idle**](Echo-Show.md#clock-when-idle).

- **A project that waits for you has an orange dot**; what works is gray. No agent waits or works: no line.
- **Names of projects only**, never what an agent wrote or wants to run. Whoever sees the screen sees the names, on
  **Do not disturb** too.
- **It changes a second or two after an agent does.** If you answer or close an agent in its window, it can take a minute.
- **Your computer sleeps or is away?** The line goes within a minute, and comes back with it.

## An agent that speaks by itself

Two commands, for the agent to run in its project's folder:

```
~/.echo-desk/desk say "The release is out."
~/.echo-desk/desk ask "Which database shall I use?" Postgres SQLite
```

On Windows it is `~/.echo-desk/desk.sh` in Git Bash and `~/.echo-desk/desk.cmd` in PowerShell. `ask` waits 90 seconds, or `--wait 60`, and prints the words of whoever answered.
The skill [agents-on-alexa](https://github.com/rafaeljabbour/agents-on-alexa) teaches an agent when to use them.

| It ends with | |
|---|---|
| 0 | Said, or answered. |
| 1 | The desk does not run here. |
| 2 | Not said: longer than 160 letters, code, or what looks like a key. |
| 3 | Not said: you are at the computer. |
| 4 | Not said: the Echo is off, out of reach, or on **Do not disturb**, or you wanted [quiet](#quiet-for-a-while). |
| 5 | Nobody answered in time, or another agent's question went unanswered before it. |

Your coding agent may ask before it runs them. To allow just these in Claude Code, add
`"Bash(~/.echo-desk/desk say *)"` and `"Bash(~/.echo-desk/desk ask *)"` to `permissions.allow` in its settings (on Windows with
`desk.sh`, and for PowerShell `"PowerShell(~/.echo-desk/desk.cmd ask *)"`).

## Its question window

Claude Code and OpenCode ask with a window of their own, and need no skill for that. The setup asks once whether a voice may answer it. To change that later, set `"voice_may_choose"` to `true` or `false`
in [desk.json](#settings). With `true` the Echo says:

*"The agent in shop asks: Which database? For Postgres, say: take 21. For SQLite: take 92."*

- Say "Alexa, take 92". The Echo says which choice the agent gets, and the window closes.
- **The window stays open at the screen meanwhile**, and whoever answers first wins. "Alexa, deny" leaves it to the screen.
- **Only the choices**, not words of your own. The Echo reads their names, not what is written under them.
- One question with two to four choices, short and without code. Several questions at once, several answers to one, and
  a plan stay at the screen.

Just Enter means no, because the agent takes the answer for yours: see [What a voice may do](#what-a-voice-may-do).

## Tasks by voice

This is off until you name a project, in the setup or later on the computer:

```
~/.echo-desk/desk work ~/code/shop
```

The folder's name is the name you say. It takes the coding agent that is connected here, and asks where both Claude Code and Codex are: `--tool codex` says it at once. OpenCode cannot be started by voice yet, but it gets [a task while it works](#a-task-for-an-agent-that-works). `desk work off` switches it off, and `desk work` alone shows the
names.

**Two folders with the same name** get the folder above in front: "client app" and "server app". Say only "app", and the Echo asks which
one you mean. That also goes for a folder you did not name, once an agent works there, and for two worktrees with the same name. For a name of your own, change it under `projects` in
[desk.json](#settings).

- **The agent runs with your own permission settings, and with more only where you said yes to [auto mode](#may-it-change-files-without-asking).** What
  they allow without asking, it does. A command on [your list](#settings) is asked for in the room. Anything else is refused, and the Echo tells you so at the end.
- **So without that yes it changes files only if your settings let it.** The Echo says before it starts which of the two holds. For Claude Code that is, for example,
  `{"permissions": {"allow": ["Edit", "Write"]}}` in the project's `.claude/settings.local.json`. For Codex, by its
  documentation, it is `sandbox_mode = "workspace-write"` in its `config.toml`; without it Codex only reads.
- It goes on where the project's agent was, if that one was started with the same permissions. Else, or if you say "anew", a new one starts. One task for each project at a time.
- A task is plain words: signs of code are left out, and one with a web address is refused, because you could not hear all of it.

### May it change files without asking?

For Claude Code, the setup and `desk work` ask this once for each project. It is asked only in a terminal window, and just Enter means no. With a yes, a task by voice runs in Claude Code's
[auto mode](https://code.claude.com/docs/en/permission-modes), as an agent at your screen usually does:

- **It changes files in the project by itself**, and the Echo says so before each task: *"It may change files and run commands without asking."* Another AI checks the rest, such as commands, and refuses what it finds dangerous. It may also push with git.
- **Whoever is in the room and hears the number can start that.** Say yes only where you could live with what a guest asks for.
- **It begins in a session of its own**, and goes on only in one that a voice started the same way. What your agent read at your screen does not come along.
- **To change it:** `~/.echo-desk/desk work ~/code/shop --auto-mode` asks you again. Or set `"auto_mode"` to `true` or `false` in that project's part of [desk.json](#settings).
  Whoever switches it on, the Echo says it in the room. A task that waits when it changes has to be said again.
  A project you listed before 28 December 2026 counts as no. `desk work` with its folder asks you.
- **Where Claude Code does not start in auto mode**, it asks as usual, and nobody is there to answer. That is so where your organization turned it off or the
  model has none. It never gets more than your own settings give instead, and the Echo says at the end: *"It was not in its auto mode, so it could change files only if your settings let it."*
- **Your own settings may start auto mode, too**, without a yes here. Then the Echo says at the end: *"It worked in auto mode, by your own settings."*
- **A Claude Code from before there was auto mode** stops with an error at once. Update it, or say no.
- **Not for Codex or OpenCode.**

### A task for an agent that works

*"When the agent in shop stops, it gets: also update the README. It works by what you set at the screen. Say: start 31, or forget it."*

- **The agent gets your words the moment it would stop, and goes on with them**, whether you started it at your screen or by voice.
  It is told that you said them aloud and that a word may be misheard. At the screen Claude Code shows them as *"Stop hook
  reported a problem"* with your words below: that is only its name for it.
- **Until then you can take it back**: "Alexa, never mind". "What are my agents doing?" names it. Each agent keeps one such task at a time.
- **It does not come late.** If the agent is stopped, closed, reaches its limit or works on for half an hour, the Echo says what it
  did not get. On **Do not disturb** you are told when you next ask what your agents do. If the computer goes off, it is
  forgotten without a word.
- **Several agents work in that project?** Say the worktree, too: "Alexa, tell shop login to also update the README". Say only "shop", and
  the Echo asks which one you mean. Two in the same worktree have no name of their own: nothing is handed over there. Ask for a new
  agent if you want one beside them; it starts in the project's own folder.
- **Not for an agent that does everything without asking** (`bypassPermissions` in Claude Code; [OpenCode as it comes](#opencode)), nor for one that was started before you
  connected the computer.

## What a voice may do

A voice has no name on it: a guest, a child or the television can say "allow". So a voice gets little:

- **It may allow a command on your list, once**, with the number that the Echo said a moment before. Everything else
  waits at your screen, and the Echo says only "a command" or "a file", never their words.
- **It may hand a task** to a project you named, also to the agent that works there at your screen. The task is said back first, and
  starts only with the number.
- **It may answer an agent's question**, in words. They reach the agent marked as said by somebody in the room, and
  allow nothing: what waits for a number still waits for it. An agent that you let do everything without asking simply does
  what the words say.
- **It may choose in the question window only if you switch that on.** The agent does not know that a voice chose, and a
  choice can be "yes, delete it". It takes the number of that choice, so the television or an AI cannot guess it, but a
  guest who hears it can say it.
- **It may hear a sentence or two** of what an agent wrote, without code, paths, or what looks like a key.
- **Only your Echo can ask the computer for anything.** The two share a key from the moment you paste the line. It
  is never sent, and the computer drops every answer that does not prove it. On a laptop in another network nothing
  happens, and at home it is there again within a minute.
- **Whoever hears the number can say it.** Keep your permission settings narrow, say yes to auto mode only where that is fine, and switch tasks by voice off when you
  have guests.

How it is protected, and what leaves the house: [Security](../SECURITY.md#coding-agents).

## Settings

`desk.json` in `.echo-desk`. The desk reads it anew by itself.

| Setting | Default | What it does |
|---|---|---|
| `voice_may_allow` | tests, builds, `git status`, `git diff`, `git log` | What a voice may allow: patterns, each for a whole command. |
| `voice_may_choose` | `false` | Whether a voice may answer an agent's [question window](#its-question-window). |
| `away_after_s` | 60 | Seconds without keyboard or mouse before the room is asked. `null`: always. |
| `wait_s` | 90 | How long an answer is waited for. After that it is left to the screen, or to the agent that asked. |
| `settle_s` | 30 | Seconds without work in a project before "done" is said. |
| `read_back` | `true` | Whether the Echo reads aloud what an agent wrote. |
| `keep_s` | 1800 | How long a task is kept for an agent that works. |
| `named_s` | 43200 | Seconds for which a project's name is still told to the service that hears you, after its last agent was heard of. |
| `quiet_s` | 600 | Seconds without anything from an agent before the desk updates itself. |
| `say_what_was_done` | `false` | Whether the agent's first sentence follows "is done", where it is short and without code. Everybody in the room hears it. |

A setting that is not in the file yet is added as a line of its own, for example `"voice_may_choose": true,`.

## Claude Code

**It hardly asks before a command.** Since version 2.1.283 it starts in [auto mode](https://code.claude.com/docs/en/permission-modes) in a terminal and in
VS Code: another AI checks what it does, instead of you. So what you mostly hear is that it is done or stopped.

- **What still asks:** its question window, what your own `ask` rules name, and the next command after three were blocked in a row, or 20 in all.
  It is told to ask you fewer questions, too.
- **You want to be asked before it runs a command?** Start it with `claude --permission-mode default`, or press Shift+Tab in it. Then you hear "wants to run npm test".
- **You set another mode yourself?** That one stays.
- **An agent started by voice** is in auto mode only if you said yes to that for its project, or your own settings start it so: see [Tasks by voice](#tasks-by-voice).

## OpenCode

**As it comes, OpenCode asks before nearly nothing**, so you only hear that it is done or stopped. To be asked in the room, and to give it
a task while it works, let it ask before it runs a command. In `~/.config/opencode/opencode.json`:

```json
{ "permissions": [{ "action": "shell", "resource": "*", "effect": "ask" }] }
```

- **What it can do:** ask, get your "allow 47" or "deny", tell that it is done or stopped and what it wrote last, let you choose in its
  question window, and take a task while it works. **What it cannot:** be started by voice, or say how much of a limit is left.
- **A voice may allow a command only where that is all that runs.** One with a `>`, a `&&` or a folder of its own waits at your screen.
- **"Deny" also refuses what it asked at the same moment.** That is OpenCode's own rule.
- **Started with `--auto`** it asks nobody, and the room is not asked either. The desk cannot see this mode. So
  a session gets a task by voice only once it has asked you something: *"It has asked nobody yet"*, the Echo says before.
- **It takes one small file**, `echo-desk.js` in `~/.config/opencode/plugins`, which `desk remove` deletes. Without the desk, OpenCode works as if it were not there.
- **OpenCode 2 only.** `opencode --version` says which one you have. An OpenCode 1 is left as it is.

## When something goes wrong

- **The Echo says nothing when an agent waits.** You touched the keyboard in the last minute, the Echo is on
  **Do not disturb**, you wanted [quiet](#quiet-for-a-while), or the coding agent was started before you connected it.
- **The page says "Off or away now".** The computer is off, asleep or in another network. Back again, it is there
  within a minute, by itself. If it stays away though it is on, it was connected before 28 December 2026, or
  **Disconnect** was pressed: press **Connect a coding agent…** and paste the new line.
- **The Echo has a new address.** The desk finds it by its name, within some minutes. Where the computer cannot look
  up such names, as inside WSL, press **Connect a coding agent…** again and paste the new line.
- **A computer with WSL is there twice, one of them away.** Inside WSL it was connected under the name of the Windows computer before 28 December 2026,
  and now under its own. If agents on Windows are not connected, press **Disconnect** on the old name. If they were, and stopped being heard, paste a new line on Windows.
- **The page says that the program on a computer is older**, or `desk say` is an "invalid choice". It was connected before
  28 December 2026, somebody changed its `desk.py` by hand, or the new version did not work there (`desk.log` says why).
  Press **Connect another…** and paste the line there once more.
- **The Echo no longer hears of an agent since the desk updated itself.** Start that agent anew. If it stays so, its
  settings are not where the desk looks for them (`desk.log` says so): press **Connect another…** and paste the new line.
- **An agent at your screen is missing from "What are my agents doing?"** It is there a second or two after its start.
  `desk.log` says when Claude Code's list could not be read. Then only agents that were started after you connected the
  computer are known. Where `claude` is on the PATH of your terminal only, put its whole path into `desk.json`:
  `"tools": {"claude": {"command": ["/path/to/claude"]}}`.
- **You never hear "wants to run".** [Claude Code](#claude-code) and [OpenCode](#opencode) ask before nearly nothing, as they come. [Codex](#which-coding-agents) may have its own reviewer.
- **"Done" is not said.** One agent of the project still counts as working: one that waits for its subagents, or one that
  was ended hard, which counts for half an hour.
- **A project has a longer name than before**, such as "client app". The desk knows of another folder called `app`: see [Tasks by voice](#tasks-by-voice).
- **The Echo says that the number is wrong.** Say it again as you heard it. After the third wrong one, answer at your
  screen, or wait ten minutes. That doubles each time, up to a day, until a right number comes.
- **The agent started by voice changed nothing.** Your settings ask before a file is changed, and nobody is at the screen: see [May it change files without asking?](#may-it-change-files-without-asking)
- What the desk did is in `.echo-desk/desk.log`.

## Which coding agents

Claude Code works: tried with the real one on Windows. Its question window also works where an app such as T3 Code shows
it: tried in the way such apps start Claude Code, not in T3 Code itself. Codex is built from its documentation and not
run yet; it wants you to trust the new hooks once, under `/hooks`, and does not tell the desk of its own questions. Where Codex's own reviewer
decides instead of you, which can be so by default since 0.180, the Echo does not ask. To be asked, set `approvals_reviewer = "user"` in its `config.toml`.
OpenCode works: tried with the real one, 2.6.7, in its terminal windows on Linux, with a stand-in for its AI. It is not tried on Windows or macOS, nor with its desktop app.
A task for an agent that works is tried with the real Claude Code on Windows and with OpenCode on Linux, and for Codex built from its documentation. The
setup is tried on Windows, Linux and inside WSL, and written but not tried on macOS.
