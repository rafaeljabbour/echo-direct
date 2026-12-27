#!/usr/bin/env python3
"""Direct mode's words on the Echo Show's screen: what build/hassmic-host-screen tells its screen UI (fake_screen.py's
stand-in; the rest of "Speech on screen": fake_screen_words.py).  Off by default: nothing of what was said; on: the question
("wh") and the answer ("wr"), cleared by the next request; a "stop" that ends a ring is not shown.  Set up for the first time, words and timers are on; an Echo that is set up keeps what
it has.  The answer keeps its lines and loses its marks, and the voice's place in it is told."""
import json, os, re, signal, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_direct_live
from fake_direct_echos import Echo, quiet
from fake_direct_live import ROOT, said, script, seen, serve, until
from webclient import Browser


def main():
    e = Echo("Echo Show", 26261, 500, f"http://127.0.0.1:{serve()}"); ui = tempfile.mkdtemp(); f = lambda n: os.path.join(ui, n)
    os.mkfifo(f("ui.fifo")); open(f("ui.sh"), "w").write(f"#!/bin/sh\nexec {sys.executable} {ROOT}/tests/fake_screen.py --ui {ui}\n"); os.chmod(f("ui.sh"), 0o755)
    e.env.update(HASSMIC_SCREEN=f("ui.sh"), FAKE_UI_LOG=f("ui.log"), FAKE_UI_FIFO=f("ui.fifo"), HASSMIC_SCREEN_READY_MS="5000")
    told = lambda: open(f("ui.log"), "rb").read().decode("utf-8", "replace") if os.path.exists(f("ui.log")) else ""
    def ask(words):
        seen.clear(); said[0] = words; e.wake(); until(e.asked, "the words of the request"); n = e.text().count("-> idle"); quiet(e); return n
    try:
        e.start(0, "hassmic-host-screen"); e.page = Browser(e.web); assert e.page.login_with_button(e.proc), e.text()[-600:]
        until(lambda: "wo 0 0 8\n" in told(), "the settings, off"); ask("What now?"); until(lambda: e.asked("messages"), "the AI asked")
        assert "What now" not in told() and "Claude here" not in told(), "off, and shown"
        print("ok   off by default: nothing that was said goes to the screen")
        e.page.set(screen_text="on"); until(lambda: "wo 1 0 8\n" in told(), "switched on"); ask("What now?")
        until(lambda: "wr Claude here.\n" in told(), "the answer on the screen"); assert told().index("wh What now?\n") < told().index("wr Claude here.\n")
        script.append({"content": [{"type": "tool_use", "id": "t1", "name": "set_timer", "input": {"seconds": 2}}], "stop_reason": "tool_use"})
        ask("Set a timer."); until(lambda: "alarm: " in e.text(), "the ring", 12)
        n = len(told()); ask("Stop."); until(lambda: "alarm: off" in e.text(), "the ring stopped"); until(lambda: "wh \n" in told()[n:] and "wr \n" in told()[n:], "cleared"); assert "wh Stop" not in told(), "a stop shown"
        print("ok   on: the question, then the answer; cleared by the next request, and the 'stop' to a ring is not shown")
        # ------------------------------------------------------------ the answer as it is written, and where the voice is in it
        long_ = "**Pancakes** for four:\n\n- 250 g of flour\n- 3 eggs\n\n" + " ".join(f"Step {i} takes a little while." for i in range(1, 60))
        n = len(told()); script.append({"content": [{"type": "text", "text": long_}], "stop_reason": "end_turn"}); short, fake_direct_live.SPEECH = fake_direct_live.SPEECH, fake_direct_live.SPEECH * 8; ask("How do I make pancakes?"); fake_direct_live.SPEECH = short
        until(lambda: "Step 59 takes" in told()[n:], "all of a long answer"); got = told()[n:]; words = re.findall(r"w[r+] [^\n]*", got)       # (a picture's bytes, without a line end, may come right before a line)
        assert "wr Pancakes for four:\t250 g of flour\t3 eggs\tStep 1 takes a little while." in got and not any("**" in w for w in words), words
        at = [int(x) for x in re.findall(r"wa (\d+)\n", got)]; assert len(at) > 5 and at == sorted(at) and at[-1] <= len(long_), at
        print("ok   an answer keeps its lines, without markdown's marks, whole however long; where the voice is in it is told")
        # ------------------------------------------------------------ the first setup
        conf = json.load(open(os.path.join(e.dir, "direct.json"))); wo = lambda: re.findall(r"^wo .*$", told(), re.M)[-1]
        def save(): rev = json.loads(e.page.call("GET", "/api/direct")[2])["rev"]; st, _, d = e.page.call("POST", "/api/direct", lambda c: b"save " + e.page.seal2(c, json.dumps({**conf, "rev": rev}).encode()).hex().encode()); assert st == 200, d
        e.page.set(screen_text="off"); until(lambda: wo() == "wo 0 0 8", "off"); save(); time.sleep(1); assert wo() == "wo 0 0 8", "a save switched it on again"
        os.remove(os.path.join(e.dir, "direct.json")); save(); until(lambda: wo() == "wo 1 1 8", "on with the first setup")
        assert {"screen_text=on", "screen_timers=on"} <= set(open(os.path.join(e.dir, "config")).read().split())
        print("ok   set up for the first time: words and timers on the screen; an Echo that is set up keeps what it has")
        print("PASS")
    except BaseException: print("".join(e.text().splitlines(True)[-60:])); raise
    finally: os.killpg(e.proc.pid, signal.SIGTERM)


if __name__ == "__main__": main()
