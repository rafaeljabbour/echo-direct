#!/usr/bin/env python3
"""Two Echos in direct mode, without Home Assistant (build/hassmic-host x2, the cloud of fake_direct_live.py): each with a
network of its own, both answer; paired with the volume buttons (SIGWINCH), only the one that heard better does and the
other ducks.  Drop In from the settings page and by the AI's tool; a "stop" at one ends the ring at the other; an Echo in a
live conversation refuses a Drop In, leaves the wake words it did not hear to the other, and keeps those both heard.
Everything between them goes over loopback (HASSMIC_ARB_ADDR)."""
import json, os, signal, subprocess, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.argv = sys.argv[:1]                                     # fake_direct_live.py's provider: gemini
from fake_direct_live import ROOT, said, script, seen, serve, sessions, tone, until
from webclient import Browser, wait_port

ARB, last = 28998, [0]                                       # last: when the last wake word was


class Echo:
    def __init__(self, name, port, score, at):
        self.name, self.port, self.web, self.score = name, port, port + 1, score
        self.node, self.me = name.lower().replace(" ", "-"), name.split()[-1].lower()
        self.dir = tempfile.mkdtemp(); f = lambda n: os.path.join(self.dir, n); self.log, self.cap = f("log"), f("cap.raw")
        for m in ("echo-en-US", "computer-en-US"): os.makedirs(f(f"models/{m}")); open(f(f"models/{m}/pryon.manifest"), "w").close()
        open(f("config"), "w").write("even_volume=off\nwake_sound=off\nlog_arbitration=on\nlog_requests=on\ntimer_stop_from_others=on\n"); open(f("clock-from"), "w").write("ha")
        at = f"{at}/{self.me}"; key = {"key": "K-x"}
        json.dump({"listen": {"url": f"{at}/stt", **key}, "speak": {"url": f"{at}/tts", **key},
                   "routes": [{"title": "Claude", "names": ["claude"], "api": "anthropic", "url": f"{at}/claude", "model": "c", **key},
                              {"title": "The other one", "names": ["buddy"], "api": "openai", "url": f"{at.rpartition('/')[0]}/v1beta/openai", "model": "g", **key,
                               "live": {"on": True, "service": "gemini"}}]}, open(f("direct.json"), "w"))
        self.env = dict(os.environ, HASSMIC_STATE=self.dir, HASSMIC_MODELS=f("models"), HASSMIC_PLAY=f("play.raw"), HASSMIC_VOIP=f("voip.raw"), HASSMIC_CAP=self.cap,
                        HASSMIC_CLOCK_FROM=f("clock-from"), HASSMIC_MDNS_FILE=f("none"), HASSMIC_ARB_ADDR="127.255.255.255", HASSMIC_ARB_SCALE="0.1", HASSMIC_ARB_RIVALS="0",
                        HASSMIC_TEST_SCORE=str(score), HASSMIC_DROPIN_TIMES="3000 4000")
        self.room(False)

    def start(self, arb, binary="hassmic-host"):
        self.proc = subprocess.Popen([f"{ROOT}/build/{binary}", "-P", "direct", "-p", str(self.port), "-n", self.name, "-B", "-W", str(self.web), "-z", "0", "-o", "0",
                                      "-a", str(arb), "-i", str(self.port + 2)], env=self.env, stderr=open(self.log, "a"), start_new_session=True)
        wait_port(self.port, self.web)

    def stop(self): self.proc.terminate(); self.proc.wait(10)
    def text(self): return open(self.log, errors="replace").read()
    def room(self, speech):                                 # a second of voice, then silence, over and over; or nobody
        with open(self.cap, "r+b" if os.path.exists(self.cap) else "wb") as g: g.write((tone(300, 1, 16000) + bytes(32000)) * 2 if speech else bytes(128000))
    def wake(self): last[0] = time.monotonic(); self.room(True); self.proc.send_signal(signal.SIGUSR1)
    def net(self): return self.page.state()["arbitration"] or {}
    def dropin(self): return self.page.state()["dropin"]
    def asked(self, what="transcriptions"): return [b for p, b in list(seen) if p.startswith(f"/{self.me}/") and p.endswith(what)]
    def rounds(self): return self.text().count("arbitration: this Echo answers") + self.text().count("arbitration: another Echo answers")
    def idle(self): return self.text().rpartition("state: ")[2].partition("\n")[0].lower().endswith("-> idle")


def quiet(*echos):
    """every Echo done with its request"""
    for e in echos: e.room(False)
    for e in echos: until(e.idle, f"{e.name} idle")


