#!/usr/bin/env python3
"""An answer is said while the AI still writes it (src/hassmic/ai_along.c, `part` of the ways, ask_along in direct_ask.c, tell_more in direct_reply.c), on build/hassmic-host against a
stand-in of each kind of service that writes at a real one's pace.  Each scene has an Echo of its own, and they run at the same time:
`fake_direct_along.py [scene ...]`; `fake_direct_along.py pace` measures how long a question waits for its first sound."""
import json, os, select, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_ai import THOUGHT, Chat, Messages, One, Responses
from fake_direct_faults import SPEECH, Script, counts_now, now, play, text
from fake_direct_long import give, silences
from fake_direct_speak import played, scene, tone
from webclient import SLOW

FIRST = 0.4                                                 # until the AI's first word
story = lambda n, start=0: " ".join(f"Sentence {i} is about a fox who asks for 3.5 berries." for i in range(start, start + n))
cut_up = lambda s, n=4: [s[i:i + n] for i in range(0, len(s), n)]                      # tokens, more or less


def messages(whole):
    yield {"type": "message_start", "message": {"id": "msg_1", "type": "message", "role": "assistant", "content": [], "stop_reason": None, "usage": {"input_tokens": 9, "output_tokens": 1}}}
    yield {"type": "ping"}
    for i, c in enumerate(whole["content"]):
        d = lambda **x: {"type": "content_block_delta", "index": i, "delta": x}
        yield {"type": "content_block_start", "index": i, "content_block": {**c, **{k: {"input": {}}.get(k, "") for k in ("text", "thinking", "signature", "input") if k in c}}}
        if c["type"] == "text": yield from (d(type="text_delta", text=t) for t in cut_up(c["text"]))
        if c["type"] == "thinking": yield d(type="thinking_delta", thinking=c["thinking"]); yield d(type="signature_delta", signature=c["signature"])
        if c["type"] == "tool_use": yield from (d(type="input_json_delta", partial_json=t) for t in ["", *cut_up(json.dumps(c["input"]))])
        yield {"type": "content_block_stop", "index": i}
    yield {"type": "message_delta", "delta": {"stop_reason": whole["stop_reason"], "stop_sequence": None}, "usage": {"output_tokens": 9}}; yield {"type": "message_stop"}
def responses(whole):
    e = lambda kind, **x: {"type": "response." + kind, "sequence_number": 1, **x}
    yield e("created", response={"status": "in_progress", "output": [], "error": None})
    for i, item in enumerate(whole["output"]):
        yield e("output_item.added", output_index=i, item={**item, **({"content": []} if item["type"] == "message" else {})})
        for c in item.get("content", []): yield from (e("output_text.delta", item_id=item["id"], output_index=i, content_index=0, delta=t, obfuscation="x" * 9) for t in cut_up(c.get("text", "")))
        yield e("output_item.done", output_index=i, item=item)
    yield e("completed" if whole["status"] == "completed" else "incomplete", response={**whole, "error": None})
def chat(whole):
    m = whole["choices"][0]["message"]; e = lambda why=None, **d: {"object": "chat.completion.chunk", "choices": [{"index": 0, "delta": d, "finish_reason": why}]}
    yield e(role="assistant", content="")
    if type(m["content"]) is list: yield from (e(content=[c]) for c in m["content"])
    else: yield from (e(content=t) for t in cut_up(m["content"] or ""))
    if m.get("refusal"): yield from (e(refusal=t) for t in cut_up(m["refusal"]))
    for i, c in enumerate(m.get("tool_calls", [])):
        parts = cut_up(c["function"]["arguments"]); f = lambda t, **x: e(tool_calls=[{"index": i, **x, "function": {**({"name": c["function"]["name"]} if x else {}), "arguments": t}}])
        yield f("", **{k: v for k, v in c.items() if k != "function"}); yield from (f(t) for t in parts)
    yield e("tool_calls" if m.get("tool_calls") else whole["choices"][0].get("finish_reason", "stop")); yield {"choices": [], "usage": {"prompt_tokens": 9}}
