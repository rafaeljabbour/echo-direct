#!/usr/bin/env python3
"""How soon direct mode answers, on build/hassmic-host: the words are found out at the first pause, while the microphone is still open
(proto_direct.c early_words), and are the request's when nothing more was said."""
import array, math, os, random, re, signal, sys, tempfile, time, wave
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from esphome_common import tls_files
from fake_direct_faults import DROPPED, SPEECH, Echo, now, play, text
from webclient import CHECKED, cap_pos, microphone

heard = lambda echo: [s for s in list(echo.seen) if s[0] == "heard"]
question = lambda request: request["messages"][-1]["content"]
def words_ms(echo):
    """how long the words of each question took; the last one's line comes with its first sound"""
    echo.until(lambda: "the first sound" in echo.log().rpartition("direct: asking")[2], "the first sound")
    return [int(m) for m in re.findall(r"the first sound \d+ ms after the request: its words (\d+),", echo.log())]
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
        # A pause lasts until its try is there, and the end is 1.25 s off: a busy computer that stands still for a moment misses neither
        echo.stop()
        with open(echo.f("config"), "a") as g: g.write("end_of_request=relaxed\n")
        echo.start(); n = numbered(echo); echo.seen.clear()
        def talker(on): echo.sound(lambda i: 9000 * math.sin(i * 0.15) if on else 0)
        echo.proc.send_signal(signal.SIGUSR1)
        for i in range(5):
            talker(True); time.sleep(1); talker(False)
            if i < 3: echo.until(lambda: len(heard(echo)) > i, f"try {i + 1}", 5)
            else: time.sleep(0.6)
            assert not echo.said(), "answered in the middle of it"       # (an answer is begun at each, and dropped: fake_direct_goes_on.py)
        over = now(); echo.until(echo.said, "an answer"); assert n[0] == len(heard(echo)) == 4 and question(echo.asked()[-1]) == "Words 4." and len(echo.said()) == 1 and heard(echo)[-1][3] > over, (n, heard(echo), over)
        yield "somebody who pauses five times: three tries, and the AI gets the whole"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def patient(port):
    """"Take your time": 2.5 s without the talker are the end"""
    echo = Echo(port, lambda service, j: text("Which city?" if question(j) == "Words 2." else "Fine."))       # (not to "Words 1.", the answer begun at a pause and dropped)
    def talker(on): echo.sound(lambda i: 9000 * math.sin(i * 0.15) if on else 0)
    def spoken(pauses):
        for p in pauses: talker(True); time.sleep(0.8); talker(False); time.sleep(p); assert not echo.asked(), f"answered in a pause of {p} s"
        talker(True); time.sleep(0.8); talker(False); over = now(); echo.until(echo.said, "an answer"); return now() - over
    try:
        echo.stop(); echo.write("config", "even_volume=off\nwake_sound=off\nend_of_request=patient\n"); echo.start(); n = numbered(echo, 0.5); echo.idle(); echo.seen.clear()
        echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3); took = spoken([0.5, 1, 1, 0.7, 2])
        assert n[0] == 2 and question(echo.asked()[-1]) == "Words 2." and len(echo.said()) == 1 and words_ms(echo)[-1] < 150 and 2.3 < took < 3.5, (n, words_ms(echo), took)
        yield "pauses of up to two seconds: not cut, the words found out once more only, and there when it is over"
        echo.until(lambda: re.search(r"speaking -> idle.*idle -> listening", echo.log(), re.S), "the question back"); echo.seen.clear(); took = spoken([])
        assert question(echo.asked()[0]) == "Words 3." and words_ms(echo)[-1] < 150 and took < 3.5, (echo.asked()[0]["messages"], words_ms(echo), took)
        yield "the answer to a question of the AI's: heard without the wake word, and in the same time"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def on_the_way(port):
    """A pause of 0.95 s, and a speech service that needs 0.9 s: the end after 0.7 s would only have waited for the words.  And one that takes longer holds nobody up"""
    echo = Echo(port, lambda service, j: text("Fine."))
    def talker(on): echo.sound(lambda i: 9000 * math.sin(i * 0.15) if on else 0)
    def say(parts):
        echo.idle(); echo.seen.clear(); talker(False); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3)
        for i in range(parts): time.sleep(0.95 if i else 0); talker(True); time.sleep(1); talker(False)
        echo.until(echo.said, "an answer"); return [question(a) for a in echo.asked()]
    try:
        n = numbered(echo, 0.9); asked = say(2)
        # (a busy computer stretches the pause, and the words are there in it: an answer is begun with them, which the rest drops)
        assert asked[-1] == "Words 2." and asked[:-1] in ([], ["Words 1."] if DROPPED in echo.log() else []) and n[0] == 2, (asked, n)
        yield "it goes on while the words are on their way: heard to the end"
        numbered(echo, 3); say(1); quiet = [int(m) for m in re.findall(r"nothing within \d+ dB of it for (\d+) ms", echo.log())]; assert 1200 <= quiet[-1] <= 1300, quiet
        yield "a speech service that takes its time: over after 1.25 s all the same"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def talking(echo):
    """somebody begins, and goes on without a pause"""
    echo.idle(); echo.seen.clear(); echo.seconds.clear(); began = now(); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.3); echo.sound(lambda i: 9000 * math.sin(i * 0.15)); return began


