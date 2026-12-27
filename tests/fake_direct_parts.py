#!/usr/bin/env python3
"""The parts of an answer in direct mode, on build/hassmic-host against stand-ins of the services: where the seconds of the wait for the first word go
(direct_usage.c), and what becomes of an answer that the wake word cut when nobody says anything after it (proto_direct.c, direct_reply.c).
Each scene has an Echo of its own, and they run at the same time: `fake_direct_parts.py [scene ...]`."""
import json, os, re, signal, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_ai import Messages
from fake_direct_along import Pen
from fake_direct_faults import SPEECH, Echo, play, text, use

LONG = SPEECH * 32                                          # 8 s of sound
MORE = "There is more, but I stop here. Ask me to go on."
story = lambda n: " ".join(f"Sentence {i} is about a fox who asks for 3.5 berries." for i in range(n))


def give(h, pcm):
    try: h.send_response(200); h.send_header("Content-Length", str(len(pcm))); h.end_headers(); h.wfile.write(pcm)
    except OSError: pass


def seconds(port):
    """The words take 0.4 s, the AI a second and the voice 0.6 s: each is known by itself, with the service that it was"""
    script = []; echo = Echo(port, lambda service, j: (time.sleep(1), script.pop(0) if script else text("Fine."))[1]); echo.hear = lambda: time.sleep(0.4); echo.voice = lambda h: (time.sleep(0.6), give(h, SPEECH))
    month = lambda: (time.sleep(1.5), echo.page()["month"])[1]; parts = lambda m: {(x["part"], x.get("by", "")): x["usual_ms"] for x in m["wait_parts"]}
    whole = ("end_of_request_pause", ""), ("speech_to_text", "home"), ("ai_first_sentence", "Haiku"), ("voice_first_sound", "home")
    try:
        assert month()["wait_parts"] == [], month()
        echo.ask("Zanzibar?"); m = month(); p = parts(m); pause, words, ai, voice = (p[k] for k in whole)
        assert set(p) == {*whole, ("upload_of_recording", "home"), ("speaker_start", "")} and [x["part"] for x in m["wait_parts"]][1] == "upload_of_recording", m["wait_parts"]
        assert 400 <= words < 1000 and 1000 <= ai < 1700 and 600 <= voice < 1300 and 0 <= pause < 1500 and 0 < p["upload_of_recording", "home"] <= words and p["speaker_start", ""] < 500, p
        assert abs(pause + words + ai + voice - m["last"][0]) <= 30 and all(x["times"] == 1 for x in m["wait_parts"]), (p, m["last"])
        yield f"a question: the pause {pause} ms, its words {words}, the AI's first sentence {ai} and the voice's first sound {voice} are the whole wait of {m['last'][0]} ms"
        up = re.findall(r"direct: /audio/transcriptions: the upload of (\d+) kB took (\d+) ms", echo.log()); assert up and all(20 < int(kb) < 400 for kb, _ in up), echo.log()[-2000:]
        yield f"the upload of the recording is logged by itself ({up[-1][0]} kB in {up[-1][1]} ms here, where the service is this computer)"
        script[:] = [use("speaker_state"), text("Fine.")]; asked, _ = echo.ask("Why are you slow?"); told = json.loads(asked[1]["messages"][-1]["content"][0]["content"])["this_month"]
        assert {"part": "ai_first_sentence", "by": "Haiku", "usual_ms": ai, "times": 1} in told["wait_parts"] and len(told["wait_parts"]) == 6, told
        yield "an AI that is asked why the Echo is slow gets the parts"
        kept = open(echo.f("direct-usage")).read(); assert "zanzibar" not in kept.lower() and "http" not in kept and kept.count("\ntook ") == 6, kept
        m = month(); echo.again(); assert month()["wait_parts"] == m["wait_parts"] and m["wait_parts"][2]["times"] == 2, (m, month())
        yield "kept over a restart, as numbers and the services' names"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def wake(echo, after=1.5):
    """The wake word in the middle of what the Echo says, and then nobody says anything"""
    time.sleep(after); echo.sound(lambda i: 0); echo.proc.send_signal(signal.SIGUSR1)
def told(echo, answer, whole):
    """What the next AI is told that was said last"""
    time.sleep(1); answer[0] = "Fine."; echo.voice = None; said = echo.ask("What was that?")[0][0]["messages"][-2]["content"]; answer[0] = whole; return said
went_on = lambda echo: echo.log().count("what it cut goes on")


