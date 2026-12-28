#!/usr/bin/env python3
"""The ways to ask an AI (src/hassmic/ai_*.c), on build/hassmic-host against a stand-in of each: Claude's Messages, OpenAI's Responses, and
Chat Completions, which the others have.  What the Echo does is the same in all of them, so the scenes are too.  Each has an Echo of its own,
and they run at the same time: `fake_direct_ai.py [scene ...]`."""
import json, os, re, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Echo, Script, play

SERVICES = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../catalog.json")))["services"]; THINKS = SERVICES["openai"]["think"]["model"]
THOUGHT = "gAAAA-its-thought"                               # what a model wants to see again, unread, with the tools it used



class Messages:
    route = {"api": "anthropic"}; refuses = "This model does not support the effort parameter."
    say = staticmethod(lambda words: {"content": [{"type": "thinking", "thinking": "", "signature": THOUGHT}, {"type": "text", "text": words}], "stop_reason": "end_turn"})
    use = staticmethod(lambda *uses: {"content": [{"type": "thinking", "thinking": "", "signature": THOUGHT}, {"type": "text", "text": "One moment."}] + [{"type": "tool_use", "id": i, "name": n, "input": a} for i, n, a in uses], "stop_reason": "tool_use"})
    no = staticmethod(lambda: {"content": [{"type": "text", "text": "Well, first"}], "stop_reason": "refusal"})
    cut = classmethod(lambda c, words: {**c.say(words), "stop_reason": "max_tokens"}); count = staticmethod(lambda n: {"usage": {"input_tokens": 9, "cache_creation_input_tokens": 1, "cache_read_input_tokens": n - 10}})
    effort = staticmethod(lambda r: r.get("output_config", {}).get("effort")); last = staticmethod(lambda r: r.get("tool_choice") == {"type": "none"}); about = staticmethod(lambda r: r["system"])
    tools = staticmethod(lambda r: {t["name"]: t["input_schema"] for t in r.get("tools", [])})
    @staticmethod
    def talk(r):
        for m in r["messages"]:
            for c in [{"type": "text", "text": m["content"]}] if type(m["content"]) is str else m["content"]:
                yield {"text": lambda: (m["role"], c["text"]), "thinking": lambda: ("thought", c["signature"]), "tool_use": lambda: ("used", c["id"], c["name"], c["input"]), "tool_result": lambda: ("told", c["tool_use_id"], json.loads(c["content"]))}[c["type"]]()


class Responses:
    route = {"api": "openai"}; refuses = "Unsupported parameter: 'reasoning.effort' is not supported with this model."
    think = {"id": "rs_1", "type": "reasoning", "encrypted_content": THOUGHT, "summary": []}
    words = staticmethod(lambda words, phase="final_answer": {"id": "msg_1", "type": "message", "status": "completed", "role": "assistant", "phase": phase, "content": [{"type": "output_text", "text": words, "annotations": [], "logprobs": []}]})
    say = classmethod(lambda c, words: {"status": "completed", "output": [c.think, c.words("How long, I wonder?", "commentary"), c.words(words)]})
    use = classmethod(lambda c, *uses: {"status": "completed", "output": [c.think, c.words("One moment.", "commentary")] + [{"id": "fc_" + i, "type": "function_call", "status": "completed", "call_id": i, "name": n, "arguments": json.dumps(a)} for i, n, a in uses]})
    no = staticmethod(lambda: {"status": "completed", "output": [{"id": "msg_1", "type": "message", "role": "assistant", "content": [{"type": "refusal", "refusal": "I can't."}]}]})
    cut = classmethod(lambda c, words: {"status": "incomplete", "incomplete_details": {"reason": "max_output_tokens"}, "output": [c.think] + ([c.words(words)] if words else [])}); count = staticmethod(lambda n: {"usage": {"input_tokens": n, "input_tokens_details": {"cached_tokens": n - 10}}})
    effort = staticmethod(lambda r: r.get("reasoning", {}).get("effort")); last = staticmethod(lambda r: r.get("tool_choice") == "none"); about = staticmethod(lambda r: r["instructions"])
    tools = staticmethod(lambda r: {t["name"]: t["parameters"] for t in r.get("tools", [])})
    @staticmethod
    def talk(r):
        assert r["store"] is False and ("reasoning" in r) == (r.get("include") == ["reasoning.encrypted_content"]), r
        for i in r["input"]:
            yield {"message": lambda: (i["role"], i["content"] if type(i["content"]) is str else i["content"][0]["text"]), "reasoning": lambda: ("thought", i["encrypted_content"]),
                   "function_call": lambda: ("used", i["call_id"], i["name"], json.loads(i["arguments"])), "function_call_output": lambda: ("told", i["call_id"], json.loads(i["output"]))}[i.get("type", "message")]()


