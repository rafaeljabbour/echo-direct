#!/usr/bin/env python3
"""The wake word picked on the settings page (web.c wake_api) on build/hassmic-host, with Home Assistant (aioesphomeapi)
beside it: the page lists the engine's words with their language, "Use" picks the one that wakes the Echo, and it is the
pick Home Assistant's "Wake word" select has (one setting: each shows what the other set, a second word stays).  It is
kept over a restart.  A model that does not load (the PC engine refuses a manifest that begins with BROKEN) never
leaves a deaf Echo: the firmware's word listens, the page and the warnings name the one that failed, at the pick and at
the next start, for a second word too.  A picked set that is no longer on the Echo: the same.  With Home Assistant as
the engine there is nothing to pick."""
import asyncio, json, os, shutil, signal, subprocess, sys, tempfile, time
from aioesphomeapi import APIClient
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import wait_port, req, Browser

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT, WEB = 16985, 16986


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond: check.failed = True
check.failed = False


def start(state, log, extra=()):
    env = dict(os.environ, HASSMIC_STATE=state, HASSMIC_CAP=f"{ROOT}/testdata/alexa_espeak.raw", HASSMIC_PLAY=os.path.join(state, "play.raw"),
               HASSMIC_MDNS_FILE=os.path.join(state, "none"), HASSMIC_ARB_ADDR="127.255.255.255", HASSMIC_MODELS=os.path.join(state, "models"),
               HASSMIC_LOG=log, HASSMIC_CLOCK_SYNCED="0", HASSMIC_LOGIN_MS="8000:0")
    p = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "esphome", "-p", str(PORT), "-n", "Echo Wake", "-L", "-z", "0", "-o", "0",
                          "-a", "0", "-W", str(WEB), *extra], env=env, stderr=open(log, "a"))
    wait_port(PORT, WEB)
    return p


def stop(proc): proc.send_signal(signal.SIGTERM); proc.wait(5)


def until(pred, secs=5):
    end = time.monotonic() + secs
    while True:
        v = pred()
        if v or time.monotonic() > end: return v
        time.sleep(0.05)


async def ha_config():
    """what Home Assistant's two selects read on a connection: the words offered, and the ones that listen"""
    for _ in range(40):                                         # (a pick from the page closes the link once: it reads anew)
        try:
            ha = APIClient("127.0.0.1", PORT, None); await ha.connect(login=True); await ha.list_entities_services()
            cfg = await ha.get_voice_assistant_configuration(5)
            return ha, {w.id: w.wake_word for w in cfg.available_wake_words}, list(cfg.active_wake_words)
        except Exception: await asyncio.sleep(0.1)
    raise AssertionError("Home Assistant cannot connect")


async def bye(ha):
    try: await ha.disconnect()          # (a pick from the page has closed the link already)
    except Exception: pass


