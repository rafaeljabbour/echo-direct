#!/usr/bin/env python3
"""Direct mode's alarm clock, on build/hassmic-host: it rings until it is stopped, and whatever else is wrong, it rings.
`fake_direct_alarm.py [scene ...]`; the scenes run at the same time."""
import array, json, math, os, re, signal, struct, sys, tempfile, threading, time, urllib.parse, wave
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import ROOT, Echo, Script, on_the_clock, play, text, use
from fake_direct_phone import Ntfy, setting
from webclient import SLOW, Browser

WEEK = ["MO", "TU", "WE", "TH", "FR", "SA", "SU"]; DAILY = "FREQ=DAILY"; on = lambda *days: "FREQ=WEEKLY;BYDAY=" + ",".join(days)        # how it comes again, as the AIs, the page and the file have it
PEAK = 12000                                                # of the stand-in for stock's alarm tone, half a second long
earcons = tempfile.mkdtemp() + "/"
with wave.open(earcons + "system_alerts_melodic_01.wav", "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000); w.writeframes(array.array("h", (int(PEAK * math.sin(i * 0.1)) for i in range(24000))).tobytes())


class Clock(Echo):
    def __init__(self, port, brain=lambda service, j: text("Fine."), config="", **env):
        super().__init__(port, brain, HASSMIC_EARCONS=earcons, HASSMIC_FAKE_MIXER=tempfile.mkdtemp(), **env)
        self.write("config", "even_volume=off\nwake_sound=off\nlog_requests=on\ntimer_ring=1\n" + config)
    def plan(self, *items):
        """it starts again with these: kind (0 timer, 1 reminder, 2 routine, 3 alarm), seconds from now, text, more"""
        self.proc.poll() is None and self.stop(); self.seen.clear()
        self.write("direct-timers.json", json.dumps([{"number": i + 1, "reminder": kind, "total": 0, "due": int(time.time()) + due, "text": words, **(more[0] if more else {})} for i, (kind, due, words, *more) in enumerate(items)])); self.start()
    left = lambda self: self.read("direct-timers.json")
    read_config = lambda self, name: dict(x.strip().split("=", 1) for x in open(self.f("config")) if "=" in x).get(name)
    rings = lambda self: self.log().count(" rings (")
    ended = lambda self: self.log().count("alarm: off")
    loud = lambda self: [int(x) for x in re.findall(r"earcon: 24000 samples @ 48000 Hz, until stopped, peak (\d+)", self.log())]
    def main(self, v=None):
        f = os.path.join(self.env["HASSMIC_FAKE_MIXER"], "MainVolume")
        if v is not None: open(f, "w").write(str(v))
        return int(open(f).read() or -1)


def rings(port):
    """Nothing works and nobody is to be disturbed: it rings all the same"""
    e = Clock(port, config="do_not_disturb=on\n")
    try:
        e.stop(); e.conf = {k: {**e.conf[k], "url": "http://127.0.0.1:9"} for k in ("listen", "speak")} | {"routes": [{**e.conf["routes"][0], "url": "http://127.0.0.1:9"}]}; e.configure(); e.main(10)
        e.plan((3, 1, ""), (3, 1, "work", {"days": 127})); e.until(lambda: "alarm: Alarm rings" in e.log() and "alarm: work rings" in e.log(), "the ring")
        time.sleep(3.5); assert not e.ended() and len(e.left()) == 2 and not e.said(), "over after a timer's time, or forgotten while it rang"
        yield "without a network, an AI or a voice, in Do not disturb: it rings, and longer than a timer"
        p = e.loud(); assert p[0] < PEAK / 5 and p == sorted(p) and p[-1] > p[0] * 1.2, p
        yield "softly at first, then louder"
        assert e.main() == 60, e.main(); e.stop(signal.SIGKILL); assert e.main() == 60; n = e.rings(); e.start(); e.until(lambda: e.rings() == n + 2, "it rings on")
        yield "the Echo starts again in the middle of it: it rings on"
        e.button(); e.until(lambda: e.ended() == 1, "the button ends it"); e.until(lambda: e.main() == 10, "the volume of before"); e.until(lambda: len(e.left()) == 1, "the one is gone")
        assert e.left()[0]["text"] == "work" and 80000 < e.left()[0]["due"] - time.time() < 90000, e.left(); time.sleep(1.2); assert e.ended() == 1 and e.rings() == n + 2
        yield "turned down for the night, it is loud enough, and the volume is what it was afterwards; one that repeats waits for tomorrow"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def quiet(port):
    e = Clock(port, config="separate_volumes=on\nassistant_volume=20\nsounds_volume=20\ntimer_volume=35\n")
    try:
        e.main(10); e.plan((3, 1, "")); e.until(e.rings, "the ring"); time.sleep(2); assert e.loud() and e.main() == 35; e.button(); e.until(e.ended, "the button ends it")
        yield "who gave timers a volume of their own is woken at that"
    except BaseException: print(e.main(), e.log()[-3000:]); raise
    finally: e.proc.kill()


def low(port):
    """The speaker is turned down to nothing, with one volume for all, and a timer ends"""
    e = Clock(port, config="timer_sound=alarm\n")
    def ring(*items):
        n, over = len(e.loud()), e.ended(); e.plan(*items); e.until(lambda: len(e.loud()) > n, "the ring"); at = e.loud()[-1], e.main(); e.button(); e.until(lambda: e.ended() > over, "its end"); return at
    try:
        e.main(0); heard, at = ring((0, 1, "")); assert heard and at == 20, (heard, at); e.until(lambda: e.main() == 0, "the volume of before")
        yield "at volume 0 a timer is heard, low, and the volume is 0 again after it"
        e.main(50); assert ring((0, 1, ""))[1] == 50; yield "louder than that it rings at the volume, as ever"
        e.stop(); e.write("config", "even_volume=on\nwake_sound=off\ntimer_sound=alarm\n"); e.write("volume.music", "0\n"); assert ring((0, 1, ""))[0]; yield "with even steps too"
        e.stop(); e.write("config", "even_volume=on\nwake_sound=off\ntimer_sound=alarm\nseparate_volumes=on\ntimer_volume=0\n"); assert not ring((0, 1, ""))[0]; yield "who gave timers a volume of their own, 0, hears none"
    except BaseException: print(e.main(), e.log()[-3000:]); raise
    finally: e.proc.kill()


def named(port):
    """What the user gave a name says it before it rings, and no ring waits for that"""
    e = Clock(port, lambda service, j: gate.wait(20) and text("Fine."), config="timer_sound=alarm\n"); gate = threading.Event(); wait = threading.Event(); wait.set(); long = [1.5]
    def voice(h):
        wait.wait(20); out = bytes(int(48000 * long[0]) // 2 * 2)
        try: h.send_response(200); h.send_header("Content-Length", str(len(out))); h.end_headers(); h.wfile.write(out)
        except OSError: pass
    def plan(*items): nonlocal at; e.plan(); at = len(e.log()); e.plan(*items)
    e.voice = voice; at = 0; log = lambda: e.log()[at:]; tone = "until stopped, peak"
    def spoken(names, n=1):
        """NAMES were said in one, then it rang"""
        e.until(lambda: tone in log(), "the ring's sound"); words = [l for l in log().splitlines() if re.search(r"state: |rings \(|" + tone, l)]
        assert "idle -> speaking" in words[0] and [n for n in names if f"{n} rings" not in "".join(words[1:1 + len(names)])] == [] and "speaking -> idle" in words[1 + len(names)] and tone in words[2 + len(names)], words
    try:
        plan((0, 3, "pasta")); due = e.left()[0]["due"]; e.until(e.said, "its name"); assert time.time() < due and "idle ->" not in log(), log(); spoken(["pasta"]); assert e.said() == ["Your pasta timer is done."], e.said()
        e.until(e.ended, "the end of the ring")
        clock = lambda what: next(int(l[14:16]) * 60 + float(l[17:23]) for l in log().splitlines() if what in l); assert 0.9 < (clock("alarm: off") - clock("speaking -> idle")) % 3600 < 1 + SLOW, log()
        yield "a timer says its name, made before it is due, and then rings for its whole time"
        plan((0, 2, ""), (3, 3000, "work"), (0, 600, "tea")); e.until(lambda: "rings (" in log(), "the ring"); e.until(lambda: "alarm: off" in log(), "its end"); assert not e.said() and "speaking" not in log(), e.said()
        yield "one without a name rings as ever, and nothing is made for those that are far off"
        plan((0, 3, "pasta"), (0, 3, "eggs")); spoken(["pasta", "eggs"]); assert sorted(e.said()) == ["Your eggs timer is done.", "Your pasta timer is done."] and log().count("idle -> speaking") == 1, (e.said(), log())
        yield "two at once: both names, then one ring"
        e.main(10); plan((3, 3, "work")); spoken(["work"]); assert e.said() == ["Your alarm: work."], e.said(); assert e.main() == 60 and float(re.findall(r"tts gain ([\d.]+)", log())[-1]) < 0.3, log(); time.sleep(1); assert log().count(tone) >= 1 and log().count("speaking") == 2 and e.left(), log(); e.button()
        e.until(lambda: e.main() == 10, "the volume of before"); yield "an alarm too, once, at the volume of the night, and it rings on"
        wait.clear(); plan((0, 2, "pasta")); due = e.left()[0]["due"]; e.until(lambda: tone in log(), "the ring"); assert e.said() and time.time() < due + 2; wait.set(); e.until(lambda: "alarm: off" in log(), "its end"); assert "speaking" not in log(), log()
        yield "a voice that is late: it rings on time, and nothing is said into the ring"
        long[0] = 6; plan((0, 3, "pasta")); e.until(lambda: "pasta rings" in log(), "its time"); time.sleep(0.5); t = time.time(); e.button(); e.until(lambda: "speaking -> idle" in log(), "silence"); assert time.time() - t < 1.5 and tone not in log(), log(); time.sleep(0.6); assert tone not in log(), log()
        long[0] = 0.5; plan((0, 3, "eggs")); spoken(["eggs"])
        yield "stopped in the middle of the name: silence at once, no ring, and the next one is said again"
        long[0] = 1; e.until(lambda: "alarm: off" in log(), "its end"); plan((3, 7, "work")); e.begin("Hello?"); e.until(lambda: "work rings" in log(), "its time", 12); assert tone not in log() and "speaking" not in log(), log(); gate.set()
        e.until(lambda: tone in log().split("speaking -> idle")[-1] and log().count("speaking -> idle") == 2, "the answer, the name, the ring"); assert e.asked()
        yield "due during a question: the answer, then the name in the ring's first pause, then the ring"
        e.button(); e.stop(); e.conf["speak"]["url"] = "http://127.0.0.1:9"; e.configure(); plan((0, 3, "pasta")); due = e.left()[0]["due"]; e.until(lambda: tone in log(), "the ring"); assert time.time() < due + 2 and "speaking" not in log(), log()
        yield "without a voice it only rings, on time"
    except BaseException: print(log()[-3000:]); raise
    finally: gate.set(); wait.set(); e.proc.kill()


def held(port):
    """A timer that ends while an answer is read that is longer than its ring: it rings when that is over"""
    script = Script(); e = Clock(port, script, config="timer_sound=alarm\n")
    def voice(h):
        out = bytes(48000 * 10)
        try: h.send_response(200); h.send_header("Content-Length", str(len(out))); h.end_headers(); h.wfile.write(out)
        except OSError: pass
    try:
        e.plan(); e.voice = voice; script[:] = [use("set_timer", seconds=4), text("A long story.")]; e.begin("A timer, and a story.")
        e.until(e.rings, "the timer's time"); assert "speaking -> idle" not in e.log(), "the answer was over before the timer was"
        e.until(e.loud, "the ring's sound", 25); log = e.log(); assert log.index("speaking -> idle") < log.index("until stopped, peak") and e.ended() == 0, log[-2000:]; e.until(e.ended, "its end")
        yield "a timer that ends in a long answer rings once it can be heard, for its time"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def snooze(port):
    """By voice and on the page"""
    script = Script(); e = Clock(port, script, config="timer_stop_any=on\n")
    told = lambda: json.loads(e.counted()[1]["messages"][-1]["content"][0]["content"])
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words); return told()
    try:
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 7200)); a = say("Wake me.", "set_alarm", at=at, repeat=on("MO", "TH")); assert a["repeat"] == on("MO", "TH"), a
        assert time.localtime(e.left()[0]["due"]).tm_wday in (0, 3) and a["at"].endswith(at[-5:]), a
        a = say("What is set?", "list_timers")["here"]["timers_and_reminders"]; assert [(x["kind"], x["repeat"]) for x in a] == [("alarm", on("MO", "TH"))], a
        assert "repeat is" in say("Wake me.", "set_alarm", at=at, repeat="someday")["error"] and "over already" in say("Wake me.", "set_alarm", at="2021-01-01T07:00")["error"] and len(e.left()) == 1
        assert say("Cancel all timers.", "cancel_timer", number=0, kind="timer")["error"] and len(e.left()) == 1 and say("Cancel my alarm.", "cancel_timer", number=0, kind="alarm") == {"cancelled": 1} and not e.left()
        yield "set, listed and cancelled by voice; to cancel all timers leaves the alarm"
        e.page(); assert "nothing rings" in say("Snooze.", "ringing", do="snooze")["here"]["error"]         # (the browser is let in now: while it rings, the press ends the ring)
        due = int(time.time()) + 1; e.plan((3, 1, "work", {"days": 127, "due": due})); e.until(e.rings, "the ring"); say("Snooze.", "ringing", do="snooze")
        t = e.left()[0]; assert 520 < t["snoozed"] - time.time() <= 540 and t["due"] == due and e.log().count("volume:") >= 2, t
        assert "nothing rings" in say("Snooze.", "ringing", do="snooze")["here"]["error"] and e.left()[0] == t; time.sleep(0.5); assert e.rings() == 1
        yield "snooze: nine minutes, once, also where any request ends a timer's ring"
        t["snoozed"] = int(time.time()) + 1; e.stop(); e.write("direct-timers.json", json.dumps([t])); e.start(); e.until(lambda: e.rings() == 2, "it rings again")
        a = e.page()["timers"][0]; assert a["rings"] and a["kind"] == "alarm" and a["repeat"] == DAILY, a
        say("Twenty minutes more.", "ringing", do="snooze", minutes=20); assert 1180 < e.left()[0]["snoozed"] - time.time() <= 1200 and e.page()["timers"][0]["snoozed"], e.left()
        t = e.left()[0]; t["snoozed"] = int(time.time()) + 1; e.stop(); e.write("direct-timers.json", json.dumps([t])); e.start(); e.until(lambda: e.rings() == 3, "it rings again")
        assert e.page(body=None)["timers"][0]["rings"] and e.browser.call("POST", "/api/direct", b"ring snooze")[0] == 200 and not e.page()["timers"][0]["rings"] and e.browser.call("POST", "/api/direct", b"ring snooze")[0] == 400
        t = e.left()[0]; t["snoozed"] = int(time.time()) + 1; e.stop(); e.write("direct-timers.json", json.dumps([t])); e.start(); e.until(lambda: e.rings() == 4, "it rings again")
        assert e.browser.call("POST", "/api/direct", b"ring stop")[0] == 200; e.until(lambda: e.left()[0]["snoozed"] == 0, "its next day"); assert abs(e.left()[0]["due"] - due - 86400) <= 3600 + 60, (e.left(), due)
        yield "again and again, by voice and on the page; stopped, it comes tomorrow at its own time, not at the snoozed one"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def change(port):
    """What is set is changed in one step, and nothing is set twice"""
    script = Script(); e = Clock(port, script)
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words); return json.loads(e.counted()[1]["messages"][-1]["content"][0]["content"])
    hour = lambda h: time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + h * 3600)); left = lambda t: t["due"] - time.time()
    try:
        assert "none of that kind" in say("Five minutes more.", "change_timer", kind="timer", add_seconds=300)["error"]
        say("Ten minutes for the pasta.", "set_timer", seconds=600, label="pasta"); a = say("Five minutes more.", "change_timer", kind="timer", add_seconds=300); t, = e.left()
        assert a["changed"] and a["text"] == "pasta" and 880 < left(t) <= 900 and t["total"] == 900, (a, t)
        say("No, four minutes from now.", "change_timer", kind="timer", number=t["number"], seconds=240); t, = e.left(); assert 220 < left(t) <= 240 and t["total"] == 240, t
        assert "cancel_timer" in say("Ten minutes less.", "change_timer", kind="timer", add_seconds=-600)["error"] and "24 hours" in say("Much more.", "change_timer", kind="timer", add_seconds=2**63 - 1)["error"] and "24 hours" in say("As long as there is.", "change_timer", kind="timer", seconds=2**63 - 1, add_seconds=1)["error"] and "what should" in say("Change it.", "change_timer", kind="timer")["error"] and e.left() == [t]
        yield "a timer: more, less, or anew; the one there is needs no number"
        a = say("And one for the eggs.", "set_timer", seconds=300, label="eggs"); assert [x["text"] for x in a["also_set"]] == ["pasta"], a; a = say("One minute more.", "change_timer", kind="timer", add_seconds=60); assert "which" in a["error"] and [x["text"] for x in a["timers_and_reminders"]] == ["pasta", "eggs"], a
        n = e.page()["timers"][1]["number"]; assert e.browser.call("POST", "/api/direct", b'plan {"kind":"timer","number":%d,"add_seconds":300}' % n)[0] == 200 and 560 < left(e.left()[1]) <= 600; assert e.browser.call("POST", "/api/direct", b'plan {"kind":"timer","number":99,"add_seconds":300}')[0] == 400
        yield "the second is set and the AI told of the first; it is told both when it does not say which, and the page has a button"
        say("Forget them.", "cancel_timer", number=0, kind="all"); H7 = hour(7); say("Wake me.", "set_alarm", at=hour(5), label="work"); a = say("No, make it later.", "change_timer", kind="alarm", at=H7, repeat="", seconds=0, add_seconds=0, text="", number=0); t, = e.left(); assert a["at"].endswith(H7[-5:]) and 6.9 < left(t) / 3600 <= 7 and t["text"] == "work", (a, t)
        a = say("On every day.", "change_timer", kind="alarm", repeat=DAILY); t, = e.left(); assert t["days"] == 127 and left(t) < 86400 and a["at"].endswith(H7[-5:]) and a["repeat"] == DAILY, (a, t)
        day = time.strftime("%a", time.localtime(time.time() + 7 * 3600 + 3 * 86400)).upper()[:2]; say("Only then.", "change_timer", kind="alarm", repeat=on(day)); t, = e.left(); assert 3.2 < left(t) / 86400 < 3.4, t
        say("Every day after all, and call it run.", "change_timer", kind="alarm", repeat=DAILY, text="run"); t, = e.left(); assert left(t) < 86400 and t["text"] == "run", t
        assert "seconds" in say("Longer.", "change_timer", kind="alarm", add_seconds=60)["error"] and "over already" in say("Once, in 2021.", "change_timer", kind="alarm", at="2021-01-01T07:00", repeat="once")["error"] and e.left() == [t]
        yield "an alarm: its time, its days, its words; the first of the new days, and what was not named stays"
        due = int(time.time()) + 1; t["due"] = due; e.stop(); e.write("direct-timers.json", json.dumps([t])); e.start(); e.until(e.rings, "the ring"); n = e.rings(); a = say("In two hours.", "change_timer", kind="alarm", at=hour(2)); e.until(lambda: not e.page()["timers"][0]["rings"], "the ring's end")
        t, = e.left(); assert 1.9 < (t["snoozed"] - time.time()) / 3600 <= 2 and not t["began"] and t["due"] == due and a["only_this_ring"], (a, t); time.sleep(0.6); assert e.rings() == n
        yield "one that rings right now stops, and rings at its new time"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def ring(port):
    """What is said while something rings is said of that ring: what comes again stays as it was set"""
    script = Script(); e = Clock(port, script, config="timer_ring=60\n")
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words); return json.loads(e.counted()[1]["messages"][-1]["content"][0]["content"])
    def ringing(*more): e.plan((3, 0, "work", {"days": 127, "minute": 420}), *more); e.until(lambda: "rings (" in e.log()[at:], "the ring")
    kept = lambda t: (t["days"], t["minute"]) == (127, 420); at = 0; soon = lambda: e.left()[0]["snoozed"] - time.time(); clock = lambda s: time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + s)); silent = lambda: e.until(lambda: not any(t["rings"] for t in e.page()["timers"]), "silence")
    try:
        e.page()
        for args, least, most in (({"seconds": 300}, 290, 300), ({"add_seconds": 300}, 290, 300), ({"at": clock(600)}, 500, 600)):
            ringing(); due = e.left()[0]["due"]; a = say("Five more minutes.", "change_timer", kind="alarm", **args); t, = e.left(); assert kept(t) and t["due"] == due and least - 5 < soon() <= most and a["only_this_ring"] and a["comes_again"].endswith("07:00"), (args, a, t); silent(); at = len(e.log())
        a = say("Ten, rather.", "change_timer", kind="alarm", seconds=600); t, = e.left(); assert kept(t) and t["due"] == due and 590 < soon() <= 600, (a, t); assert "24 hours" in say("On Friday week.", "change_timer", kind="alarm", at=clock(10 * 86400))["error"] and e.left() == [t]
        yield "five more minutes, however the AI asks for it: this ring is later, and tomorrow's time is the old one"
        a = say("Forget it.", "cancel_timer", number=0, kind="alarm"); t, = e.left(); assert a["stopped"] and a["still_set"][0]["comes_again"] == time.strftime("%A %Y-%m-%d 07:00", time.localtime(t["due"])) and kept(t) and not t["snoozed"] and t["due"] > time.time(), (a, t)
        for args in ({"number": 0, "kind": "alarm"}, {"number": 1, "kind": "alarm"}, {"number": 0, "kind": "all"}):
            at = len(e.log()); ringing((3, 9000, "bus")); a = say("Turn off the alarm.", "cancel_timer", **args); t, other = e.left(); assert "stopped" in a and kept(t) and t["due"] > time.time() and not t["began"] and other["text"] == "bus", (args, a, e.left()); silent()
        assert say("Delete them all.", "cancel_timer", number=0, kind="alarm") == {"cancelled": 2} and not e.left()
        yield "turned off by the tool that deletes: the ring ends and the alarm stays, and so does every other; asked for once it is silent, they are gone"
        at = len(e.log()); e.plan((3, 0, "once")); e.until(lambda: "once rings" in e.log()[at:], "the ring"); a = say("Turn off the alarm.", "cancel_timer", number=0, kind="alarm"); assert a["stopped"] and "still_set" not in a and not e.left(), a
        for name, args in (("change_timer", {"kind": "timer", "add_seconds": 300}), ("ringing", {"do": "snooze", "minutes": 5})):
            at = len(e.log()); e.plan((0, 1, "pasta")); e.until(lambda: "pasta rings" in e.log()[at:] and not e.left(), "the ring, and the file without the timer"); assert e.page()["timers"][0]["rings"]; at = len(e.log())      # (the file is written just after the line)
            a = say("Five more minutes.", name, **args); t, = e.left(); assert (t["text"], t["total"]) == ("pasta", 300) and 290 < t["due"] - time.time() <= 300, (a, t); silent()
        yield "a timer that rings runs again for so long, by its name"
        rang = lambda *items: (e.plan(*items), e.until(lambda: e.rings() >= at + len(items), "the ring"), e.ask("I'm up."))[2][0][0].now; at = e.rings(); held = "rings, held while the user speaks.)"
        [now] = rang((3, 0, "work")); assert now.startswith("(The speaker as of now: volume ") and now.endswith(" percent, an alarm " + held) and "work" not in now, now
        at = e.rings(); [now] = rang((3, 0, "work"), (0, 0, "pasta"), (0, 0, "eggs")); assert now.endswith(" percent, an alarm rings, a timer " + held), now
        e.button(); silent(); [now] = e.ask("And now?")[0][0].now; assert now.endswith(" percent, nothing plays.)"), now
        yield "the AI is told with the question that something rings, and what kind of thing, not its name"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def skip(port):
    """The next time alone is left out"""
    script = Script(); e = Clock(port, script)
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words); return json.loads(e.counted()[1]["messages"][-1]["content"][0]["content"])
    day = lambda t: time.localtime(t).tm_wday; hour = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 7200))
    try:
        say("Wake me on weekdays.", "set_alarm", at=hour, repeat=on(*WEEK[:5]), label="work"); say("Once.", "set_reminder", text="bins", at=hour); a, b = e.left(); then = [t for t in range(1, 8) if day(a["due"] + t * 86400) < 5][0]
        r = say("Skip the next one.", "cancel_timer", number=1, kind="alarm", times="next"); t, other = e.left(); assert (t["days"], t["minute"]) == (62, a["minute"]) and abs(t["due"] - a["due"] - then * 86400) <= 3600 and not t["snoozed"] and other == b, (r, a, t)
        assert r["cancelled"] == 0 and r["skipped_once"] and r["still_set"] == [{"number": 1, "text": "work", "comes_again": time.strftime("%A %Y-%m-%d %H:%M", time.localtime(t["due"]))}], r
        yield "the next one of a weekday alarm: the one after it is told, and it stays on weekdays"
        r = say("Only the next one.", "cancel_timer", number=1, kind="alarm", only_next=True); assert "only_next" in r["error"] and e.left() == [t, other], r
        yield "an argument there is not: nothing is done"
        assert say("Not the bins.", "cancel_timer", number=2, kind="reminder", times="next") == {"cancelled": 1} and say("No alarm at all.", "cancel_timer", number=1, kind="alarm", times="all") == {"cancelled": 1} and not e.left()
        yield "what comes once is gone with its next time; all times: deleted"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def shown(port):
    """The line under the clock of an Echo with a screen (screen_alarm): which alarm it is told of; its screen's program is fake_screen.py's"""
    tmp = tempfile.mkdtemp() + "/"; os.environ["HASSMIC"] = f"{ROOT}/build/hassmic-host-screen"; os.mkfifo(tmp + "fifo"); open(tmp + "log", "wb").close()      # (read before the program writes it)
    with open(tmp + "ui.sh", "w") as f: f.write(f"#!/bin/sh\nexec {sys.executable} {ROOT}/tests/fake_screen.py --ui {tmp}\n")
    os.chmod(tmp + "ui.sh", 0o755); script = Script()
    e = Clock(port, script, HASSMIC_SCREEN=tmp + "ui.sh", FAKE_UI_LOG=tmp + "log", FAKE_UI_FIFO=tmp + "fifo", HASSMIC_SCREEN_READY_MS="5000")
    told = lambda: [int(x) for x in re.findall(rb"al (\d+)\n", open(tmp + "log", "rb").read().split(b"#start")[-1])]      # (the light band's bytes may come right before a line)
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words)
    def tells(at, what): e.until(lambda: told()[-1:] == [at], what)
    try:
        e.until(lambda: "screen: up" in e.log(), "the first screen program")      # (one still starting over a restart writes its "#start" after the next one's lines)
        e.plan((0, 600, "tea"), (1, 700, "bins")); e.until(lambda: b"ck " in open(tmp + "log", "rb").read().split(b"#start")[-1], "the screen's program"); time.sleep(1); assert not told(), told()
        yield "a timer and a reminder are no alarm: nothing is told"
        e.plan((3, 9000, "late"), (3, 7200, "work", {"days": 127})); late, work = (t["due"] for t in e.left()); tells(work, "the earlier of two")
        yield "of two alarms the one that rings first"
        say("Not tomorrow.", "cancel_timer", number=2, kind="alarm", times="next"); tells(late, "the one that really rings next"); say("Cancel the late one.", "cancel_timer", number=1, kind="alarm"); again, = (t["due"] for t in e.left()); assert again > late; tells(again, "the day after")
        yield "a next time that is left out is not shown: the one that really rings"
        say("No alarm.", "cancel_timer", number=0, kind="alarm"); tells(0, "none")
        yield "the last one is cancelled: the line goes"
    except BaseException: print(told(), e.log()[-3000:]); raise
    finally: e.proc.kill()