def long(port):
    """A request of twenty seconds"""
    echo = Echo(port, lambda service, j: text("Fine."))
    try:
        talking(echo); time.sleep(20); assert not echo.seen, "cut while the user still speaks"
        echo.room(False); echo.until(echo.said, "an answer"); assert 20 <= echo.seconds[-1] <= 24 and len(echo.asked()) == 1, echo.seconds
        yield "a request of twenty seconds: not cut, and the whole of it is written down"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def interrupted(port):
    """The wake word during a long answer.  The log is as it comes, without tests/run.py's HASSMIC_LOG_TOPICS"""
    os.environ.pop("HASSMIC_LOG_TOPICS", None); echo = Echo(port, lambda service, j: text("Quokka."))
    def voice(h): sound = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(24000 * 12))).tobytes(); h.send_response(200); h.send_header("Content-Length", str(len(sound))); h.end_headers(); h.wfile.write(sound)
    try:
        echo.voice = voice; echo.ask("Zanzibar."); time.sleep(1); began = now(); echo.voice = None; echo.ask("Marzipan."); took = now() - began
        assert took < 6 and question(echo.asked()[0]) == "Marzipan.", took
        yield "its name while it speaks: it listens at once, and answers that"
        found = [w for w in ("zanzibar", "marzipan", "quokka") if w in echo.log().lower()]; assert not found and "direct: " in echo.log(), found
        yield "what was said and answered is not in the log"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def endless(port):
    """A TV after a false wake that never pauses"""
    echo = Echo(port, lambda service, j: text("Fine.")); held = lambda: int(re.search(r"VmRSS:\s+(\d+)", open(f"/proc/{echo.proc.pid}/status").read())[1])
    try:
        echo.words = "\u0939" * 1300; before = held(); began = talking(echo); echo.until(lambda: heard(echo), "the end of the request", 70); took = heard(echo)[0][3] - began
        assert 55 < took < 65 and echo.seconds == [60], (took, echo.seconds); echo.until(echo.said, "an answer"); echo.idle()
        assert question(echo.asked()[0]) == echo.words and len(echo.seconds) == 1, "not all of its words, or it listens on"
        assert CHECKED or held() - before < 9000, (before, held())
        yield "a noise that never pauses: over after a minute, uploaded once, and answered with what is there"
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


