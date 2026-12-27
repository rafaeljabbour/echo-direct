#!/usr/bin/env python3
"""A new version found and installed from the settings page in direct mode (POST /api/direct "update ..."), on
build/hassmic-host: GitHub and root's installer are fake_ha_update.py's stand-ins, and so are the bundles' keys.  A new Echo looks
once a day by itself and installs nothing; its clock is put forward for that (tests/fasttime.c)."""
import json, mmap, os, shutil, subprocess, sys, tempfile, threading, time
from http.server import ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_ha_update import PCTOOL, ROOT, GitHub, installer, release
from webclient import Browser, wait_port

PORT, WEB, GH = 26191, 26192, 26193


class Clock:
    """the Echo's clock (tests/fasttime.c's struct shared): the computer's, put forward by skip()"""
    def __init__(self, file):
        with open(file, "wb") as g: g.write(bytes(80))
        with open(file, "r+b") as g: self.m = memoryview(mmap.mmap(g.fileno(), 80)).cast("q")
        self.m[0], self.m[3], self.m[8] = 1, time.time_ns() - time.monotonic_ns(), 2 ** 63 - 1
    def skip(self, secs): self.m[2] += secs * 10 ** 9


def main():
    tmp = tempfile.mkdtemp(); f = lambda n: os.path.join(tmp, n); state = f("state"); os.makedirs(state); pub, key = f("release.pub"), f("release.key"); stop = threading.Event(); proc = None
    for k in (key, f("evil.key")): subprocess.run(PCTOOL + ["keygen", k, pub if k == key else f("evil.pub")], check=True)
    open(f("main.sh"), "w").write("#!/bin/sh\necho main\n")
    def publish(tag, k, beta=False):
        out = f(tag); subprocess.run(PCTOOL + ["pack", k, tag[1:].removesuffix("-beta"), out, f("main.sh")], check=True, capture_output=True)
        for end in ("", ".sig"): GitHub.files[tag, "hassmic-donut.bundle" + end] = open(out + end, "rb").read()
        GitHub.releases.insert(0, release(tag, beta, "What is new."))
    gh = ThreadingHTTPServer(("127.0.0.1", GH), GitHub); threading.Thread(target=gh.serve_forever, daemon=True).start()
    threading.Thread(target=installer, args=(state, pub, stop), daemon=True).start()
    open(os.path.join(state, "config"), "w").write("wake_sound=off\n"); open(f("clock"), "w").write("ha")
    clock = Clock(f("clock-now")); config = lambda: open(os.path.join(state, "config")).read(); looks = lambda: sum("/releases" in h for h in GitHub.hits)
    env = dict(os.environ, LD_PRELOAD=f"{ROOT}/build/fasttime.so", FASTTIME=f("clock-now"), HASSMIC_CATALOG="http://127.0.0.1:9/none", HASSMIC_STATE=state, HASSMIC_PLAY="/dev/null", HASSMIC_CAP="/dev/zero", HASSMIC_CLOCK_FROM=f("clock"), HASSMIC_RELEASE_PUB=pub,
               HASSMIC_UPDATE_API=f"http://127.0.0.1:{GH}/repos/o/r", HASSMIC_UPDATE_DOWNLOAD=f"http://127.0.0.1:{GH}/dl")
    def until(pred, what, secs=15):
        end = time.time() + secs
        while time.time() < end:
            if pred(): return
            time.sleep(0.1)
        raise AssertionError(f"timeout: {what}: {get()}")
    try:
        def start(): p = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(PORT), "-n", "Test Echo", "-B", "-W", str(WEB), "-z", "0", "-a", "0", "-o", "0"], env=env, stderr=open(f("log"), "a"), start_new_session=True); wait_port(WEB); return p
        proc = start(); b = Browser(WEB); assert b.login_with_button(proc), "no login"
        get = lambda: json.loads(b.call("GET", "/api/direct")[2])["update"]
        def post(what): st, _, out = b.call("POST", "/api/direct", b"update " + what); return st, json.loads(out)
        # nobody chose anything: it looks by itself, a minute after the start and then once a day, and only offers
        publish("v2098.01.01.000000", key); u = get(); assert u["channel"] == "release" and not (u["newer"] or u["busy"] or u["looked"] or u["failed"]) and not looks(), u
        clock.skip(61); until(lambda: get()["newer"], "the first look"); assert looks() == 1, GitHub.hits
        clock.skip(23 * 3600); time.sleep(1); assert looks() == 1, "looked again on the same day"
        clock.skip(3600); until(lambda: looks() == 2, "the next day's look"); u = get()
        assert u["latest"] == "2098.01.01.000000" and not u["busy"] and not any("/dl/" in h for h in GitHub.hits) and not os.path.exists(os.path.join(state, "installed1")), (u, GitHub.hits)
        b.set(wake_sound="on"); assert "wake_sound=on" in config() and "online_updates" not in config() and b"online_updates" not in b.call("GET", "/api/export")[2], "saved as if somebody had chosen it"
        print("ok   a new Echo looks once a day and offers what is new; it installs nothing")
        # somebody chose Off: that stays, over a restart too
        b.set(online_updates="off"); assert "online_updates=off" in config(); proc.kill(); proc.wait(); proc = start(); GitHub.hits.clear(); clock.skip(61); time.sleep(1); clock.skip(2 * 86400); time.sleep(1)
        u = get(); assert u["channel"] == "off" and not (u["newer"] or u["busy"] or u["looked"] or u["failed"]), u
        for what in (b"look", b"install"): st, a = post(what); assert st == 400 and "off" in a["error"], a
        assert not GitHub.hits, f"looked while it is off: {GitHub.hits}"; print("ok   off: nothing is looked for or installed")
        GitHub.releases.clear(); publish("v2020.01.01.000000", key); b.set(online_updates="release"); until(lambda: get()["looked"], "a look")
        u = get(); assert not u["newer"] and u["latest"] == "2020.01.01.000000", f"an older release offered: {u}"; print("ok   an older version is not offered")
        # its signature is as good as ever: asked for all the same (a page that does not look at "newer", the server's word that it is the newest), it stays where it is
        assert post(b"install")[0] == 200; until(lambda: "v2020.01.01.000000 is not newer" in open(f("log")).read(), "the older release left alone")
        assert not any("/dl/" in h for h in GitHub.hits) and not os.path.exists(f("state/installed1")), f"an older release downloaded: {GitHub.hits}"; print("ok   nor installed when asked for: no way back to a version from before a fix")
        publish("v2099.01.01.093000", f("evil.key")); assert post(b"look")[0] == 200; until(lambda: get()["newer"], "the new version")
        u = get(); assert u["latest"] == "2099.01.01.093000" and u["url"].endswith("/v2099.01.01.093000") and not u["failed"], u; print("ok   a newer one is, with the page of its notes")
        assert post(b"install")[0] == 200; until(lambda: get()["failed"], "the refusal"); u = get(); assert "not installed" in u["failed"] and u["newer"] and not u["busy"] and not os.path.exists(os.path.join(state, "installed1", "VERSION")), u
        print("ok   one that somebody else signed is refused, and the page says so")
        publish("v2099.01.01.093000", key); assert post(b"install")[0] == 200; until(lambda: get()["percent"] == 100 and get()["busy"], "the install")
        until(lambda: os.path.exists(f("state/installed1/VERSION")), "root's installer")
        print("ok   the genuine one is downloaded and handed to root's installer")
        GitHub.down = True; post(b"look"); until(lambda: "could not look" in get()["failed"], "GitHub out of reach"); print("ok   GitHub out of reach: said")
        print("PASS")
    except BaseException:
        print("".join(open(f("log")).readlines()[-30:]), file=sys.stderr); raise
    finally:
        stop.set(); gh.shutdown()
        if proc: proc.kill()
        shutil.rmtree(tmp, True)


main()
