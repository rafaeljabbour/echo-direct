#!/usr/bin/env python3
"""Somebody who pauses in the middle of a request and goes on, on build/hassmic-host: the answer is begun at the pause while the microphone
stays open until its first sound is there (proto_direct.c run_sure), dropped when the talker goes on, and the whole request is asked.  Nothing of an answer is
noticed before."""
import math, os, re, statistics, sys, time, signal
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_early import heard, numbered
from fake_direct_faults import DROPPED, SPEECH, Echo, now, play, text, use
from webclient import SLOW

asked_for = lambda request: [m["content"] for m in request["messages"] if m["role"] == "user" and type(m["content"]) is str][-1]
told = lambda echo: [a for a in echo.asked() if type(a["messages"][-1]["content"]) is list]       # the AI is told what its tool did
def later(seconds, answer):
    """an AI that needs SECONDS"""
    def brain(service, j): time.sleep(seconds); return answer(j) if callable(answer) else answer
    return brain
def voice_in(echo, seconds):
    """a voice that needs SECONDS for its first sound"""
    def voice(h):
        time.sleep(seconds)
        try: h.send_response(200); h.send_header("Content-Length", str(len(SPEECH))); h.end_headers(); h.wfile.write(SPEECH)
        except OSError: pass                # (nobody wants it any more)
    echo.voice = voice
sounds = lambda echo: echo.log().count("the first sound")       # that were played
quiet = lambda echo: [int(m) for m in re.findall(r"nothing within \d+ dB of it for (\d+) ms", echo.log())]       # how long, when each request ended
def say(echo, parts, pause=1.3, then=lambda i: 0):
    """PARTS of a second each with PAUSE between them, and THEN is the room: how long it took from the last word until the voice was asked"""
    def talker(on): echo.sound(lambda i: 9000 * math.sin(i * 0.15) if on else then(i))
    echo.idle(); echo.seen.clear(); echo.sound(lambda i: 0); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3)
    for i in range(parts): time.sleep(pause if i else 0); talker(True); time.sleep(1); talker(False)
    over = now(); echo.until(echo.said, "an answer"); return [s[3] for s in echo.seen if s[0] == "said"][0] - over


