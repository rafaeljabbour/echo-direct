#!/usr/bin/env python3
"""What direct mode remembers without being asked to, on build/hassmic-host: facts that an AI notices once a conversation is over
(direct_notes.c, proto_direct.c learn), and what was said in the last weeks (direct_past.c).  Both until they are switched off."""
import json, os, signal, stat, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import BUSY, Echo, play, text, use

told = lambda request: [json.loads(c["content"]) for m in request["messages"] if type(m["content"]) is list for c in m["content"] if c.get("type") == "tool_result"]
tools = lambda request: [t["name"] for t in request["tools"]]
keep = lambda *facts: use("notice", facts=[{"fact": f, "replaces": n} for f, n in facts])
learns = lambda request: "notice" in tools(request)
def about(request): s = request["system"]; return s if type(s) is str else "".join(x["text"] for x in s)
def post(echo, body): echo.page(); st, _, out = echo.browser.call("POST", "/api/direct", body.encode()); return st, json.loads(out)


def noticed(port):
    """A conversation counts as over after 6 s here (2 % of 5 minutes)"""
    script = []; echo = Echo(port, lambda service, j: (lambda x: x() if callable(x) else x)(script.pop(0) if learns(j) and script else text("Fine.")), HASSMIC_DIRECT_PATIENCE="2", routes=lambda at: [{"title": t, "names": [t.lower()], "api": "anthropic", "url": at(t.lower()), "key": "K", "model": "m"} for t in ("Usual", "Other")])
    notes = lambda: [(x["number"], x["text"], x["noticed"]) for x in echo.page()["notes"]]
    looks = lambda: [r for r in echo.asked() if learns(r)]
    try:
        assert echo.page()["learns"] is True and post(echo, "learn off")[1]["learns"] is False; echo.ask("I live in Vaughan."); time.sleep(8); assert not looks(), "it learns while that is off"
        assert post(echo, "learn on")[1]["learns"] is True and post(echo, "remember The user's sister is called Anna.")[0] == 200
        yield "on as it comes; switched off, nobody looks"
        script[:] = [keep(("The user lives in Vaughan.", 0), ("The user eats no fish.", 0)), text("done")]
        asked, _ = echo.ask("I live in Vaughan and I hate fish."); assert not learns(asked[0])
        first = echo.until(looks, "a look at what was said")[0]; assert first["messages"][-1]["content"] == "- I live in Vaughan and I hate fish.\n" and tools(first) == ["notice"] and "Anna" in about(first) and "Fine." not in json.dumps(first["messages"]) and asked[0].now and not first.now, first
        echo.until(lambda: len(notes()) == 3, "both facts"); assert notes()[1:] == [(2, "The user lives in Vaughan.", True), (3, "The user eats no fish.", True)], notes()
        time.sleep(7); assert len(looks()) == 2 and len(echo.said()) == 1, "looked twice, or said something of it"
        yield "a conversation is over: the AI sees the people's own words alone, and keeps two facts without a sound"
        script[:] = [keep(("The user is called Bob.", 1), ("The user lives in Toronto.", 2)), use("set_timer", seconds=60), text("done")]
        asked, _ = echo.ask("Other, we moved to Toronto."); assert "Vaughan" in about(asked[0]) and "out of date" in about(asked[0]); echo.until(lambda: len(looks()) == 3, "the looks"); assert {s[1] for s in echo.seen if s[0] == "asked"} == {"other"}, "another AI was told than the one that was asked"
        a = told(looks()[-1]); assert "asked for stays" in a[0][0]["error"] and a[0][1]["kept"] and "no such tool" in a[1]["error"] and not echo.page()["timers"], a
        assert [x[1:] for x in notes()] == [("The user's sister is called Anna.", False), ("The user eats no fish.", True), ("The user lives in Toronto.", True)], notes()
        yield "a fact that changed takes the old one's place; what was asked for stays, and nothing else can be done"
        echo.again(); assert len(notes()) == 3 and notes()[1][2] and echo.page()["learns"] and post(echo, "remember the user eats no fish.")[0] == 200 and notes()[1][2] is False, notes()
        yield "kept over a restart; asked for as well, it is no longer only noticed"
        for lot in range(4):
            script[:] = [keep(*((f"Fact {lot}.{i}.", 0) for i in range(6)))]; echo.ask("Facts."); echo.until(lambda: any(x[1] == f"Fact {lot}.5." for x in notes()), "the facts")
        n = notes(); assert sum(x[2] for x in n) == 20 and len(n) == 22 and n[0][1].endswith("Anna."), n
        yield "at most twenty: the oldest noticed one makes room"
        echo.ask("I like tea."); time.sleep(1.5); echo.begin("And coffee."); echo.until(echo.said, "an answer"); echo.until(looks, "a look"); assert "tea" in looks()[0]["messages"][-1]["content"] and "coffee" in looks()[0]["messages"][-1]["content"], looks()[0]["messages"]
        yield "a talk that goes on is one conversation"
        script[:] = [BUSY]; echo.ask("I play the oboe."); echo.until(looks, "a look that is refused"); n = len(looks()); script[:] = [keep(("The user plays the oboe.", 0)), text("done")]
        echo.ask("What now?"); echo.until(lambda: any("oboe" in x[1] for x in notes()), "the next look, at that too", 20); assert looks()[-1]["messages"][0]["content"] == "- I play the oboe.\n- What now?\n", looks()[-1]["messages"]
        n = len(notes()); time.sleep(7); assert all("oboe" not in r["messages"][0]["content"] for r in looks()[3:]), "looked through again"
        yield "the AI could not look through it: it is looked through later, once"
        for how in "forget 0", "learn off":
            post(echo, "learn on"); open_, script[:] = threading.Event(), [lambda: open_.wait(10) and keep(("Has a daughter called Mia.", 0)), text("done")]
            echo.ask("My daughter is called Mia."); echo.until(looks, "a look at it"); assert post(echo, how)[0] == 200; open_.set(); time.sleep(2); assert not any("Mia" in x[1] for x in notes()), (how, notes())
            post(echo, "remember The user has a dog."); script.clear()
        yield "all is to be forgotten, or no more learned, while an AI looks through the words: nothing of it is kept"
        n = len(notes()); assert post(echo, "learn off")[1]["learns"] is False; echo.ask("I like cocoa."); time.sleep(8); assert not looks()
        yield "switched off, nothing new is kept"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def past(port):
    """What was said is kept here, and looked up"""
    script = []; echo = Echo(port, lambda service, j: script.pop(0) if script else text("Try Pizzeria Libretto."))
    def ask(words): r = echo.ask(words); echo.idle(); return r        # (what was heard is written down once it was)
    def look(**args): script[:] = [use("past_conversations", **args), text("That one.")]; return told(ask("What was it?")[0][1])[-1]["here"]
    said = lambda a: [x["user"] for x in a["newest_first"]]; p = echo.f("direct-past")
    try:
        assert echo.page()["past"] == {"on": True, "count": 0} and post(echo, "past off")[1]["past"]["on"] is False; asked, _ = ask("Where can we eat pizza?"); assert "past_conversations" not in tools(asked[0]) and not os.path.exists(p)
        assert post(echo, "past on")[1]["past"] == {"on": True, "count": 0}
        yield "on as it comes; switched off, the AI is not offered it"
        asked, _ = ask("Where can we eat pizza?"); assert "past_conversations" in tools(asked[0]) and stat.S_IMODE(os.stat(p).st_mode) == 0o600
        ask("Is it far?"); a = look(search="restaurant pizza"); assert said(a)[-1] == "Where can we eat pizza?" and a["newest_first"][0]["you"] == "Try Pizzeria Libretto." and time.strftime("%Y-%m-%d") in a["newest_first"][0]["when"], a
        assert len(said(look(search="elephant"))) == 3 and echo.page()["past"]["count"] == 4
        yield "looked up by a few words: what was asked, answered, and when"
        now = int(time.time()); old = lambda days, q: json.dumps({"at": now - days * 86400, "user": q, "you": "Yes. " + "\u00e9" * 900}) + "\n"
        echo.write("direct-past", old(40, "Older than that?") + old(20, "Three weeks ago?") + old(2, "The day before yesterday?") + '{"at": 17'); echo.again()
        a = look(days=30); assert said(a) == ["The day before yesterday?", "Three weeks ago?"], said(a); assert said(look(days=1))[-1] != "The day before yesterday?"; a = look(days=5); assert said(a)[1:] == ["What was it?", "The day before yesterday?"] and len(a["newest_first"][2]["you"].encode()) < 1400, a
        echo.write("direct-past", old(2, "The day before yesterday?") + '{"at": 17'); echo.again(); ask("Kept?"); a = look(days=30); assert said(a) == ["Kept?", "The day before yesterday?"], a
        yield "of the days asked for, and nothing older than thirty; a line that a power cut broke does no harm"
        echo.write("direct-past", "".join(old(1, f"Question {i}?" if i != 300 else "Elephants?") for i in range(600))); echo.again(); ask("One more?"); assert 495 <= echo.page()["past"]["count"] <= 501, echo.page()["past"]
        a = look(search="question"); assert len(a["newest_first"]) == 20 and a["left_out"] > 400 and said(a)[0] == "Question 599?", (said(a), a["left_out"]); a = said(look(search="big elephant")); assert len(a) == 20 and a[-1] == "Elephants?" and "Question 599?" in a, a
        yield "never more than six hundred, and twenty for one look: what has the words, then the newest"
        assert post(echo, "past forget")[1]["past"] == {"on": True, "count": 0} and not os.path.exists(p); r, _ = ask("Again?"); assert "One more?" not in json.dumps(r[0]["messages"]), r[0]["messages"]; assert echo.page()["past"]["count"] == 1
        assert post(echo, "past off")[1]["past"] == {"on": False, "count": 0} and not os.path.exists(p); r, _ = ask("Now?"); assert not os.path.exists(p) and "Again?" not in json.dumps(r[0]["messages"]), r[0]["messages"]
        yield "forgotten at once, by the conversation too; switched off, all of it is deleted"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def lists(port):
    """Shopping and the like (direct_lists.c)"""
    script = []; echo = Echo(port, lambda service, j: script.pop(0) if script else text("Done."))
    def do(**args): script[:] = [use("lists", **args), text("Done.")]; return told(echo.ask("The list, please.")[0][1])[-1]
    page = lambda: {x["list"]: x["items"] for x in echo.page()["lists"]}
    try:
        assert page() == {} and do(do="read") == {"lists": []}; a = do(do="add", list="shopping", items=["2 liters of milk", "Eggs", "  "]); assert a == {"list": "shopping", "added": ["2 liters of milk", "Eggs"], "now_on_it": ["2 liters of milk", "Eggs"]}, a
        a = do(do="add", list="Shopping", items=["eggs", "salt: fine"]); assert a["added"] == ["salt: fine"] and a["on_it_already"] == ["eggs"], a; do(do="add", list="to: do", items=["call Anna"])
        asked, _ = echo.ask("What now?"); assert "Lists there are now: shopping (3), to  do (1)." in about(asked[0]) and "milk" not in about(asked[0]), about(asked[0])
        yield "put on by voice, once each; the AI knows which lists there are, and reads one when it is asked"
        do(do="add", list="shopping", items=["3 ripe bananas", "coffee", "coffee filters", "shampoo"])
        a = do(do="remove", list="shopping", items=["Bananas", "EGGS", "coff", "ham"]); assert a["removed"] == ["3 ripe bananas", "Eggs"] and a["not_on_it"] == ["ham"] and a["several_fit"] == {"coff": ["coffee", "coffee filters"]} and "coffee" in a["now_on_it"], a
        a = do(do="remove", list="shopping", items=["coffee", "coffee filters", "shampoo"]); assert a["now_on_it"] == ["2 liters of milk", "salt: fine"], a
        a = do(do="read"); assert a == {"lists": [{"list": "shopping", "items": ["2 liters of milk", "salt: fine"]}, {"list": "to  do", "items": ["call Anna"]}]}, a
        yield "taken off by its name, or by a word that only one has; where several have it, it is told which, and none goes"
        assert "which list" in do(do="add", items=["x"])["error"] and "items" in do(do="add", list="x")["error"] and "one of" in do(do="eat", list="x")["error"] and do(do="add", list="shopping", items=["y" * 195])["no_room_for"]
        assert "one of" in post(echo, "list {}")[1]["error"] and post(echo, "list nonsense")[0] == 400; post(echo, 'list {"do":"add","list":"shopping","items":["Eggs"]}'); assert page()["shopping"] == ["2 liters of milk", "salt: fine", "Eggs"], page()
        echo.again(); assert page() == {"shopping": ["2 liters of milk", "salt: fine", "Eggs"], "to  do": ["call Anna"]}, page(); assert stat.S_IMODE(os.stat(echo.f("direct-lists")).st_mode) == 0o600
        yield "the page does the same; kept over a restart, and what makes no sense is refused in words"
        listed = lambda name: next(x for x in echo.page()["lists"] if x["list"] == name); on = lambda what, **args: post(echo, "list " + json.dumps({"do": what, **args}))
        on("add", list="shop", items=["Milk", "Milk chocolate", "Eggs"]); milk, choc, eggs = listed("shop")["marks"]
        assert on("remove", marks=[milk])[0] == 200; st, a = on("remove", marks=[milk]); assert st == 400 and "off the list" in a["error"] and listed("shop")["items"] == ["Milk chocolate", "Eggs"], (st, a, listed("shop"))
        assert on("remove", marks=[eggs, choc])[0] == 200 and "shop" not in page()
        yield "ticked off twice, as by two phones: only that one goes, not another with the same word"
        long_ = ["\u00fc" * 98, "z" * 260]; a = do(do="add", list="shopping", items=[*long_, "Jam"]); assert a["added"] == ["Jam"] and a["no_room_for"][0] == long_[0] and a["no_room_for"][1].startswith("zzz"), a
        st, a = on("add", list="shopping", items=[*long_, "Tea"]); assert st == 400 and "\u00fc\u00fc\u2026" in a["error"] and "zzz\u2026" in a["error"] and "Tea" not in a["error"] and page()["shopping"][3:] == ["Jam", "Tea"], (st, a)
        assert on("remove", marks=listed("shopping")["marks"][3:])[0] == 200
        yield "what is too long is named, to the AI and on the page"
        a = do(do="clear", list="shopping"); assert len(a["removed"]) == 3 and a["now_on_it"] == [] and list(page()) == ["to  do"] and "milk" not in open(echo.f("direct-lists")).read(), a
        a = do(do="add", list="big", items=[f"Thing {i}" for i in range(210)]); assert len(a["added"]) == 199 and len(a["no_room_for"]) == 11, a; st, a = on("add", list="big", items=["Insulin", "A", "B", "C", "D"]); assert st == 400 and "Insulin" in a["error"] and "and 2 more" in a["error"] and "200 things" in a["error"], (st, a)
        yield "cleared, its words are gone from the Echo; two hundred things at most"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def aside(port):
    """What the Echo said or rang for by itself: "what was that?" (direct_past.c past_aside)"""
    script = []; echo = Echo(port, lambda service, j: script.pop(0) if script else text("A cat walks into a bar."))
    def look(): script[:] = [use("past_conversations", search="elephant"), text("That one.")]; r = echo.ask("What was that?")[0]; echo.idle(); return [(x["kind"], x["text"]) for x in told(r[1])[-1]["here"]["said_by_itself"]]
    def rings(): echo.until(lambda: all(t["rings"] for t in echo.page()["timers"]), "the ring"); assert post(echo, "ring stop")[0] in (200, 400)
    try:
        now = int(time.time()); echo.stop(); plan = [(1, f"Nothing {i}", -60 + i) for i in range(9)] + [(1, "take the pills", -20), (2, "tell me a joke", -10), (0, "", 12)]
        echo.write("direct-timers.json", json.dumps([{"number": i + 1, "reminder": kind, "total": 60, "due": now + due, "text": words} for i, (kind, words, due) in enumerate(plan)])); echo.start(); rings()
        a = look(); assert ("routine", "A cat walks into a bar.") in a and ("reminder", "take the pills") in a and ("timer", "") in a and len(a) == 10 and ("reminder", "Nothing 1") not in a and a[-1] == ("reminder", "Nothing 2"), a
        yield "the last ten things that it said or rang for by itself are told when somebody asks what that was: reminders, a routine's answer, a timer"
        assert not any("pills" in open(echo.f(n), errors="replace").read() for n in os.listdir(echo.state) if n.startswith("direct-")), "kept in a file"
        post(echo, "past forget"); assert look() == []; post(echo, "past off"); script[:] = [use("set_timer", seconds=1, label="egg"), text("Set.")]; echo.ask("An egg."); rings(); post(echo, "past on"); assert look() == []
        yield "in memory only; forgotten with the past conversations, and with those off nothing of it is kept"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([noticed, past, aside, lists], 26700)