async def main():
    state = tempfile.mkdtemp(); log = os.path.join(state, "log"); models = os.path.join(state, "models")
    manifest = lambda m: os.path.join(models, m, "pryon.manifest")
    for m in ("alexa-de-DE", "computer-de-DE", "computer-en-US"): os.makedirs(os.path.join(models, m)); open(manifest(m), "w").close()
    saved = lambda: open(os.path.join(state, "wake_word")).read().split()
    proc = start(state, log)
    try:
        b = Browser(WEB)
        check(b.login_with_button(proc), "logged in with the button")
        def wake(): st, _, body = b.call("GET", "/api/wake"); assert st == 200, (st, body); return json.loads(body)
        def use(word): st, _, body = b.call("POST", "/api/wake/use", word.encode() if isinstance(word, str) else word); return st, json.loads(body)
        on = lambda: [w["id"] for w in sorted(wake()["words"], key=lambda w: w["second"]) if w["on"]]       # the first, then the second
        warned = lambda: [w for w in b.state()["warnings"] if w.startswith("Wake word: ")]
        log_has = lambda text, n0=0: until(lambda: text in open(log).read()[n0:])

        check(req(WEB, "GET", "/api/wake")[0] == 401 and req(WEB, "POST", "/api/wake/use", b"alexa-de-DE")[0] == 401, "not logged in: neither read nor picked")
        w = wake(); by = {x["id"]: x for x in w["words"]}
        check(set(by) == {"alexa", "alexa-de-DE", "computer-de-DE", "computer-en-US"} and w["words"][0]["id"] == "alexa" and "lost" not in w, f"the firmware's word first, then the sets: {w}")
        check(by["alexa"].get("own") and by["alexa"]["lang"] == "en-US" and by["alexa"]["name"] == "Alexa" and not any(x.get("own") for i, x in by.items() if i != "alexa"),
              f"the firmware's own word is marked, and is US English: {by['alexa']}")
        check([by[i]["lang"] for i in ("alexa-de-DE", "computer-de-DE", "computer-en-US")] == ["de-DE", "de-DE", "en-US"], "each set says its language and region")
        check(on() == ["alexa"], "the firmware's word listens until one is picked")

        # the page picks: Home Assistant's select shows it
        st, r = use("alexa-de-DE")
        ha, avail, active = await ha_config()
        check(st == 200 and on() == ["alexa-de-DE"] and saved() == ["alexa-de-DE"] and log_has('wake word: now "Alexa (de-DE)"'), f"picked on the page: it listens, and is kept: {r} {on()}")
        check(active == ["alexa-de-DE"] and set(avail) == set(by), f"Home Assistant's select reads the same pick: {active}")
        # Home Assistant picks: the page shows it
        await ha.set_voice_assistant_configuration(["computer-en-US"])
        check(until(lambda: on() == ["computer-en-US"]) and saved() == ["computer-en-US"], f"picked in Home Assistant: the page shows it: {on()}")
        await ha.set_voice_assistant_configuration(["computer-en-US", "alexa-de-DE"])
        check(until(lambda: on() == ["computer-en-US", "alexa-de-DE"]), f"a second word picked in Home Assistant: marked as the second: {wake()['words']}")
        st, r = use("alexa-de-DE")
        check(st == 400 and "already" in r["error"] and on() == ["computer-en-US", "alexa-de-DE"], f"the second word is not picked as the first as well: {r}")
        st, r = use("alexa"); await bye(ha)
        ha, avail, active = await ha_config()
        check(st == 200 and on() == ["alexa", "alexa-de-DE"] and saved() == ["alexa", "alexa-de-DE"] and active == ["alexa", "alexa-de-DE"],
              f"another first word from the page: the second stays, on the page and in Home Assistant: {on()} {active}")
        for bad in (b"", b"nobody", b"../x", b"alexa\n", b"x" * 900):
            st, r = use(bad)
            check(st == 400 and r["error"] and on() == ["alexa", "alexa-de-DE"], f"no such word ({bad[:12]!r}): refused, nothing changes: {r}")
        await ha.set_voice_assistant_configuration(["computer-de-DE"]); await bye(ha)
        check(until(lambda: on() == ["computer-de-DE"]), "one word again")

        # over a restart
        stop(proc); proc = start(state, log)
        check(on() == ["computer-de-DE"] and "lost" not in wake() and not warned(), f"after a restart the pick listens: {on()}")

        # a model that does not load: the firmware's word listens, and the page says which one failed
        open(manifest("computer-en-US"), "w").write("BROKEN\n")
        n0 = len(open(log).read()); st, r = use("computer-en-US")
        check(st == 200 and until(lambda: "loading" not in wake()) and on() == ["alexa"] and log_has("back to Alexa", n0), f"a model that does not load: once the engine is done, the firmware's word listens: {on()}")
        w = wake()
        check(w.get("lost") == {"id": "computer-en-US", "gone": False}, f"the page is told which pick failed: {w.get('lost')}")
        check(len(warned()) == 1 and "computer-en-US did not load" in warned()[0] and "listens for Alexa" in warned()[0], f"and the warnings say it: {warned()}")
        ha, avail, active = await ha_config()
        started = asyncio.Event()
        async def handle_start(conv_id, flags, settings, phrase): started.phrase = phrase; started.set(); return 0
        async def nothing(*a, **k): pass
        ha.subscribe_voice_assistant(handle_start=handle_start, handle_stop=nothing, handle_audio=nothing)
        await asyncio.sleep(0.5); proc.send_signal(signal.SIGUSR1)
        try: await asyncio.wait_for(started.wait(), 5)
        except asyncio.TimeoutError: pass
        check(active == ["alexa"] and started.is_set() and started.phrase == "Alexa", f"Home Assistant shows the word that listens, and it wakes the Echo: {active} {getattr(started, 'phrase', None)}")
        await bye(ha)
        stop(proc); proc = start(state, log)
        w = wake()
        check(saved() == ["computer-en-US"] and on() == ["alexa"] and w.get("lost") == {"id": "computer-en-US", "gone": False} and len(warned()) == 1,
              f"a start with the broken pick: the firmware's word again, and said again: {on()} {w.get('lost')}")
        st, r = use("alexa")
        check(st == 200 and saved() == ["alexa"] and "lost" not in wake() and not warned(), f"the word that stood in, picked: it is the pick, nothing to say any more: {wake()}")
        # ... mended, it is picked like any other
        open(manifest("computer-en-US"), "w").close(); use("computer-en-US")
        check(until(lambda: on() == ["computer-en-US"]) and "lost" not in wake(), "the same set whole again: picked, it listens")
        # a second word that does not load: the first listens alone
        open(manifest("alexa-de-DE"), "w").write("BROKEN\n")
        ha, avail, active = await ha_config(); n0 = len(open(log).read())
        await ha.set_voice_assistant_configuration(["computer-en-US", "alexa-de-DE"]); await bye(ha)
        check(log_has("the first one listens alone", n0) and until(lambda: wake().get("lost") == {"id": "alexa-de-DE", "gone": False}) and on() == ["computer-en-US"],
              f"a second word that does not load: the first listens alone, and the page names the second: {wake()}")
        st, r = use("computer-de-DE")
        check(st == 200 and until(lambda: on() == ["computer-de-DE"]) and "lost" not in wake(), "another pick: nothing to say any more")

        # the picked set taken off the Echo
        stop(proc); shutil.rmtree(os.path.join(models, "computer-de-DE")); proc = start(state, log)
        w = wake()
        check(on() == ["alexa"] and w.get("lost") == {"id": "computer-de-DE", "gone": True} and "computer-de-DE" not in [x["id"] for x in w["words"]],
              f"the picked set is gone: the firmware's word listens, and the page says so: {on()} {w.get('lost')}")
        check(len(warned()) == 1 and "computer-de-DE is no longer on this Echo" in warned()[0], f"and the warnings: {warned()}")
        st, r = use("alexa")
        check(st == 200 and saved() == ["alexa"] and "lost" not in wake(), "picked, the word that stood in is the pick")

        # Home Assistant listens for the wake word: nothing of the Echo's to pick
        stop(proc); proc = start(state, log, ("-w", "remote"))
        st, r = use("alexa")
        check(wake() == {"words": []} and st == 400 and "Home Assistant" in r["error"] and saved() == ["alexa"], f"with Home Assistant's engine: no words, none picked: {r}")
    finally:
        proc.terminate(); proc.wait()
        if check.failed: sys.stdout.write(open(log).read()[-6000:])
        shutil.rmtree(state, ignore_errors=True)
    print("FAILED" if check.failed else "wake word page: all good")
    return 1 if check.failed else 0


sys.exit(asyncio.run(main()))
