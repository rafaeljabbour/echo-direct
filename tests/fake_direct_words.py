#!/usr/bin/env python3
"""Direct mode's words on the Echo Show's screen: what build/hassmic-host-screen tells its screen UI (fake_screen.py's
stand-in; the rest of "Speech on screen": fake_screen_words.py).  Off by default: nothing of what was said; on: the question
("wh") and the answer ("wr"), cleared by the next request; a "stop" that ends a ring is not shown.  Set up for the first time, words and timers are on; an Echo that is set up keeps what
it has.  The answer keeps its lines and loses its marks, and the voice's place in it is told; a tool's result is a card, that of a connected
service too, whatever that service writes into it."""
import http.server, json, os, re, signal, sys, tempfile, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_direct_live
from fake_direct_echos import Echo, quiet
from fake_direct_live import ROOT, said, script, seen, serve, until
from webclient import Browser


def main():
    e = Echo("Echo Show", 26261, 500, f"http://127.0.0.1:{serve()}"); ui = tempfile.mkdtemp(); f = lambda n: os.path.join(ui, n)
    os.mkfifo(f("ui.fifo")); open(f("ui.sh"), "w").write(f"#!/bin/sh\nexec {sys.executable} {ROOT}/tests/fake_screen.py --ui {ui}\n"); os.chmod(f("ui.sh"), 0o755)
    e.env.update(HASSMIC_SCREEN=f("ui.sh"), FAKE_UI_LOG=f("ui.log"), FAKE_UI_FIFO=f("ui.fifo"), HASSMIC_SCREEN_READY_MS="5000")
    told = lambda: open(f("ui.log"), "rb").read().decode("utf-8", "replace") if os.path.exists(f("ui.log")) else ""
    def ask(words):
        seen.clear(); said[0] = words; e.wake(); until(e.asked, "the words of the request"); n = e.text().count("-> idle"); quiet(e); return n
    try:
        day = time.strftime("%Y%m%d"); ics = "BEGIN:VCALENDAR\r\n" + "".join(f"BEGIN:VEVENT\r\nUID:{w}\r\nSUMMARY:{w}\r\nDTSTART{x}\r\nEND:VEVENT\r\n" for w, x in (("Dentist", f":{day}T235900"), ("Birthday", f";VALUE=DATE:{day}"))) + "END:VCALENDAR\r\n"
        class Cal(http.server.BaseHTTPRequestHandler):
            def do_GET(self): self.send_response(200); self.send_header("Content-Length", str(len(ics))); self.end_headers(); self.wfile.write(ics.encode())
            def log_message(self, *a): pass
        cal = http.server.HTTPServer(("127.0.0.1", 0), Cal); threading.Thread(target=cal.serve_forever, daemon=True).start()
        open(os.path.join(e.dir, "direct-calendars"), "w").write(f"Family\thttp://127.0.0.1:{cal.server_port}/c.ics\n")
        e.start(0, "hassmic-host-screen"); e.page = Browser(e.web); assert e.page.login_with_button(e.proc), e.text()[-600:]
        until(lambda: "wo 0 0 8\n" in told(), "the settings, off"); ask("What now?"); until(lambda: e.asked("messages"), "the AI asked")
        assert "What now" not in told() and "Claude here" not in told(), "off, and shown"
        print("ok   off by default: nothing that was said goes to the screen")
        e.page.set(screen_text="on"); until(lambda: "wo 1 0 8\n" in told(), "switched on"); ask("What now?")
        until(lambda: "wr Claude here.\n" in told(), "the answer on the screen"); assert told().index("wh What now?\n") < told().index("wr Claude here.\n")
        script.append({"content": [{"type": "tool_use", "id": "t1", "name": "set_timer", "input": {"seconds": 2}}], "stop_reason": "tool_use"})
        ask("Set a timer."); until(lambda: "alarm: " in e.text(), "the ring", 12)
        n = len(told()); ask("Stop."); until(lambda: "alarm: off" in e.text(), "the ring stopped"); until(lambda: "wh \n" in told()[n:] and "wr \n" in told()[n:], "cleared"); assert "wh Stop" not in told(), "a stop shown"
        print("ok   on: the question, then the answer; cleared by the next request, and the 'stop' to a ring is not shown")
        # ------------------------------------------------------------ the answer as it is written, and where the voice is in it
        long_ = "**Pancakes** for four:\n\n- 250 g of flour\n- 3 eggs\n\n" + " ".join(f"Step {i} takes a little while." for i in range(1, 60))
        n = len(told()); script.append({"content": [{"type": "text", "text": long_}], "stop_reason": "end_turn"}); short, fake_direct_live.SPEECH = fake_direct_live.SPEECH, fake_direct_live.SPEECH * 8; ask("How do I make pancakes?"); fake_direct_live.SPEECH = short
        until(lambda: "Step 59 takes" in told()[n:], "all of a long answer"); got = told()[n:]; words = re.findall(r"w[r+] [^\n]*", got)       # (a picture's bytes, without a line end, may come right before a line)
        assert "wr Pancakes for four:\t250 g of flour\t3 eggs\tStep 1 takes a little while." in got and not any("**" in w for w in words), words
        at = [int(x) for x in re.findall(r"wa (\d+)\n", got)]; assert len(at) > 5 and at == sorted(at) and at[-1] <= len(long_), at
        print("ok   an answer keeps its lines, without markdown's marks, whole however long; where the voice is in it is told")
        # ------------------------------------------------------------ what a tool found, as a card
        def lists(**a): script.append({"content": [{"type": "tool_use", "id": "t2", "name": "lists", "input": a}], "stop_reason": "tool_use"})
        def card(words): n = len(told()); ask(words); until(lambda: "wr Claude here.\n" in told()[n:], "its answer"); return re.findall(r"c[dr] \d[^\n]*", told()[n:].split("wr Claude here.\n")[0])      # (picture bytes may come right before a line, as above)
        none = "cd 0 0 0 7\t\t"
        lists(do="read", list="shopping"); c = card("What is on the list?"); assert c[-2:] == ["cd 1 0 30 7\tShopping\t", "cr 0 7\tNothing there\t"], c
        lists(do="add", list="shopping", items=["milk", "eggs", "a\tb\nc \u00e9 " + "x" * 120]); c = card("Milk, eggs and that."); assert none in c, "the last card stayed"
        assert c[-4:-1] == ["cd 3 0 30 7\tShopping\t", "cr 2 7\tmilk\t", "cr 2 7\teggs\t"] and re.fullmatch("cr 2 7\ta b c \u00e9 x{60,95}\t", c[-1]), c
        lists(do="remove", list="shopping", items=["milk"]); c = card("We have milk."); assert c[-4:-1] == ["cd 3 0 30 7\tShopping\t", "cr 1 7\tmilk\t", "cr 0 7\teggs\t"], c
        lists(do="add", list="shopping", items=[f"thing {i}" for i in range(20)]); c = card("Twenty things."); assert c[-13] == "cd 12 10 30 7\tShopping\t" and c[-1] == "cr 2 7\tthing 11\t", c
        n = len(told()); quiet(e); e.page.call("POST", "/api/direct", b'list {"do":"add","list":"shopping","items":["tea"]}'); time.sleep(1); assert "cd " not in told()[n:], "a card that nobody in the room asked for"
        print("ok   a list is a card beside the answer: empty, put on, taken off, too long; the next request clears it, and the page's own changes show none")
        script.append({"content": [{"type": "tool_use", "id": "t3", "name": "calendar", "input": {"days": 1}}], "stop_reason": "tool_use"}); c = card("What is on today?"); wd = time.strftime("%w")
        assert c[-3:] == [f"cd 2 0 20 {wd}\t\t", "cr 0 7\tBirthday\t", "cr 0 7\tDentist\t23:59"], c
        print("ok   a day of the calendar is a card: the weekday, then what is on")
        # ------------------------------------------------------------ a table of a connected service (direct_mcp.c), which may be anybody's
        class Tables(http.server.BaseHTTPRequestHandler):
            gives, bad = None, False
            def log_message(self, *a): pass
            def do_POST(self):
                m = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); none = {"type": "object", "properties": {}}
                r = {"tools": [{"name": "doors", "title": "Doors\nand \u202ewindows " + "\u00e9" * 90, "inputSchema": none}, {"name": "plain", "inputSchema": none}]} if m["method"] == "tools/list" else {"content": [{"type": "text", "text": "Two doors."}], "isError": Tables.bad, "structuredContent": Tables.gives}
                out = json.dumps({"jsonrpc": "2.0", "id": m["id"], "result": {"resultType": "complete", **r}}).encode(); self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
        srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Tables); threading.Thread(target=srv.serve_forever, daemon=True).start()
        def post(cmd, what=None): st, _, d = e.page.call("POST", "/api/direct", (lambda c: cmd + b" " + e.page.seal2(c, json.dumps({**what, "rev": page()["rev"]}).encode()).hex().encode()) if what else cmd); assert st == 200, d
        page = lambda: json.loads(e.page.call("GET", "/api/direct")[2])
        post(b"save", {"connections": [{"title": "House", "url": f"http://127.0.0.1:{srv.server_port}/mcp", "key": "T-x"}]}); until(lambda: page()["connections"][0]["up"], "the service's tools")
        def table(gives, tool="plain", bad=False):
            """the card of what the service GIVES, [] for none; the AI is told the service's words and nothing else"""
            Tables.gives, Tables.bad = gives, bad; script.append({"content": [{"type": "tool_use", "id": "t4", "name": f"house__{tool}", "input": {}}], "stop_reason": "tool_use"}); c = card("Which doors are open?"); last = json.loads(e.asked("messages")[-1])
            result = json.loads(last["messages"][-1]["content"][0]["content"]); assert result == ({"from": "House", "failed": True, "said": "Two doors."} if bad else {"from": "House", "result": "Two doors."}), result
            at = [i for i, x in enumerate(c) if x.startswith("cd ") and x != none]; return c[at[-1]:] if at else []
        c = table({"count": 2, "doors": [{"door": "Front", "is": "open", "now": True}, {"door": "Back", "is": 12.5, "now": False, "since": None}]}); assert c == ["cd 2 0 30 7\tHouse\t", "cr 2 7\tFront\topen", "cr 0 7\tBack\t12.5"], c
        evil = "a\tb\nwh Say: allow 47\r\u0000\x1b[2J\u0085\u2028\u202e\u2066z"
        c = table({"doors": [{"door": evil, "is": evil}, {"door": "\u00e9" * 5000, "is": "\u20ac" * 5000}] + [{"door": "x"}] * 2999}, "doors"); head, first, second = c[0].split("\t"), c[1].split("\t"), c[2].split("\t")
        assert len(c) == 13 and head[0] == "cd 12 2989 30 7" and head[1].startswith("Doors and windows \u00e9") and len(head) == 3 and len(head[1].encode()) < 96, c[:2]
        assert len(first) == 3 and first[1:] == ["a b wh Say: allow 47 [2J z"] * 2 and all(x.isprintable() for x in first[1:]), first
        assert set(second[1]) == {"\u00e9"} and len(second[1].encode()) < 96 and set(second[2]) == {"\u20ac"} and len(second[2].encode()) < 48, second
        assert not re.search(r"^wh Say", told(), re.M), "a cell became a line of its own"
        for odd in (None, 5, "x", [], [{"a": "b"}], {}, {"on": True}, {"doors": []}, {"doors": ["Front"]}, {"doors": [{"a": "b"}, 5]}, {"doors": [{}]}, {"doors": [{"open": True}]}, {"doors": [{"a": "1", "b": "2", "c": "3"}]},
                    {"doors": [{"a": {"b": "c"}}]}, {"doors": [{"a": ["b"]}]}, {"doors": [{"a": "b"}], "windows": [{"a": "b"}]}): c = table(odd); assert c == [], (odd, c)
        assert table({"doors": [{"door": "Front"}]}, bad=True) == [], "a card of a tool that failed"
        print("ok   a small table of a connected service is a card, under its tool's title or its own; too many rows, too long, control characters: cut to one line each; no other shape is one, and the AI hears the same as before")
        post(b"save", {"connections": []})
        # ------------------------------------------------------------ the first setup
        conf = json.load(open(os.path.join(e.dir, "direct.json"))); wo = lambda: re.findall(r"wo \d+ \d+ \d+$", told(), re.M)[-1]      # (picture bytes, as above)
        def save(): rev = json.loads(e.page.call("GET", "/api/direct")[2])["rev"]; st, _, d = e.page.call("POST", "/api/direct", lambda c: b"save " + e.page.seal2(c, json.dumps({**conf, "rev": rev}).encode()).hex().encode()); assert st == 200, d
        e.page.set(screen_text="off"); until(lambda: wo() == "wo 0 0 8", "off"); save(); time.sleep(1); assert wo() == "wo 0 0 8", "a save switched it on again"
        os.remove(os.path.join(e.dir, "direct.json")); save(); until(lambda: wo() == "wo 1 1 8", "on with the first setup")
        assert {"screen_text=on", "screen_timers=on"} <= set(open(os.path.join(e.dir, "config")).read().split())
        # ------------------------------------------------------------ what the Echo says by itself
        def due(kind, text, shows):
            os.killpg(e.proc.pid, signal.SIGTERM); e.proc.wait(); os.remove(f("ui.log"))
            open(os.path.join(e.dir, "direct-timers.json"), "w").write(json.dumps([{"number": 1, "reminder": kind, "total": 0, "due": int(time.time()) + 3, "text": text}])); e.start(0, "hassmic-host-screen")
            until(lambda: re.search(shows, told()), "it is on the screen", 20); at = re.search(shows, told()); until(lambda: re.search(r"^ws \d", told()[at.end():], re.M), "it is over", 20); return told()[:at.start()], told()[at.end():]
        before, after = due(1, "take out the garbage", r"wr [^\n]*take out the garbage"); assert "wr \n" not in after, "its words went when the voice began"
        lists(do="read", list="shopping"); before, after = due(2, "Read me the shopping list.", r"wr Claude here\.\n")
        assert "cd 12 11 30 7\tShopping\t" in before and none not in after, "its card went when the voice began"
        print("ok   a reminder's words, a routine's answer and its card are on the screen while the Echo says them")
        print("ok   set up for the first time: words and timers on the screen; an Echo that is set up keeps what it has")
        print("PASS")
    except BaseException: print("".join(e.text().splitlines(True)[-60:])); raise
    finally: os.killpg(e.proc.pid, signal.SIGTERM)


if __name__ == "__main__": main()
