#!/usr/bin/env python3
"""How soon direct mode answers, on build/hassmic-host: the words are found out at the first pause, while the microphone is still open
(proto_direct.c early_words), and are the request's when nothing more was said."""
import array, math, os, re, signal, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Echo, now, play, text

heard = lambda echo: [s for s in list(echo.seen) if s[0] == "heard"]
question = lambda request: request["messages"][-1]["content"]
def words_ms(echo): return [int(m) for m in re.findall(r"the first sound \d+ ms after the request: its words (\d+),", echo.log())]
def numbered(echo, seconds=0.0):
    """every request to the speech service gets other words, SECONDS later"""
    n = [0]
    def hear(): n[0] += 1; echo.words = f"Words {n[0]}."; time.sleep(seconds)
    echo.hear = hear; return n


def pauses(port):
    """0.3 s without the talker, and 0.7 s are the end"""
    echo = Echo(port, lambda service, j: text("Fine."))
    try:
        numbered(echo, 0.2); asked, _ = echo.ask(); time.sleep(0.3)
        assert len(heard(echo)) == 1 and question(asked[0]) == "Words 1." and words_ms(echo)[-1] < 150, (heard(echo), words_ms(echo))
        yield "a question without a pause: asked for once, and its words are there when it is over"
        n = numbered(echo); echo.idle(); echo.seen.clear(); echo.room(False); speech = [i % 16000 < 8000 for i in range(64000)]
        echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.4)
        with open(echo.f("cap.raw"), "r+b") as g: g.write(array.array("h", (int(9000 * math.sin(i * 0.15)) if on else 0 for i, on in enumerate(speech))).tobytes())
        time.sleep(5); assert not echo.asked(), "answered in the middle of it"; echo.room(False); over = now()
        echo.until(echo.said, "an answer"); assert n[0] == len(heard(echo)) == 4 and question(echo.asked()[0]) == "Words 4." and heard(echo)[-1][3] > over, (n, heard(echo), over)
        yield "somebody who pauses five times: three tries, and the AI gets the whole"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def slow(port):
    """A computer at home that needs two seconds for the words"""
    echo = Echo(port, lambda service, j: text("Fine."))
    try:
        numbered(echo, 2); echo.ask(); echo.ask(); time.sleep(0.3); ms = words_ms(echo)
        assert len(ms) == 2 and ms[0] < 1900 <= ms[1] and len(heard(echo)) == 1, (ms, heard(echo))
        yield "one at home that is slow is asked once, when the request is over"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([pauses, slow], 26740)