WRITES = {Messages: messages, Responses: responses, Chat: chat}


class Pen:
    """Writes WHOLE as the service of WAY does, RATE tokens a second.  at: when it began and when it was done; gone: when nobody read any more.  UPTO: only so many
    events, and then END(handler) or nothing.  Of two requests (one dropped, then sent again) the times are the later one's"""
    def __init__(self, way, whole, rate=100, first=0.1, upto=None, end=None): self.way, self.whole, self.rate, self.first, self.upto, self.end = way, whole, rate, first, upto, end; self.began = self.done = self.gone = None
    def __call__(self, h):
        h.send_response(200); h.send_header("Content-Type", "text/event-stream"); h.end_headers(); self.h, self.began, self.done, self.gone = h, now(), None, None; events = [*WRITES[self.way](self.whole)]; t = now() + self.first
        try:
            for e in events[:self.upto]:
                left = t - now(); t += 1 / self.rate
                if left > 0 and select.select([h.connection], [], [], left)[0]: raise ConnectionError       # (the Echo has nothing to say here: it hung up)
                h.wfile.write(f"event: {e.get('type', 'message')}\r\ndata: {json.dumps(e)}\r\n\r\n".encode()); h.wfile.flush()
            if self.upto: self.end and self.end(h)
            elif self.way is Chat: h.wfile.write(b"data: [DONE]\n\n")
            self.done = now()
        except OSError:
            if h is self.h: self.gone = now()


class Along(One):
    """One, whose AI writes along when it is asked to: script's answers with a Pen"""
    def __init__(self, port, way, **route):
        super().__init__(port, way, **route); self.pens = []; whole = self.brain
        def brain(service, j):
            out = whole(service, j); out = out(j) if callable(out) and type(out) is not Pen else out
            if not j.get("stream") or type(out) is tuple: return out.whole if type(out) is Pen else out
            self.pens.append(out if type(out) is Pen else Pen(way, out)); return self.pens[-1]
        self.brain = brain
        if way is Chat: super().ask("Are you there?")           # (a server of one's own is known to be tidy after its first answer)
    def begin(self, words, *script): self.script[:] = script; self.pens.clear(); super().begin(words)
    def quiet(self, n, timeout=30): self.until(lambda: self.log().count("-> idle") > n, "the end of it", timeout)
    def whole(self, words, *script, timeout=30):
        """a question: all that was said, once it was"""
        self.idle(); n = self.ends(); self.begin(words, *script); self.quiet(n, timeout); return self.said()
    ends = lambda self: self.log().count("-> idle")


