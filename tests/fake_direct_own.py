#!/usr/bin/env python3
"""What the Echo says by itself is in the user's language (src/hassmic/direct_own.c, own_thread in proto_direct.c), on build/hassmic-host.  The AI's stand-in
translates into a language of its own: « and » around every sentence.  So whatever is said without them, and not by the AI, is English."""
import json, os, re, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import BUSY, Echo, ROOT, now, play, text, use

SRC = os.path.join(ROOT, "src", "hassmic"); read = lambda n: open(os.path.join(SRC, n), encoding="utf-8").read()
def about(j): s = j.get("system", ""); return s if type(s) is str else "".join(x["text"] for x in s)
def listed(j):
    """the sentences that are to be translated, None: that is a question"""
    if "Translate them" not in about(j): return None
    assert not j.get("tools"), "tools to translate with"; return json.loads(j["messages"][-1]["content"])
translate = lambda sentences: text(json.dumps({k: f"«{v}»" for k, v in sentences.items()}, ensure_ascii=False))


class Abroad(Echo):
    """script: what the AI answers to questions; other: what it makes of the list, None: as above"""
    def __init__(self, port, language="xx", before=None, **env):
        self.script, self.other, self.asks = [], None, []; self.language, self.before = language, before
        super().__init__(port, self.think, **env)
    def configure(self):
        if self.language: self.conf["listen"]["language"] = self.language
        if self.before: self.before(self)
        super().configure()
    def think(self, service, j):
        s = listed(j)
        if s is None: a = self.script.pop(0) if self.script else text("Fine."); return a
        self.asks.append((now(), s, about(j))); return (self.other or translate)(s)
    own = lambda self: self.page()["own"]
    def ready(self, timeout=30): self.until(lambda: self.own()["state"] == "ready", "the translation", timeout)