def main():
    at = f"http://127.0.0.1:{serve()}"; a, b = Echo("Echo A", 26241, 500, at), Echo("Echo B", 26251, 700, at); both = (a, b)
    def ask(words, *echos):
        time.sleep(max(0, last[0] + 1.6 - time.monotonic()))                      # sooner it is the last wake word again (arb.c LOOKBACK_MS)
        n = {e: e.rounds() for e in echos}; seen.clear(); said[0] = words
        for e in echos: e.wake()
        return n
    try:
        # ------------------------------------------------------------ each with a network of its own, then in sight of each other
        a.start(ARB); b.start(ARB + 1)
        for e in both: e.page = Browser(e.web); assert e.page.login_with_button(e.proc), e.text()[-600:]
        for e in both: until(lambda: e.net().get("network"), f"{e.name}: a network of its own")
        b.stop(); b.start(ARB)
        for e, o in (a, b), (b, a): until(lambda: any(x["node"] == o.node for x in e.net()["others"]), f"{e.name} sees {o.name}")
        assert a.net()["network"] != b.net()["network"] and not a.net()["members"], a.net()
        ask("What now?", *both); until(lambda: a.asked("messages") and b.asked("messages"), "both answer")
        assert not any(b"drop_in" in x for x in a.asked("messages")), "Drop In offered with nobody to call"
        quiet(*both); print("ok   not paired: they see each other, both answer, and the AI is offered no Drop In")
        # ------------------------------------------------------------ paired as the page says: first the one that is to change its network
        first, then = (a, b) if a.net()["others"][0]["state"] == "older" else (b, a); keep = then.net()["network"]
        first.proc.send_signal(signal.SIGWINCH); until(lambda: first.net()["pairing"], "the first press"); then.proc.send_signal(signal.SIGWINCH)
        for e, o in (a, b), (b, a): until(lambda: [m["node"] for m in e.net()["members"]] == [o.node], f"{e.name} has {o.name} in its network")
        assert a.net()["network"] == b.net()["network"] == keep, (a.net(), b.net())
        n = ask("What now?", *both); until(lambda: b.asked("messages") and a.rounds() > n[a], "the better one answers"); quiet(*both)
        assert not a.asked() and f"duck: {b.node} answers" in a.text(), a.text()[-900:]
        print("ok   paired with the volume buttons: only the one that heard better answers, the other ducks")
        # ------------------------------------------------------------ Drop In
        def connected(): return a.dropin()["state"] == b.dropin()["state"] == "connected"
        def over(): return a.dropin()["state"] == b.dropin()["state"] == "idle"
        assert a.page.call("POST", "/api/dropin", b.node.encode())[0] == 200; until(connected, "the Drop In"); a.page.call("POST", "/api/dropin", b"end"); until(over, "its end")
        script.append({"content": [{"type": "tool_use", "id": "t1", "name": "drop_in", "input": {"echo": b.node}}], "stop_reason": "tool_use"})
        ask("Drop in on the kitchen.", a); until(connected, "the Drop In the AI starts")
        tool = next(t for t in json.loads(a.asked("messages")[0])["tools"] if t["name"] == "drop_in")
        assert tool["input_schema"]["properties"]["echo"]["enum"] == [b.node] and "127.0.0" not in json.dumps(tool), tool
        b.proc.send_signal(signal.SIGUSR2); until(over, "ended by the other one's button"); quiet(*both)
        print("ok   Drop In: from the page, and asked of the AI, which is told the other Echo's name and not its address")
        # ------------------------------------------------------------ a ring at one, "stop" at the other
        script.append({"content": [{"type": "tool_use", "id": "t1", "name": "set_timer", "input": {"seconds": 2}}], "stop_reason": "tool_use"})
        ask("Set a timer.", a); until(lambda: f"ringstop: {a.node} rings" in b.text(), "the ring, known to the other", 15); a.room(False)
        n = b.rounds(); b.wake(); b.proc.send_signal(signal.SIGHUP); until(lambda: f"alarm: off (stop heard by {b.node})" in a.text(), "the ring ended from there"); until(lambda: b.rounds() > n, "its round over"); quiet(*both)
        print("ok   a timer rings at one: a stop at the other ends it")
        # ------------------------------------------------------------ a live conversation
        ask("Talk to buddy.", a); s = until(lambda: sessions and len(sessions[-1].audio) > 6400 and sessions[-1], "a live conversation", 12); a.room(False)
        assert not any("drop_in" in t["name"] for t in s.setup()[1]), "Drop In offered in a call"
        before = b.dropin()["attempt"]; assert b.page.call("POST", "/api/dropin", a.node.encode())[0] == 200
        until(lambda: b.dropin()["attempt"] > before and b.dropin()["state"] == "idle", "the answer to the Drop In"); assert b.dropin()["result"] == "busy" and not s.over, b.dropin()
        ask("What now?", b); until(lambda: b.asked("messages"), "the other Echo answers its own wake word"); quiet(b); assert not s.over and not a.asked(), "the conversation did not go on"
        n = ask("What now?", *both); until(lambda: a.asked("messages") and b.rounds() > n[b], "the Echo in the conversation answers"); assert not b.asked(), "the other one answered too"
        quiet(*both); print("ok   a live conversation: a Drop In is refused as busy, the other Echo answers what it alone heard, and this one what both did")
        print("PASS")
    except BaseException:
        for e in both: print(f"---- {e.name}\n" + "".join(e.text().splitlines(True)[-50:]))
        raise
    finally:
        for e in both:
            if getattr(e, "proc", None): e.proc.kill(); e.proc.wait()


if __name__ == "__main__": main()