def repeats(port):
    """Every other week, on a date, every few hours (direct_repeat.h; which days those are: tests/unit/direct_repeat_test.c)"""
    script = Script(); e = Clock(port, script)
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words); return json.loads(e.counted()[1]["messages"][-1]["content"][0]["content"])
    now = time.time(); when = lambda s: time.strftime("%Y-%m-%dT%H:%M", time.localtime(now + s)); wday = lambda s: WEEK[time.localtime(now + s).tm_wday]; gone = lambda: say("Forget them.", "cancel_timer", number=0, kind="all")
    try:
        due = lambda: e.left()[0]["due"] - time.time(); say("Stir it in half a minute.", "set_reminder", text="stir", seconds=30); assert 20 < due() <= 30, e.left()
        say("No, in an hour.", "change_timer", kind="reminder", seconds=3600); assert 3590 < due() <= 3600, e.left(); gone()
        bins = "FREQ=WEEKLY;INTERVAL=2;BYDAY=" + wday(7200); a = say("The bins, every other week.", "set_reminder", text="bins", at=when(7200), repeat=bins); t, = e.left(); assert a["repeat"] == bins and a["at"].endswith(when(7200).replace("T", " ")), a
        # a version from before it knows DAYS alone: 0 is once
        assert (t["rule"], t["days"]) == (bins, 0) and say("What is set?", "list_timers")["here"]["timers_and_reminders"][0]["repeat"] == e.page()["timers"][0]["repeat"] == bins, t
        for rule, why in (("FREQ=MINUTELY;INTERVAL=5", "30 minutes"), ("FREQ=DAILY;COUNT=3", "UNTIL"), ("FREQ=DAILY;UNTIL=20210101", "end is before"), ("FREQ=DAILY;" + "WKST=MO;" * 40, "too long")): assert why in say("Again and again.", "set_reminder", text="x", at=when(7200), repeat=rule)["error"], rule
        assert e.left() == [t]; e.stop(); e.start(); assert e.page()["timers"][0]["repeat"] == bins and e.left() == [t]
        yield "every other week: set, listed, on the page, there after a restart; every five minutes for ever is refused, and an old version has it come once"
        a = say("An hour later.", "change_timer", kind="reminder", at=when(10800)); assert a["repeat"] == bins and a["at"].endswith(when(10800)[-5:]), a
        a = say("On the first Monday of the month.", "change_timer", kind="reminder", repeat="FREQ=MONTHLY;BYDAY=1MO"); d = time.localtime(e.left()[0]["due"]); assert d.tm_wday == 0 and d.tm_mday < 8 and a["at"].startswith("Monday") and a["at"].endswith(when(10800)[-5:]) and e.left()[0]["due"] - now < 36 * 86400, a
        a = say("Only that once.", "change_timer", kind="reminder", repeat="once"); assert a["repeat"] == "once" and "rule" not in e.left()[0], a; gone()
        say("Rent.", "set_reminder", text="rent", at="2036-02-28T09:00", repeat="FREQ=MONTHLY;BYMONTHDAY=31"); assert time.localtime(e.left()[0]["due"])[:3] == (2036, 2, 29), e.left()
        a = say("At ten.", "change_timer", kind="reminder", at="2036-02-29T10:00"); assert a["repeat"] == "FREQ=MONTHLY;BYMONTHDAY=31", a; a = say("On the third.", "change_timer", kind="reminder", at="2036-03-03T10:00"); assert a["repeat"] == "FREQ=MONTHLY;BYMONTHDAY=3" and "2036-03-03 10:00" in a["at"], a; gone()
        a = say("Rent on the 31st.", "set_reminder", text="rent", at="2036-06-31T09:00", repeat="FREQ=MONTHLY"); assert a["repeat"] == "FREQ=MONTHLY;BYMONTHDAY=31" and "2036-06-30" in a["at"], a; gone()
        say("Anna's birthday.", "set_reminder", text="Anna", at="2036-05-03T09:00"); a = say("Every year.", "change_timer", kind="reminder", repeat="FREQ=YEARLY"); assert a["repeat"] == "FREQ=YEARLY;BYMONTH=5;BYMONTHDAY=3" and a["at"][-11:-6] == "05-03" and e.left()[0]["due"] - now < 367 * 86400, a; gone()
        yield "changed: the time alone, the rule alone, to once; the 31st stays the 31st in a short month, and another date is another date"
        e.stop(); end = time.strftime("%Y%m%dT%H%M%S", time.localtime(now + 1800))
        e.plan((1, 1, "bins", {"rule": "FREQ=WEEKLY;INTERVAL=2;BYDAY=" + wday(1)}), (1, -5 * 3600, "pills", {"rule": "FREQ=HOURLY;INTERVAL=2"}), (1, -60, "eggs", {"rule": "FREQ=HOURLY;UNTIL=" + end})); went = time.time()
        e.until(lambda: len(e.said()) == 3, "each of them once", 15); e.until(lambda: len(e.left()) == 2 and all(x["due"] > time.time() for x in e.left()), "the next times"); x, y = e.left()
        step = next(t for k in range(1, 9) if (t := on_the_clock(went - 5 * 3600, 2 * k)) > went)       # in step: by the clock on the wall, every two hours from where it was
        assert abs(x["due"] - went - 14 * 86400) <= 3660 and abs(y["due"] - step) <= 90, (went, step, e.left()); time.sleep(1); assert len(e.said()) == 3, e.said()
        yield "due: said, then the next time; after five hours without power what came every two hours is said once, in step; what has reached its end is gone"
        e.plan((3, 1, "pills", {"rule": "FREQ=HOURLY;INTERVAL=8"})); later = on_the_clock(time.time(), 8); e.until(e.rings, "the ring"); e.button(); e.until(lambda: abs(e.left()[0]["due"] - later) <= 90, "eight hours later"); assert e.left()[0]["rule"] == "FREQ=HOURLY;INTERVAL=8"
        yield "an alarm every eight hours: stopped, it rings eight hours later"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def missed(port):
    """The Echo was off, or did not know the time"""
    e = Clock(port)
    try:
        e.plan((3, -3600, "work", {"days": 127}), (3, -300, "bus")); then = e.left()[0]["due"]; e.until(e.rings, "the one five minutes late"); time.sleep(1); e.button(); e.until(e.said, "what was missed")
        assert e.said()[0].startswith(time.strftime("Sorry, I missed your alarm at %H:%M.", time.localtime(then))) and "alarm: bus rings" in e.log() and "work rings" not in e.log(), e.said()
        e.until(lambda: [x["text"] for x in e.left()] == ["work"] and e.left()[0]["due"] > time.time(), "its next day"); e.idle()
        yield "five minutes late: it rings; an hour late: said, not rung, and set for the next day"
        e.stop(); e.write("clock-from", ""); e.plan((3, 2, "work")); n = e.rings(); e.until(lambda: e.rings() == n + 1, "the ring")
        yield "started again without a network: the clock ran on, so it rings"
        # after a power cut a clock without a battery is behind what was written last
        n = e.rings(); e.stop(); e.write("direct-timers.json", json.dumps([{"number": 1, "reminder": 3, "total": 0, "due": int(time.time()) + 1, "text": "work"}])); os.utime(e.f("direct-timers.json"), (time.time() + 9e4,) * 2); e.start()
        time.sleep(3); assert e.rings() == n and e.left(); e.write("clock-from", "ntp"); e.until(lambda: e.rings() == n + 1, "the ring once the time is known")
        yield "after a power cut the clock is wrong: nothing by that, and it rings as soon as the time is known"
        e.button(); e.until(lambda: not e.left(), "the button ends it"); said = []
        def again(due, began): e.stop(signal.SIGKILL); n = e.rings(); e.write("direct-timers.json", json.dumps([{**x, "due": x["due"] + due, "began": x["began"] + began}])); e.start(); return n
        e.plan((3, -590, "work")); e.until(lambda: e.log().count("work rings") == 3, "the one almost ten minutes late"); e.until(lambda: e.left()[0].get("began"), "when it began"); x = e.left()[0]
        n = again(-1200, -1200); e.until(lambda: e.rings() == n + 1, "it rings on"); time.sleep(1); assert e.left()[0]["began"] == x["began"] - 1200 and e.said() == said, (e.left(), e.said())
        yield "started again twenty minutes into its ring, it rings on: it was not missed"
        n = again(-3595, -3595); e.until(lambda: e.rings() == n + 1, "the rest of its hour"); e.until(lambda: not e.left(), "the end of the hour", 12); assert e.said() == said, e.said()
        n = again(-3700, -3700); e.until(lambda: not e.left(), "over"); assert e.rings() == n and e.said() == said, e.said()
        yield "for the rest of its hour, and not once that is over"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def clocks(port):
    """The clocks change, and files of before there were days"""
    # local time is UTC, and an hour more from three hours ago on: the clocks skipped an hour then
    old = time.time() - 3 * 3600; g = time.gmtime(old); zone = f"AAA0BBB,{g.tm_yday - 1}/{g.tm_hour},{(g.tm_yday + 150) % 365}/3"
    e = Clock(port, TZ=zone); os.environ["TZ"] = zone; time.tzset(); clock = lambda t: time.strftime("%H:%M", time.localtime(t)); gap = g.tm_hour * 60 + 30
    try:
        start = int(old) - int(old) % 3600; assert (time.localtime(start - 1).tm_hour + 2) % 24 == time.localtime(start).tm_hour, zone
        e.plan((2, start - 86400 + 60 - time.time().__trunc__(), "before", {"days": 127}), (2, start + 1800 - time.time().__trunc__(), "in the hour that was skipped", {"days": 127, "minute": gap}))
        e.until(lambda: all(x["due"] > time.time() for x in e.left()), "the next days"); a, b = e.left()
        assert clock(a["due"]) == clock(start - 86400 + 60) and clock(b["due"]) == f"{gap // 60:02}:30", (zone, clock(a["due"]), clock(b["due"]))
        yield "the same time of day before and after the clocks change, also where the clocks skipped it once"
        noon = lambda d: int(time.time()) + 86400 * d + 3600; wday = lambda t: (time.localtime(t).tm_wday + 1) % 7
        e.stop(); e.write("direct-timers.json", json.dumps([{"number": n + 1, "reminder": 1, "repeat": n, "total": 0, "due": noon(1), "text": "x"} for n in range(4)])); e.start(); t = e.page()["timers"]
        assert [x["repeat"] for x in t] == ["once", DAILY, on(*WEEK[:5]), on(WEEK[time.localtime(noon(1)).tm_wday])], t
        yield "a file of the version before is understood: once, daily, on weekdays, weekly"
        due = int(time.time()) - 3600; e.stop(); e.write("direct-timers.json", json.dumps([{"number": 1, "reminder": 2, "days": 1 << wday(due), "total": 0, "due": due, "text": "a week"}, {"number": 2, "reminder": 2, "days": 1 << wday(due + 2 * 86400) | 1 << wday(due + 5 * 86400), "total": 0, "due": due, "text": "two days"}])); e.start()
        e.until(lambda: all(x["due"] > time.time() for x in e.left()), "the next days"); assert [round((x["due"] + 3600 - time.time()) / 86400) for x in e.left()] == [7, 2], e.left()
        yield "any set of days: the next of them"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def busy(port):
    """Somebody asks an AI, something else is planned for the same time"""
    gate = threading.Event(); e = Clock(port, lambda service, j: gate.wait(20) and text("Fine."))
    try:
        e.plan((2, 6, "Tell me the weather."), (3, 6, "work")); e.begin("Hello?"); e.until(e.rings, "its time", 12); assert not e.loud(), "over the question"
        gate.set(); e.until(lambda: e.said() == ["Fine."], "the answer"); e.until(e.loud, "the ring after it"); time.sleep(1.5); assert len(e.counted()) == 1 and not e.ended(), e.asked()
        yield "due while an AI thinks: it rings as soon as the answer was said"
        e.button(); e.until(lambda: len(e.counted()) == 2, "the routine"); assert "Tell me the weather." in json.dumps(e.counted()[1]), e.asked()
        yield "a routine for the same time waits until the ring was ended"
        e.idle(); e.plan((3, 1, "work"), *((0, 1, f"timer {i}") for i in range(5))); e.until(lambda: "timer 4 rings" in e.log(), "all of them"); time.sleep(1.5); assert not e.log().split("timer 4 rings")[1].count("alarm: off") and len(e.left()) == 1, e.left()
        yield "timers that end meanwhile do not take its place"
    except BaseException: print(e.log()[-3000:]); raise
    finally: gate.set(); e.proc.kill()


