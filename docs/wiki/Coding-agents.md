# Coding agents

A coding agent such as Claude Code or Codex works for minutes and then waits for you. With the desk, a small program on
your computer, it asks in the room, tells you when it is done, and takes a task from you by voice.

The Echo has to be in [direct mode](../direct.md) with an AI set up. The computer and the Echo are in the same network.

> [!TIP]
> **The short version.** On the computer where your coding tool runs: `python desk/desk.py setup`. It tells you which two
> switches to press on the Echo's page, and ends with a sentence that the Echo says. Python 3.8 or later, nothing to install.

- [What you can say](#what-you-can-say)
- [Setting it up](#setting-it-up)
- [Many agents at once](#many-agents-at-once)
- [Tasks by voice](#tasks-by-voice)
- [What a voice may do, and what not](#what-a-voice-may-do-and-what-not)
- [What remains](#what-remains)
- [What leaves the house](#what-leaves-the-house)
- [Which coding tools](#which-coding-tools)
- [The desk's settings](#the-desks-settings)
- [What is not tested](#what-is-not-tested)
- [When something goes wrong](#when-something-goes-wrong)

## What you can say

| The Echo says, or you say | What happens |
|---|---|
| *"The agent in shop wants to run npm test. Say: allow 47, or deny."* | An agent waits for you. The number is new each time. |
| "Alexa, allow 47" | It runs, this once. |
| "Alexa, deny" | It does not, and the agent is told so. |
| *"The agent in shop wants to change a file. That waits at your screen."* | A voice may not allow this one. It waits where it always did. |
| *"The agent in shop is done."* | Nothing works in that project any more, and you are away from the keyboard. |
| *"The 3 agents in shop are done."* | The same, when [several worked there](#many-agents-at-once). |
| "Alexa, what did it say?" | The Echo reads a sentence or two of what the agent wrote last. |
| "Alexa, what are my agents doing?" | Which wait and for what, which work, which finished lately. |

With [tasks by voice](#tasks-by-voice) switched on:

| The Echo says, or you say | What happens |
|---|---|
| "Alexa, ask shop to fix the failing test" | Nothing starts yet. |
| *"For a new agent in shop, I understood: fix the failing test. Say: start 31, or forget it."* | The Echo says back what it understood, with a number. |
| "Alexa, start 31" | The agent of that project begins. |
| "Alexa, tell the agent in shop to also update the README" | The same, and it goes on where it was. Say "anew" for a new one. |
| "Alexa, stop the agent in shop" | It ends, with what it had started. |

The room is asked only while nobody has touched the keyboard or mouse for a minute, on Windows and macOS. On Linux
the desk cannot tell, and always asks. An agent that works on a task given by voice always asks in the room.

## Setting it up

1. On the computer where your coding tool runs, in a copy of this repository: `python desk/desk.py setup`. It looks for
   the Echo in your network; if it finds none, it asks for the address of its settings page.
2. On the Echo's page: **AI** > **Other programs** > **Switch on…** Copy the token and paste it into the terminal.
3. Setup shows the lines it would add to your coding tool's settings, and asks. A copy of the file as it was is kept
   beside it, ending in `.before-desk`.
4. On the Echo's page: **AI** > **Connections** > **Add another service…**, with the title, address and token that setup
   prints. If the computer asks whether Python may be reached from the network, allow it for private networks.
5. The Echo says: *"Your coding agents can reach you here now. Ask me what they are doing."*

Leave the window open, and start your coding tool anew. Next time `python desk/desk.py` is enough.
`python desk/desk.py remove` takes the lines out of the coding tool's settings again. While the desk does not run, your
coding tool works as it did before.

## Many agents at once

An orchestrator with ten agents, or five terminals side by side: the room hears of a project, not of each agent.

- **A project is a repository.** Agents in its folders and in its git worktrees are "the agents in shop".
- **"Done" is said once for a project**, when nothing has worked there for half a minute, in one sentence for all that
  finished.
- **An agent that only pauses is not done.** That is one that waits for a subagent or a command in the background, or
  has set itself a time to go on. An orchestrator that is woken by its agent's report within that half minute is not
  done either.
- **An agent that was stopped, or failed, is not counted**, and holds the others up no longer.
- **One question at a time.** The next is said once the first is answered. Agents of one project that want the same
  command are asked for once, and the answer is for all of them. If nobody answers, the questions behind it are not
  said to an empty room: they wait at the screen.
- **"That waits at your screen" is said once for a project** while it waits there, however many of its agents wait.

"Alexa, what are my agents doing?" tells how many work in each project.

## Tasks by voice

This is off until you name a project:

```
python desk/desk.py work ~/code/shop
```

The folder's name is the name you say. Add `--tool codex` where Codex works. Then start the desk again and press
**Test** at the connection on the Echo's page. `python desk/desk.py work off` switches it off.

- **The agent runs with your own permission settings, and never with more.** What your settings allow without asking, it
  does. A command on [your list](#the-desks-settings) is asked for in the room. Anything else it would ask for is
  refused, as nobody is at a screen, and the Echo tells you at the end: *"It was refused 2 things that nobody could
  allow by voice."*
- **So an agent changes files only if your settings let it.** For Claude Code that is, for example,
  `{"permissions": {"allow": ["Edit", "Write"]}}` in the project's `.claude/settings.local.json`.
- **The mode that asks nothing is never used.** The desk passes Claude Code one line of settings that forbids it, and ends
  an agent that reports it. For Codex it starts nothing while your `config.toml` takes the sandbox away.
- **It goes on in the session it knows.** That is the last one in that project that the desk saw finish. Otherwise it is a new one.
- One task for each project at a time.

## What a voice may do, and what not

A voice has no name on it: a guest, a child or the television can say "allow". So the desk gives a voice little, and
ties that to a number.

| A voice | Why |
|---|---|
| **may allow a command on your list, once**, with the number | The list is yours and short: tests, builds, `git status`. The whole command has to match, so `npm test && something` does not. |
| **may not allow anything else**: a change to a file, another command, another tool | These wait at your screen. The Echo says only "a command" or "a file", never their words. |
| **may never allow "always"** or change a mode | The desk has no way to. |
| **may deny** what was asked in the room | Denying is safe. |
| **may hand a task** to a project you named, as one sentence of at most 180 letters | It is said back first, and starts only with the number. |
| **may hear a sentence or two** of what an agent wrote | Code, paths, links and whatever looks like a key or password are left out. |

- **The number** is made anew for each question and said aloud. The Echo's AI is never given it, so a web page or an email
  that the AI reads cannot allow or start anything. After three wrong numbers a voice can allow and start nothing for ten
  minutes, and what waited is left to the screen.
- **What an agent wrote never goes to the Echo's AI.** The desk has the Echo read it aloud itself. So a text that the
  agent picked up somewhere cannot tell the Echo's AI what to do.
- **The desk takes orders from your Echo only**: with its token, and from its address. The coding tools reach it from
  the same computer only. Web pages in a browser are refused.

## What remains

- **Whoever hears the number can say it.** Anybody in the room can allow a command on your list, and, with tasks by
  voice on, give a task to a project you named. That task can do what your permission settings allow without asking.
  Keep those narrow, and switch tasks by voice off when you have guests.
- **A command on your list runs what the project says it runs.** `npm test` is whatever the project's scripts make of it.
- **The task is what the Echo's AI passed on**, not your sound. Listen to the sentence before you say the number.
- **What is read aloud is sound in the room.** The filter for keys and passwords goes by what they look like, and can
  miss one. An Echo that hears its wake word in such a sentence may take it for you.
- **Everything goes over your home network unencrypted**, like the Echo's own page. Do not open the desk's port to the
  internet.

## What leaves the house

Your coding tool talks to its own service as it always did. What the desk adds goes through the Echo:

- **To the AI you chose on the Echo**, as with every question: what you said, the names of your projects, which agent
  waits, a command from your list that it wants to run, and the task you gave.
- **To the service that speaks for the Echo**: every sentence that the Echo says for the desk, with the number, and the
  sentence or two of what an agent wrote. With [speech at home](../helper.md) these stay in your network.
- **Never**: code, file names, commands that are not on your list, and to the Echo's AI nothing that an agent wrote.

`"read_back": false` in the desk's settings ends the reading aloud.

## Which coding tools

A coding tool is one entry in the desk: where its hooks are written, how it asks and is answered, and how it is started
without a screen. Nothing on the Echo knows which tool it is.

| Tool | State |
|---|---|
| Claude Code | Works. Tried with the real tool, without a screen: version 2.1.358 on Windows. |
| Codex | Built from its documentation and not run. Codex wants you to trust new hooks once, under `/hooks`. Without a screen it may only read until your own settings say otherwise. |
| Gemini CLI | Not built. It can be started and can tell when it is done, but its hooks cannot allow what it asks for. |
| OpenCode | Not built. It can be started, but has no hook for what it asks: that goes to its own screen. |

## The desk's settings

They are in `.echo-desk/desk.json` in your home folder. Start the desk again after a change.

| Setting | Default | What it does |
|---|---|---|
| `voice_may_allow` | tests, builds, `git status`, `git diff`, `git log` | What a voice may allow: patterns, each for a whole command. |
| `away_after_s` | 60 | Seconds without keyboard or mouse before the room is asked. `null`: always. |
| `wait_s` | 90 | How long an answer is waited for. After that it is left to the screen. |
| `settle_s` | 30 | Seconds without work in a project before "done" is said. |
| `lock_s` | 600 | How long a voice allows nothing after three wrong numbers. |
| `read_back` | `true` | Whether the Echo reads aloud what an agent wrote. |
| `work`, `projects` | off, none | Tasks by voice. `desk.py work` writes these. |
| `port` | 28940 | Where the desk listens. |

## What is not tested

- A real Echo, and a real AI on it: the tests use a stand-in for both. How well an AI understands "allow 47" is not measured.
- Claude Code with its screen: what it shows while the room is asked, and a task by voice for a session that is open in a terminal.
- An orchestrator with its agents. Many at once are tried with three sessions of Claude Code side by side, and with
  stand-ins; an agent that is stopped or fails with stand-ins only.
- Looking for the Echo in a real network, and the question of the Windows firewall.
- macOS and Linux as the computer. Codex itself.

## When something goes wrong

### The Echo says nothing when an agent waits

You touched the keyboard in the last minute, so it waits at your screen only: set `away_after_s` to `null` to be asked
always. Or the Echo is on **Do not disturb**, the desk does not run, or your coding tool was started before setup.

### "Done" is not said for a project

One of its agents still counts as working. One that has a time set at which it goes on, such as a loop, never is done.
One that was ended hard, so that it could tell nobody, counts for half an hour after the last thing it wrote.

### "Done" is said while an agent still works

It told nothing and wrote nothing for half an hour, as during one very long command. Or it works in a folder that is
not in the project's repository, and so is another project.

### The Echo does not know about agents

The connection is not there. On the Echo's page, under **AI** > **Connections**, press **Test**. If it fails, the
computer's firewall refuses the Echo, or the computer has a new address: put it into the connection.

### The Echo says that the number is wrong

The AI passed on another number than the one the Echo said. Say it again as you heard it. After the third wrong one,
answer at your screen, or wait ten minutes.

### The agent started by voice changed nothing

Your permission settings ask before a file is changed, and a voice may not allow that. See [Tasks by voice](#tasks-by-voice).

### The Echo has a new address

Run `python desk/desk.py setup` again. It keeps the rest.
