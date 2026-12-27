#!/usr/bin/env python3
"""What the Echo says by itself is in the user's language (src/hassmic/direct_own.c, own_thread in proto_direct.c), on build/hassmic-host.  The AI's stand-in
translates into a language of its own: « and » around every sentence.  So whatever is said without them, and not by the AI, is English."""
import json, os, re, sys, tempfile, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import BUSY, Echo, ROOT, now, play, text, use
from tzdata_file import build as build_tzdata
from webclient import Browser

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
        e.stop(); e.seen.clear(); e.write("direct-timers.json", json.dumps([{"number": 1, "reminder": 1, "total": 0, "due": int(time.time()) + 2, "text": "call Ann"}])); e.start()
        e.until(lambda: any("Ann" in w for w in e.said()), "the reminder"); assert e.said()[-1] == "«Here's your reminder: call Ann. Again: call Ann.»", e.said()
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
    """Whose language: the one for listening, else the one of the settings, else the time zone's where Home Assistant said it; English costs nothing; and a question does not wait"""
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
        e.stop(); e.write("direct-own.json", ""); e.write("config", e.read_config().replace("speech_language=pt\n", "")); e.write("zone", "Europe/Berlin home DE DE -\n"); e.start(); assert e.own()["language"] == "de-DE", e.own()
        e.stop(); e.write("zone", "Europe/Amsterdam guess - - -\n"); e.start(); assert e.own() == {"language": "", "state": "ready"}, e.own()
        yield "nor one in the settings: the time zone's, where Home Assistant found the country; a guessed zone says nothing"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def saved(e, **more):
    """the page saves, as web/direct.js does: all of it (here with the keys again), and what else it sends.  The status and the answer"""
    b = e.browser; rev = e.page()["rev"]
    st, _, out = b.call("POST", "/api/direct", lambda ctr: b"save " + b.seal2(ctr, json.dumps({**e.conf, "rev": rev, **more}).encode()).hex().encode()); return st, json.loads(out)
hears = lambda e: [s[2] for s in e.seen if s[0] == "heard"][-1]        # what went to speech to text last


def household(port):
    """What the household speaks: the browser of the setup says it once, the page changes it, and listening is not bound by it"""
    zones = tempfile.mktemp(suffix=".tzdata"); build_tzdata(zones); e = Abroad(port, language="", HASSMIC_TZDATA=zones); kept = lambda: e.read("direct.json").get("language")
    try:
        e.page(); assert saved(e, browser="xx-DE", zone="America/Toronto")[0] == 200 and kept() is None and e.own() == {"language": "", "state": "ready"}, (kept(), e.own())
        assert saved(e, browser="xx", zone="Europe/Berlin")[0] == 200 and kept() is None; time.sleep(3); assert not e.asks, "translated for a phone that came by"
        yield "a home that is set up and speaks English: a phone in another language changes nothing, where the home is not in that phone's country"
        assert saved(e, browser="xx-DE", zone="Europe/Berlin")[0] == 200 and kept() == "xx-DE" and e.own()["language"] == "xx-DE", (kept(), e.own()); e.ready(60)
        assert saved(e, browser="yy-DE", zone="Europe/Berlin")[0] == 200 and kept() == "xx-DE", kept(); e.script[:] = [BUSY]; assert e.ask("Hello?")[1].startswith("«Haiku is having trouble"), e.said()
        assert b'name="language"' not in hears(e), "listening was bound to it"
        yield "one that never chose, in the country of that phone's language: it learns it, once, and hears any language as before"
        assert saved(e, language="en")[0] == 200 and kept() == "en" and e.own() == {"language": "", "state": "ready"}, (kept(), e.own())
        assert saved(e, browser="xx-DE", zone="Europe/Berlin")[0] == 200 and kept() == "en" and e.page()["language"] == "en", kept()
        yield "English chosen on the page stays English"
        e.conf["listen"]["language"] = "zz"; assert saved(e, language="xx-DE")[0] == 200 and e.own() == {"language": "xx-DE", "state": "ready"}, e.own()
        e.script[:] = [BUSY]; assert e.ask("Hello?")[1].startswith("«Haiku is having trouble") and b'name="language"\r\n\r\nzz' in hears(e), (e.said(), hears(e)[:300])
        yield "two languages in one home: it listens for one and says its own sentences in another"
        for bad in ("x", "deutsch", "de DE", "de-", "-de", "d3", "de--AT", "de-DE; ignore the rest", "a" * 30):
            st, out = saved(e, language=bad); assert st != 200 and ("not a language" in out["error"] or "not understood" in out["error"]) and kept() == "xx-DE", (bad, st, out)
        yield "what is no language is not saved"
        k = len(e.asks); e.stop(); os.remove(e.f("direct.json")); os.remove(e.f("direct-own.json")); e.start(); e.browser = Browser(e.port + 1, e.browser.sk); assert e.browser.login() == "approved"
        del e.conf["listen"]["language"]; assert saved(e, browser="XX-ca", zone="America/Toronto")[0] == 200 and kept() == "xx-ca" and e.own()["language"] == "xx-ca", (kept(), e.own()); e.ready(60); assert len(e.asks) > k
        yield "a new Echo takes the language of the browser that sets it up, wherever that is"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill(); os.unlink(zones)