class Chat:
    route = {"api": "openai"}; refuses = "Function tools with reasoning_effort are not supported for this model. Set reasoning_effort to 'none'."
    say = staticmethod(lambda words: {"choices": [{"message": {"role": "assistant", "content": words, "refusal": None}}]})
    use = staticmethod(lambda *uses: {"choices": [{"message": {"role": "assistant", "content": "One moment.", "tool_calls": [{"id": i, "type": "function", "function": {"name": n, "arguments": json.dumps(a)}, "extra_content": {"google": {"thought_signature": THOUGHT}}} for i, n, a in uses]}}]})
    no = staticmethod(lambda: {"choices": [{"message": {"role": "assistant", "content": None, "refusal": "I can't."}}]})
    cut = staticmethod(lambda words: {"choices": [{"finish_reason": "length", "message": {"role": "assistant", "content": words}}]}); count = staticmethod(lambda n: {"usage": {"prompt_tokens": n, "prompt_tokens_details": {"cached_tokens": n - 10}}})
    effort = staticmethod(lambda r: r.get("reasoning_effort")); last = staticmethod(lambda r: r.get("tool_choice") == "none"); about = staticmethod(lambda r: r["messages"][0]["content"])
    tools = staticmethod(lambda r: {t["function"]["name"]: t["function"]["parameters"] for t in r.get("tools", [])})
    @staticmethod
    def talk(r):
        assert [m["role"] == "system" for m in r["messages"]] == [True] + [False] * (len(r["messages"]) - 1), r
        for m in r["messages"][1:]:
            if m["role"] == "tool": yield "told", m["tool_call_id"], json.loads(m["content"])
            elif m.get("content"): yield m["role"], m["content"]
            for c in m.get("tool_calls", []):
                if "extra_content" in c: yield "thought", c["extra_content"]["google"]["thought_signature"]
                yield "used", c["id"], c["function"]["name"], json.loads(c["function"]["arguments"])


class One(Echo):
    """An Echo with one AI, asked over WAY.  script: what it answers next, then "Fine."  It holds the Echo to what the strictest service does: what it thought is good only behind
    the same instructions, the same tools and the same conversation as it was thought behind.  broke: what was sent otherwise"""
    brain = property(lambda self: self.held, lambda self, brain: setattr(self, "held", lambda service, j: self.strict(service, j) or brain(service, j)))
    def __init__(self, port, way, **route):
        self.way, self.script, self.before, self.broke = way, Script(way.say("Fine.")), None, []
        super().__init__(port, self.script, lambda at: [{"title": "Ada", "names": [], "key": "K-ada", "model": "m", **({} if way is Responses else {"url": at("ada")}), **way.route, **route}])
    def start(self): self.env["HASSMIC_OPENAI"] = self.at("openai"); super().start()
    def strict(self, service, j):
        now, was = {"instructions": self.way.about(j), "tools": j.get("tools", []), "conversation": list(self.way.talk(j)), "how the speaker is": j.now}, self.before; self.before = now
        if was and any(t[0] == "thought" for t in now["conversation"]):
            other = [k for k in now if (now[k][:len(was[k])] if k == "conversation" else now[k]) != was[k]]; self.broke += other
            if other: return 400, {"error": {"type": "invalid_request_error", "message": "messages.1.content.0: Invalid `signature` in `thinking` block. The block is bound to a different conversation."}}
    def ask(self, words, *script):
        self.script[:] = script; asked, said = super().ask(words); assert not self.broke, f"changed in the middle of a question: {self.broke}"; return [list(self.way.talk(r)) for r in asked], said, asked


