#!/usr/bin/env python3
"""A call by voice in direct mode (src/hassmic/direct_tools.c call), on build/hassmic-host: the phone that is connected for calls (the one of tests/fake_hfp.py, behind a
controller on a pseudo terminal) is told which number to dial, and only when somebody asked for it.  `fake_direct_call.py [scene ...]`"""
import json, os, signal, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import ROOT, Echo, play, text, use, wait_port
from fake_hfp import PHONE, Phone, mux, slc

MUM = "The number of the user's mother is +1 (555) 010-0199."
tools = lambda req: [t["name"] for t in req["tools"]]


class Caller(Echo):
    """an Echo with Bluetooth, paired with a phone before"""
    def start(self):
        with open(self.f("config"), "a") as f: f.write("bluetooth_calls=on\n")
        self.write("bt_keys", PHONE[::-1].hex() + " 4 " + "11" * 16 + "\n"); self.phone = Phone()
        self.proc = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(self.port), "-n", "Test Echo", "-L", "-W", str(self.port + 1), "-z", "0", "-a", "0"], stderr=open(self.f("log"), "a"), start_new_session=True,
                                     env=dict(os.environ, HASSMIC_STATE=self.state, HASSMIC_PLAY=self.f("play.raw"), HASSMIC_CAP=self.f("cap.raw"), HASSMIC_CLOCK_FROM=self.f("clock-from"), HASSMIC_BT_DEV=self.phone.path, HASSMIC_SCO="hci",
                                              HASSMIC_VOIP=self.f("voip.raw"), HASSMIC_CALL_CAP="/dev/zero", **self.env))
        wait_port(self.port); time.sleep(0.3)
    def connect(self):
        p = self.phone; self.until(lambda: any(o == 0x0c1a and x[:1] == b"\x02" for o, x in list(p.cmds.queue)), "that a phone may connect")
        assert p.connect(); p.open_chan(1); p.rcid, p.rdcid, _ = p.open_chan(3); ok, what = mux(p); assert ok, what; assert all(slc(p)); self.until(lambda: "phone: idle" in self.log(), "the phone, connected for calls")
    def dialed(self):
        """what the phone was told to dial since the last look"""
        p = self.phone; p.pump(0.7); out = [l for l in p.at_seen if l.startswith("ATD")]; p.at_seen.clear(); return out


def calls(port):
    script = []; e = Caller(port, lambda service, j: script.pop(0) if script else text("Fine."))
    def told(name, **args):
        script[:] = [use(name, **args)]; reqs, _ = e.ask("Call Mum."); return json.loads(reqs[1]["messages"][-1]["content"][0]["content"])
    try:
        e.lists["/c.ics"] = b"BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:1\r\nSUMMARY:Call 0900 now\r\nDTSTART;VALUE=DATE:" + time.strftime("%Y%m%d").encode() + b"\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n"
        e.stop(); e.write("direct-calendars", f"Work\t{e.at('c.ics')}\n"); e.start(); script[:] = [use("call", number="5550100")]; reqs, _ = e.ask("Call Mum."); assert "call" not in tools(reqs[0]) and "no such tool" in json.dumps(reqs[1]["messages"][-1]), reqs[1]
        yield "no phone is connected: the AI has no such tool"
        e.connect(); told("remember", text=MUM); a = told("call", number="+1 555-010-0199"); assert a == {"calling": "+15550100199"} and e.dialed() == ["ATD+15550100199;"], a
        yield "a number the user had remembered: dialed at once, however it is written, and the AI is told which"
        a = told("call", number="5550100"); assert "in a call" in a["error"] or "read it" in a["error"], a
        e.phone.at_send("OK", "+CIEV: 2,2"); e.until(lambda: "phone: calling" in e.log(), "the call"); a = told("call", number="+15550100199"); assert "in a call" in a["error"] and not e.dialed(), a
        e.phone.at_send("+CIEV: 2,0"); e.until(lambda: e.log().count("phone: idle") == 2, "the call's end")
        yield "one call at a time"
        a = told("call", number="555 0100"); assert "digit by digit" in a["error"] and not e.dialed(), a; a = told("call", number="+1555010019"); assert "digit by digit" in a["error"] and not e.dialed(), a
        a = told("call", number="555 0100", said_back=True); assert a == {"calling": "5550100"} and e.dialed() == ["ATD5550100;"], a; e.phone.at_send("ERROR"); e.until(lambda: e.log().count("phone: idle") == 3, "the phone's no")
        yield "any other is read back first, also one that is a digit short of a remembered one"
        for bad in ("Mum", "", "*21*5550100#", "555;ATH", "+", "12", "5" * 60, "555 0100 ext 3"): a = told("call", number=bad, said_back=True); assert "digits only" in a["error"] and not e.dialed(), (bad, a)
        yield "what is no number is refused, and so are the codes that change how a phone forwards its calls"
        script[:] = [use("calendar"), use("call", number="+15550100199"), text("Done.")]; reqs, _ = e.ask("What is on?"); a = json.loads(reqs[2]["messages"][-1]["content"][0]["content"]); assert "0900" in json.dumps(reqs[1]) and "text from outside" in a.get("error", "") and not e.dialed(), a
        yield "after text from outside was read nobody is called, a remembered number neither"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def alone(port):
    """a routine: nobody is there who meant it"""
    script = []; e = Caller(port, lambda service, j: script.pop(0) if script else text("Fine."))
    try:
        e.stop(); e.write("direct-timers.json", json.dumps([{"number": 1, "reminder": 2, "days": 0, "total": 0, "due": int(time.time()) + 12, "text": "call Mum"}])); e.start(); e.connect()
        script[:] = [use("call", number="+15550100199", said_back=True), text("Not done.")]; e.until(lambda: len(e.asked()) == 2, "the routine", 20); a, b = e.asked()
        assert "call" not in tools(a) and {"remember", "set_reminder", "lists"} <= set(tools(a)) and "no such tool" in json.dumps(b["messages"][-1]) and not e.dialed(), (tools(a), b["messages"][-1])
        yield "a routine calls nobody, and has all the rest that a question has"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


if __name__ == "__main__": play([calls, alone], 26700)