def scenes(way):
    def says(port):
        e = Along(port, way)
        try:
            text = story(60); e.idle(); e.voice = lambda h: (time.sleep(0.5), give(h, tone(len(e.said()[-1]) / 60)))           # (four times as fast as one speaks)
            pen = Pen(way, way.say(text)); n = e.ends(); e.begin("Tell me a story.", pen); e.until(e.said, "the first piece"); at = now(); assert not pen.done, "it waited for the whole answer"
            e.quiet(n, 90); pieces = e.said(); worst = max([s for _, s in silences(e)], default=0)
            assert " ".join(pieces) == text and all(p[-1] == "." for p in pieces) and pen.done > at + 3 and len(e.counted()) == 1 and e.counted()[0]["stream"] is True, (pieces, len(e.counted()))
            yield f"said while it is written, every word once: the first of {len(pieces)} pieces {(at - pen.began) * 1000:.0f} ms after the AI began, the last word came {pen.done - at:.1f} s later"
            assert worst < 0.1 * SLOW, worst
            yield f"no silence between them (the longest {worst * 1000:.0f} ms)"
            e.voice = None; talk = e.ask("And then?")[0][0]; assert ("assistant", text) in talk, talk
            yield "the next question knows all of it"
            use = {u["name"]: u["questions"] for u in e.page()["usage"]}; assert use == {"Ada": 2 + (way is Chat)}, use
            yield "it counts as one question"
            for words in ("Fine.", "It is four. That is all.", "Yes \u2013 \"both\"!\nReally."): assert e.whole("Hm?", way.say(words)) == [words.replace("\n", " ")], e.said()
            yield "a short answer is said in one piece"
            nothing = {Messages: {"content": [], "stop_reason": "end_turn"}, Responses: {"status": "completed", "output": [Responses.think]}, Chat: {"choices": [{"finish_reason": "stop", "message": {"role": "assistant", "content": None}}]}}[way]
            assert e.whole("Never mind.", nothing) == [] and not e.page()["trouble"] and e.whole("Louder, and say nothing.", way.use(("call_1", "set_volume", {"how": "up_by", "amount": 1, "scale": "0 to 10"})), nothing) == [], e.said()
            talk = e.ask("Still there?")[0][0]; assert "Never mind." not in str(talk) and "set_volume" in str(talk), talk
            yield "nothing to say: nothing is said, and nothing is wrong"
            e.seen.clear(); e.browser.call("POST", "/api/direct", b"test 0"); e.until(e.asked, "the test"); e.until(lambda: e.page()["routes"][0]["tried"]["what"] == "none", "its result"); assert not e.counted()[0].get("stream")
            yield "the page's test asks as always"
        except BaseException: print(e.log()[-3000:]); raise
        finally: e.stop()
    def tools(port):
        e = Along(port, way); aside = "Let me look at the timers that are set right now. It takes a moment."
        def words(use, text):                               # in the place of "One moment."
            return json.loads(json.dumps(use).replace("One moment.", text))
        try:
            uses = way.use(("call_1", "set_timer", {"seconds": 600, "label": "egg \"soft\"\nnow"}), ("call_2", "set_timer", {"seconds": 0}))
            e.idle(); open(e.f("play.raw"), "wb").close()
            said = e.whole("Two timers, please.", words(uses, aside), way.say("Only the egg.")); talk = [*way.talk(e.counted()[1])]; told = {t[1]: t[2] for t in talk if t[0] == "told"}
            assert said[-1] == "Only the egg." and said[:-1] in ([], [aside[:49]]) and len(played(e)) == len(SPEECH), (said, len(played(e)))       # (its first sentence may have gone to the voice, ahead)
            yield "what it says before it uses a tool is not said"
            assert ("thought", THOUGHT) in talk and "error" not in told["call_1"] and "error" in told["call_2"] and ("used", "call_1", "set_timer", {"seconds": 600, "label": "egg \"soft\"\nnow"}) in talk, talk
            yield "two tools at once, in pieces: each is told its result, and its thoughts come back to it"
            if way is Responses: return
            text = story(9); said = e.whole("What is coming?", Pen(way, words(way.use(("call_1", "list_timers", {})), text), rate=60), way.say("An egg.")); assert 1 < len(said) < 9 and said[-1] == "An egg." and text.startswith(" ".join(said[:-1])) and len(e.counted()) == 2, said
            talk = e.ask("And now?")[0][0]; assert talk[-2] == ("assistant", " ".join(said)), talk
            yield "one that talks long before it uses a tool: what was said stays said and is remembered, the rest falls away, and its answer follows"
        except BaseException: print(e.log()[-3000:]); raise
        finally: e.stop()
    def breaks(port):
        e = Along(port, way); text = story(40); down = {Messages: {"type": "error", "error": {"type": "overloaded_error", "message": "Overloaded"}}, Responses: {"type": "response.failed", "response": {"status": "failed", "error": {"code": "server_error", "message": "Oh."}}},
                                                       Chat: {"error": {"code": 503, "message": "The model is overloaded.", "status": "UNAVAILABLE"}}}[way]
        fails = lambda h: h.wfile.write(f"data: {json.dumps(down)}\n\n".encode())
        try:
            for end, why in ((fails, "Ada is having trouble right now. Please try again later."), (None, "Sorry, the connection to Ada broke off.")):
                said = e.whole("Tell me a story.", Pen(way, way.say(text), upto=150, end=end)); came = " ".join(said[:-1]); assert said[-1] == why and text.startswith(came) and 400 < len(came) < 640 and came[-1] == ".", said
                assert len(e.counted()) == 1, "it was asked again"
                talk = e.ask("What happened?")[0][0]; assert talk[-2] == ("assistant", came + " " + why), talk[-2]
            yield "it breaks off in the middle: what came is said up to a whole sentence, then why; nobody begins anew, and it is remembered so"
            for end, why in ((fails, "Ada is having trouble right now. Please try again later."), (None, "Sorry, I can't reach Ada right now.")): said = e.whole("Hello?", Pen(way, way.say(text), upto=8, end=end)); assert said == [why], said
            yield "it breaks off before anything was said: only why"
            no = (400, {"error": {"message": "Your organization must be verified to stream this model.", "param": "stream", "code": "unsupported_value"}})
            assert e.whole("Hello?", no, way.say(text)) and " ".join(e.said()) == text and [r.get("stream") for r in e.counted()] == [True, None], [r.get("stream") for r in e.counted()]
            assert e.whole("Hello?") == ["Fine."] and [r.get("stream") for r in e.counted()] == [None]
            yield "one that cannot is asked for the answer at once, the next time without a detour"
        except BaseException: print(e.log()[-3000:]); raise
        finally: e.stop()
    def cut(port):
        e = Along(port, way); text = story(100)
        try:
            e.voice = lambda h: give(h, tone(len(e.said()[-1]) / 15)); pen = Pen(way, way.say(text), rate=60); e.idle(); n = e.ends(); e.begin("Tell me a story.", pen); e.until(lambda: e.said() and counts_now(e.log()[e.since:]), "the first piece"); time.sleep(2); assert not pen.done; at = now(); e.button(); e.until(lambda: pen.gone, "the end of the request", 1.5)
            took = pen.gone - at; e.quiet(n, 2); e.voice = None; talk = e.ask("Go on.")[0][0]; asked, heard = talk[-3:-1]; assert asked == ("user", "Tell me a story.") and text.startswith(heard[1]) and 0 < len(heard[1]) < 60, talk[-3:]
            yield f"the button in the middle: the request is over {took * 1000:.0f} ms later, and only what was heard counts as said"
            pen = Pen(way, way.say(text), first=5); e.begin("Tell me a story.", pen); e.until(lambda: pen.began and "-> thinking" in e.log()[e.since:], "the request"); time.sleep(0.3); e.button(); e.until(lambda: pen.gone, "the end of the request", 1.5); assert not e.said()
            yield "before the first word: the same, and nothing is said"
        except BaseException: print(e.log()[-3000:]); raise
        finally: e.stop()
    def ahead(port):
        """A short answer of two sentences, with a real Echo's times (a Dot 2, 146 spoken requests, 2026-12-27, the middle one of each): the AI's first word after 0.33 s, the
        rest 0.53 s later, the voice's first sound 0.58 s after it is asked.  One whose model names no phases (Responses)"""
        first, rest, VOICE = "The capital of Australia is Canberra, not Sydney.", "It was built between the two, so that neither of them had to give way.", 0.58
        say = (lambda t: {"status": "completed", "output": [way.think, way.words(t, None)]}) if way is Responses else way.say
        e = Along(port, way); sound = lambda: len(played(e)); voice_at = lambda: [s[3] for s in e.seen if s[0] == "said"]; wait = [VOICE]
        def pen(whole, s=0.53): return Pen(way, whole, rate=len([*WRITES[way](whole)]) / s, first=0.33)
        try:
            e.voice = lambda h: (time.sleep(wait[0]), give(h, tone(len(h.asked["input"]) / 15))); e.idle()
            p = pen(say(first + " " + rest)); n, was = e.ends(), sound(); e.begin("What is the capital of Australia?", p); e.until(lambda: sound() > was, "the first sound"); at = now(); e.quiet(n)
            assert e.said() == [first, rest] and voice_at()[0] < p.done, (e.said(), voice_at()[0] - p.began, p.done - p.began)
            yield f"the voice is asked for the first sentence while the AI writes the second: the first sound {(at - p.began) * 1000:.0f} ms after the AI was asked, {(at - p.done) * 1000:.0f} ms after its last word (the voice alone needs {VOICE * 1000:.0f})"
            assert at - p.done < VOICE * SLOW and not silences(e), (at - p.done, silences(e))
            yield "that is sooner than the voice can be, and the second sentence follows without a silence"
            wait[0] = 0.05; p = pen(say(first + " " + rest), 1.5); n, was = e.ends(), sound(); e.begin("Once more?", p); e.until(lambda: sound() > was, "the first sound"); at = now(); e.quiet(n)
            assert voice_at()[0] + 0.5 < p.done and p.done - 0.05 < at < p.done + 0.3 * SLOW and e.said() == [first, rest], (voice_at()[0] - p.began, p.done - p.began, at - p.began)
            yield f"a voice that is there long before the AI has ended: its sound waits for that, and comes {(at - p.done) * 1000:.0f} ms after it"
            if way is Responses: return                     # (what it says before a tool is commentary by name, and never the answer)
            uses = json.loads(json.dumps(way.use(("call_1", "list_timers", {}))).replace("One moment.", first + " " + rest))
            p = pen(uses, 1.5); n, was = e.ends(), sound(); e.begin("And the timers?", p, way.say("Only the egg.")); e.until(lambda: len(e.counted()) == 2, "the tool's answer"); time.sleep(0.3); e.quiet(n)
            assert e.said() == [first, "Only the egg."] and voice_at()[0] + 0.5 < p.done and sound() - was < 48000 * 1.5, (e.said(), sound() - was)
            yield "the same words before a tool: their sound was there and is not played, only the answer is"
            talk = e.ask("And now?")[0][0]; assert talk[-2] == ("assistant", "Only the egg."), talk[-4:]
            yield "and they are not remembered as said"
        except BaseException: print(e.log()[-3000:]); raise
        finally: e.stop()
    for s in (says, tools, breaks, cut, ahead): s.__name__ = f"{way.__name__.lower()}_{s.__name__}"; yield s