def everything(port):
    """The sentences, once the AI has translated them; also when it cannot be reached, and after a restart"""
    n = len(re.findall(r"^OWN\(", read("direct_own_words.h"), re.M)); e = Abroad(port)
    try:
        assert e.own() == {"language": "xx", "state": "preparing"}, e.own(); e.ready(); s = [x for a in e.asks for x in a[1]]; assert len(s) == len(set(s)) == n and len(e.asks) == -(-n // 15) and "«" in e.asks[1][2], (len(s), n)
        assert not e.said() and "Haiku" not in str(e.asks) and "K-claude" not in str(e.asks)
        yield "translated once, in the background, without a sound: the list alone goes out"
        e.script[:] = [BUSY]; assert e.ask("Hello?")[1] == "«Haiku is having trouble right now. Please try again later.»", e.said()
        e.script[:] = [use("set_timer", seconds=600, label="egg"), BUSY]; assert e.ask("An egg.")[1] == "«I started on that, but couldn't finish.» «Haiku is having trouble right now. Please try again later.»", e.said()
        e.script[:] = [{"content": [], "stop_reason": "refusal"}]; assert e.ask("Bad.")[1] == "«Sorry, I can't help with that.»", e.said()
        e.script[:] = [{**text("One. Two. Thr"), "stop_reason": "max_tokens"}]; e.ask("Tell me."); assert " ".join(e.said()).endswith("«There is more, but I stop here. Ask me to go on.»"), e.said()
        yield "an AI that fails, before and after a tool, refuses, or writes too long"
        e.idle(); e.seen.clear(); e.script[:] = [use("set_reminder", text="call Ann", at=time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 62))), text("Set.")]; e.ask("Remind me.")
        e.until(lambda: any("Ann" in w for w in e.said()), "the reminder", 75); assert e.said()[-1] == "«Here's your reminder: call Ann. Again: call Ann.»", e.said()
        yield "a reminder"
        e.idle(); e.seen.clear(); e.script[:] = [use("set_timer", seconds=4, label="pasta"), text("Set.")]; e.ask("Pasta."); e.until(lambda: "«Your pasta timer is done.»" in e.said(), "the timer's name"); e.button()
        yield "a timer with a name"
        k = len(e.asks); e.stop(); e.conf["routes"][0]["url"] = "http://127.0.0.1:9/v1"; e.configure(); e.start()
        assert e.ask("Hello?")[1] == "«Sorry, I can't reach Haiku right now.»" and e.own()["state"] == "ready", e.said(); time.sleep(12); assert len(e.asks) == k, "translated again"
        yield "after a restart without any AI: still so, and nothing is asked again"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def broken(port):
    """What comes back is not trusted"""
    e = Abroad(port, HASSMIC_DIRECT_PATIENCE="10")
    def spoils(s):
        out = {k: f"«{v}»" for k, v in s.items()}
        for k, v in (("AI_DOWN", "%s%n {name}"), ("NO_HELP", "x" * 900), ("AI_REACH", "No name"), ("MORE", 7)):
            if k in out: out[k] = v
        return text("Here you are:\n```json\n" + json.dumps(out) + "\n```")
    try:
        e.other = lambda s: text("I'd rather not."); e.until(lambda: e.own()["state"] == "failed", "that it failed", 25); e.script[:] = [BUSY]
        assert e.ask("Hello?")[1].startswith("Haiku is having trouble"), e.said()
        yield "no translation: English, never silence, and the page says that it failed"
        e.other = spoils; e.until(lambda: len(json.loads(e.log() and open(e.f("direct-own.json")).read())["said"]) > 30 if os.path.exists(e.f("direct-own.json")) else 0, "the good ones", 60)
        e.script[:] = [BUSY]; assert e.ask("Hello?")[1] == "Haiku is having trouble right now. Please try again later.", e.said()
        e.until(lambda: "HALF_DONE" in e.read("direct-own.json")["said"], "all the others", 60); kept = e.read("direct-own.json")["said"]; assert not {"AI_DOWN", "NO_HELP", "AI_REACH", "MORE"} & set(kept), kept
        e.script[:] = [use("set_timer", seconds=600, label="egg"), BUSY]; assert e.ask("An egg.")[1].startswith("«I started on that, but couldn't finish.» Haiku is having"), e.said()
        yield "bad ones stay English, each alone"
        e.other = None; e.until(lambda: e.own()["state"] == "ready", "the rest", 90)
        yield "it tries again by itself, and asks only for those that are missing"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def which(port):
    """Whose language: the one for listening, else the time zone's; English costs nothing; and a question does not wait"""
    zone = lambda name: lambda e: (e.write("timezone", name + "\n"), e.write("clock-from", "ha"))
    e = Abroad(port, language="")
    try:
        assert e.own() == {"language": "", "state": "ready"}; time.sleep(12); e.ask("Hello?"); assert not e.asks, "English was translated"
        yield "English: no AI is asked"
        gate = threading.Event()
        def late(s): gate.wait(20); return translate(s)
        e.stop(); e.other = late; e.language = "xx"; e.configure(); e.start(); e.until(lambda: e.asks, "the translation begins", 25); assert e.ask("Hello?")[1] == "Fine." and not gate.is_set()
        e.until(lambda: "translated, cut" in e.log(), "that it stopped for the question"); e.other = None; gate.set(); e.ready(60)
        yield "a question in the middle of it: answered at once, and the rest comes later"
        e.stop(); e.write("direct-own.json", ""); e.language = ""; e.conf["listen"].pop("language"); e.configure(); e.write("config", e.read_config() + "speech_language=pt\n"); e.start(); assert e.own()["language"].startswith("pt"), e.own()
        yield "no language for listening: the one spoken here, of the settings"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def listing(port):
    """No sentence outside the list: nothing that speaks is given a text of the source"""
    speaks = re.compile(r"\b(?:reply|speak|plans_say|tools_aloud|tell_end)\s*\((?:[^;\"]|\"\")*\"[^\"]*[A-Za-z]{2}|\btell\s*\(\s*\"|\.text = \""); made = re.compile(r"\bsnprintf\((?:sorry|words|all)\b[^;]*?,\s*\"[^\"]*[A-Za-z]{3}")
    for n in sorted(os.listdir(SRC)):
        if re.fullmatch(r"(proto_direct|direct_\w+|live\w*)\.c", n):
            for i, line in enumerate(read(n).splitlines(), 1):
                bad = [m.group(0) for r in (speaks, made) for m in r.finditer(line)]; assert not bad, f"{n}:{i}: a sentence that belongs in direct_own_words.h: {bad}"
    yield "every sentence is in direct_own_words.h"


Abroad.read_config = lambda self: open(self.f("config")).read()
if __name__ == "__main__": play([everything, broken, which, listing], 27000)
