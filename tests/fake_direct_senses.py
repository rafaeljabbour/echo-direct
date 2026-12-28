#!/usr/bin/env python3
"""The Echo's own senses in direct mode (src/hassmic/direct_sense.c) on build/hassmic-host: that motion, sound detection
and temperature run there once their settings are on, what an AI is told of them, the alarm said aloud, and the phone's
text with its address kept to itself."""
import array, json, math, os, signal, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import DROPPED, Script, counts_now, without_dropped
from webclient import Browser, as_said, microphone, req, wait, wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT, WEB = 26165, 26166
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(6000))).tobytes()      # 0.25 s at 24 kHz
seen, script, delay, phone_says = [], Script({"content": [{"type": "text", "text": "The answer."}], "stop_reason": "end_turn"}), [0], [200]


class Cloud(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def do_POST(self):
        body = as_said(self.rfile.read(int(self.headers["Content-Length"]))); path = self.path.split("/", 2)[-1]
        seen.append((path, dict(self.headers), body)); code, out = 200, b"{}"
        if path == "audio/transcriptions": out = json.dumps({"text": "What about the room?"}).encode()
        elif path == "messages":
            time.sleep(delay[0])
            out = json.dumps(script("claude", json.loads(body))).encode()
        elif path == "audio/speech": out = SPEECH
        elif "topic" in path: code = phone_says[0]
        try: self.send_response(code); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
        except OSError: pass


def until(pred, what, timeout=12):
    return wait(pred, what, timeout, lambda: f"asked: {[s[0] for s in seen]}")


spoken = lambda: [json.loads(s[2])["input"] for s in list(seen) if s[0] == "audio/speech"]
phoned = lambda: [s for s in list(seen) if "topic" in s[0]]


def main():
    server = ThreadingHTTPServer(("127.0.0.1", 0), Cloud); threading.Thread(target=server.serve_forever, daemon=True).start()
    at = lambda s: f"http://127.0.0.1:{server.server_port}/{s}"
    state = tempfile.mkdtemp(); f = lambda n: os.path.join(state, n)
    def write(n, data, mode="w"):
        with open(f(n) + ".new", mode) as g: g.write(data)
        os.replace(f(n) + ".new", f(n))
    write("config", "even_volume=off\nwake_sound=off\n"); write("clock-from", "ha")
    write("direct.json", json.dumps({"listen": {"url": at("stt"), "key": "K-stt"}, "speak": {"url": at("tts"), "key": "K-tts"},
                                     "routes": [{"title": "Haiku", "names": [], "api": "anthropic", "url": at("claude"), "key": "K-claude", "model": "m"}]}))
    write("cap.raw", microphone(array.array("h", (int(9000 * math.sin(i * 0.15) * (0.6 + 0.4 * math.sin(i * 0.002))) if i < 24000 else 0 for i in range(64000)))), "wb")
    write("temp", "21.4"); write("lux", "93"); write("wireless", "Inter-| sta-|\n face |\n wlan0: 0000    0.  199.    0.  0 0 0 0 0 0\n")
    walking, done = threading.Event(), threading.Event()
    def radio():                                            # the level of what the Wi-Fi receives: steady, or somebody walks through
        n = 0
        while not done.is_set():
            n += 1; write("rcpi", f"RCPI RX0 = {112 - 14 * (n // 3 % 2) if walking.is_set() else 112}\n"); time.sleep(0.1)
    write("rcpi", "RCPI RX0 = 112\n"); threading.Thread(target=radio, daemon=True).start()
    log = open(f("log"), "a"); text = lambda: open(f("log")).read()
    proc = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(PORT), "-n", "Test Echo", "-B", "-W", str(WEB), "-z", "0"], stderr=log, start_new_session=True,
                            env=dict(os.environ, HASSMIC_STATE=state, HASSMIC_PLAY=f("play.raw"), HASSMIC_CAP=f("cap.raw"), HASSMIC_CLOCK_FROM=f("clock-from"), HASSMIC_LUX=f("lux"),
                                     HASSMIC_FAKE_WIFI=f("rcpi"), HASSMIC_FAKE_AMBTEMP=f("temp"), HASSMIC_PROC_WIRELESS=f("wireless"),
                                     HASSMIC_FAKE_SOUND="smokeAlarm", HASSMIC_FAKE_SOUND_WINDOW="1000"))
    try:
        wait_port(PORT, WEB); time.sleep(0.3)
        def use(name, args):                                # the AI uses that tool: what it is told, and what it was told of the tool
            script[:] = [{"content": [{"type": "tool_use", "id": "t", "name": name, "input": args}], "stop_reason": "tool_use"}]
            seen.clear(); since = len(text()); proc.send_signal(signal.SIGUSR1)
            until(lambda: "The answer." in spoken() and counts_now(text()[since:]), f"the answer after {name}", 14); time.sleep(0.6)
            two = without_dropped([json.loads(s[2]) for s in seen if s[0] == "messages"], text()[since:]); assert len(two) == 2, [s[0] for s in seen]
            return json.loads(two[1]["messages"][-1]["content"][0]["content"]), {t["name"]: t["description"] for t in two[0]["tools"]}
        a, tools = use("room_sense", {})
        assert "room_light" not in tools and "Motion is not presence" in tools["room_sense"], tools.keys()
        assert a["light"] == {"lux": 93, "looks": "lit, as with the lights on"} and a["wifi_signal"] == {"dbm": -57, "is": "good"}, a
        write("lux", "7"); b, _ = use("room_sense", {}); past = json.dumps([json.loads(s[2]) for s in seen if s[0] == "messages"][0]["messages"])
        assert b["light"] == {"lux": 7, "looks": "dim"} and "room_sense" in past and "for whatever is asked now, use the tool again" in past and "93" not in past, past; write("lux", "93")
        print("ok   what was measured is not in the conversation any more when it is asked for again: it is measured anew")
        for k, name in (("wifi_motion", "Wi-Fi motion"), ("sounds", "Sound detection"), ("temperature", "Temperature")):
            assert a[k]["state"] == "switched off" and a[k]["to_switch_on"].startswith(name), (k, a)
        assert "does not have it" in a["ultrasound_motion"]["state"], a
        a, _ = use("notify_on_motion", {"hours": 1}); assert "no motion sensor is on" in a["error"], a
        assert "wifi motion: moving" not in text() and len(spoken()) == 1 and "sound detection: switched on" not in text()
        print("ok   all off, as at first: light and Wi-Fi told, the rest named with the switch for it, nothing listens")

        b = Browser(WEB); assert req(WEB, "GET", "/api/sense")[0] == 401 and req(WEB, "GET", "/api/phone")[0] == 401 and req(WEB, "POST", "/api/phone", b"test")[0] == 401, "unsigned: let in"
        assert b.login_with_button(proc), "no login"
        def post(body): st, _, out = b.call("POST", "/api/phone", body); return st, json.loads(out)
        get = lambda: json.loads(b.call("GET", "/api/sense")[2]); phone = lambda: json.loads(b.call("GET", "/api/phone")[2])
        save = lambda url: post(lambda c: b"save " + b.seal2(c, json.dumps({"phone": url}).encode()).hex().encode())
        switch = lambda name, v="on": b.call("POST", "/api/set", f"{name}={v}\n".encode())
        d = get(); assert d["running"] and d["light"]["lux"] == 93 and d["wifi"]["dbm"] == -57 and phone() == {"set": False, "goes_to": "", "rings": False, "last": None} and not d["sound"]["on"], d
        assert post(b"test")[0] == 400
        for bad in ("ftp://x/topic", "https://ntfy.sh", "https://ntfy.sh/", "https://a:b@ntfy.sh/topic", "https://ntfy.sh/a b", "https:///topic", "https://ntfy.sh/" + "t" * 500): assert save(bad)[0] == 400, bad
        assert post(b"save " + json.dumps({"phone": at("topic-x")}).encode().hex().encode())[0] == 400 and not os.path.exists(f("direct-phone")), "unsealed: taken"
        for host, home in (("[2606:4700::1]", 0), ("[::ffff:8.8.8.8]", 0), ("8.8.8.8", 0), ("134744072", 0), ("172.32.0.1", 0), ("ntfy.sh", 0),
                           ("[fd00::1]", 1), ("[fe80::1]", 1), ("[::1]", 1), ("[::ffff:10.0.0.1]", 1), ("10.0.0.1", 1), ("nas", 1), ("nas.local:80", 1)):
            st, d = save(f"http://{host}/topic"); assert st == (200 if home else 400), (host, d)      # without encryption: only in the home network
        secret = "topic-7h1s-1s-s3cr3t"; st, d = save(at(secret))
        assert st == 200 and d["set"] and d["goes_to"] == at("")[:-1] and "s3cr3t" not in json.dumps(d) and os.stat(f("direct-phone")).st_mode & 0o777 == 0o600, d
        seen.clear(); assert post(b"test")[0] == 200; until(lambda: not phone()["last"]["busy"], "the test"); assert phone()["last"]["ok"] and b"It works" in phoned()[0][2]
        phone_says[0] = 403; post(b"test"); until(lambda: not phone()["last"]["busy"], "the second test"); l = phone()["last"]; phone_says[0] = 200
        assert not l["ok"] and "refuses" in l["why"], l
        print("ok   page: the phone's address sealed, for hassmic alone, never shown again; a test, and why one failed; bad ones refused")

        switch("wifi_motion"); switch("ambient_temperature")
        until(lambda: get()["wifi_motion"]["now"] == 0, "Wi-Fi motion to run in direct mode"); assert get()["wifi_motion"]["ago_s"] == -1
        walking.set(); until(lambda: get()["wifi_motion"]["now"] == 1, "motion"); a, _ = use("room_sense", {})
        assert a["wifi_motion"]["state"].startswith("something moves now") and a["temperature"] == {"celsius": 21.4}, a
        walking.clear(); until(lambda: get()["wifi_motion"]["now"] == 0, "still again"); until(lambda: get()["wifi_motion"]["ago_s"] >= 10, "longer ago than just now")
        a, _ = use("room_sense", {}); assert a["wifi_motion"]["state"] == "nothing moves" and "ago" in a["wifi_motion"]["last_moved"], a
        print("ok   Wi-Fi motion and temperature run once their settings are on; moving, still, and when it last moved")
        assert "hours must be" in use("notify_on_motion", {"hours": 99})[0]["error"]
        a, _ = use("notify_on_motion", {"hours": 1, "after_minutes": 0}); assert a["watching"] and "phone" in a["tells"], a
        seen.clear(); walking.set(); until(lambda: spoken() and phoned(), "the movement told"); walking.clear()
        assert "I just noticed movement" in spoken()[0] and "reminder" not in spoken()[0], spoken()
        until(lambda: get()["wifi_motion"]["now"] == 0, "still"); seen.clear(); walking.set(); until(lambda: get()["wifi_motion"]["now"] == 1, "motion again"); time.sleep(1); walking.clear()
        assert not spoken() and not phoned(), "told twice"
        print("ok   'tell me when something moves': once, aloud and on the phone")

        seen.clear(); delay[0] = 3; since = len(text()); proc.send_signal(signal.SIGUSR1); until(lambda: any(s[0] == "messages" for s in seen), "a question", 14)
        switch("sound_detection"); until(phoned, "the alarm on the phone"); assert not spoken(), "it talked into a conversation"
        until(lambda: any(x.startswith("I may") for x in spoken()), "the answer, then the alarm"); delay[0] = 0; answers = 1 + text()[since:].count(DROPPED)     # (an answer that was dropped had the voice asked as well)
        assert spoken()[:-1] == ["The answer."] * answers and spoken()[-1].startswith("I may have heard a smoke or carbon monoxide alarm. Please check. Again: "), spoken()
        p = phoned(); assert len(p) == 1 and b"smoke or carbon monoxide" in p[0][2] and p[0][1]["Priority"] == "urgent" and not any(k in str(p[0]) for k in ("K-", "Test Echo")), p
        n = get()["sound"]["heard"][0]["times"]; until(lambda: get()["sound"]["heard"][0]["times"] >= n + 2, "it goes on")
        assert len(spoken()) == answers + 1 and len(phoned()) == 1, "an alarm that goes on is told over and over"
        a, _ = use("room_sense", {}); assert a["sounds"]["last_heard"][0]["sound"] == "smoke_or_co_alarm" and a["sounds"]["last_heard"][0]["times"] > 2, a
        print("ok   a smoke alarm: said after the conversation, not in it, sent to the phone, and not repeated at once; the AI knows of it")
        switch("sound_detection", "off"); d = get(); assert d["sound"]["heard"] == [] and not d["sound"]["on"], d
        st, d = save(""); assert st == 200 and not d["set"] and not os.path.exists(f("direct-phone")), d
        print("ok   switched off: what was heard is forgotten, the phone's address gone")
        assert not any(k in text() for k in ("s3cr3t", "K-stt", "K-tts", "K-claude")), "a secret in the log"
        print("ok   no secret in the log\nPASS")
    except BaseException:
        print("".join(open(f("log")).readlines()[-40:]), file=sys.stderr); raise
    finally:
        done.set(); proc.kill()


main()
