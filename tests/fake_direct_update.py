#!/usr/bin/env python3
"""A new version found and installed from the settings page in direct mode (POST /api/direct "update ..."), on
build/hassmic-host: GitHub and root's installer are fake_ha_update.py's stand-ins, and so are the bundles' keys."""
import json, os, shutil, subprocess, sys, tempfile, threading, time
from http.server import ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_ha_update import PCTOOL, ROOT, GitHub, installer, release
from webclient import Browser, wait_port

PORT, WEB, GH = 26191, 26192, 26193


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
    env = dict(os.environ, HASSMIC_STATE=state, HASSMIC_PLAY="/dev/null", HASSMIC_CAP="/dev/zero", HASSMIC_CLOCK_FROM=f("clock"), HASSMIC_RELEASE_PUB=pub,
               HASSMIC_UPDATE_API=f"http://127.0.0.1:{GH}/repos/o/r", HASSMIC_UPDATE_DOWNLOAD=f"http://127.0.0.1:{GH}/dl")
    def until(pred, what, secs=15):
        end = time.time() + secs
        while time.time() < end:
            if pred(): return
            time.sleep(0.1)
        raise AssertionError(f"timeout: {what}: {get()}")
    try:
        proc = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(PORT), "-n", "Test Echo", "-B", "-W", str(WEB), "-z", "0", "-a", "0", "-o", "0"], env=env, stderr=open(f("log"), "a"), start_new_session=True)
        wait_port(WEB); b = Browser(WEB); assert b.login_with_button(proc), "no login"
        get = lambda: json.loads(b.call("GET", "/api/direct")[2])["update"]
        def post(what): st, _, out = b.call("POST", "/api/direct", b"update " + what); return st, json.loads(out)
        u = get(); assert u["channel"] == "off" and not (u["newer"] or u["busy"] or u["looked"] or u["failed"]), u
        for what in (b"look", b"install"): st, a = post(what); assert st == 400 and "off" in a["error"], a
        assert not GitHub.hits, "looked while it is off"; print("ok   off: nothing is looked for or installed")
        GitHub.releases.append(release("v2020.01.01.000000", False, "Old.")); b.set(online_updates="release"); until(lambda: get()["looked"], "a look")
        u = get(); assert not u["newer"] and u["latest"] == "2020.01.01.000000", f"an older release offered: {u}"; print("ok   an older version is not offered")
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
