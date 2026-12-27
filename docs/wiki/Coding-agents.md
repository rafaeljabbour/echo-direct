# Coding agents

A coding agent such as Claude Code or Codex works for minutes and then waits for you. Connected to the Echo, it asks in
the room, tells you when it is done, and takes a task from you by voice.

## Setting it up

1. On the Echo's page: **AI** > **Coding agents** > **Connect a coding agent…**
2. Paste the line it shows into a terminal on the computer where your coding agent runs, and answer its one question.
3. The Echo says *"Your coding agents can reach you here now."*, and its page shows **Connected** with the computer's name.

Start your coding agent anew after it. The Echo has to be in [direct mode](../direct.md) with an AI set up, where the
computer can reach it.

The line puts a small program, the desk, into `.echo-desk` in your home folder. It runs without a window and starts with
the computer. It goes to the Echo by itself, so nothing has to be opened on the computer, and it works inside WSL too.
`desk remove` in that folder takes all of it off again.

**It updates itself.** When the Echo has a new version, the desk brings itself to the same one, once no agent has worked or
asked for ten minutes. It never goes back to an older version, and it leaves your settings and your coding agent's as they are.

## What you can say

| The Echo says, or you say | What happens |
|---|---|
| *"The agent in shop wants to run npm test. Say: allow 47, or deny."* | An agent waits for you. The number is new each time. |
| "Alexa, allow 47" or "Alexa, deny" | It runs, this once. Or it does not, and the agent is told so. |
| *"The agent in shop wants to change a file. That waits at your screen."* | A voice may not allow this one. |
| *"The agent in shop is done."* | Nothing works in that project any more. |
| *"The agent in shop asks: Postgres or SQLite? Say: answer shop, and then your answer."* | The agent asked [by itself](#an-agent-that-speaks-by-itself). |
| "Alexa, answer shop: SQLite" | The agent gets your words and goes on. |
| "Alexa, what did it say?" | The Echo reads a sentence or two of what the agent wrote last. |
| "Alexa, what are my agents doing?" | Which wait and for what, which work, which finished lately. |
| "Alexa, ask shop to fix the failing test" | With [tasks by voice](#tasks-by-voice). The Echo says it back with a number. |
| "Alexa, start 31" | The agent of that project begins. |
| "Alexa, stop the agent in shop" | It ends, with what it had started. |

- **You are asked in the room only while you are away**: nobody touched the keyboard or mouse for a minute. On Linux the
  desk cannot tell, and always asks.
- **Many agents at once keep the room quiet.** A project is a repository with its worktrees. You hear one question at a
  time, and "done" once for a project, when nothing has worked there for half a minute. An agent that only pauses for
  its subagents is not done.
- **An app that starts Claude Code for you**, such as T3 Code, is heard too. Where it lets the agent do everything without
  asking, you only hear that it is done.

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
| 4 | Not said: the Echo is off, out of reach, or on **Do not disturb**. |
| 5 | Nobody answered in time, or another agent's question went unanswered before it. |

Your coding agent may ask before it runs them. To allow just these in Claude Code, add
`"Bash(~/.echo-desk/desk say *)"` and `"Bash(~/.echo-desk/desk ask *)"` to `permissions.allow` in its settings (on Windows with
`desk.sh`, and for PowerShell `"PowerShell(~/.echo-desk/desk.cmd ask *)"`).

## Tasks by voice

This is off until you name a project, on the computer:

```
~/.echo-desk/desk work ~/code/shop
```

The folder's name is the name you say. Add `--tool codex` where Codex works. `desk work off` switches it off.

- **The agent runs with your own permission settings, and never with more.** What they allow without asking, it does. A
  command on [your list](#settings) is asked for in the room. Anything else is refused, and the Echo tells you so at the end.
- **So it changes files only if your settings let it.** For Claude Code that is, for example,
  `{"permissions": {"allow": ["Edit", "Write"]}}` in the project's `.claude/settings.local.json`.
- It goes on where the project's agent was. Say "anew" for a new one. One task for each project at a time.

## What a voice may do

A voice has no name on it: a guest, a child or the television can say "allow". So a voice gets little:

- **It may allow a command on your list, once**, with the number that the Echo said a moment before. Everything else
  waits at your screen, and the Echo says only "a command" or "a file", never their words.
- **It may hand a task** to a project you named. The task is said back first, and starts only with the number.
- **It may answer an agent's question**, in words. They reach the agent marked as said by somebody in the room, and
  allow nothing: what waits for a number still waits for it.
- **It may hear a sentence or two** of what an agent wrote, without code, paths, or what looks like a key.
- **Only your Echo can ask the computer for anything.** The two share a key from the moment you paste the line. It
  is never sent, and the computer drops every answer that does not prove it. On a laptop in another network nothing
  happens, and at home it is there again within a minute.
- **Whoever hears the number can say it.** Keep your permission settings narrow, and switch tasks by voice off when you
  have guests.

How it is protected, and what leaves the house: [Security](../SECURITY.md#coding-agents).

## Settings

`desk.json` in `.echo-desk`. The desk reads it anew by itself.

| Setting | Default | What it does |
|---|---|---|
| `voice_may_allow` | tests, builds, `git status`, `git diff`, `git log` | What a voice may allow: patterns, each for a whole command. |
| `away_after_s` | 60 | Seconds without keyboard or mouse before the room is asked. `null`: always. |
| `wait_s` | 90 | How long an answer is waited for. After that it is left to the screen, or to the agent that asked. |
| `settle_s` | 30 | Seconds without work in a project before "done" is said. |
| `read_back` | `true` | Whether the Echo reads aloud what an agent wrote. |
| `quiet_s` | 600 | Seconds without anything from an agent before the desk updates itself. |

## When something goes wrong

- **The Echo says nothing when an agent waits.** You touched the keyboard in the last minute, the Echo is on
  **Do not disturb**, or the coding agent was started before you connected it.
- **The page says "Off or away now".** The computer is off, asleep or in another network. Back again, it is there
  within a minute, by itself. If it stays away though it is on, it was connected before 28 December 2026, or
  **Disconnect** was pressed: press **Connect a coding agent…** and paste the new line.
- **The Echo has a new address.** The desk finds it by its name, within some minutes. Where the computer cannot look
  up such names, as inside WSL, press **Connect a coding agent…** again and paste the new line.
- **The page says that the program on a computer is older**, or `desk say` is an "invalid choice". It was connected before
  28 December 2026, somebody changed its `desk.py` by hand, or the new version did not work there (`desk.log` says why).
  Press **Connect another…** and paste the line there once more.
- **"Done" is not said.** One agent of the project still counts as working: one that set itself a time to go on never
  is done, and one that was ended hard counts for half an hour.
- **The Echo says that the number is wrong.** Say it again as you heard it. After the third wrong one, answer at your
  screen, or wait ten minutes.
- **The agent started by voice changed nothing.** Your settings ask before a file is changed: see [Tasks by voice](#tasks-by-voice).
- What the desk did is in `.echo-desk/desk.log`.

## Which coding agents

Claude Code works: tried with the real one on Windows. Codex is built from its documentation and not run yet; it wants
you to trust the new hooks once, under `/hooks`. The setup is tried on Windows, Linux and inside WSL, and written but
not tried on macOS.