def odd(port):
    """Endings that void or shorten what came"""
    e = Along(port, Messages); text = story(12)
    try:
        said = e.whole("Something bad.", {**Messages.say(text), "stop_reason": "refusal"}); assert said[-1] == "Sorry, I can't help with that." and text.startswith(" ".join(said[:-1])) and len(said) < 13, said
        yield "it refuses in the middle: what was said stays, and nothing more of it"
        said = e.whole("Tell me.", {**Messages.say(text + " And th"), "stop_reason": "max_tokens"}); assert " ".join(said) == text + " There is more, but I stop here. Ask me to go on.", said
        yield "it ends at its limit: the whole sentences that came, each once, and that there is more"
        said = e.whole("Nothing.", {"content": [], "stop_reason": "pause_turn"}); assert said == ["I didn't understand the answer from Ada."], said
        yield "no words at all, and it does not say that this was its end"
        def voice(h): give(h, b"{}", 500) if len(e.said()) > 1 else give(h, tone(5))
        e.voice = voice; pen = Pen(Messages, Messages.say(story(60)), rate=60); n = e.ends(); e.begin("A story.", pen); e.until(lambda: pen.gone, "the end of the request"); e.quiet(n); e.voice = None; assert len(e.said()) == 2 and e.page()["trouble"]["who"] == "Speaking", e.said()
        talk = [*Messages.talk(e.ask("And?") and e.counted()[0])]; heard = talk[-2][1]; assert story(60).startswith(heard) and 50 < len(heard) < 330, heard
        yield "the voice fails: the AI need not write any more, and what was heard is remembered"
        e.stop(); e.env["HASSMIC_DIRECT_PATIENCE"] = "10"; e.start(); hang = lambda h: time.sleep(6)
        e.conf["routes"][0]["url"] = e.conf["routes"][0]["url"].replace("127.0.0.1", "0.0.0.0"); e.configure()
        said = e.whole("Tell me.", Pen(Messages, Messages.say(story(40)), upto=150, end=hang)); assert said[-1] == "Ada took too long to answer. Please try again." and len(said) > 1, said
        yield "it stops writing and says nothing: given up in time"
        said = e.whole("Tell me.", Pen(Messages, Messages.say(story(35)), rate=100)); assert " ".join(said) == story(35), said
        yield "one that writes for longer than that is not cut"
        whole = Messages.say(story(12)); last = json.dumps([*messages(whole)][-2]).encode(); said = e.whole("Tell me.", Pen(Messages, whole, upto=-2, end=lambda h: h.wfile.write(b"data: " + last))); assert " ".join(said) == story(12) and not e.page()["trouble"], said
        yield "its last line has no end: the answer is whole all the same"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.stop()


