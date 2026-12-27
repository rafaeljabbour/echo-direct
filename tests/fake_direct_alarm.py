#!/usr/bin/env python3
"""Direct mode's alarm clock, on build/hassmic-host: it rings until it is stopped, and whatever else is wrong, it rings.
`fake_direct_alarm.py [scene ...]`; the scenes run at the same time."""
import array, json, math, os, re, signal, struct, sys, tempfile, threading, time, wave
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import ROOT, Echo, play, text, use
from webclient import SLOW

WEEK = ["mon", "tue", "wed", "thu", "fri", "sat", "sun"]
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


def snooze(port):
    """By voice and on the page"""
    script = []; e = Clock(port, lambda service, j: script.pop(0) if script else text("Fine."), config="timer_stop_any=on\n")
    told = lambda: json.loads(e.asked()[1]["messages"][-1]["content"][0]["content"])
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words); return told()
    try:
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 7200)); a = say("Wake me.", "set_alarm", at=at, repeat=["mon", "thu"]); assert a["repeat"] == ["mon", "thu"], a
        assert time.localtime(e.left()[0]["due"]).tm_wday in (0, 3) and a["at"].endswith(at[-5:]), a
        a = say("What is set?", "list_timers")["timers_and_reminders"]; assert [(x["kind"], x["repeat"]) for x in a] == [("alarm", ["mon", "thu"])], a
        assert "repeat is" in say("Wake me.", "set_alarm", at=at, repeat=["someday"])["error"] and "over already" in say("Wake me.", "set_alarm", at="2021-01-01T07:00")["error"] and len(e.left()) == 1
        assert say("Cancel all timers.", "cancel_timer", number=0, kind="timer")["error"] and len(e.left()) == 1 and say("Cancel my alarm.", "cancel_timer", number=0, kind="alarm") == {"cancelled": 1} and not e.left()
        yield "set, listed and cancelled by voice; to cancel all timers leaves the alarm"
        e.page(); assert "no alarm" in say("Snooze.", "ringing", do="snooze")["here"]["error"]         # (the browser is let in now: while it rings, the press ends the ring)
        due = int(time.time()) + 1; e.plan((3, 1, "work", {"days": 127, "due": due})); e.until(e.rings, "the ring"); say("Snooze.", "ringing", do="snooze")
        t = e.left()[0]; assert 520 < t["snoozed"] - time.time() <= 540 and t["due"] == due and e.log().count("volume:") >= 2, t
        assert "no alarm" in say("Snooze.", "ringing", do="snooze")["here"]["error"] and e.left()[0] == t; time.sleep(0.5); assert e.rings() == 1
        yield "snooze: nine minutes, once, also where any request ends a timer's ring"
        t["snoozed"] = int(time.time()) + 1; e.stop(); e.write("direct-timers.json", json.dumps([t])); e.start(); e.until(lambda: e.rings() == 2, "it rings again")
        a = e.page()["timers"][0]; assert a["rings"] and a["kind"] == "alarm" and a["repeat"] == WEEK, a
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
    script = []; e = Clock(port, lambda service, j: script.pop(0) if script else text("Fine."))
    def say(words, name, **args): script[:] = [use(name, **args)]; e.ask(words); return json.loads(e.asked()[1]["messages"][-1]["content"][0]["content"])
    hour = lambda h: time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + h * 3600)); left = lambda t: t["due"] - time.time()
    try:
        assert "none of that kind" in say("Five minutes more.", "change_timer", kind="timer", add_seconds=300)["error"]
        say("Ten minutes for the pasta.", "set_timer", seconds=600, label="pasta"); a = say("Five minutes more.", "change_timer", kind="timer", add_seconds=300); t, = e.left()
        assert a["changed"] and a["text"] == "pasta" and 880 < left(t) <= 900 and t["total"] == 900, (a, t)
        say("No, four minutes from now.", "change_timer", kind="timer", number=t["number"], seconds=240); t, = e.left(); assert 220 < left(t) <= 240 and t["total"] == 240, t
        assert "cancel_timer" in say("Ten minutes less.", "change_timer", kind="timer", add_seconds=-600)["error"] and "what should" in say("Change it.", "change_timer", kind="timer")["error"] and e.left() == [t]
        yield "a timer: more, less, or anew; the one there is needs no number"
        a = say("And one for the eggs.", "set_timer", seconds=300, label="eggs"); assert [x["text"] for x in a["also_set"]] == ["pasta"], a; a = say("One minute more.", "change_timer", kind="timer", add_seconds=60); assert "which" in a["error"] and [x["text"] for x in a["timers_and_reminders"]] == ["pasta", "eggs"], a
        n = e.page()["timers"][1]["number"]; assert e.browser.call("POST", "/api/direct", b'plan {"kind":"timer","number":%d,"add_seconds":300}' % n)[0] == 200 and 560 < left(e.left()[1]) <= 600; assert e.browser.call("POST", "/api/direct", b'plan {"kind":"timer","number":99,"add_seconds":300}')[0] == 400
        yield "the second is set and the AI told of the first; it is told both when it does not say which, and the page has a button"
        say("Forget them.", "cancel_timer", number=0, kind="all"); H7 = hour(7); say("Wake me.", "set_alarm", at=hour(5), label="work"); a = say("No, make it later.", "change_timer", kind="alarm", at=H7, repeat=[], seconds=0, add_seconds=0, text="", number=0); t, = e.left(); assert a["at"].endswith(H7[-5:]) and 6.9 < left(t) / 3600 <= 7 and t["text"] == "work", (a, t)
        a = say("On every day.", "change_timer", kind="alarm", repeat=WEEK); t, = e.left(); assert t["days"] == 127 and left(t) < 86400 and a["at"].endswith(H7[-5:]) and a["repeat"] == WEEK, (a, t)
        day = time.strftime("%a", time.localtime(time.time() + 7 * 3600 + 3 * 86400)).lower(); say("Only then.", "change_timer", kind="alarm", repeat=[day]); t, = e.left(); assert 3.2 < left(t) / 86400 < 3.4, t
        say("Every day after all, and call it run.", "change_timer", kind="alarm", repeat=WEEK, text="run"); t, = e.left(); assert left(t) < 86400 and t["text"] == "run", t
        assert "seconds" in say("Longer.", "change_timer", kind="alarm", add_seconds=60)["error"] and "over already" in say("Once, in 2021.", "change_timer", kind="alarm", at="2021-01-01T07:00", repeat=["once"])["error"] and e.left() == [t]
        yield "an alarm: its time, its days, its words; the first of the new days, and what was not named stays"
        due = int(time.time()) + 1; t["due"] = due; e.stop(); e.write("direct-timers.json", json.dumps([t])); e.start(); e.until(e.rings, "the ring"); n = e.rings(); say("In two hours.", "change_timer", kind="alarm", at=hour(2)); e.until(lambda: not e.page()["timers"][0]["rings"], "the ring's end")
        t, = e.left(); assert 1.9 < left(t) / 3600 <= 2 and not t["began"], t; time.sleep(0.6); assert e.rings() == n
        yield "one that rings right now stops, and rings at its new time"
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
        assert [x["repeat"] for x in t] == [[], WEEK, WEEK[:5], [WEEK[time.localtime(noon(1)).tm_wday]]], t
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
        gate.set(); e.until(lambda: e.said() == ["Fine."], "the answer"); e.until(e.loud, "the ring after it"); time.sleep(1.5); assert len(e.asked()) == 1 and not e.ended(), e.asked()
        yield "due while an AI thinks: it rings as soon as the answer was said"
        e.button(); e.until(lambda: len(e.asked()) == 2, "the routine"); assert "Tell me the weather." in json.dumps(e.asked()[1]), e.asked()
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


def stepped(port):
    """The Echo's clock is put right while a timer runs (tests/clockstep.c, as Home Assistant or a time server do)"""
    script = []; step = os.path.join(tempfile.mkdtemp(), "step"); off = [0]; open(step, "wb").write(struct.pack("q", 0))
    e = Clock(port, lambda service, j: script.pop(0) if script else text("Fine."), LD_PRELOAD=f"{ROOT}/build/clockstep.so", CLOCKSTEP=step)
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


if __name__ == "__main__": play([rings, quiet, named, snooze, change, missed, clocks, busy, talk, stepped], 26800)