def talk(port):
    """In a live conversation"""
    import fake_direct_echos, fake_direct_live as live
    e = fake_direct_echos.Echo("Echo A", port, 500, f"http://127.0.0.1:{live.serve()}")
    try:
        with open(os.path.join(e.dir, "direct-timers.json"), "w") as f: json.dump([{"number": 1, "reminder": 3, "days": 127, "total": 0, "due": int(time.time()) + 9, "text": "work"}], f)
        e.start(0); live.said[0] = "Talk to buddy."; e.wake(); s = live.until(lambda: live.sessions and len(live.sessions[-1].audio) > 6400 and live.sessions[-1], "a live conversation", 12); e.room(False)
        assert {"set_alarm", "ringing"} <= {t["name"] for t in s.setup()[1]}; live.until(lambda: "alarm: work rings" in e.text(), "the ring", 15); live.until(lambda: re.search(r"earcon: \d+ samples", e.text().split("work rings")[1]), "its sound"); assert not s.over
        s.tool(("ringing", {"do": "snooze", "minutes": 5})); live.until(lambda: s.told(), "the tool's answer"); assert "rings_again_at" in json.dumps(s.told()), s.told()
        t = json.load(open(os.path.join(e.dir, "direct-timers.json")))[0]; assert 280 < t["snoozed"] - time.time() <= 300 and not s.over, t
        yield "it rings in a live conversation, and the AI there can snooze it"
    except BaseException: print(e.text()[-3000:]); raise
    finally: e.proc.kill()


