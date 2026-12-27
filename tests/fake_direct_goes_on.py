#!/usr/bin/env python3
"""Somebody who pauses in the middle of a request and goes on, on build/hassmic-host: the answer is begun at the pause while the microphone
stays open (proto_direct.c sure), dropped when the talker goes on, and the whole request is asked.  Nothing of an answer is noticed before."""
import math, os, statistics, sys, time, signal
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_early import heard, numbered
from fake_direct_faults import Echo, now, play, text, use

asked_for = lambda request: [m["content"] for m in request["messages"] if m["role"] == "user" and type(m["content"]) is str][-1]
told = lambda echo: [a for a in echo.asked() if type(a["messages"][-1]["content"]) is list]       # the AI is told what its tool did
def later(seconds, answer):
    """an AI that needs SECONDS"""
    def brain(service, j): time.sleep(seconds); return answer(j) if callable(answer) else answer
    return brain
def say(echo, parts, pause=1.3, then=lambda i: 0):
    """PARTS of a second each with PAUSE between them, and THEN is the room: how long the answer took from the last word"""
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
        echo.seen.clear(); say(echo, 1); time.sleep(0.5); quiet = [int(m) for m in __import__("re").findall(r"nothing within \d+ dB of it for (\d+) ms", echo.log())]
        assert len(told(echo)) == 1 and timers() == before + 2 and quiet[-1] >= 700, (len(told(echo)), timers(), quiet)
        yield "an AI that wants its tool at once: not before the pause that ends a request"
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


def off(port):
    """HASSMIC_GOES_ON=0, for a trial side by side: no answer is begun at a pause"""
    echo = Echo(port, later(1.5, text("Fine.")), HASSMIC_GOES_ON="0")
    try:
        numbered(echo, 0.1); say(echo, 2); time.sleep(0.5); asked = [asked_for(a) for a in echo.asked()]
        assert asked == ["Words 1."] and "begun at the pause" not in echo.log(), asked
        yield "switched off for a trial: the pause ends the request, as before"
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


if __name__ == "__main__": play([goes_on, tool_once, tv, plain, off], 26960)