def thoughts(port):
    """A server at home whose model thinks aloud"""
    e = Along(port, Chat); text = story(12)
    try:
        for t in ("<think>\n" + story(9, 50) + "\n</think>\n\n", "[THINK]" + story(9, 50) + "[/THINK]"): said = e.whole("Hm?", Chat.say(t + text)); assert " ".join(said) == text and len(said) > 1, said
        yield "its thoughts are not said, and the answer after them while it is written"
        said = e.whole("Hm?", {"choices": [{"message": {"role": "assistant", "content": [{"type": "thinking", "thinking": [{"type": "text", "text": story(9, 50)}]}, {"type": "text", "text": text}]}}]}); assert " ".join(said) == text, said
        yield "thinking in a part of its own"
        e.stop(); e.start(); said = e.whole("Hm?", Chat.say(story(9, 50) + "\n</think>\n" + text)); assert said == [text] and not e.counted()[0].get("stream"), said
        said = e.whole("Hm?", Chat.say(story(9, 50) + "\n</think>\n" + text)); assert said == [text] and not e.counted()[0].get("stream"), said
        yield "thoughts without a beginning: only the whole answer shows where they end, so it is waited for"
        e.whole("Hm?"); said = e.whole("Hm?", Chat.say(text)); assert " ".join(said) == text and len(said) > 1, said
        yield "after an answer without them the next one is said while it is written"
        call = lambda i, n: {"id": f"c{i}", "type": "function", "function": {"name": n, "arguments": "{}"}, "extra_content": {"google": {"thought_signature": THOUGHT}}}
        def all_at_once(h, index):                              # Gemini gives no numbers, older Ollamas the same one to all
            h.send_response(200); h.end_headers()
            for i, n in enumerate(("list_timers", "get_time")): h.wfile.write(b"data: " + json.dumps({"choices": [{"delta": {"role": "assistant", "tool_calls": [{**call(i, n), **index}]}, "finish_reason": None if not i else "tool_calls"}]}).encode() + b"\n\n")
        for index in ({}, {"index": 0}):
            whole = e.brain; e.brain = lambda s, j: (lambda h: all_at_once(h, index)) if j["messages"][-1]["role"] != "tool" else whole(s, j); assert e.whole("Hm?") == ["Fine."]; e.brain = whole
            talk = [*Chat.talk(e.counted()[1])]; assert [t[:3] for t in talk if t[0] == "used"][-2:] == [("used", "c0", "list_timers"), ("used", "c1", "get_time")] and ("thought", THOUGHT) in talk, talk
        yield "tools without numbers of their own"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.stop()