MP3 = open(f"{ROOT}/testdata/sine440_24k.mp3", "rb").read()     # 1 s
HUSH = (b"\xff\xfb\x90\x44" + bytes(413)) * 39                      # 1 s of MP3 in which nothing is heard
class Station:
    """A directory with one station in it.  how: "plays", "mute" (it connects and sends nothing), "hush" (it sends silence), "breaks" (it plays for four seconds, and never again)"""
    def __init__(self, how):
        self.how, self.played, self.on, self.asked = how, 0, 0, []; me = self
        class Web(BaseHTTPRequestHandler):
            def log_message(self, *a): pass
            def do_GET(self):
                u = urllib.parse.urlparse(self.path); q = dict(urllib.parse.parse_qsl(u.query))
                if u.path.startswith("/json/"):
                    me.asked.append(q); hit = "uuids" in q or "cbc" in q.get("name", "").lower()
                    out = json.dumps([{"stationuuid": "00000000-0000-4000-8000-000000000001", "name": "CBC Radio One", "url": f"http://127.0.0.1:{self.server.server_port}/live", "codec": "MP3", "countrycode": "CA", "lastcheckok": 1}] if hit else []).encode()
                    self.send_response(200); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out); return
                me.played += 1
                if me.how == "breaks" and me.played > 1: return self.send_error(503)
                me.on += 1; t, sent, sound = time.time(), 0, HUSH if me.how == "hush" else MP3
                try:
                    if me.how == "mute": self.connection.recv(1); return
                    self.send_response(200); self.send_header("Content-Type", "audio/mpeg"); self.end_headers()
                    while me.how != "breaks" or time.time() < t + 4:
                        if sent < (time.time() - t + 1.5) * len(sound): self.wfile.write(sound[sent % len(sound):][:500]); sent += len(sound[sent % len(sound):][:500])
                        else: time.sleep(0.02)
                except OSError: pass
                finally: me.on -= 1
        s = ThreadingHTTPServer(("127.0.0.1", 0), Web); s.daemon_threads = True; threading.Thread(target=s.serve_forever, daemon=True).start(); self.at = f"http://127.0.0.1:{s.server_port}"
    kept = lambda self, url=None: {"with": {"id": "00000000-0000-4000-8000-000000000001", "name": "CBC Radio One", "url": url or self.at + "/live", "country": "CA", "codec": "MP3", "kbps": 128}}