def nothing(port):
    """The wake word cuts a story, from a TV or the Echo's own voice, and nobody says anything"""
    whole = story(40); answer = [whole]; echo = Echo(port, lambda service, j: text(answer[0])); once = lambda h: give(h, LONG if len(echo.said()) == 1 else SPEECH)
    try:
        echo.voice = once; echo.ask("Tell me a story."); wake(echo); echo.until(lambda: len(echo.said()) == 2, "the rest of the story", 12); rest = echo.said()[1]
        assert rest.startswith("Sentence ") and whole.endswith(rest) and 600 < len(rest) < len(whole) - 100, rest[:80]
        yield f"the wake word after a second and a half, then silence: the story goes on with sentence {rest.split()[1]} of 40, the one that was cut"
        said = told(echo, answer, whole); assert said == whole, (len(said), next((i, said[max(0, i - 40):i + 40]) for i in range(len(said)) if said[:i + 1] != whole[:i + 1]))
        yield "the next question knows all of it as said"
        echo.voice = lambda h: give(h, SPEECH if len(echo.said()) == 3 else LONG); echo.ask("Once more."); wake(echo); echo.until(lambda: len(echo.said()) == 2, "the rest", 12); wake(echo)
        echo.until(lambda: len(echo.said()) == 3, "the rest of the rest", 12); _, a, b = echo.said(); assert a.endswith(b) and len(b) < len(a) - 100 and b.startswith("Sentence "), (a[:40], b[:40])
        said = told(echo, answer, whole); assert said == whole, (len(said), said[-80:])
        yield f"cut for nothing once more: on with sentence {b.split()[1]}, and all of it counts as said"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def meant(port):
    """What was meant to end it does: a "stop", the button, another question"""
    whole = story(40); answer = [whole]; echo = Echo(port, lambda service, j: text(answer[0])); long = lambda h: give(h, LONG)
    try:
        echo.voice = long; echo.ask("Tell me a story."); time.sleep(1.5); echo.begin("Stop."); echo.room(False); time.sleep(8); assert not echo.said() and not echo.asked() and not went_on(echo), echo.seen
        said = told(echo, answer, whole); assert whole.startswith(said) and 100 < len(said) < 900, len(said)
        yield "the wake word and \"stop\": it stays ended, and what was heard counts as said"
        echo.voice = long; echo.ask("Another one."); time.sleep(1.5); echo.sound(lambda i: 0); echo.button(); time.sleep(8); assert len(echo.said()) == 1 and not went_on(echo), echo.said()
        yield "the button, and then silence: it stays ended"
        echo.voice = long; echo.ask("And another."); time.sleep(1.5); answer[0] = "Four."; echo.voice = None; _, words = echo.ask("What is two and two?"); time.sleep(3)
        assert words == "Four." and echo.said() == ["Four."] and not went_on(echo), echo.said()
        yield "the wake word and a question: its answer, and nothing of the story after it"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def written(port):
    """The AI was still writing when the wake word came: what it had written is said, and that there is more"""
    whole = story(40); echo = Echo(port, lambda service, j: Pen(Messages, text(whole), rate=25))
    try:
        echo.voice = lambda h: give(h, SPEECH * 8); echo.ask("Tell me a story."); wake(echo, 2); before = " ".join(echo.said())
        echo.until(lambda: MORE in echo.said()[-1], "the rest of what was written", 12); rest = echo.said()[-1][:-len(MORE) - 1]
        assert rest.startswith("Sentence ") and rest in whole and rest[-1] == "." and whole.index(rest) < len(before) and whole.index(rest) + len(rest) < len(whole) - 500, (rest[:60], len(rest), len(before))
        yield f"the rest goes on with sentence {rest.split()[1]}, ends with a whole sentence, and says that there is more"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def planned(port):
    """A reminder, which no AI wrote, and a timer that rings before the silence is over"""
    words = story(4); whole = story(40); script = []; echo = Echo(port, lambda service, j: script.pop(0) if script else text(whole))
    try:
        echo.stop(); echo.write("direct-timers.json", json.dumps([{"number": 1, "reminder": 1, "total": 0, "due": int(time.time()) + 2, "text": words}]))
        echo.voice = lambda h: give(h, LONG if len(echo.said()) == 1 else SPEECH); echo.seen.clear(); echo.start(); echo.until(echo.said, "the reminder", 15); wake(echo)
        echo.until(lambda: len(echo.said()) == 2, "the rest of the reminder", 12); first, rest = echo.said(); assert words in first and first.endswith(rest) and rest.startswith("Sentence ") and len(rest) < len(first) - 50, (first[:60], rest[:60])
        yield f"a reminder that the wake word cut for nothing goes on with sentence {rest.split()[1]} (it is said twice)"
        time.sleep(1); script[:] = [use("set_timer", seconds=5)]; echo.voice = lambda h: give(h, LONG); echo.ask("A timer, and a story."); wake(echo); time.sleep(9)
        tails = [x for x in echo.said() if whole.endswith(x)]; assert len(tails) == 1 and "is not said any more" in echo.log() and went_on(echo) == 1, (len(echo.said()), echo.log()[-1500:])
        yield "a timer rings before the silence is over: the story does not come back after it"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([seconds, nothing, meant, written, planned], 26980)