def lines(port):
    """Services over TLS: a question goes over the connections that were made while it was still being said, and nothing stays open for long"""
    ca, pem, _ = tls_files(tempfile.mkdtemp()); echo = Echo(port, lambda service, j: text("Fine."), tls=pem, HASSMIC_CA_FILE=ca)
    servers = [echo.server]
    def standing(): return [c for c in open(f"/proc/{echo.proc.pid}/net/tcp").read().splitlines()[1:] if int(c.split()[2].split(":")[1], 16) in [s.server_port for s in servers] and c.split()[3] == "01"]
    def question(words):
        """...asked of an Echo that has none open: the connections, and what went over them"""
        echo.until(lambda: not standing(), "the connections closed", 25); echo.opened.clear(); echo.over.clear(); echo.ask(words); time.sleep(0.3); return {p: t for t, p in echo.opened}, [(s, p, t) for t, p, s in echo.over]
    try:
        opened, over = question("Do it."); assert [s for s, _, _ in over] == ["stt", "claude", "tts"] and len(opened) == 1 and {p for _, p, _ in over} == set(opened), (opened, over)
        assert over[0][2] - opened[over[0][1]] > 0.2, "connected only when the words were there to be sent"
        yield "the words, the answer and the voice at one service: one connection, made while the user speaks"
        other = echo.serve(); servers.append(other); echo.conf["routes"].append({"title": "Gemini", "names": ["gemini"], "api": "anthropic", "url": echo.at("gemini", server=other), "key": "K", "model": "m"}); echo.configure(); echo.ask("Gemini, hello.")        # (its list of models is asked for beside this one)
        opened, over = question("Gemini, do it."); at = {s: (p, t) for s, p, t in over}
        assert len(opened) == 2 and at["stt"][0] == at["tts"][0] != at["gemini"][0] and at["gemini"][1] > opened[at["gemini"][0]] and at["gemini"][1] < at["stt"][1] + 0.2, (opened, over)     # (and asked then too: the answer is begun at the pause)
        yield "an AI by its name elsewhere: connected as soon as the words are known, before the question is over"
        assert standing(), "closed at once"; opened, over = question("Do it."); assert len(opened) == 1 and len(over) == 3, (opened, over)
        yield "nobody talks: they are closed, and made again for the next question"
        far = echo.serve(); servers.append(far); echo.conf["speak"]["url"] = echo.at("tts", server=far); echo.configure(); echo.ask("Hello?")      # (its list as well)
        opened, over = question("Do it."); at = {s: (p, t) for s, p, t in over}; assert len(opened) == 2 and at["tts"][0] != at["stt"][0] and opened[at["tts"][0]] < at["stt"][1], (opened, over)
        yield "the voice elsewhere: connected while the user speaks, too"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def softly(port):
    """The last word is said softly, after the pause at which the words were found out"""
    echo = Echo(port, lambda service, j: text("Fine."))
    try:
        echo.stop(); echo.write("config", "even_volume=off\nwake_sound=off\nlog_requests=on\n"); echo.start()
        echo.room(False); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.4)
        loud = lambda i: 9000 if i < 24000 else 2250 if 25280 <= i < 33280 else 0          # 12 dB less
        echo.sound(lambda i: loud(i) * math.sin(i * 0.15))
        echo.until(echo.said, "an answer"); wav = heard(echo)[-1][2].partition(b"WAVE")[2].partition(b"data")[2][4:]; pcm = array.array("h", wav[:len(wav) // 320 * 320])
        level = [math.sqrt(sum(x * x for x in pcm[i:i + 160]) / 160) for i in range(0, len(pcm) - 159, 160)]; top = max(level); soft = sum(top / 8 < x < top / 2.5 for x in level)
        assert soft >= 45, (soft, [int(x) for x in level]); yield "a last word said softly goes to the speech service too"
        why = re.search(r"do not count: something was heard after it \((\d+) dB over the quietest tenth of a second, \d+ ms (?:after|before) it, (\d+) dB under the talker\)", echo.log()); assert why and int(why[1]) > 4 and 10 <= int(why[2]) <= 14, echo.log()[-600:]
        yield f"and the log says how loud it was: {why[1]} dB over the room, {why[2]} dB under the talker"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def breath(port):
    """A quiet room, and in the pause something 9 dB over it that is 27 dB under the talker: no word"""
    echo = Echo(port, lambda service, j: text("Fine.")); n = numbered(echo, 0.2); dice = random.Random(2)
    try:
        echo.stop(); echo.write("config", "even_volume=off\nwake_sound=off\nlog_requests=on\n"); echo.start()
        echo.room(False); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.4)
        with open(echo.f("cap.raw"), "r+b") as g: g.write(array.array("h", (round((146 * math.sin(i * 0.15) if i < 24000 else 0) + dice.gauss(0, 4.5 if 30400 <= i < 33600 else 1.6)) for i in range(64000))).tobytes())
        echo.until(echo.said, "an answer"); assert n[0] == 1 and words_ms(echo)[-1] < 150 and "do not count" not in echo.log(), (n, words_ms(echo), echo.log()[-600:])
        yield "a breath in a quiet room, far under the talker: the early words count"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def louder_first(port):
    """A request that begins much louder than it goes on, and its last word said softly after the pause: 21 dB under what was said in the second before it"""
    echo = Echo(port, lambda service, j: text("Fine.")); n = numbered(echo, 0.2); dice = random.Random(3)
    try:
        echo.stop(); echo.write("config", "even_volume=off\nwake_sound=off\nlog_requests=on\n"); echo.start()
        loud = lambda i: 438 if i < 1600 else 146 if i < 24000 else 13 if 25280 <= i < 33280 else 0
        sound = array.array("h", (round(loud(i) * math.sin(i * 0.15) + dice.gauss(0, 1.6)) for i in range(64000))).tobytes()
        echo.room(False); time.sleep(0.5); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.4)
        at = (cap_pos(echo.proc.pid, echo.f("cap.raw")) // 2 + 8000) % 64000 * 2           # it begins half a second from now, wherever the microphone is in its four seconds
        with open(echo.f("cap.raw"), "r+b") as g: g.write(sound[len(sound) - at:] + sound[:len(sound) - at])
        echo.until(lambda: "speaking -> idle" in echo.log(), "an answer"); why = re.search(r"do not count: something was heard after it \(\d+ dB over the quietest tenth of a second, \d+ ms (?:after|before) it, (\d+) dB under the talker\)", echo.log())
        assert n[0] == 2 and why and 18 <= int(why[1]) <= 24 and echo.log().count("direct: the first sound") == 1, (n, echo.log()[-600:])      # (what was begun at the pause without that word is not heard)
        yield f"a last word said softly after a request that began louder: found, {why[1]} dB under the talker of the last second"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def one_word(port):
    """One short word after the wake word ("Mute."): the talker is heard for 0.2 s"""
    echo = Echo(port, lambda service, j: text("Fine."))
    try:
        echo.stop(); echo.write("config", "even_volume=off\nwake_sound=off\n"); echo.start()
        sound = microphone(array.array("h", (int(9000 * math.sin(i * 0.15)) if i < 3200 else 0 for i in range(64000))))
        echo.room(False); time.sleep(0.5); echo.seen.clear(); echo.words = "Mute."; echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.4)
        at = (cap_pos(echo.proc.pid, echo.f("cap.raw")) // 2 + 8000) % 64000 * 2; began = now()            # (said half a second from now)
        with open(echo.f("cap.raw"), "r+b") as g: g.write(sound[len(sound) - at:] + sound[:len(sound) - at])
        echo.until(echo.said, "an answer"); took = now() - began; assert len(heard(echo)) >= 1 and took < 3, (took, len(heard(echo)))
        yield f"one short word: written down and answered, {took - 0.7:.1f} s after it"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def lower(port):
    """A question said 8 dB lower than the last one (the gain starts from that talker), and what is written to flash"""
    echo = Echo(port, lambda service, j: text("Fine.")); n = numbered(echo, 0.2); told = []
    def say(peak):
        before = n[0]; echo.idle(); echo.seen.clear(); echo.room(False); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.4)
        echo.sound(lambda i: peak * math.sin(i * 0.15) * (0.75 + 0.25 * math.sin(i * 0.002)) if i < 24000 else 0); echo.until(echo.said, "an answer"); echo.room(False); time.sleep(0.5); return n[0] - before
    def voice(h): told.append(os.path.exists(echo.f("direct-usage"))); h.send_response(200); h.send_header("Content-Length", str(len(SPEECH))); h.end_headers(); h.wfile.write(SPEECH)
    try:
        echo.voice = voice; say(24600); assert told == [False] and os.path.exists(echo.f("direct-usage")), told
        yield "an answer is said before it is counted: flash may be slow"
        assert say(9800) == 1 and words_ms(echo)[-1] < 150, (n, words_ms(echo)); yield "a question said lower than the last one: its early words count too"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def under(port):
    """A wake sound as long as Alexa's (0.65 s), and its echo as loud as the talker"""
    earcons = tempfile.mkdtemp() + "/"
    with wave.open(earcons + "ui_wakesound.wav", "wb") as w: w.setparams((1, 2, 48000, 0, "NONE", "")); w.writeframes(array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(31200))).tobytes())
    echo = Echo(port, lambda service, j: text("Fine."), HASSMIC_EARCONS=earcons, HASSMIC_FAKE_ECHO="90:-45")
    try:
        echo.idle(); echo.write("config", "even_volume=off\nwake_sound=on\n"); echo.again(); echo.idle(); echo.proc.send_signal(signal.SIGUSR1)
        echo.sound(lambda i: 9000 * math.sin(i * 0.15)); time.sleep(0.5); echo.room(False); echo.until(echo.said, "an answer"); assert len(heard(echo)) == 1
        yield "a short command under the wake sound: answered"
        echo.write("config", "even_volume=off\nwake_sound=off\n"); echo.again(); echo.idle(); echo.seen.clear(); began = now(); n = len(echo.log()); echo.proc.send_signal(signal.SIGUSR1)
        echo.until(lambda: "listening -> idle" in echo.log()[n:], "the end"); assert 5.7 < now() - began < 7 and not echo.seen, (now() - began, echo.seen)
        yield "nobody says anything: over after six seconds, and nothing is sent"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def straight_on(port):
    """The wake word goes along to speech to text, and an Echo that was never told otherwise plays its sound only after a pause"""
    echo = Echo(port, lambda service, j: text("Fine."), HASSMIC_EARCONS=tempfile.mkdtemp() + "/")
    try:
        echo.idle(); echo.stop(); echo.write("config", "even_volume=off\nlog_requests=on\n"); echo.start(); echo.idle()
        echo.words = "Alexa, will it rain today?"; echo.sound(lambda i: 9000 * math.sin(i * 0.15)); time.sleep(1); echo.proc.send_signal(signal.SIGUSR1); time.sleep(0.8); echo.room(False)
        echo.until(echo.said, "an answer"); asked = echo.asked(); log = echo.log()
        assert question(asked[0]) == "will it rain today?" and "the wake word sent too" in log and "wake sound after a pause only" in log and "sound: wake" not in log, question(asked[0])
        yield "said straight on: the whole of it is heard, the wake word is no part of the question, and no sound covers it"
        n = len(echo.log()); echo.begin("Alexa."); echo.until(lambda: "-> idle" in echo.log()[n:].partition("listening")[2], "the end"); assert not echo.asked(), echo.seen
        yield "the wake word alone: nobody is asked"
        echo.stop(); echo.write("config", "even_volume=off\nwake_sound=on\nlog_requests=on\n"); echo.start(); echo.idle(); n = len(echo.log()); echo.ask("Hello.")
        assert "wake sound after a pause only" not in echo.log()[n:]
        yield "whoever chose the sound keeps it"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([pauses, patient, on_the_way, lower, under, straight_on, softly, breath, louder_first, one_word, long, interrupted, endless, slow, lines], 26740)