class Waker(Clock):
    def __init__(self, port, how, **more):
        self.script = Script(); self.station = Station(how); radio = tempfile.mktemp()
        super().__init__(port, self.script, HASSMIC_RADIO_DIRECTORY=self.station.at, HASSMIC_RADIO_MUSIC=radio, HASSMIC_RADIO_BACKOFF_MS="200", HASSMIC_LOG_TOPICS="all", **more); self.radio = radio
    def say(self, words, name, **args): self.script[:] = [use(name, **args)]; self.ask(words); return json.loads(self.counted()[1]["messages"][-1]["content"][0]["content"])
    heard = lambda self: open(self.radio, "rb").read() if os.path.exists(self.radio) else b""
    def level(self): d = self.heard(); a = array.array("h", d[len(d) % 4:][-24000:]); return math.sqrt(sum(x * x for x in a) / len(a)) if a else 0
    def when(self, what, after=""):
        """the second of the hour at which the log first says so"""
        l = next(l for l in (self.log().split(after, 1)[-1] if after else self.log()).splitlines() if what in l); return int(l[14:16]) * 60 + float(l[17:23])


def radio(port):
    """It wakes with a radio station"""
    e = Waker(port, "plays")
    try:
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 7200)); a = e.say("Wake me with CBC.", "set_alarm", at=at, play="CBC Radio One"); assert a["set"] and a["wakes_with"] == "CBC Radio One", a
        assert e.left()[0]["with"]["url"].endswith("/live") and e.say("What is set?", "list_timers")["here"]["timers_and_reminders"][0]["wakes_with"] == e.page()["timers"][0]["with"] == "CBC Radio One" and not e.station.played
        a = e.say("Later.", "change_timer", kind="alarm", at=time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 9000))); assert a["changed"] and e.left()[0]["with"]["name"] == "CBC Radio One", a
        a = e.say("Wake me with that.", "set_alarm", at=at, play="xyzzy"); assert a["set"] and "tone" in a["wakes_with"] and "no station" in a["why"] and len(e.left()) == 2 and "with" not in e.left()[1], a
        yield "found when it is set, its name told then, and kept when the time changes; one that is not there: an alarm all the same, and it says so"
        e.main(10); t = e.left()[0]; t["due"] = int(time.time()) + 4; e.stop(signal.SIGKILL); e.station.asked.clear(); e.write("direct-timers.json", json.dumps([t])); e.start(); e.until(e.rings, "the ring"); e.until(lambda: e.station.on == 1 and len(e.heard()) > 60000, "the station")
        assert not [q for q in e.station.asked if "name" in q] and e.main() == 60, e.main(); soft = e.level(); time.sleep(8); assert 0 < soft and e.level() > soft * 1.3, (soft, e.level())
        time.sleep(3.5); assert not e.loud() and not e.ended() and e.station.on == 1 and e.left()[0]["began"], e.loud()
        yield "started again before its time: it rings with the station, softly at first, at an alarm's volume, and the tone is not heard"
        loud = e.level(); e.words = "Is it raining?"; e.seen.clear(); e.room(True); e.proc.send_signal(signal.SIGUSR1); e.until(lambda: e.level() < loud * 0.5, "quieter while the Echo listens"); e.until(lambda: any(s[0] == "heard" for s in e.seen), "the words"); e.room(False); e.until(e.said, "the answer"); [now] = e.asked()[0].now; assert now == "(The speaker as of now: volume 10 percent, an alarm rings, held while the user speaks.)", now; e.until(lambda: e.level() > loud * 0.9, "loud again"); assert not e.ended() and not e.loud()
        yield "a question in between: quieter, and then on"
        n = len(e.log()); e.say("Snooze.", "ringing", do="snooze"); e.until(lambda: not e.station.on, "the station's end"); e.until(lambda: e.main() == 10, "the volume of before"); time.sleep(1); assert not e.loud() and e.left()[0]["snoozed"], e.left()
        t = e.left()[0]; t["snoozed"] = int(time.time()) + 1; e.stop(); e.write("direct-timers.json", json.dumps([t])); e.start(); e.until(lambda: e.station.on == 1 and e.rings() == 2, "it is back"); e.stop(signal.SIGKILL); e.start(); e.until(lambda: e.station.on == 1 and e.rings() == 3, "it plays on after a restart")
        n = len(e.heard()); e.until(lambda: len(e.heard()) > 60000, "its sound"); e.button(); e.until(lambda: not e.station.on, "the button ends it"); e.until(lambda: not e.left(), "it is over"); time.sleep(1); n = len(e.heard()); e.button(); time.sleep(1); assert len(e.heard()) == n and not e.loud() and not e.station.on
        yield "snooze ends the station and brings it back, a restart in the middle too; the button ends it for good"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def falls_back(e, after="", within=11):
    """the tone rings so soon after the ring began, or after AFTER, and goes on"""
    e.until(e.loud, "the tone", 30); wait = (e.when("until stopped, peak", "rings (") - e.when(*after or ("rings (",))) % 3600; assert 9 < wait < within + SLOW, (wait, e.log()[-2000:])
    n = len(e.loud()); time.sleep(2); assert len(e.loud()) > n and not e.ended() and not e.station.on and e.left(), "the tone does not go on, or beside the station"; assert e.main() == 60; e.button(); e.until(lambda: not e.left(), "the button ends it")


