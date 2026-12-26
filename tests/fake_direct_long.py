#!/usr/bin/env python3
"""A long answer in direct mode is said to its end (proto_direct.c speak, direct_spoken.c), on build/hassmic-host against stand-ins of the three kinds
of speech services: in pieces that end with a sentence, without a silence between them, cut at once by the button, and only what was heard counts as said.
Each scene has an Echo of its own, and they run at the same time: `fake_direct_long.py [scene ...]`."""
import asyncio, json, os, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Echo, now, play, text
from fake_direct_speak import Gemini, OpenAI, how, played, scene, tone

LATE = 0.6                                                  # until a service sends the first sound of a piece
story = lambda n, end="": " ".join(f"Sentence {i} is about a fox who asks for 3.5 berries." for i in range(n)) + end


class Speaker:
    """How the speaker of ECHO goes on while this runs: silences() between its first sound and its last one, in seconds; wav(): what one hears"""
    def __init__(self, echo): self.name, self.at, self.on = echo.f("play.raw"), [], True; open(self.name, "wb").close(); self.thread = threading.Thread(target=self.follow, daemon=True); self.thread.start()
    def follow(self):
        size = 0
        while self.on:
            n = os.path.getsize(self.name)
            if n != size: self.at.append((now(), n)); size = n
            time.sleep(0.005)
    def silences(self):
        self.on = False; self.thread.join(); end, was, out = 0, 0, []
        for t, n in self.at:
            if end and t > end: out.append((was, t - end))
            end = max(end, t) + (n - was) / 48000; was = n
        return out
    def wav(self, name):
        import wave
        pcm, was = open(self.name, "rb").read(), 0
        with wave.open(name, "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(24000)
            for at, gap in self.silences(): w.writeframes(pcm[was:at] + bytes(int(gap * 24000) * 2)); was = at
            w.writeframes(pcm[was:])


def whole(port, echo, most, slowly):
    """What each kind of service has to do with a long text: ECHO's says at most MOST bytes at once, and SLOWLY() makes it say the next pieces late"""
    answer = [""]; echo.brain = lambda service, j: text(answer[0]); idle = lambda: echo.log().count("-> idle"); echo.idle()
    slowly(); answer[0] = story(2 * most // 50 + 5, " Shall I go on?"); speaker = Speaker(echo); n = idle(); echo.ask("Tell me a story.")
    echo.until(lambda: len(echo.said()) > 2, "three pieces", 20); pieces = echo.said()
    assert " ".join(pieces) == answer[0] and all(len(p) <= most and p[-1] in ".?" for p in pieces) and len(pieces) == 3, [(len(p), p[-30:]) for p in pieces]
    yield "a long answer: every word of it, in pieces that end with a sentence"
    echo.room(True); echo.until(lambda: sum(s[0] == "heard" for s in echo.seen) == 2, "the answer to its question", 20); echo.room(False); silences = speaker.silences()
    if os.environ.get("WAV"): speaker.wav(f"{os.environ['WAV']}-{sys.argv[2]}.wav")
    worst = max([s for _, s in silences], default=0); assert worst < 0.1, silences
    yield f"no silence between them (the longest {worst * 1000:.0f} ms, each piece came {LATE * 1000:.0f} ms late), and the question at the end opens the microphone"
    echo.until(lambda: len(echo.asked()) == 2, "the next question"); assert echo.asked()[1]["messages"][1]["content"] == answer[0], echo.asked()[1]["messages"]
    yield "all of it was heard, and counts as said"


def realtime(port):
    s, echo = scene(port)
    async def late(x): await asyncio.sleep(LATE); await x.speak(tone(3))
    try:
        yield from whole(port, echo, 2000, lambda: s.script.extend([late] * 3))
        assert [len(x.texts) for x in s.sessions[:3]] == [1, 1, 1]
        yield "each piece has a connection of its own"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def gemini(port):
    s = Gemini(); echo = Echo(port, None, HASSMIC_GEMINI=s.url); s.echo = echo; echo.conf["speak"] = {"url": s.url, "key": s.key}; echo.configure()
    async def late(r):
        await asyncio.sleep(LATE)
        for e in s.sound(tone(3)): await r.write(b"data: " + json.dumps(e).encode() + b"\r\n\r\n")
    try: yield from whole(port, echo, 6000, lambda: s.script.extend([late] * 3))
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def give(h, pcm, code=200):
    try: h.send_response(code); h.send_header("Content-Length", str(len(pcm))); h.end_headers(); h.wfile.write(pcm)
    except OSError: pass
def http(port):
    echo = Echo(port, None)
    def late(h): time.sleep(LATE); give(h, tone(3))
    try: yield from whole(port, echo, 4000, lambda: setattr(echo, "voice", late))
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def small(port):
    """A service that takes less at once than others of its kind"""
    answer, took = story(12), []; echo = Echo(port, lambda service, j: text(answer))
    def voice(h):
        words = echo.said()[-1]
        if len(words) > 200: return give(h, json.dumps({"error": {"message": "input must be at most 200 characters"}}).encode(), 400)
        took.append(words); give(h, tone(0.1))
    try:
        echo.voice = voice; echo.ask("A short one."); echo.until(lambda: " ".join(took) == answer, "all of it"); assert all(p[-1] == "." for p in took) and len(took) < 8, took
        took.clear(); echo.idle(); echo.ask("Again."); echo.until(lambda: " ".join(took) == answer, "all of it"); assert len(echo.said()) == len(took), "it was refused again"
        yield "it says so, once, and gets less"
    except BaseException: print(took, echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def cut(port):
    """The button in the middle: silence at once, and the AI knows how far it came"""
    echo = Echo(port, None); answer = [story(170)]; echo.brain = lambda service, j: text(answer[0]); gate = threading.Event(); idle = lambda: echo.log().count("-> idle"); last = lambda j: j["messages"][-2]["content"]
    def voice(h):
        if len(echo.said()) > 1: gate.wait(20)
        give(h, tone(4))
    def stopped(): n = idle(); t = now(); echo.button(); echo.until(lambda: idle() > n, "the end", 1.5); return now() - t
    try:
        echo.voice = voice; echo.ask("Tell me a story."); echo.until(lambda: len(echo.said()) == 2, "the next piece asked for"); time.sleep(1.2); took = stopped(); gate.set()
        yield f"the button while the next piece is being asked for: over after {took * 1000:.0f} ms"
        answer[0] = "Fine."; asked, _ = echo.ask("What was that?"); said = last(asked[0]); assert story(170).startswith(said) and 400 < len(said) < 2400 and story(170)[len(said)] == " ", (len(said), said[-60:])
        yield f"a second of the first piece's four was heard, and {len(said)} letters of its 4000 count as said"
        answer[0] = story(170); gate.set(); echo.idle(); echo.ask("Another story."); echo.until(lambda: len(echo.said()) == 3, "all of it at the service"); echo.until(lambda: "next piece" in echo.log(), "the log"); time.sleep(4.5); stopped()
        answer[0] = "Fine."; asked, _ = echo.ask("And now?"); said = last(asked[0]); assert story(170).startswith(said) and 4000 < len(said) < 7900, (len(said), said[-60:])
        yield "cut in the second piece, with all of it there already: the first and a part of the second"
        gate.clear(); echo.voice = lambda h: (gate.wait(20), give(h, tone(1))); echo.idle(); echo.begin("Hello?"); echo.until(echo.said, "the voice asked"); time.sleep(0.2); echo.button(); time.sleep(0.4); gate.set(); echo.voice = None
        asked, _ = echo.ask("Once more?"); assert "Hello?" not in json.dumps(asked[0]), asked[0]["messages"]
        yield "cut before the first sound: nothing was said, and nothing is kept"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: gate.set(); echo.proc.kill()


def far_too_long(port):
    """An hour of it: the end is said, and the AI knows where it was.  (Two percent of the usual times: 12 seconds of sound)"""
    echo = Echo(port, None, HASSMIC_DIRECT_PATIENCE="2"); answer = [story(800)]; echo.brain = lambda service, j: text(answer[0]); echo.voice = lambda h: give(h, tone(5))
    try:
        echo.ask("Tell me everything."); echo.until(lambda: echo.said()[-1].startswith("There is more"), "that something is left out", 20); pieces = echo.said(); time.sleep(0.5); assert echo.said() == pieces and len(pieces) == 4, len(pieces)
        n = echo.log().count("-> idle"); echo.until(lambda: echo.log().count("-> idle") > n, "the end", 25)
        answer[0] = "Fine."; echo.voice = None; asked, _ = echo.ask("Go on."); said = asked[0]["messages"]; assert said[-2]["content"] == " ".join(pieces), said[-2]["content"][-200:]
        yield "after ten minutes it says that there is more, and stops; the next question knows how far it came"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def marks(port):
    """What is written is not what is said"""
    echo = Echo(port, None); written = "# Milk\n\n- **2** liters \U0001f600\n- see [the shop](https://x.org/a)\n\nShall I go on?"; echo.brain = lambda service, j: text(written)
    try:
        _, words = echo.ask("What do I need?"); assert words == "Milk. 2 liters. see the shop. Shall I go on?", words
        asked, _ = echo.ask("Go on."); assert asked[0]["messages"][1]["content"] == written, asked[0]["messages"]
        yield "marks, pictures and addresses are not said, and the AI gets its answer back as it wrote it"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([realtime, gemini, http, small, cut, far_too_long, marks], 26840)
