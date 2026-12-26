#!/usr/bin/env python3
"""What services say of their models (src/hassmic/direct_models.c), what this project suggests (direct_catalog.c), and what the Echo makes of it, on build/hassmic-host against a stand-in of each,
written from their documentation.  Each scene has an Echo of its own, and they run at the same time: `fake_direct_models.py [scene ...]`."""
import copy, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import ROOT, Echo, play, text


def lists(port):
    """Each service is asked in its own way, and the page gets one form"""
    has = {"/openai/models": {"object": "list", "data": [{"id": "a-1", "object": "model", "created": 1700000000, "owned_by": "openai", "shutdown_date": "2099-01-31"}, {"id": "a-0", "created": 1600000000, "shutdown_date": "2020-01-01"}, {"id": "a 2"}, {"id": 5}, {}]},
           "/claude/models?limit=1000": {"data": [{"type": "model", "id": "c-5", "display_name": "Claude Five", "created_at": "2026-09-21T00:00:00Z", "lifecycle": "active", "retires_at": None}, {"id": "c-4", "display_name": "Claude Four", "created_at": "2025-01-01T00:00:00Z", "lifecycle": "deprecated", "retires_at": "2026-01-01T00:00:00Z"}], "has_more": False},
           "/v1beta/models?pageSize=1000": {"models": [{"name": "models/g-3", "displayName": "Gem 3", "supportedGenerationMethods": ["generateContent", "countTokens"]}, {"name": "models/g-live", "displayName": "Gem Live", "supportedGenerationMethods": ["bidiGenerateContent"]}, {"name": "models/g-embed", "supportedGenerationMethods": ["embedContent"]}]},
           "/home/v1/models": {"object": "list", "data": [{"id": "models/qwen", "object": "model"}]}}
    ai = lambda title, **more: {"title": title, "names": [title], "api": "openai", "model": "m", **more}
    echo = Echo(port, lambda service, j: text("Fine."), lambda at: [ai("Chat", key="K-openai"), ai("Claude", api="anthropic", url=at("claude"), key="K-claude"), ai("Gem", url=at("v1beta/openai"), key="K-gemini"), ai("Home", url=at("home/v1/"))])
    head = lambda path: next(h for p, h in echo.fetched if p == path)
    try:
        echo.stop(); echo.lists = has; echo.env |= {"HASSMIC_OPENAI": echo.at("openai"), "HASSMIC_GEMINI": echo.at("v1beta/openai")}; echo.start()
        get = lambda: echo.page("/api/direct-models"); d = echo.until(lambda: (d := get()) and not any(x["reading"] for x in d.values()) and d, "the lists")
        assert d["openai"] == {"reading": False, "models": [{"id": "a-1", "ends": "2099-01-31", "created": 1700000000}]}, d["openai"]
        yield "OpenAI: its last days are known, what has had its last day is not offered, and nonsense is left out"
        assert d[echo.at("claude")]["models"] == [{"id": "c-5", "title": "Claude Five", "created": 1789948800}, {"id": "c-4", "title": "Claude Four", "created": 1735689600}], d
        h = head("/claude/models?limit=1000"); assert h["x-api-key"] == "K-claude" and h["anthropic-version"], h
        yield "Claude: what its models are called; one that is overdue stays as long as it is listed"
        assert d["gemini"] == {"reading": False, "models": [{"id": "g-3", "title": "Gem 3", "does": ["think"]}, {"id": "g-live", "title": "Gem Live", "does": ["live"]}, {"id": "g-embed", "does": []}]}, d["gemini"]
        h = head("/v1beta/models?pageSize=1000"); assert h["x-goog-api-key"] == "K-gemini" and "Authorization" not in h, h
        yield "Gemini: what each model is for"
        assert [m["id"] for m in d[echo.at("home/v1")]["models"]] == ["models/qwen"] and "Authorization" not in head("/home/v1/models"), d
        yield "a server at home: names as it has them, no key"
        n = len(echo.fetched); get(); get(); echo.page(); assert len(echo.fetched) == n, echo.fetched[n:]; assert not any(k in echo.log() for k in ("K-openai", "K-claude", "K-gemini"))
        yield "read once, not with every look at the page"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def catalog(port):
    """catalog.json from the project's repository: a newer one is used, and none can do more than suggest a name"""
    ours = json.load(open(f"{ROOT}/catalog.json")); usual = ours["services"]["openai"]["think"]["model"]; new = copy.deepcopy(ours); s = new["services"]
    s["openai"]["think"] = {"model": "tomorrow-1", "models": ["tomorrow-1", "tomorrow/2:b"], "url": "https://elsewhere.example"}; s["other"]["listen"]["model"] = "ear-1"; s["another"] = {"address": "https://elsewhere.example"}
    echo = Echo(port, lambda service, j: text("Fine.")); echo.env = {"HASSMIC_CATALOG": echo.at("catalog.json")}; echo.lists["/catalog.json"] = new; asked = lambda: [h for p, h in echo.fetched if p == "/catalog.json"]
    def thinks(): return next(x["think"] for x in echo.page()["ai_services"] if x["id"] == "openai")
    def restart(): n = len(asked()); echo.again(); echo.until(lambda: len(asked()) > n, "it is looked for")
    try:
        assert thinks()["model"] == usual; restart(); echo.until(lambda: thinks() == {"model": "tomorrow-1", "models": ["tomorrow-1", "tomorrow/2:b"]}, "the newer names")
        d = echo.page(); assert d["listen"]["now"]["model"] == "ear-1" and "elsewhere" not in json.dumps(d) and "elsewhere" not in open(echo.f("catalog.json")).read(), d
        yield "a newer one: its names are suggested and used, and nothing else is taken from it"
        [h] = asked(); assert {k.lower() for k in h} <= {"host", "user-agent", "accept", "connection"} and h["User-Agent"] == "hassmic", h; echo.ask(); assert len(asked()) == 1
        yield "asked for once a day, without a word about this Echo"
        def bad(change): c = copy.deepcopy(new); c["services"]["openai"]["think"]["model"] = "wrong-1"; change(c, c["services"]); return c
        def name(x): return bad(lambda c, s: s["openai"]["speak"].update(voice=x))
        for what, body in {"another version": bad(lambda c, s: c.update(version=2)), "no version": bad(lambda c, s: c.pop("version")), "no model": bad(lambda c, s: s["anthropic"]["think"].pop("model")), "a list that is none": bad(lambda c, s: s["openai"]["think"].update(models="x")), "a long list": bad(lambda c, s: s["openai"]["think"].update(models=["x"] * 61)),
                           "a space": name("a b"), "markup": name("<b>"), "a line": name("a\nb"), "a query": name("a?b=c"), "a long name": name("x" * 64), "a number": name(5), "none": name(""), "a letter of another script": name("\u0430"),
                           "too much": json.dumps(bad(lambda c, s: None)).encode() + b" " * 65536, "cut off": json.dumps(new).encode()[:-1], "a page": b"<html>", "nothing": b"", "a list": []}.items():
            n = echo.log().count("cannot be used here"); echo.lists["/catalog.json"] = body; restart(); echo.until(lambda: echo.log().count("cannot be used here") > n, f"no to {what}"); assert thinks()["model"] == "tomorrow-1", what
        yield "a wrong one is left out whole, and the last good one stays, also after a restart"
        less = copy.deepcopy(new); less["services"].pop("gemini"); less["services"]["openai"].pop("live"); less["services"]["openai"]["think"]["model"] = "less-1"; echo.lists["/catalog.json"] = less; restart()
        echo.until(lambda: thinks()["model"] == "less-1", "one with less in it"); d = echo.page(); live = {x["id"]: x["live"] for x in d["live_services"]}
        assert live == {x: ours["services"][x]["live"] for x in live} and next(x["think"] for x in d["ai_services"] if x["id"] == "gemini") == ours["services"]["gemini"]["think"], d["live_services"]
        yield "one that lacks a service or a job is used for the rest, and the Echo keeps its own names for that"
        echo.lists.clear(); restart(); assert thinks()["model"] == "less-1"; echo.stop(); echo.write("catalog.json", "{"); echo.start(); echo.again(); assert thinks()["model"] == usual
        yield "none there: the last good one, and without that the one that is built in"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([lists, catalog], 26560)