def nowhere(port):
    e = Waker(port, "plays", **{})
    try:
        e.main(10); e.env["HASSMIC_RADIO_DIRECTORY"] = "http://127.0.0.1:9"; e.plan((3, 1, "", e.station.kept("http://127.0.0.1:9/live"))); falls_back(e)
        yield "no network at its time: the tone, ten seconds late"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def mute(port):
    e = Waker(port, "mute")
    try:
        e.main(10); e.plan((3, 1, "", e.station.kept())); e.until(lambda: e.station.on, "the connection"); falls_back(e)
        yield "a station that connects and sends nothing: the tone"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def hush(port):
    e = Waker(port, "hush")
    try:
        e.main(10); e.plan((3, 1, "", e.station.kept())); e.until(lambda: len(e.heard()) > 60000, "its silence"); falls_back(e)
        yield "a station that sends silence: the tone, and not beside it"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def breaks(port):
    e = Waker(port, "breaks")
    try:
        e.main(10); e.plan((3, 1, "", e.station.kept())); e.until(lambda: len(e.heard()) > 200000 and not e.station.on, "it breaks off"); assert not e.loud(); falls_back(e, ("it dropped",), 14)
        yield "a station that breaks off after some seconds: the tone"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def others(port):
    """What moved, and what else happens while the station plays"""
    e = Waker(port, "plays")
    try:
        e.main(10); e.plan((3, 1, "", e.station.kept("http://127.0.0.1:9/old"))); e.until(lambda: e.station.on == 1 and len(e.heard()) > 60000, "the station at its new address"); assert not e.loud()
        yield "a station whose address moved since is found again"
        e.button(); e.until(lambda: not e.left(), "the end"); e.plan((3, 1, "work", e.station.kept()), (0, 6, "")); e.until(lambda: e.station.on == 1, "the station"); e.until(e.loud, "the timer's ring"); e.until(lambda: not e.station.on, "the station gives way"); assert e.left() and not e.log().split("work rings")[-1].count("alarm: off")
        yield "a timer that ends meanwhile is heard: the tone, for both"
        e.button(); e.until(lambda: not e.left(), "the end"); n = len(e.loud()); e.plan((3, 1, "work", e.station.kept())); e.until(lambda: e.station.on == 1 and len(e.heard()) > 60000, "the station"); assert "stopped" in json.dumps(e.say("Stop the radio.", "radio", action="stop")); e.until(lambda: len(e.loud()) > n, "the tone", 15); assert e.left()
        yield "who stops only the radio is still woken"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


class Quiet(Clock):
    """A volume that was asked for until some time"""
    def __init__(self, port, config="", **env):
        self.script = Script(); self.speaker = os.path.join(tempfile.mkdtemp(), "speaker"); super().__init__(port, self.script, config, HASSMIC_FAKE_SPEAKER=self.speaker, **env); self.stop(); self.main(40); self.start()
    def shows(self): self.page(); return self.browser.state()
    vol = lambda self: self.shows()["volume"]
    row = lambda self, name: next(s for s in self.shows()["settings"] if s["name"] == name)
    ends = lambda self, name="volume": self.row(name).get("until", 0)
    def set(self, **what): self.page(); assert self.browser.set(**what)["applied"] == len(what), what
    def until_then(self, to=1, **more):
        """the AI has it at TO (0 to 10): what it was told, and how often it was asked"""
        self.script[:] = [use("set_volume", how="to", amount=to, scale="0 to 10", **more)]; asked, words = self.ask("Quietly."); self.last = time.time()
        return json.loads(asked[1]["messages"][-1]["content"][0]["content"]) if len(asked) > 1 else {}, len(asked), words
    def kept(self): self.until(lambda: os.path.exists(self.f("volume.music")) and self.read("volume.music") == 10, "the volume on the flash (once a second)")
    def killed(self): self.kept(); self.again()
    def again(self): self.stop(signal.SIGKILL); self.start(); self.browser = Browser(self.port + 1, self.browser.sk); assert self.browser.login() == "approved", "the browser is not known any more"
    def stays(self, at, seconds): time.sleep(max(0, self.last + seconds - time.time())); assert self.vol() == at, (self.vol(), at)
    def back(self, at, seconds=14): self.until(lambda: self.vol() == at, f"the volume at {at}", seconds); assert not self.ends(), self.ends()


def until(port):
    """A volume with an end: it goes back by itself, and never over somebody's own"""
    e = Quiet(port)
    try:
        e.set(volume=80); assert e.until_then(seconds=11, answer="Quiet for a while.")[1:] == (1, "Quiet for a while."); assert 0 < e.ends() - time.time() < 11 and e.vol() == 10, e.ends()
        e.killed(); assert e.vol() == 10 and not e.shows()["night"]["active"]; e.seen.clear(); e.back(80); assert not e.seen and e.until(lambda: not os.path.exists(e.f("night")), "its file gone") is not False
        yield "back at its time, also after a restart, without a word and without the AI"
        e.until_then(seconds=5); e.set(volume=30); assert not e.ends(); e.stays(30, 7); assert not os.path.exists(e.f("night"))
        yield "changed by somebody meanwhile: that stays"
        e.until_then(seconds=5); e.until_then(); e.stays(10, 6); e.set(volume=80)
        yield "asked for again without an end: for good"
        told, n, _ = e.until_then(seconds=4); assert n == 2 and told["was"] == 8 and told["goes_back_at"], told; e.until_then(2, seconds=7); e.stays(20, 4); e.back(80)
        yield "another volume and another end: back to what it was before the first"
        told, n, words = e.until_then(0, answer="Muted."); assert told["microphone"] == "on" and n == 2 and words == "Fine.", (told, n, words); e.set(volume=80)
        yield "at 0 the AI is told whether the microphone listens, before anything is said of it"
        told = e.until_then(at="2021-01-01T07:00")[0]; assert "over already" in told["error"] and e.vol() == 80, told
        far = time.localtime(time.time() + 3 * 86400); told, n, _ = e.until_then(at=time.strftime("%Y-%m-%dT07:00", far), answer="Until then."); assert n == 2 and told["goes_back_at"].endswith(time.strftime("%Y-%m-%d 07:00", far)), told
        yield "an end that is over: nothing is done; one days off: the AI is told which day that is"
        assert e.vol() == 10 and e.main() == 80; e.kept(); e.plan((3, 1, "")); e.until(e.rings, "the ring"); time.sleep(1); assert e.main() == 80, e.main(); e.button(); e.until(e.ended, "its end"); assert e.vol() == 10
        n = e.rings(); e.plan((0, 1, "")); e.until(lambda: e.rings() > n, "the timer"); time.sleep(1); assert e.main() == 80 and e.vol() == 10, (e.main(), e.vol()); e.button()
        yield "an alarm and a timer ring as loud as without it"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