def pace(port):
    """How long a question waits: from the request to the AI to the first text at the voice, and to the first sound"""
    e = Along(port, Messages); text = lambda words: " ".join(("The little fox went down to the river and asked for some more berries again.".split() * 80)[:words]).rstrip(".") + "."
    try:
        e.voice = lambda h: (time.sleep(0.3), give(h, tone(1)))
        for rate in (60, 150):
            for words in (10, 60, 1000):
                n = len(played(e)); whole = Messages.say(text(words))
                def brain(service, j):
                    if j.get("stream"): return Pen(Messages, whole, rate=rate, first=FIRST)
                    time.sleep(FIRST + len([*messages(whole)]) / rate); return whole                   # (the same service, asked for all of it)
                e.brain = brain; e.begin(f"{words} words."); e.until(e.said, "the voice", 60); asked = next(s[3] for s in e.seen if s[0] == "asked"); said = next(s[3] for s in e.seen if s[0] == "said")
                e.until(lambda: len(played(e)) > n, "a sound"); sound = now(); e.button(); time.sleep(0.5)
                yield f"{rate:3} tokens a second, {words:4} words: text at the voice after {said - asked:5.2f} s, sound after {sound - asked:5.2f} s"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.stop()


def line(port):
    """A beginning's sound is held with a voice that has a line of its own too: Claude and OpenAI's Realtime, as on the Echo that was measured"""
    first, rest = "The capital of Australia is Canberra, not Sydney.", "It was built between the two, so that neither of them had to give way."; script, pens = Script(), []
    def brain(service, j):
        whole = script(service, j)
        if j.get("stream"): pens.append(Pen(Messages, whole, rate=len([*messages(whole)]), first=0.33)); return pens[-1]       # (a second for all of it)
        return whole
    s, e = scene(port, brain); sound = lambda: len(played(e)); ends = lambda: e.log().count("speaking -> idle"); voice_at = lambda: [x[3] for x in e.seen if x[0] == "said"]
    try:
        s.voice = tone(3); e.idle(); script[:] = [text(first + " " + rest)]; n, was = ends(), sound(); e.begin("What is the capital of Australia?"); e.until(lambda: sound() > was, "the first sound"); at = now(); e.until(lambda: ends() > n, "the end of it", 30)
        assert e.said() == [first, rest] and voice_at()[0] + 0.3 < pens[-1].done and pens[-1].done - 0.15 < at < pens[-1].done + 0.3 * SLOW, (e.said(), voice_at()[0] - pens[-1].began, pens[-1].done - pens[-1].began, at - pens[-1].began)
        yield f"its sound was there {(pens[-1].done - voice_at()[0]) * 1000:.0f} ms before the AI ended, and is heard {(at - pens[-1].done) * 1000:.0f} ms after that; the second sentence has a line of its own"
        aside = {"content": [{"type": "text", "text": first + " " + rest}, {"type": "tool_use", "id": "t1", "name": "list_timers", "input": {}}], "stop_reason": "tool_use"}
        e.idle(); script[:] = [aside, text("Only the egg.")]; pens.clear(); n, was = ends(), sound(); e.begin("And the timers?"); e.until(lambda: ends() > n, "the end of it", 30)
        held = [x for x in s.sessions if first in x.texts]
        assert e.said() == [first, "Only the egg."] and len(e.counted()) == 2 and sound() - was < 1.5 * len(tone(3)) and held[-1].over, (e.said(), sound() - was)
        yield f"before a tool: nothing of it is heard, and the Echo hangs up on that line {(held[-1].over - pens[-2].done) * 1000:.0f} ms after the AI's last word"
    except BaseException: print(e.log()[-3000:]); raise
    finally: e.stop(); s.off()


if __name__ == "__main__":
    if sys.argv[1:] == ["pace"]: sys.argv[1:] = ["-1", "pace"]
    play([*([pace] if "pace" in sys.argv else []), odd, thoughts, line, *(s for way in (Messages, Responses, Chat) for s in scenes(way))], 26900)