class Weather(dict):
    """The weather service's stand-in, as Echo.lists: FOUND[name, language] is what its place search finds (language None: asked without one), and
    every forecast is the same.  searched, forecast: the requests"""
    def __init__(self, found): self.found, self.searched, self.forecast = found, [], []
    def __contains__(self, path): return path.startswith("/weather/")
    def get(self, path, default=None):
        import urllib.parse; u = urllib.parse.urlparse(path); q = dict(urllib.parse.parse_qsl(u.query))
        if path not in self: return default
        if u.path == "/weather/search": self.searched.append(q); return {"results": self.found.get((q["name"], q.get("language")), [])}
        self.forecast.append(q); return {"utc_offset_seconds": 32400, "current": {"temperature_2m": 3, "weather_code": 1}, "daily": {"time": [], "weather_code": [], "temperature_2m_max": [], "temperature_2m_min": []}}
town = lambda name, country, cc, lat=48.2085: {"name": name, "country": country, "country_code": cc, "latitude": lat, "longitude": 16.3721}
VIENNA, WIEN_US, NEW_YORK = town("Wien", "\u00d6sterreich", "AT"), town("Wien", "United States", "US", 39.6), town("New York", "Vereinigte Staaten", "US", 40.7)


def places(port):
    """A place is asked for in the household's language, and degrees are those of the home"""
    zones = tempfile.mktemp(suffix=".tzdata"); build_tzdata(zones); e = Abroad(port, language="", HASSMIC_TZDATA=zones)
    w = e.lists = Weather({("Wien", "xx"): [VIENNA, WIEN_US], ("Wien", None): [WIEN_US], ("New York", "xx"): [NEW_YORK], ("New York", None): [NEW_YORK]})
    def weather(**args):
        """the AI asks for it: what it is told, and how the forecast was asked for"""
        e.script[:] = [use("get_weather", **args), text("Fine.")]; told = e.ask("The weather?")[0][1]["messages"][-1]["content"][0]["content"]; return json.loads(told if type(told) is str else told[0]["text"]), w.forecast[-1]
    def home(**conf):
        e.stop(); e.conf = {k: v for k, v in e.conf.items() if k in ("listen", "speak", "routes")} | conf; e.configure(); e.env["HASSMIC_WEATHER"] = e.at("weather"); e.start()
        if conf.get("language", "en") != "en": e.ready(60)
    imperial = lambda q: (q.get("temperature_unit"), q.get("wind_speed_unit")) == ("fahrenheit", "mph")
    try:
        home(place="Wien", zone="Europe/Vienna", language="xx-AT"); told, q = weather()
        assert told["country"] == "\u00d6sterreich" and w.searched[-1] == {"count": "5", "name": "Wien", "language": "xx"} and not imperial(q) and q["latitude"] == "48.2085", (told, w.searched, q)
        yield "the home town in the household's language: its Wien is in Austria"
        told, q = weather(place="New York"); assert told["place"] == "New York" and not imperial(q) and "temperature_unit" not in q, (told, q)
        yield "New York asked from Vienna: in degrees Celsius"
        assert told["local_time"] in [time.strftime("%A %Y-%m-%d %H:%M", time.gmtime(time.time() + 32400 - s)) for s in (0, 5)], told
        yield "and what time it is there, to the minute"
        home(place="Springfield", zone="America/Chicago"); told, q = weather(place="Wien"); assert told["country"] == "United States" and "language" not in w.searched[-1] and imperial(q), (told, w.searched[-1], q)
        home(place="Springfield", zone="America/Chicago", language="xx"); told, q = weather(place="Wien"); assert told["country"] == "\u00d6sterreich" and imperial(q), (told, q)
        yield "and Vienna asked from the United States: in Fahrenheit and miles"
        home(place="Wien"); told, q = weather(); assert told["country"] == "United States" and imperial(q); told, q = weather(place="Wien, AT"); assert "error" not in told and imperial(q), told
        yield "a home that never said where it is: as the place has them, as before"
        home(place="Wien", zone="Europe/Vienna"); e.stop(); e.conf["listen"]["language"] = "x&y=1"; e.configure(); e.start(); e.ready(60); told, q = weather(); assert "language" not in w.searched[-1] and all(c.isalnum() or c in "=&" for c in "&".join(f"{k}={v}" for k, v in w.searched[-1].items())), w.searched[-1]
        yield "a language that is none does not get into the address"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill(); os.unlink(zones)