DND, WAKE = "do_not_disturb", "wake_sound"
class Settings(Quiet):
    """What the table of settings lets a voice change, for good or until some time"""
    def value(self, name=DND): row = self.row(name); return row["value"], bool(row.get("until"))
    def tool(self, name, **args):
        self.script[:] = [use(name, **args)]; asked, words = self.ask("Do it.")
        return json.loads(asked[1]["messages"][-1]["content"][0]["content"]) if len(asked) > 1 else {}, len(asked), words
    def change(self, to, name=DND, **more): return self.tool("change_setting", setting=name, to=to, **more)
    def told(self, name=DND): return self.tool("speaker_state")[0][name]
    def comes(self, value, why, seconds=12, name=DND): self.until(lambda: self.value(name) == (value, False), why, seconds)
def scene(run):
    def play_(port):
        now = time.localtime(); clock = lambda hours: f"{(now.tm_hour + hours) % 24:02}:{now.tm_min:02}"; step = os.path.join(tempfile.mkdtemp(), "step"); open(step, "wb").write(struct.pack("q", 0))
        e = Settings(port, f"night_mode=off\nnight_from={clock(-2)}\nnight_until={clock(2)}\n", LD_PRELOAD=f"{ROOT}/build/clockstep.so", CLOCKSTEP=step); e.step = step
        try: yield from run(e)
        except BaseException: print(e.log()[-3000:]); raise
        finally: e.proc.kill()
    play_.__name__ = run.__name__; return play_


@scene
def alone(e):
    assert e.change("on", seconds=12, answer="Nobody will disturb you.")[1:] == (1, "Nobody will disturb you.") and e.value() == (1, True) and 0 < e.ends(DND) - time.time() < 12 and e.row(DND)["then"] == "off"
    e.again(); assert e.value() == (1, True); told = e.told(); assert told["is"] == "on" and told["until"] and told["then"] == "off", told
    n = e.rings(); e.script[:] = [use("set_timer", seconds=1, label="")]; e.ask("A second."); e.until(lambda: e.rings() > n, "the timer rings all the same"); e.button(); e.comes(0, "its end"); assert not os.path.exists(e.f("night")) and e.told() == {"is": "off"}
    yield "do not disturb for a while: over a restart, told as it is, timers ring; and off again by itself"


@scene
def put_right(e):
    def put(by): open(e.step, "r+b").write(struct.pack("q", by))
    e.change("on", seconds=8); put(1200); time.sleep(3); assert e.value() == (1, True) and e.ends(DND) - time.time() > 1195, e.ends(DND) - time.time(); e.comes(0, "its end")
    e.change("on", at=time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 1900))); put(2400); e.comes(0, "a time of day that is over", 5)
    yield "the clock is put right meanwhile: an hour stays an hour, and eight o'clock is eight o'clock"


@scene
def by_hand(e):
    e.set(do_not_disturb="on"); e.change("on", seconds=3); e.comes(0, "on already, and off at the end")
    e.change("off", seconds=2); time.sleep(4); assert e.value() == (0, False), e.value(); e.change("on", seconds=600); e.change("off", seconds=2); time.sleep(4); assert e.value() == (0, False), e.value()
    e.set(do_not_disturb="on"); e.change("off", seconds=2); assert not e.value()[0]; e.comes(1, "on for good, but for a while")
    e.change("on", seconds=4); e.set(do_not_disturb="off"); assert e.value() == (0, False); e.set(do_not_disturb="on"); assert e.value() == (1, False); time.sleep(5); assert e.value() == (1, False)
    e.change("on", seconds=600); assert e.change("off", answer="I'm back.")[1] == 1 and e.value() == (0, False); e.until(lambda: not os.path.exists(e.f("night")), "nothing is kept of it", 5)
    yield "on already: off at its end; off for a while: on again only if it was on for good; switched by hand meanwhile: that stays; \"you may talk again\": at once, and for good"


@scene
def which(e):
    e.set(wake_sound="auto"); e.change("off", WAKE, seconds=3); assert e.value(WAKE) == (0, True) and e.row(WAKE)["then"] == "auto"; e.comes(2, "the wake sound as it was", name=WAKE)
    assert "no such setting" in e.change("on", "mute")[0]["error"] and "no such setting" in e.change("on", "plugins")[0]["error"] and not e.row("mute")["value"]
    assert "not a value" in e.change("loud")[0]["error"] and "over already" in e.change("on", at="2021-01-01T07:00")[0]["error"] and e.value() == (0, False)
    told, n, _ = e.change("on", at=time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 3 * 86400)), answer="Until then."); assert n == 2 and told["is"] == "on" and told["until"], told
    yield "the wake sound too; no other setting, no value that it does not take, no time that is over; a day further off is told to the AI"


@scene
def in_the_night(e):
    e.change("on", seconds=4); e.set(night_mode="on"); time.sleep(5); assert e.value() == (1, False); e.set(night_mode="off"); e.comes(0, "the morning")
    e.set(night_mode="on"); e.change("off", seconds=3); assert e.value() == (0, True) and e.row(DND)["then"] == "on"; e.comes(1, "the night's again"); e.set(night_mode="off"); e.comes(0, "the morning")
    yield "beside night mode: its end in the night leaves the night's, and the morning is as the day was"


def nights(port):
    """The same, and night mode"""
    now = time.localtime(); clock = lambda hours: f"{(now.tm_hour + hours) % 24:02}:{now.tm_min:02}"
    e = Quiet(port, f"night_mode=off\nnight_from={clock(-2)}\nnight_until={clock(2)}\n")
    try:
        e.until_then(seconds=7); e.set(night_mode="on"); assert e.shows()["night"]["active"]; e.stays(10, 5); e.back(20); e.set(night_mode="off"); e.back(40)
        yield "a night that begins meanwhile: its volume after it, and the day's in the morning"
        e.set(night_mode="on"); e.until_then(seconds=6); e.set(night_mode="off"); e.killed(); assert not e.shows()["night"]["active"]; e.stays(10, 4); e.back(40)
        yield "a night that ends meanwhile: the day's after it"
        e.until_then(seconds=60); e.set(volume=30); e.set(night_mode="on"); e.back(20); e.set(night_mode="off"); e.back(30)
        yield "somebody changed it before the night: the night's as ever, and theirs in the morning"
        e.set(night_mode="on"); e.until_then(seconds=4); e.set(volume=60); e.stays(60, 6); e.set(night_mode="off"); time.sleep(1.5); e.back(60)
        yield "somebody changed it in the night: that stays, in the morning too"
        open(e.speaker, "w").write("absolute 70\n"); e.back(70); told, n, words = e.until_then(seconds=3, answer="Until then."); assert n == 2 and told["volume"] == 1 and "goes_back_at" not in told and "Bluetooth" in told["note"], told
        e.stays(10, 5); open(e.speaker, "w").write("none\n"); e.back(60)
        yield "on a Bluetooth speaker: its volume is changed for good, the AI is told, and the Echo's own stays"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def stepped(port):
    """The Echo's clock is put right while a timer runs (tests/clockstep.c, as Home Assistant or a time server do)"""
    script = Script(); step = os.path.join(tempfile.mkdtemp(), "step"); off = [0]; open(step, "wb").write(struct.pack("q", 0))
    e = Clock(port, script, LD_PRELOAD=f"{ROOT}/build/clockstep.so", CLOCKSTEP=step)
    def late(by):
        """a timer of ten seconds, the clock put elsewhere BY seconds: how long after its time it rings"""
        n = e.rings(); script[:] = [use("set_timer", seconds=10, label="")]; e.ask("Ten seconds."); t, = e.left(); end = t["due"] - off[0]; off[0] += by
        with open(step, "r+b") as f: f.write(struct.pack("q", off[0]))
        e.until(lambda: e.rings() > n, "the ring", 25); s = time.time() - end; e.button(); e.until(lambda: e.ended() > n, "its end"); return s
    try:
        s = late(1200); assert -1 < s < 2, s
        yield "put forward by twenty minutes: a timer rings when its time is over, not at once"
        s = late(-1200); assert -1 < s < 2, s
        yield "put back: not twenty minutes late"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


MICS = "mute"
class Deaf(Settings):
    """"Stop listening": the microphones off, for good or until some time"""
    def off(self, words="Until then.", before=lambda: None, **args):
        """an AI has them switched off, once BEFORE was done: what it was told"""
        def first(h): before(); out = json.dumps(use("stop_listening", **args)).encode(); h.send_response(200); h.send_header("Content-Length", str(len(out))); h.end_headers(); h.wfile.write(out)
        self.script[:] = [first, text(words)]; asked, said = self.ask("Stop listening."); told = json.loads(asked[1]["messages"][-1]["content"][0]["content"]); assert said == words, said
        return told
    def hears(self):
        """whether the wake word opens the microphones, and then a question gets an answer"""
        opened = lambda: self.log().count("idle -> listening"); self.idle(); n = opened(); self.seen.clear(); self.proc.send_signal(signal.SIGUSR1); time.sleep(1)
        if opened() == n: assert not self.seen; return False
        self.room(True); self.until(self.said, "an answer"); self.room(False); self.idle(); return True
    is_off = lambda self, ends: self.value(MICS) == (1, ends)