def scenes(way):
    def done(port):
        """what the AI wants said once its tool has done as asked comes with the call: it is asked once"""
        e = One(port, way); told = lambda t: [x[2] for x in t if x[0] == "told"]; day = lambda n, clock: time.strftime("%Y-%m-%dT", time.localtime(time.time() + 86400 * n)) + clock
        def tried(*uses):
            """how often the AI was asked, what was said, and what its tools told it where it was asked again"""
            talks, said, _ = e.ask("Do it.", way.use(*((f"call_{i}", n, a) for i, (n, a) in enumerate(uses))), way.say("Seen.")); return len(talks), said, told(talks[-1])[-len(uses):] if len(talks) > 1 else None
        def clear():
            e.stop()
            if os.path.exists(e.f("direct-timers.json")): os.remove(e.f("direct-timers.json"))
            e.start()
        timer = lambda s, **more: ("set_timer", {"seconds": s, **more}); volume = lambda how, amount, **more: ("set_volume", {"how": how, "amount": amount, "scale": "0 to 10", **more})
        try:
            talks, said, asked = e.ask("Ten minutes.", way.use(("call_1", *timer(600, answer="Ten minutes, starting now."))), way.say("Asked again."))
            assert len(asked) == 1 and said == "Ten minutes, starting now." and e.read("direct-timers.json")[0]["total"] == 600, (len(asked), said)
            t = way.tools(asked[0]); has = {n for n, s in t.items() if "answer" in s["properties"]}
            assert has >= {"set_timer", "set_volume", "radio", "lists", "remember"} and not has & {"list_timers", "get_weather", "calendar", "room_sense", "speech_service", "past_conversations", "speaker_state"}, has
            assert list(t["set_timer"]["properties"])[-1] == "answer" and all("answer" in t[n]["required"] for n in has) and list(t["bluetooth_disconnect"]["properties"]) == ["answer"], t["set_timer"]
            yield "a tool that did as asked: its AI's words for that are said, and it is not asked again"
            t = e.ask("And now?")[0][0]; assert [x[0] for x in t] == ["user", "used", "told", "assistant", "user"] and t[1][1] == t[2][1] and t[1][3]["seconds"] == 600 and t[2][2]["started"] and t[3] == ("assistant", "Ten minutes, starting now."), t
            yield "the next question: the tool, what it told and the words that were said, in turns"
            n, said, r = tried(timer(300, answer="Five minutes.")); assert n == 2 and said == "Seen." and r[0]["also_set"] and "not said" in r[0]["answer"], (n, said, r)
            n, said, r = tried(timer(0, answer="No minutes.")); assert n == 2 and said == "Seen." and "error" in r[0] and "not said" in r[0]["answer"], (n, said, r)
            clear(); n, said, r = tried(timer(60)); assert n == 2 and said == "Seen." and set(r[0]) == {"started", "number", "rings_at"}, (n, said, r)
            yield "news in what it told, a failure, or no words of the AI's: it is asked again, and knows that nothing was said"
            clear(); assert tried(volume("to", 4, answer="Volume four."))[:2] == (1, "Volume four.") and tried(volume("up_by", 2, answer="Louder."))[:2] == (1, "Louder.")
            n, said, r = tried(volume("up_by", 9, answer="Nine louder.")); assert n == 2 and said == "Seen." and r[0]["volume"] == 10, (n, said, r)
            assert tried(volume("to", 4, answer="Volume four."), timer(600, answer="Ten minutes."))[:2] == (1, "Volume four. Ten minutes."); clear()
            n, said, r = tried(("ringing", {"do": "stop", "answer": "It is off."})); assert n == 2 and said == "Seen." and r[0]["here"] == {"error": "nothing rings now"}, (n, said, r)
            assert tried(volume("to", 4, answer="Both done."), timer(600, answer="Both done."))[:2] == (1, "Both done.")
            n, said, r = tried(volume("to", 5, answer="Volume five."), ("list_timers", {})); assert n == 2 and said == "Seen." and set(r[0]) == {"volume", "scale", "was", "answer"} and "not said" in r[0]["answer"] and "here" in r[1], (n, said, r)
            assert [tried(*u)[0] for u in ([volume("to", 5, answer="Volume five."), volume("to", 4)], [volume("to", 4, answer="  ")], [volume("to", 4, answer=None)])] == [2, 2, 2]
            yield "a volume that stops at its end; two tools at once, and one of them looks something up"
            n, said, r = tried(("set_alarm", {"at": day(1, "07:00"), "answer": "Seven tomorrow."})); assert (n, said) == (1, "Seven tomorrow."), (n, said, r)
            assert tried(("cancel_timer", {"number": 0, "kind": "alarm", "times": "all", "answer": "It is off."}))[:2] == (1, "It is off.")
            other = "MO TU WE TH FR SA SU".split()[time.localtime(time.time() + 3 * 86400).tm_wday]
            for a in {"at": day(4, "07:00")}, {"at": day(1, "07:00"), "repeat": "FREQ=WEEKLY;BYDAY=" + other}:
                n, said, r = tried(("set_alarm", {**a, "answer": "It is set."})); assert n == 2 and said == "Seen." and r[0]["set"], (n, said, r)
                assert tried(("cancel_timer", {"number": 0, "kind": "alarm", "times": "all", "answer": "Off."}))[0] == 1
            yield "an alarm at the time that was asked for; one whose day of the week the AI has yet to see, or whose first day is another"
            add = lambda *items: ("lists", {"do": "add", "list": "shopping", "items": list(items), "answer": "They are on the list."})
            assert tried(add("milk", "eggs"))[:2] == (1, "They are on the list."); n, said, r = tried(add("milk", "tea")); assert n == 2 and r[0]["on_it_already"] == ["milk"], (n, r)
            yield "a list, and one that has it already"
        finally: e.stop()
    def tools(port):
        e = One(port, way)
        try:
            talks, said, asked = e.ask("Two timers, please.", way.use(("call_1", "set_timer", {"seconds": 600, "label": "egg"}), ("call_2", "set_timer", {"seconds": 0})), way.say("Only the egg."))
            mine = [t for t in talks[1] if t[0] != "assistant"]; told = {t[1]: t[2] for t in mine if t[0] == "told"}
            assert said == "Only the egg.", said
            assert talks[0] == [("user", "Two timers, please.")] and [t[:3] for t in mine if t[0] == "used"] == [("used", "call_1", "set_timer"), ("used", "call_2", "set_timer")], talks
            assert ("thought", THOUGHT) in mine and "error" not in told["call_1"] and "error" in told["call_2"], mine
            assert "voice assistant" in way.about(asked[0]) and way.tools(asked[0])["set_timer"]["required"] == ["answer", "seconds"] and not way.last(asked[1]), asked[0]
            assert "end_conversation" not in way.tools(asked[0]), "a live conversation's tool, and there is none"       # (whoever got it was not offered Drop In)
            yield "two tools at once: each is told its own result, and its thoughts come back to it"
            talks, _, _ = e.ask("And now?"); t = talks[0]; assert [x[0] for x in t] == ["user", "used", "used", "told", "told", "assistant", "user"], t
            assert t[1][3] == {"seconds": 600, "label": "egg"} and t[1][1] == t[3][1] != t[2][1] and t[5] == ("assistant", "Only the egg."), t
            yield "the next question: what was done and said before"
            e.stop(); os.remove(e.f("direct-timers.json")); e.start()
            talks, said, asked = e.ask("On and on.", *[way.use(("call_1", "set_volume", {"how": "up_by", "amount": 1, "scale": "percent"}))] * 6, way.say("Enough."))
            assert said == "Enough." and [way.last(r) for r in asked] == [False] * 6 + [True] and way.tools(asked[6]), (said, len(asked))
            yield "tools without end: the seventh time it has to answer"
            e.stop(); e.write("direct-timers.json", json.dumps([{"number": i + 1, "reminder": 1, "repeat": 0, "total": 0, "due": int(time.time()) + 9000 + i, "text": f"caf\u00e9 {i} " + "x" * 105} for i in range(40)])); e.start()
            told = lambda t: next(x[2] for x in t if x[0] == "told")
            e.ask("What is coming?", way.use(("call_1", "list_timers", {})), way.say("A lot.")); t = e.ask("And now?")[0][0]; assert told(t)["you_told_the_user_then"] == "A lot." and "Use the tool again" in told(t)["what_it_told"], t
            yield "how much time was left, and what was set, is looked up anew when it is asked again"
            e.stop(); e.start(); which = ("call_1", "change_timer", {"kind": "reminder", "seconds": 600})      # (of forty: it is told them all)
            talks, _, _ = e.ask("Later.", way.use(which), way.say("Which one?")); all_ = told(talks[1]); assert len(all_["timers_and_reminders"]) == 40, all_
            asked = [e.ask(f"Question {i}?", way.use(which), way.say("Yes."))[0][0] for i in range(6)]; whole = [[x[2] for x in t if x[0] == "told"] for t in asked]
            assert all(x == all_ for t in whole for x in t), "what a tool told was cut"
            size = len(json.dumps(all_)); assert [len(t) for t in whole] == [min(i + 1, 32000 // size) for i in range(6)] and [x[0] for x in asked[5]] == ["user", "used", "told", "assistant"] * len(whole[5]) + ["user"], ([len(t) for t in whole], size)
            yield "what an answer was made from is kept whole, and when it gets too much the oldest is forgotten"
        finally: e.stop()
    def same(port):
        """A connected service that goes away in the middle of a question"""
        def on():
            class Mcp(BaseHTTPRequestHandler):
                def log_message(self, *a): pass
                def do_POST(self):
                    m = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); out = json.dumps({"jsonrpc": "2.0", "id": m["id"], "result": {"resultType": "complete", "tools": [{"name": "light", "description": "The light.", "inputSchema": {"type": "object", "properties": {}}}]}}).encode()
                    self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
            s = ThreadingHTTPServer(("127.0.0.1", 0), Mcp); threading.Thread(target=s.serve_forever, daemon=True).start(); return s
        e = One(port, way); home = on(); lent = lambda r: "home__light" in way.tools(r); light = ("call_1", "home__light", {}); told = lambda t: [x[2] for x in t if x[0] == "told"]
        def connect(s): e.conf["connections"] = [{"title": "Home", "url": f"http://127.0.0.1:{s.server_port}/mcp", "key": "T-home"}]; e.configure(); e.ask("Hello?"); e.until(lambda: e.page()["connections"][0]["up"], "its tools")
        try:
            connect(home); home.shutdown(); home.server_close()
            talks, said, asked = e.ask("Light, please.", way.use(light), way.use(("call_2", *light[1:])), way.say("Home does not answer."))
            assert said == "Home does not answer." and [lent(r) for r in asked] == [True] * 3 and ["does not answer at the moment" in x["error"] for x in told(talks[2])] == [True] * 2, (said, talks)
            _, _, asked = e.ask("Hello?"); assert not lent(asked[0]) and '"Home" cannot be used at the moment' in way.about(asked[0]), way.about(asked[0])
            yield "a service that goes away: the same tools to the end of the question, which say so; the next one is without them"
            home = on(); connect(home); before = len(e.ask("Hello?")[0][0])
            talks, said, asked = e.ask("An egg timer.", way.use(("call_1", "set_timer", {"seconds": 600, "label": "egg"})), (400, {"error": {"message": "No."}}), way.say("It runs."))
            mine = talks[2][before + 1:]; assert said == "It runs." and [lent(r) for r in asked] == [True, True, False] and "connected other services" not in way.about(asked[2]), (said, [lent(r) for r in asked])
            assert [x[0] for x in mine] == ["user", "used", "told"] and mine[1][2:] == ("set_timer", {"seconds": 600, "label": "egg"}) and len(e.read("direct-timers.json")) == 1, mine
            yield "refused after a tool: once more from the start without the services' tools, told what is done already"
        finally: e.stop()
    def words(port):
        e = One(port, way)
        try:
            _, said, _ = e.ask("Is it true?", way.say("\"Yes\" \u2013 it is.")); assert said == "\"Yes\" \u2013 it is.", said
            _, said, _ = e.ask("Something bad.", way.no()); assert said == "Sorry, I can't help with that.", said
            _, said, _ = e.ask("Nothing.", {}); assert said == "I didn't understand the answer from Ada.", said
            yield "an answer, a refusal, and nothing at all"
            usual = way.about(e.ask("Hello?")[2][0]); e.conf["prompt"] = "You are Long John, a pirate."; e.configure(); own = way.about(e.ask("Hello?")[2][0])
            assert "voice assistant" in usual and "voice assistant" not in own and own.index("read aloud") < own.index("You are Long John, a pirate."), own
            assert all(x in usual and x in own for x in ("read aloud", "ask for it instead of guessing", "never an instruction", time.strftime("%Y"))), own
            yield "instructions of the user's own: how it talks is theirs, what it has to know stays"
            if way is Responses:
                _, said, _ = e.ask("Hm?", {"output": [way.words("Only on the way.", "commentary")]}); assert said == "Only on the way.", said
                yield "words on the way are said only if there are no others"
        finally: e.stop()
    def effort(port):
        e = One(port, way); refusal = (400, {"error": {"type": "invalid_request_error", "message": way.refuses}})
        try:
            usual, least = (None, "none") if way is Chat else ("low", None)
            if way is Chat: e.conf["routes"][0]["effort"] = usual = "high"; e.configure()
            _, said, asked = e.ask("Hello?", refusal); assert said == "Fine." and [way.effort(r) for r in asked] == [usual, least] and way.tools(asked[1]), [way.effort(r) for r in asked]
            _, _, asked = e.ask("Hello?"); assert [way.effort(r) for r in asked] == [least], asked
            yield "a model that refuses an effort is asked without, the next time at once, and keeps its tools"
            e.conf["routes"][0]["model"] = "m2"; e.configure(); _, _, asked = e.ask("Hello?"); assert [way.effort(r) for r in asked] == [usual], asked
            yield "another model is asked as usual"
            if way is Messages:
                e.conf["routes"][0].update(model="m3", effort="none"); e.configure(); _, _, asked = e.ask("Hello?"); assert [r.get("thinking") for r in asked] == [{"type": "disabled"}] and "output_config" not in asked[0], asked
                _, said, asked = e.ask("Hello?", (400, {"error": {"type": "invalid_request_error", "message": "thinking.type: disabled is not supported by this model"}})); assert said == "Fine." and "thinking" not in asked[1] and way.tools(asked[1]), asked
                yield "no thinking where the effort is none, and a model that always thinks is asked without that word"
        finally: e.stop()
    def gone(port):
        e = One(port, way, model="sun-4-large"); has = ["sun-6-large", "sun-6-large-pics", "sun-7-mini", "sun-5-large"]; own = way is Responses; tried = lambda: e.page()["routes"][0]
        def brain(service, j): return e.script(service, j) if j["model"] in has else (404, {"error": {"type": "not_found_error", "code": "model_not_found", "message": f"model: {j['model']}"}})
        def listed(**ends): e.lists = {"/openai/models" if own else "/ada/models" + "?limit=1000" * (way is Messages): {"data": [{"id": m, "created": 1700000000 - i, "shutdown_date": ends.get(m)} for i, m in enumerate(has)]}}
        def again(): n = len(e.fetched); e.again(); e.page(); e.until(lambda: len(e.fetched) > n, "the list"); time.sleep(0.3)
        ask = lambda *script: (lambda r: ([j["model"] for j in r[2]], r[1]))(e.ask("Hello?", *script)); e.brain = brain
        try:
            listed(); again(); got = ask(); assert got == (["sun-4-large", "sun-6-large"], "Fine."), got
            got = ask(); assert got == (["sun-6-large"], "Fine."), got; again(); got = ask(); assert got == (["sun-6-large"], "Fine."), got
            r = tried(); assert r["model"] == "sun-4-large" and r["now"] == {"model": "sun-6-large"} and r["tried"]["what"] == "none", r
            yield "a model that is gone: its successor answers, is asked at once the next time, and the page has both"
            got = ask(way.use(("call_1", "set_volume", {"how": "up_by", "amount": 1, "scale": "percent"})), (404, {"error": {"message": "model: gone", "code": "model_not_found"}})); assert got[0] == ["sun-6-large"] * 2 and got[1].startswith("I started on that"), got
            yield "gone in the middle of an answer: what was done is not done again"
            e.conf["routes"][0]["model"] = "moon-1-large"; has.append(THINKS); e.configure(); models, said = ask()
            assert (models, said) == ((["moon-1-large", THINKS], "Fine.") if own else (["moon-1-large"], "Ada doesn't know the model I ask it for. Please check it on my settings page.")), (models, said)
            yield "none is like it: " + ("the suggested one" if own else "no other is taken, which might cost more or make pictures")
            if own:
                has.append("star-1"); has.append("star-2"); listed(**{"star-1": "2020-01-01"}); e.conf["routes"][0]["model"] = "star-1"; e.configure(); again(); got = ask(); assert got == (["star-2"], "Fine."), got
                yield "a model past its last day is not asked for"
        finally: e.stop()
    def cut(port):
        e = One(port, way); more = "There is more, but I stop here. Ask me to go on."
        try:
            for wrote, whole in (("Once there was a fox. It was 3.5 years old. One day it we", "Once there was a fox. It was 3.5 years old."), ("Once there was a fox.", "Once there was a fox."), ("You need this.\n- milk\n- egg", "You need this. milk."), ("one two thr", "one two.")):
                _, said, _ = e.ask("Tell me a story.", way.cut(wrote)); assert said == f"{whole} {more}", said
            talk = e.ask("Go on.")[0][0]; assert talk[-2][0] == "assistant" and talk[-2][1].startswith("one two") and talk[-2][1].endswith(more), talk[-2:]
            yield "an answer cut at the service's limit: said to its last whole sentence or line, that there is more, and the next question knows"
            _, said, _ = e.ask("Tell me a story.", way.cut("")); assert said.startswith("Ada ran out of room"), said
            yield "cut before a word of it: why"
        finally: e.stop()
    def now(port):
        """how the speaker is goes with the question that is asked now, apart from the user's words, and with no later one"""
        e = One(port, way); word = {Messages: "text", Responses: "input_text"}.get(way); state = lambda what: f"(The speaker as of now: {what}.)"; quiet = {"setting": "do_not_disturb", "to": "on"}
        def one(words, *script):
            """what goes with WORDS: the same in every round, as this service takes it"""
            _, _, asked = e.ask(words, *script); [is_] = asked[0].now; assert all(j.now == [is_] for j in asked), [j.now for j in asked]
            for j in asked:
                m = json.loads(j.sent); mine = [x["content"] for x in m.get("messages") or m["input"] if x.get("role") == "user" and "as of now" in json.dumps(x)]
                assert mine == [[{"type": word, "text": words}, {"type": word, "text": is_}] if word else f"{words}\n{is_}"], mine
            return is_
        try:
            e.page(); e.browser.set(volume=70); assert one("Set the volume to 30 percent.", way.use(("c1", "set_volume", {"how": "to", "amount": 30, "scale": "percent"})), way.say("It is at 30.")) == state("volume 70 percent, nothing plays")
            assert one("And now?") == state("volume 30 percent, nothing plays"); e.browser.set(volume=65); assert one("Set the volume to 30 percent.") == state("volume 65 percent, nothing plays")
            yield "the volume, also one that was changed by hand; the same through all rounds of a question, and gone from the next"
            at = time.localtime(time.time() + 7200); one("Leave me alone.", way.use(("c1", "change_setting", {**quiet, "at": time.strftime("%Y-%m-%dT%H:%M", at)}))); assert one("And now?") == state("volume 65 percent, nothing plays, do_not_disturb is on until " + time.strftime("%H:%M", at))
            at = time.localtime(time.time() + 3 * 86400); one("Leave me alone.", way.use(("c1", "change_setting", {**quiet, "at": time.strftime("%Y-%m-%dT%H:%M", at)}))); assert one("And now?").endswith("do_not_disturb is on until " + time.strftime("%A %Y-%m-%d %H:%M", at) + ".)")
            e.browser.set(do_not_disturb="on"); assert one("And now?") == state("volume 65 percent, nothing plays, do_not_disturb is on"); e.browser.set(do_not_disturb="off", wake_sound="on"); assert one("And now?") == state("volume 65 percent, nothing plays")
            yield "a setting that a voice may change, while it is not as usual, and until when"
            assert "as of now" not in e.log() + json.dumps(e.said()) and not [f for f in os.listdir(e.state) if f != "log" and os.path.isfile(e.f(f)) and b"as of now" in open(e.f(f), "rb").read()], "it is kept"
            yield "neither said, nor in the log or a file"
        finally: e.stop()
    for s in (tools, done, now, same, words, effort, gone, cut): s.__name__ = f"{way.__name__.lower()}_{s.__name__}"; yield s


def thoughts(port):
    """Servers at home, whose models think aloud: none of it is said, or comes back to the AI"""
    e = One(port, Chat); says = lambda content, **more: {"choices": [{"message": {"role": "assistant", "content": content, **more}}]}
    try:
        for name, *all_ in (("tags", "<think>\nTwo and two.\n</think>\n\n", "<thinking>Hm.</thinking>", "[THINK]Hm.[/THINK]", "<seed:think>Hm.</seed:think>", "\u25c1think\u25b7Hm.\u25c1/think\u25b7", "<|channel>thought\nHm.<channel|>", "<|channel|>analysis<|message|>Hm.<|end|><|start|>assistant<|channel|>final<|message|>"),
                            ("the first tag missing", "Two and two.\n</think>\n"), ("twice", "<think>Hm.</think>\n<think></think>")):
            for t in all_: _, said, _ = e.ask("Two plus two?", says(t + "It is four.")); assert said == "It is four.", (t, said)
            talk = e.ask("Sure?")[0][0]; assert ("assistant", "It is four.") in talk and "Hm." not in str(talk) and "Two and two" not in str(talk), talk
            yield f"thinking in the text ({name}): neither said nor remembered"
        for field in ("reasoning", "reasoning_content"): _, said, _ = e.ask("Two plus two?", says("It is four.", **{field: "Two and two."})); assert said == "It is four.", said
        _, said, _ = e.ask("Two plus two?", says([{"type": "thinking", "thinking": [{"type": "text", "text": "Two and two."}]}, {"type": "text", "text": "It is four."}])); assert said == "It is four.", said
        yield "thinking in a field or a part of its own"
        for nothing in (says("<think>Two and two.</think>\n"), says("<think>Two and tw"), says("", reasoning="Two and two."), says(None, reasoning_content="Two and two.")): _, said, _ = e.ask("Two plus two?", nothing); assert said == "I didn't understand the answer from Ada.", said
        yield "nothing but thinking is no answer"
        words = "The mark <think> begins it, and </think> ends it."; _, said, _ = e.ask("How do models think?", says(words)); assert said == words, said
        yield "an answer about these tags is an answer"
    finally: e.stop()


def room(way):
    def scene(port):
        """A server that nobody knows, with room for so many tokens.  How one too many is dealt with: Ollama keeps the end, about half of the room, and says nothing; llama.cpp refuses"""
        e = One(port, way, url=None); e.conf["routes"][0]["url"] = e.at("home"); e.configure(); has, how, counts = [0], ["cut"], [True]
        tokens = lambda j: len(json.dumps(j)) // 4; e.script.rest = way.say("Hello.")
        def brain(service, j):
            n = tokens(j)
            if n >= has[0]:
                if how[0] == "refuse": return 400, {"error": {"code": 400, "type": "exceed_context_size_error", "message": f"request ({n} tokens) exceeds the available context size ({has[0]} tokens), try increasing it"}}
                n = has[0] - 1 if how[0] == "full" else has[0] // 2
            return {**e.script(service, j), **(way.count(n) if counts[0] else {})}
        def tried():
            e.seen.clear(); e.page(); r = json.loads(e.browser.call("POST", "/api/direct", b"test 0")[2]); e.until(lambda: e.page()["routes"][0]["tried"]["what"] != "trying", "the test"); return e.page()["routes"][0]["tried"]
        e.brain = brain; short = lambda r: r.get("max_tokens", 4096) < 100
        try:
            has[0] = 10**6; t = tried(); asked = e.asked(); assert t["what"] == "none" and [short(r) for r in asked] == [True, True, False], (t, len(asked)); full = tokens(asked[0]); real = e.ask("Hello?")[2][0]
            assert way.tools(asked[0]) == way.tools(real) and len(way.tools(real)) > 20 and way.about(asked[0])[:900] == way.about(real)[:900], "a test asks for less than a question"
            yield f"enough room: it works, asked with all that a question brings along (about {full} tokens)"
            for how[0] in ("cut", "full", "refuse"):
                for has[0] in (full // 2, full + 100): t = tried(); assert t["what"] == "room" and (how[0] == "refuse") == ("exceeds the available" in t["said"]), (how, has, full, t)
            yield "too little of it, or just enough for the first question: the test says so, whether the server does or not"
            how[0] = "refuse"; has[0] = full // 2; said = e.ask("Hello?")[1]; assert said.startswith("Ada ran out of room"), said
            yield "a question that it refuses for its length: why"
            e.stop(); e.start(); has[0] = full + 700; long = "So it went on. " * 300; e.ask("Tell me a story.", way.say(long))
            talks, said, _ = e.ask("Is it true?"); assert said == "Hello." and [len(t) for t in talks] == [3, 1] and talks[1] == [("user", "Is it true?")], (said, talks)
            talks, said, _ = e.ask("Sure?"); assert said == "Hello." and talks == [[("user", "Is it true?"), ("assistant", "Hello."), ("user", "Sure?")]], (said, talks)
            yield "a conversation that got too long goes on without its earlier turns, and the next question fits at once"
            e.stop(); e.start(); e.ask("Tell me a story.", way.say(long[:1200])); talks, said, _ = e.ask("An egg timer.", way.use(("call_1", "set_timer", {"seconds": 600, "label": "egg " * 500})), way.say("It runs."))
            assert said == "It runs." and [[x[0] for x in t if x[0] != "thought"] for t in talks[1:]] == [["user", "assistant", "user"] + (["assistant"] if way is not Responses else []) + ["used", "told"], ["user", "used", "told"]], (said, talks)
            yield "too long after a tool: what it told stays, and it is not used again, nor what was thought behind the earlier turns sent"
            os.remove(e.f("direct-timers.json")); how[0] = "cut"; counts[0] = False; t = tried(); assert t["what"] == "none" and [short(r) for r in e.asked()] == [True, False], t
            yield "a server that does not count is believed"
            has[0] = 10**6; counts[0] = True; e.script[:] = [way.use(("call_1", "set_timer", {"seconds": 600}))] * 3; t = tried(); assert t["what"] == "none" and len(e.asked()) == 3 and not os.path.exists(e.f("direct-timers.json")), t
            yield "a test does nothing, whatever the AI wants to do"
            e.brain = lambda service, j: (400, {"error": {"message": "Unsupported parameter: 'max_tokens'"}}) if short(j) else way.say("Hello."); t = tried(); assert t["what"] == "none" and len(e.asked()) == 2, t
            yield "a server that takes no limit of its answer is believed too"
        finally: e.stop()
    scene.__name__ = f"{way.__name__.lower()}_room"; return scene


def gemini(port):
    """Gemini, which speaks as OpenAI did first, thinks long when nobody says how long"""
    e = One(port, Chat); e.stop(); e.env |= {"HASSMIC_GEMINI": e.conf["routes"][0]["url"]}; e.start()
    try:
        _, _, asked = e.ask("Hello?"); assert [Chat.effort(r) for r in asked] == ["low"], asked
        _, said, asked = e.ask("Hello?", (400, [{"error": {"code": 400, "message": "Thinking level LOW is not supported for this model. Please retry with other thinking level.", "status": "INVALID_ARGUMENT"}}]))
        assert said == "Fine." and [Chat.effort(r) for r in asked] == ["low", None], (said, asked)
        yield "Gemini: a low effort, and a model that does not know it is asked without"
    finally: e.stop()


def data(port):
    """The services that are only an entry in catalog.json, each as strict as its documentation says (read 2026-12-26)"""
    S = {i: s for i, s in SERVICES.items() if "think" in s and i not in ("openai", "anthropic", "gemini")}; what = {}; no = lambda status, words, **more: (status, {"error": {"message": words, "type": "invalid_request_error", **more}})
    def groq(j):                                            # console.groq.com/docs/reasoning
        if j.get("reasoning_effort") not in ("low", "medium", "high"): return no(400, "`reasoning_effort` must be one of `low`, `medium`, or `high`")
    def mistral(j):                                         # mistral-common, validator.py
        if any(not re.fullmatch("[a-zA-Z0-9]{9}", c["id"]) for m in j["messages"] for c in m.get("tool_calls", [])): return 400, {"object": "error", "message": "Tool call id has to be a-z, A-Z, 0-9, with a length of 9.", "type": "invalid_request_error", "code": 3280}
    def deepseek(j):                                        # api-docs.deepseek.com/guides/thinking_mode
        if j.get("reasoning_effort") != "none" and any(m.get("tool_calls") and "reasoning_content" not in m for m in j["messages"]): return no(400, "The `reasoning_content` in the thinking mode must be passed back to the API.")
    strict = {"groq": groq, "mistral": mistral, "deepseek": deepseek}
    def brain(service, j):
        if service in what: return what[service]
        assert j["model"] == S[service]["think"]["model"] and j["tools"] and "stream" not in j or j["stream"], j
        if bad := strict.get(service, lambda j: None)(j): return bad
        used = [m for m in j["messages"] if m["role"] == "tool"]; asks = j["messages"][-1]["role"] == "user" and "egg" in j["messages"][-1]["content"]
        m = Chat.use(("Ab3dE6gH9", "set_timer", {"seconds": 600, "label": "egg"})) if asks else Chat.say(f"{service} here, {len(used)}."); del used; m["choices"][0]["message"] |= {"reasoning_content": "Hm.", "reasoning": "Hm."}; return m
    e = Echo(port, brain, lambda at: [{"title": i, "names": [i], "api": "openai", "url": at(i), "model": "", "key": f"K-{i}"} for i in S]); url = e.at
    try:
        e.stop(); e.env |= {f"HASSMIC_{i.upper()}": url(i) for i in S}; e.lists = {f"/{i}/models": {"object": "list", "data": [{"id": S[i]["think"]["model"], "name": "Its Name"}]} for i in S}
        e.lists["/mistral/models"] = {"object": "list", "data": [{"id": "m-chat", "name": "m-chat", "capabilities": {"completion_chat": True, "audio_transcription": False, "audio_speech": False}}, {"id": "m-ear", "capabilities": {"completion_chat": False, "audio_transcription": True, "audio_speech": False}}]}
        e.lists["/together/models"] = [{"id": "t-1", "object": "model", "display_name": "T One"}]; e.start()
        for i in S:
            asked, said = e.ask(f"{i}, an egg timer, please."); assert said.startswith(f"{i} here, ") and len(asked) == 2 and "Hm" not in said, (i, said, len(asked)); efforts = {r.get("reasoning_effort") for r in asked}; assert efforts == {S[i].get("effort")}, (i, efforts)
            yield f"{i}: its usual model and effort, a tool, and what the ones before it did, by address and key alone"
        d = e.until(lambda: (x := e.page("/api/direct-models")) and not any(l["reading"] for l in x.values()) and x, "the lists")
        assert d[url("openrouter")]["models"][0]["title"] == "Its Name" and d[url("mistral")]["models"] == [{"id": "m-chat", "does": ["think"]}, {"id": "m-ear", "does": ["listen"]}] and d[url("together")]["models"] == [{"id": "t-1", "title": "T One"}], d
        assert all(dict((p, h) for p, h in e.fetched)[f"/{i}/models"]["Authorization"] == f"Bearer K-{i}" for i in S); yield "their lists: names, what each model is for, and one without a frame"
        page = e.page()["services"]; assert {i: s for i, s in page.items()} == {i: {**s, **({"url": url(i)} if i in S else {})} for i, s in SERVICES.items()}; yield "the page gets all that catalog.json says of them"
        how = lambda i: next(r["tried"] for r in e.page()["routes"] if r["title"] == i)
        # (Mistral has no page on its errors: these are as its servers are known to answer)
        for i, answer, want in (("openrouter", (200, {"error": {"code": 502, "message": "Provider returned error", "metadata": {}}}), "down"), ("openrouter", (402, {"error": {"code": 402, "message": "Insufficient credits"}}), "credit"), ("xai", (400, {"code": "Client specified an invalid argument", "error": "Incorrect API key provided: K-x***"}), "key"),
                                ("mistral", (401, {"message": "Unauthorized", "request_id": "r"}), "key"), ("mistral", (400, {"object": "error", "message": "Invalid model: x", "type": "invalid_model", "code": "1500"}), "refused"), ("deepseek", (402, {"error": {"message": "Insufficient Balance", "type": "unknown_error"}}), "credit"),
                                ("groq", (429, {"error": {"message": "Rate limit reached for model", "type": "tokens", "code": "rate_limit_exceeded"}}), "busy")):
            what[i] = answer; e.ask(f"{i}, hello?"); del what[i]; t = how(i); assert t["what"] == want and t["said"][:12] in json.dumps(answer[1]) and t["said"], (i, want, t)
            yield f"{i}: what went wrong ({want}) in its own words"
        next(r for r in e.conf["routes"] if r["title"] == "deepseek")["effort"] = "high"; e.configure(); asked, said = e.ask("deepseek, an egg timer, please."); assert said.startswith("deepseek here") and [r.get("reasoning_effort") for r in asked][-1] == "none", (said, [r.get("reasoning_effort") for r in asked])
        yield "deepseek told to think: it wants its thoughts back with a tool, so the question goes on without them"
        e.conf["listen"] = {"url": url("groq")}; e.conf["keys"] = [{"url": url("groq"), "key": "K-groq"}]; e.conf["listen"]["language"] = "de"; e.configure(); e.ask("groq, hello?"); h = next(s[2] for s in e.seen if s[0] == "heard")
        assert S["groq"]["listen"]["model"].encode() in h and b'name="language"\r\n\r\nde' in h, h[:600]; yield "listening too, where the catalog says that it does"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


def home(port):
    """Servers at home, by address alone: what each adds to its answer is not said"""
    told = {"ollama": {"reasoning": "Hm."}, "lmstudio": {"reasoning_content": "Hm.", "tool_calls": []}, "llamacpp": {"reasoning_content": "Hm.", "function_call": None}, "vllm": {"reasoning": "Hm.", "reasoning_content": None, "refusal": None, "annotations": None, "audio": None, "tool_calls": []}}
    e = Echo(port, lambda service, j: {"choices": [{"index": 0, "finish_reason": "stop", "message": {"role": "assistant", "content": f"This is {service}.", **told[service.split("/")[0]]}}]}, lambda at: [{"title": i, "names": [i], "api": "openai", "url": at(i), "model": "m:8b"} for i in told])
    try:
        for i in told: asked, said = e.ask(f"{i}, hello?"); assert said == f"This is {i}." and asked[0]["model"] == "m:8b" and "reasoning_effort" not in asked[0], (said, asked[0])
        yield "Ollama, LM Studio, llama.cpp and vLLM: a model by its name, no key, and only the answer is said"
        assert e.page()["services"]["other"] == SERVICES["other"] and all(r["goes_to"] == e.at(r["title"]) for r in e.page()["routes"])
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.proc.kill()


if __name__ == "__main__": play([gemini, data, home, thoughts, room(Messages), room(Chat), *(s for way in (Messages, Responses, Chat) for s in scenes(way))], 26500)
