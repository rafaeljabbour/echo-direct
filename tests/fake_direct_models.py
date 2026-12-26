#!/usr/bin/env python3
"""What services say of their models (src/hassmic/direct_models.c) and what the Echo makes of it, on build/hassmic-host against a stand-in of each,
written from their documentation.  Each scene has an Echo of its own, and they run at the same time: `fake_direct_models.py [scene ...]`."""
import json, os, sys, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import Echo, play, text


class Lists:
    """The services' lists.  has: {path: what it answers}; asked: (path, headers)"""
    def __init__(self, has):
        self.has, self.asked = has, []; me = self
        class H(BaseHTTPRequestHandler):
            def log_message(self, *a): pass
            def do_GET(self):
                me.asked.append((self.path, dict(self.headers))); out = me.has.get(self.path); body = out if type(out) is bytes else json.dumps(out).encode()
                self.send_response(404 if out is None else 200); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), H); self.server.daemon_threads = True; threading.Thread(target=self.server.serve_forever, daemon=True).start(); self.url = f"http://127.0.0.1:{self.server.server_port}"
    def head(self, path): return next(h for p, h in self.asked if p == path)


def lists(port):
    """Each service is asked in its own way, and the page gets one form"""
    s = Lists({"/openai/models": {"object": "list", "data": [{"id": "a-1", "object": "model", "created": 1700000000, "owned_by": "openai", "shutdown_date": "2099-01-31"}, {"id": "a-0", "created": 1600000000, "shutdown_date": "2020-01-01"}, {"id": "a 2"}, {"id": 5}, {}]},
               "/claude/models?limit=1000": {"data": [{"type": "model", "id": "c-5", "display_name": "Claude Five", "created_at": "2026-09-21T00:00:00Z", "lifecycle": "active", "retires_at": None}, {"id": "c-4", "display_name": "Claude Four", "created_at": "2025-01-01T00:00:00Z", "lifecycle": "deprecated", "retires_at": "2026-01-01T00:00:00Z"}], "has_more": False},
               "/v1beta/models?pageSize=1000": {"models": [{"name": "models/g-3", "displayName": "Gem 3", "supportedGenerationMethods": ["generateContent", "countTokens"]}, {"name": "models/g-live", "displayName": "Gem Live", "supportedGenerationMethods": ["bidiGenerateContent"]}, {"name": "models/g-embed", "supportedGenerationMethods": ["embedContent"]}]},
               "/v1beta/voices": {"voices": [{"id": "voice_mine", "type": "prompted", "display_name": "Mine"}, {"id": "Puck", "type": "prebuilt", "display_name": "Puck"}, {"id": "Kore", "type": "prebuilt"}]},
               "/home/v1/models": {"object": "list", "data": [{"id": "models/qwen", "object": "model"}]}})
    gemini = s.url + "/v1beta/openai"; ai = lambda title, **more: {"title": title, "names": [title], "api": "openai", "model": "m", **more}
    echo = Echo(port, lambda service, j: text("Fine."), lambda at: [ai("Chat", key="K-openai"), ai("Claude", api="anthropic", url=s.url + "/claude", key="K-claude"), ai("Gem", url=gemini, key="K-gemini"), ai("Home", url=s.url + "/home/v1/")], HASSMIC_OPENAI=s.url + "/openai", HASSMIC_GEMINI=gemini)
    try:
        get = lambda: echo.page("/api/direct-models"); d = echo.until(lambda: (d := get()) and not any(x["reading"] for x in d.values()) and d, "the lists")
        assert d["openai"] == {"reading": False, "models": [{"id": "a-1", "ends": "2099-01-31", "created": 1700000000}], "voices": []}, d["openai"]
        yield "OpenAI: its last days are known, what has had its last day is not offered, and nonsense is left out"
        assert d[s.url + "/claude"]["models"] == [{"id": "c-5", "title": "Claude Five", "created": 1789948800}, {"id": "c-4", "title": "Claude Four", "created": 1735689600}], d
        h = s.head("/claude/models?limit=1000"); assert h["x-api-key"] == "K-claude" and h["anthropic-version"], h
        yield "Claude: what its models are called; one that is overdue stays as long as it is listed"
        assert d["gemini"] == {"reading": False, "models": [{"id": "g-3", "title": "Gem 3", "does": ["think"]}, {"id": "g-live", "title": "Gem Live", "does": ["live"]}, {"id": "g-embed"}], "voices": ["Puck", "Kore"]}, d["gemini"]
        assert all(s.head(p)["x-goog-api-key"] == "K-gemini" and "Authorization" not in s.head(p) for p in ("/v1beta/models?pageSize=1000", "/v1beta/voices"))
        yield "Gemini: what each model is for, and its voices"
        assert [m["id"] for m in d[s.url + "/home/v1"]["models"]] == ["models/qwen"] and "Authorization" not in s.head("/home/v1/models"), d
        yield "a server at home: names as it has them, no key"
        n = len(s.asked); get(); get(); echo.page(); assert len(s.asked) == n + 0, s.asked[n:]; assert not any(k in echo.log() for k in ("K-openai", "K-claude", "K-gemini"))
        yield "read once, not with every look at the page"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([lists], 26560)
