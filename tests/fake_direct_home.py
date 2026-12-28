#!/usr/bin/env python3
"""What is said to an AI at home stays at home (src/hassmic/direct_talk.h talk_may), on build/hassmic-host.  One AI is on a server at home (127.0.0.1), the
usual one in the cloud (198.51.100.9 is on lo for that: tests/run.py LO_ADDRS).  The one in the cloud gets nothing of a conversation with the other: not
as the turns before its own question, not to look through for lasting facts, not from the past conversations, and not as a routine to carry out.  The
one at home gets all of it, and with every AI at home nothing is different."""
import json, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Echo, Script, text, use

PORT = 26790
SECRET, ANSWER = "positive", "I am sorry to hear that."     # of what is said at home, and of its answer
tools = lambda request: [t["name"] for t in request.get("tools", [])]
told = lambda request: [json.loads(c["content"]) for m in request["messages"] if type(m["content"]) is list for c in m["content"] if c.get("type") == "tool_result"]


def main():
    script, got = Script(False), []                                    # got: (service, request) of all that the AIs were asked
    def brain(service, j):
        got.append((service, j))
        return text("done") if "notice" in tools(j) else script(service, j) or text(ANSWER if service == "home" else "Fine.")
    echo = Echo(PORT, brain, HASSMIC_DIRECT_PATIENCE="2", routes=lambda at: [{"title": "Haiku", "names": ["haiku"], "api": "anthropic", "url": at("cloud"), "key": "K-c", "model": "m", "live": {"on": True, "service": "gemini"}},
                                                                              {"title": "Llama", "names": ["llama"], "api": "anthropic", "url": at("home"), "key": "K-h", "model": "m"}])
    sent = lambda service: json.dumps([j for s, j in got if s == service]); looks = lambda: [(s, j) for s, j in got if "notice" in tools(j)]
    def look(words, **args): script[:] = [use("past_conversations", **args), text("That.")]; return [x["user"] for x in told(echo.ask(words)[0][1])[-1]["here"]["newest_first"]]
    try:
        echo.stop(); far = echo.serve("198.51.100.9"); echo.conf["routes"][0]["url"] = echo.at("cloud", "198.51.100.9", far); echo.configure(); echo.start()
        echo.ask("Llama, my test came back positive."); assert SECRET in sent("home"), "the AI at home was not asked"
        asked, _ = echo.ask("What is the time?"); assert SECRET not in sent("cloud") and ANSWER not in sent("cloud"), asked[0]["messages"]
        asked, _ = echo.ask("Llama, and now?"); m = json.dumps(asked[0]["messages"]); assert SECRET in m and ANSWER in m and "What is the time?" in m, m
        yield "the next question, to the AI in the cloud, comes without what was said to the one at home; that one knows both"
        echo.ask("And then?"); s, j = echo.until(looks, "a look at what was said", 20)[0]; words = j["messages"][-1]["content"]
        assert s == "cloud" and words == "- What is the time?\n- And then?\n" and len(looks()) == 1 and SECRET not in sent("cloud"), (s, words)
        yield "a conversation is over: nobody looks through what was said to the AI at home, as what is noticed goes to every AI"
        script[:] = [use("start_conversation", topic=True), text("Say its name.")]; asked, _ = echo.ask("Llama, let us talk about my positive test."); assert "by its name" in told(asked[-1])[-1]["error"], told(asked[-1])
        assert echo.said()[-1:] == ["Say its name."] and SECRET not in sent("cloud") and "direct: live: " not in echo.log(), (echo.said(), echo.log()[-900:])
        yield "a wish to talk that names nobody, said to the one at home, opens no conversation with the one in the cloud"
        time.sleep(1); assert look("What did I say?", search="test came back") == ["And then?", "What is the time?"], "the AI in the cloud was told of it"
        assert SECRET in " ".join(look("Llama, what did I say?", search="test came back")) and SECRET not in sent("cloud")
        yield "past conversations: the AI in the cloud finds its own, the one at home all"
        at = time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 3600)); script[:] = [use("set_reminder", text="Tell me whether the positive test changed.", at=at, carry_out=True), text("Set.")]
        echo.ask("Llama, ask me that again in an hour."); echo.stop(); plan = echo.read("direct-timers.json"); assert [(t["reminder"], t.get("home")) for t in plan] == [(2, 1)], plan
        plan[0]["due"] = int(time.time()) - 5; echo.write("direct-timers.json", json.dumps(plan)); del got[:]; echo.start()
        echo.until(lambda: "positive test changed" in sent("home"), "the routine, at the AI at home", 20); time.sleep(1); assert SECRET not in sent("cloud"), sent("cloud")
        yield "a routine that the AI at home set is carried out by it, not by the usual one in the cloud"
        def aside(words): script[:] = [use("past_conversations"), text("That.")]; return [(x["kind"], x["text"]) for x in told(echo.ask(words)[0][1])[-1]["here"]["said_by_itself"]]
        assert aside("What was that?") == [] and aside("Llama, what was that?") == [("routine", ANSWER)] and ANSWER not in sent("cloud")
        yield "what the AI at home said by itself is told by it, and not by the one in the cloud"
        echo.stop(); echo.conf["routes"][0]["url"] = echo.at("cloud"); echo.configure(); del got[:]; echo.start()
        echo.ask("Llama, I live in Vaughan."); asked, _ = echo.ask("And now?"); assert "Vaughan" in sent("cloud")
        s, j = echo.until(looks, "a look at what was said", 20)[0]; assert "Vaughan" in j["messages"][-1]["content"], j["messages"]
        yield "with every AI at home, each knows what the other was told, and what was said is looked through"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__":
    for x in main(): print("ok  ", x, flush=True)