def deaf(run):
    def play_(port):
        e = Deaf(port)
        try: yield from run(e)
        except BaseException: print(e.log()[-3000:]); raise
        finally: e.proc.kill()
    play_.__name__ = run.__name__; return play_


@deaf
def deaf_hour(e):
    told = e.off("Not for a while. Is that all right?", seconds=14); end = e.ends(MICS); assert told["microphone"] == "off" and time.strftime("%H:%M", time.localtime(end)) in told["listens_again"] and "error" not in told and e.is_off(True) and not e.value()[0], told
    e.set(separate_volumes="on"); assert "soft mute: 0" not in e.log() and e.is_off(True), "another setting switched them on for a moment"
    assert not e.hears() and "muted: the conversation" in e.log(); e.again(); assert e.is_off(True) and not e.hears() and time.time() < end, "the scene took longer than the time asked for"
    yield "for a while: the answer is said, no question after it opens the microphone, and the wake word does nothing, also after a restart"
    e.until(lambda: e.value(MICS) == (0, False), "its end"); assert time.time() >= end - 1 and e.hears(); e.until(lambda: not os.path.exists(e.f("night")), "nothing is kept of it", 5); e.again(); assert e.hears()
    yield "then it listens again by itself, and after the next restart too"


@deaf
def deaf_for_good(e):
    told = e.off(); assert told["listens_again"].startswith("only when") and "twice" in told["by_hand"] and e.is_off(False), told
    n = e.rings(); e.plan((0, 1, "")); e.until(lambda: e.rings() > n, "the timer"); time.sleep(0.5); e.proc.send_signal(signal.SIGHUP); e.until(e.ended, "\"stop\" ends it, heard in the Echo alone"); time.sleep(1); assert not any(s[0] == "heard" for s in e.seen) and e.read_config(MICS) == "on"
    yield "without a time: off, also after a restart; a timer rings, and \"stop\" still ends it"
    e.set(mute="off"); assert e.hears()
    yield "until somebody switches it on by hand"


@deaf
def deaf_by_hand(e):
    e.off(seconds=5); e.set(mute="off"); assert e.value(MICS) == (0, False); e.set(mute="on"); assert e.is_off(False); time.sleep(6); assert e.is_off(False), e.value(MICS); e.set(mute="off")
    yield "switched by hand meanwhile: that stays, and the end that was asked for is forgotten"
    over = lambda: e.log().count("listening -> thinking"); n = over(); told = e.off(before=lambda: (e.until(lambda: over() > n, "the request's end"), e.set(mute="on")), seconds=2); assert "already" in told["note"] and told["listens_again"].startswith("only when") and e.is_off(False), told; time.sleep(3.5); assert e.is_off(False); e.set(mute="off")
    yield "off by hand before: it stays off, whatever time an AI asks for"
    assert "no such setting" in e.change("on", MICS)[0]["error"] and e.value(MICS) == (0, False)
    told = e.off(at="2021-01-01T07:00"); assert "over already" in told["error"] and "still on" in told["error"] and e.value(MICS) == (0, False), told
    yield "no other tool switches it, and of what was not done the AI is told that the microphones are on"


@deaf
def deaf_no_clock(e):
    e.off(seconds=9); e.stop(signal.SIGKILL); e.write("clock-from", ""); e.start(); time.sleep(10); assert e.is_off(True) and not e.hears(); yield "started again without knowing the time, long after its end: it stays off"
    e.write("clock-from", "ntp"); e.until(lambda: e.value(MICS) == (0, False), "the time is known", 90); yield "and listens again once it knows the time"
    e.write("clock-from", ""); e.stop(); e.start(); told = e.off(seconds=60); assert "does not know the time" in told["error"] and "still on" in told["error"] and e.value(MICS) == (0, False), told
    yield "asked while it does not know the time: not done, and said so"


def until_done(port):
    """A reminder that is said again until somebody says it is done, in Do not disturb as any other"""
    script = Script(); e = Clock(port, script, config="do_not_disturb=on\n"); ntfy = Ntfy(); PILL = "Here's your reminder: pill. Again: pill."
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words); return json.loads(e.counted()[1]["messages"][-1]["content"][0]["content"])
    def times(what=PILL): return len([w for w in e.said() if w == what])
    def soon(**more):
        """the ten minutes are over, in the middle of which the Echo was started again"""
        t, = e.left(); assert 590 < t["snoozed"] - time.time() <= 600, t; e.stop(signal.SIGKILL); e.seen.clear(); e.write("direct-timers.json", json.dumps([{**t, "snoozed": int(time.time()) + 1, **more}])); e.start()
    def waits(said): e.until(lambda: e.left() and e.left()[0]["said"] == said and e.left()[0]["snoozed"], f"that it was said, {said}"); time.sleep(0.4); assert times() == 1, e.said()
    at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 7200))
    try:
        setting(e, ntfy.at); assert e.browser.call("POST", "/api/phone", b"rings on")[0] == 200
        assert "carry_out" in say("Do it until done.", "set_reminder", text="x", at=at, until_done=True, carry_out=True)["error"] and not e.page()["timers"]
        a = say("Keep reminding me.", "set_reminder", text="pill", at=at, repeat=DAILY, until_done=True); assert a["until_done"], a; x, = say("What is set?", "list_timers")["here"]["timers_and_reminders"]; assert x["until_done"] and "waits_for_done" not in x and e.page()["timers"][0]["until_done"], x
        say("And the bins.", "set_reminder", text="bins", at=at); assert [t.get("until_done") for t in e.left()] == [1, None] and say("Not the bins.", "cancel_timer", number=2, kind="reminder", times="all") == {"cancelled": 1}
        a = say("And the plants.", "set_reminder", text="plants", at=at); n = a["number"]; a = say("Keep reminding me about that.", "change_timer", kind="reminder", number=n, until_done=True); assert a.get("until_done") and [t.get("until_done") for t in e.left()] == [1, 1], (a, e.left())
        say("Not the plants.", "cancel_timer", number=n, kind="reminder", times="all"); say("Ten minutes.", "set_timer", seconds=600); assert "until_done" in say("Until it is done.", "change_timer", kind="timer", until_done=True)["error"]; say("No timer.", "cancel_timer", number=0, kind="timer")
        yield "set when the user wants it, listed and on the page; not for a routine, and no other reminder has it"
        due = int(time.time()) + 1; e.stop(); t = {**e.left()[0], "due": due, "minute": time.localtime(due).tm_hour * 60 + time.localtime(due).tm_min}; e.seen.clear(); e.write("direct-timers.json", json.dumps([t])); e.start(); waits(1); soon(); waits(2); assert e.left()[0]["due"] == due, e.left()
        yield "said, and ten minutes later again, over a restart"
        x, = say("What is set?", "list_timers")["here"]["timers_and_reminders"]; assert x["waits_for_done"], x; a = say("I took it.", "cancel_timer", number=1, kind="reminder", times="all"); t, = e.left()
        assert a["still_set"][0]["comes_again"] and not t["snoozed"] and not t["said"] and t["until_done"] and abs(t["due"] - due - 86400) <= 3600 + 60, (a, t); assert not ntfy.got
        yield "done: it ends for today, and begins anew tomorrow"
        e.stop(); e.seen.clear(); e.write("direct-timers.json", json.dumps([{**t, "due": int(time.time()) + 1}])); e.start(); waits(1); soon(said=4); waits(5); assert not ntfy.got; soon(); e.until(lambda: ntfy.got, "a text"); e.until(lambda: e.left()[0]["due"] > time.time() + 80000, "its next day"); time.sleep(0.6)
        assert [g[1] for g in ntfy.got] == ["I reminded you several times, and nobody said it is done: pill."] and not e.said() and not e.left()[0]["said"] and not e.left()[0]["snoozed"], (ntfy.got, e.said(), e.left())
        yield "nobody answers: five times, then one text to the phone and silence until tomorrow"
        voice = e.conf["speak"]["url"]; e.stop(); e.conf["speak"]["url"] = "http://127.0.0.1:9"; e.configure(); e.seen.clear(); e.write("direct-timers.json", json.dumps([{"number": 1, "reminder": 1, "total": 0, "due": int(time.time()) + 1, "text": "pill", "until_done": 1}])); e.start()
        e.until(lambda: "pill rings" in e.log() and e.left()[0].get("unsaid"), "the ring"); assert not e.left()[0]["said"]; e.stop(); e.conf["speak"]["url"] = voice; e.configure(); e.start(); waits(1)
        assert say("Done.", "cancel_timer", number=1, kind="reminder", times="all")["stopped"] and not e.left(); yield "without a voice it does not count as said; one for once is gone when it is done"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


if __name__ == "__main__": play([rings, quiet, low, named, held, snooze, change, repeats, missed, clocks, busy, talk, stepped, radio, nowhere, mute, hush, breaks, others, ring, skip, shown, until, nights, alone, put_right, by_hand, which, in_the_night, deaf_hour, deaf_for_good, deaf_by_hand, deaf_no_clock, until_done], 26800)