def goes_on(port):
    """A pause of 1.3 s, where 0.7 s were the end, and an AI that needs 1.5 s"""
    echo = Echo(port, later(1.5, text("Fine.")))
    try:
        n = numbered(echo, 0.1); say(echo, 2); time.sleep(0.5); asked = [asked_for(a) for a in echo.asked()]
        assert asked == ["Words 1.", "Words 2."] and len(echo.said()) == 1 and echo.seconds[-1] >= 3, (asked, echo.said(), echo.seconds)
        yield "a pause in the middle, and the talker goes on: the answer that was begun is dropped unheard, and the whole request is asked"
        assert "begun at the pause is dropped" in echo.log() and "the first sound" in echo.log(); echo.seen.clear(); say(echo, 1); time.sleep(0.5)
        assert len(echo.asked()) == 1 and len(echo.said()) == 1, (echo.asked(), echo.said())
        yield "nothing more is said: the answer that was begun is the answer"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def tool_once(port):
    """The AI wants a tool for the first half.  A tool changes something: none runs before the request is over"""
    echo = Echo(port, later(1.5, lambda j: text("Done.") if type(j["messages"][-1]["content"]) is list else use("set_timer", seconds=600)))
    timers = lambda: len(echo.page()["timers"])
    try:
        before = timers(); numbered(echo, 0.1); say(echo, 2); time.sleep(0.5); ran = told(echo)
        assert len(ran) == 1 and asked_for(ran[0]) == "Words 2." and timers() == before + 1, ([asked_for(a) for a in echo.asked()], timers(), before)
        yield "a pause, and the talker goes on: the tool runs once, for the whole request"
        echo.brain = lambda service, j: text("Done.") if type(j["messages"][-1]["content"]) is list else use("set_timer", seconds=600)
        echo.seen.clear(); say(echo, 1); time.sleep(0.5)
        assert len(told(echo)) == 1 and timers() == before + 2 and quiet(echo)[-1] >= 700, (len(told(echo)), timers(), quiet(echo))
        yield "an AI that wants its tool at once: not before the pause that ends a request"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def tool_dropped(port):
    """The AI wants a tool for the first half, and none for the whole"""
    echo = Echo(port, lambda service, j: use("set_timer", seconds=600) if j["messages"][-1]["content"] == "Words 1." else text("Fine."))      # (at once: the tool waits for the request's end)
    asked = lambda: [s[2]["messages"] for s in list(echo.seen) if s[0] == "asked"]        # (every request, also what echo.asked() leaves out)
    def talker(on): echo.sound(lambda i: 9000 * math.sin(i * 0.15) if on else 0)
    try:
        echo.stop()
        with open(echo.f("config"), "a") as g: g.write("end_of_request=relaxed\n")     # (the end 1.25 s off: the talker goes on well before it)
        echo.start(); numbered(echo, 0.1); echo.idle(); echo.seen.clear(); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3)
        talker(True); time.sleep(1); talker(False); echo.until(asked, "the AI asked in the pause"); time.sleep(0.2); talker(True); time.sleep(1); talker(False)
        echo.until(echo.said, "an answer"); time.sleep(0.5)
        assert "begun at the pause is dropped" in echo.log() and [m[-1]["content"] for m in asked()] == ["Words 1.", "Words 2."] and not echo.page()["timers"], (asked(), echo.page()["timers"])
        yield "the answer that wanted a tool is dropped: no timer, and the AI is not asked about it again"
        say(echo, 1); time.sleep(0.5); [m] = asked()
        assert [t["content"] for t in m if t["role"] != "system"] == ["Words 2.", "Fine.", "Words 3."], m
        yield "the next question knows nothing of it"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def called_again(port):
    """The wake word again while the request is still open, too softly to count as the talker (SIGUSR1: no sound at all)"""
    echo = Echo(port, later(0.5, text("Fine.")))
    def talker(on): echo.sound(lambda i: 9000 * math.sin(i * 0.15) if on else 0)
    try:
        echo.stop()
        with open(echo.f("config"), "a") as g: g.write("end_of_request=patient\n")     # (the end 2.5 s off)
        echo.start(); numbered(echo, 0.1); echo.idle(); echo.seen.clear(); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3)
        talker(True); time.sleep(1); talker(False); time.sleep(1.7); echo.proc.send_signal(signal.SIGUSR1); time.sleep(1.7); talker(True); time.sleep(1); talker(False)
        echo.until(echo.said, "an answer"); time.sleep(0.5); asked = [asked_for(a) for a in echo.asked()]
        assert asked == ["Words 1.", "Words 2."] and len(echo.said()) == 1, (asked, echo.said())
        yield "the wake word again just before the pause would have ended the request: it listens on, and what follows is part of it"
        echo.idle(); before = len(echo.asked()); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3)
        talker(True); time.sleep(5.5); talker(False); time.sleep(1.2); echo.proc.send_signal(signal.SIGUSR1)
        echo.until(lambda: len(echo.said()) > 1, "an answer", 15); assert len(echo.asked()) > before, echo.asked()
        yield "that after more than six seconds, and nothing loud follows: the pause ends the request, and it is answered"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def same_words(port):
    """Something faint in the room after the pause at which the words were found out, 12 dB under the talker, and nobody says more: the whole request has the same words"""
    echo = Echo(port, later(1, text("Fine."))); n = [0]; words = lambda *w: (n.__setitem__(0, 0), setattr(echo, "hear", lambda: (setattr(echo, "words", w[min(n[0], len(w) - 1)]), n.__setitem__(0, n[0] + 1), time.sleep(0.3))))
    def talker(peak): echo.sound(lambda i: peak * math.sin(i * 0.15))
    def said_with_more():
        """a second of the talker, and once the AI is asked at the pause something faint for 0.2 s: when the first sound came, counted from when the whole request was sent to be written down"""
        echo.idle(); echo.seen.clear(); was = sounds(echo); talker(0); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3)
        talker(9000); time.sleep(1); talker(0); echo.until(echo.asked, "the AI asked at the pause"); talker(2250); time.sleep(0.2); talker(0)
        echo.until(lambda: sounds(echo) > was, "the first sound"); at = now(); time.sleep(0.5); assert len(heard(echo)) == 2 and sounds(echo) == was + 1, (len(heard(echo)), sounds(echo))
        return at - heard(echo)[1][3]
    try:
        timers = lambda: len(echo.page()["timers"]); before = timers(); words("Do it.", "do it"); took = said_with_more(); asked = [asked_for(a) for a in echo.asked()]
        assert asked == ["Do it."] and len(echo.said()) == 1 and DROPPED not in echo.log() and took < 0.3 + 0.25 * SLOW, (asked, echo.said(), took)
        yield f"something faint after the pause, and the same words: the answer that was begun is the answer, {1000 * (took - 0.3):.0f} ms after the words were there again"
        words("Words 1.", "Words 2."); said_with_more(); asked = [asked_for(a) for a in echo.asked()]
        assert asked == ["Words 1.", "Words 2."] and n[0] == 2 and echo.log().count(DROPPED) == 1, (asked, n)       # (and one first sound: said_with_more)
        yield "other words: the answer that was begun is dropped unheard, and the request is asked with the words that were just found out"
        echo.brain = later(1, lambda j: text("Done.") if type(j["messages"][-1]["content"]) is list else use("set_timer", seconds=600)); words("Set it."); said_with_more()
        assert len(told(echo)) == 1 and len(echo.asked()) == 2 and timers() == before + 1 and echo.log().count(DROPPED) == 1, ([asked_for(a) for a in echo.asked()], timers(), before)
        yield "a tool that changes something, and the same words: it runs once"
        echo.brain = later(1, text("Quokka.")); words("Do it."); echo.hear = lambda: len(heard(echo)) > 1 and time.sleep(2); echo.idle(); echo.seen.clear(); was, spoke = sounds(echo), echo.log().count("-> speaking")
        talker(0); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3); talker(9000); time.sleep(1); talker(0); echo.until(echo.asked, "the AI asked at the pause"); talker(2250); time.sleep(0.2); talker(0)
        echo.until(lambda: len(heard(echo)) > 1, "the words asked for again"); echo.button(); time.sleep(2.5)
        assert sounds(echo) == was and echo.log().count("-> speaking") == spoke and len(echo.asked()) == 1 and len(heard(echo)) == 2, echo.log()[-1500:]
        echo.brain = later(0.1, text("Fine.")); words("And now?"); echo.seen.clear(); say(echo, 1); time.sleep(0.5); [m] = [a["messages"] for a in echo.asked()]
        assert "Quokka." not in str(m) and m[-1]["content"] == "And now?" and timers() == before + 1, m
        yield "the button while the words are found out again: nothing is heard, and nothing of it is remembered"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def first_sound(port):
    """The answer's text is there half a second after the words, and its voice needs 1.1 s more: until there is something to play the microphone is open, so
    a pause of 1.6 s is none"""
    echo = Echo(port, later(0.5, text("Fine.")))
    try:
        numbered(echo, 0.1); voice_in(echo, 1.1); say(echo, 2, pause=1.6); echo.until(lambda: sounds(echo), "the first sound"); time.sleep(0.5)
        asked, log = [asked_for(a) for a in echo.asked()], echo.log()
        assert asked == ["Words 1.", "Words 2."] and echo.seconds[-1] >= 4 and len(echo.said()) == 2, (asked, echo.seconds, echo.said())
        assert sounds(echo) == 1 and log.count("-> speaking") == 1 and "begun at the pause is dropped" in log and "text to speech" not in log and "the other service" not in log, log[-2000:]
        yield "a pause of 1.6 s, and the voice of the answer that was begun is asked by then: nothing of it is heard, and the whole request is asked"
        voice_in(echo, 0.6); took, after = [], []
        for _ in range(5):
            echo.seen.clear(); n = sounds(echo); asked_at = say(echo, 1)
            while sounds(echo) == n: time.sleep(0.005)
            after.append(now() - [s[3] for s in echo.seen if s[0] == "said"][0] - 0.6); took.append(asked_at + 0.6 + after[-1]); time.sleep(0.5)
        assert statistics.median(took) < 1.9 and max(after) < 0.15 and min(quiet(echo)[-5:]) >= 1300 and len(echo.said()) == 1, (took, after, quiet(echo))
        yield f"a plain question: the request ends with the first sound, {statistics.median(took):.2f} s after the last word, and that is {1000 * statistics.median(after):.0f} ms after the voice gave it"
        echo.seen.clear(); n, was = sounds(echo), echo.log().count("-> speaking"); voice_in(echo, 1); say(echo, 1); echo.button(); time.sleep(2)
        assert sounds(echo) == n and echo.log().count("-> speaking") == was and len(echo.asked()) == 1, echo.log()[-1500:]
        yield "the button while that voice is made: nothing is heard"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def tv(port):
    """A TV talks on, 14 dB under the talker, loud and soft by turns"""
    echo = Echo(port, later(1.5, text("Fine.")))
    try:
        numbered(echo, 0.1); took = say(echo, 1, then=lambda i: 1800 * math.sin(i * 0.11) * (0.55 + 0.45 * math.sin(i * 0.004))); time.sleep(0.5)
        assert len(echo.asked()) == 1 and len(echo.said()) == 1 and took < 4 and "begun at the pause is dropped" not in echo.log(), (took, len(echo.asked()))
        yield "a TV that talks on: the answer is neither dropped nor asked twice"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def plain(port):
    """A question without a pause, and "turn on the light": as soon as without all this"""
    echo = Echo(port, later(0.5, text("Fine.")))
    try:
        numbered(echo, 0.2); took = [say(echo, 1) for _ in range(7)]; assert statistics.median(took) < 1.7 and max(took) < 2.4, took
        yield f"a plain question: the voice is asked {statistics.median(took):.2f} s after the last word (the slowest of 7: {max(took):.2f} s)"
        echo.brain = later(0.5, lambda j: text("Done.") if type(j["messages"][-1]["content"]) is list else use("set_timer", seconds=600)); took = []
        for _ in range(5): echo.seen.clear(); over = say(echo, 1); took.append(over - (echo.said() and [s[3] for s in echo.seen if s[0] == "said"][0] - [s[3] for s in echo.seen if s[0] == "asked"][1]))
        assert statistics.median(took) < 1.7, took
        yield f"a request for a tool: it runs {statistics.median(took):.2f} s after the last word"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([goes_on, tool_once, tool_dropped, called_again, same_words, first_sound, tv, plain], 26960)