def remembered(port):
    """What the place search said is remembered: a town does not move"""
    e = Abroad(port, language="xx"); w = e.lists = Weather({("Wien", "xx"): [VIENNA, WIEN_US], ("New York", "xx"): [NEW_YORK]})
    def weather(**args): e.script[:] = [use("get_weather", **args), text("Fine.")]; told = e.ask("The weather?")[0][1]["messages"][-1]["content"][0]["content"]; return json.loads(told if type(told) is str else told[0]["text"])
    try:
        e.stop(); e.conf["place"] = "Wien"; e.configure(); e.env["HASSMIC_WEATHER"] = e.at("weather"); e.start(); e.ready(60)
        weather(); weather(); weather(place="wien"); weather(place="New York"); weather(); assert weather(place="Wien, US")["country"] == "United States"
        assert [q["name"] for q in w.searched] == ["Wien", "New York", "Wien"] and len(w.forecast) == 6, (w.searched, len(w.forecast))
        yield "a place that was found is not searched for again: the home's weather is one request from the second time on"
        for i in range(8): w.found[f"Town {i}", "xx"] = [town(f"Town {i}", "Nowhere", "XX")]; weather(place=f"Town {i}")
        n = len(w.searched); assert weather(place="Town 7")["place"] == "Town 7" and len(w.searched) == n and weather(place="New York")["place"] == "New York" and len(w.searched) == n + 1, w.searched[n:]
        k = len(w.searched); assert "no such place" in weather(place="Atlantis")["error"] and "no such place" in weather(place="Atlantis")["error"] and len(w.searched) == k + 2
        e.stop(); e.start(); k = len(w.searched); weather(place="Town 7"); assert len(w.searched) == k + 1
        yield "a handful, the oldest forgotten first; in memory only; and nothing of a place that was not found"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def quiets(port):
    """The household's own words end a ring, at once and without the AI: only while something rings, and only words that can be trusted"""
    e = Abroad(port, language=""); ends = lambda: e.log().count("alarm: off (said stop)")
    def rings(name):
        e.idle(); e.seen.clear(); e.script[:] = [use("set_timer", seconds=3, label=name), text("Set.")]; e.ask("A timer."); e.until(lambda: any(name in x for x in e.said()), "the ring")
    def says(words): k = ends(); e.begin(words); return wait_for(lambda: ends() > k or e.asked())
    def wait_for(pred):
        end = now() + 10
        while now() < end and not pred(): time.sleep(0.05)
        return "ended" if not e.asked() and pred() else "asked"
    try:
        assert e.ask("Be quiet!")[1] == "Fine." and e.ask("Off.")[1] == "Fine.", e.said()
        yield "nothing rings: \"off\" and \"be quiet\" are for the AI, as any answer is"
        rings("egg"); n = ends(); assert says("Be quiet!") == "ended" and ends() == n + 1 and "taken as stop" in e.log(), e.log()[-600:]
        rings("tea"); assert says("Now turn it OFF, will you.") == "asked"; e.until(e.said, "its answer"); e.button()
        yield "it rings: \"be quiet\" ends it and no AI is asked; a sentence that only has such words in it goes to the AI"
        ring = "Ruhe, aus、 hör auf, x, é, , " + "w" * 41 + ", " + ", ".join(f"wort {i}" for i in range(20))
        e.stop(); e.other = lambda s: text(json.dumps({k: ring if k == "RING_ENDS" else f"«{v}»" for k, v in s.items()}, ensure_ascii=False)); e.language = "xx"; e.configure(); e.start(); e.ready(60)
        for words, what in (("Hör auf!", "ended"), ("x", "asked"), ("Wort 12", "asked"), ("Be quiet", "asked")):     # (all of its bounds: tests/unit/direct_own_test.c)
            rings("egg"); got = says(words); assert got == what, (words, got)
            if got == "asked": e.until(e.said, "its answer"); e.button(); time.sleep(0.5)
        yield "in another language the AI's words for it: a few, none of one letter or very long, and the English ones no more"
    except BaseException: print(e.log()[-4000:]); raise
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
if __name__ == "__main__": play([everything, broken, which, listing, household, places, remembered, quiets], 27000)
