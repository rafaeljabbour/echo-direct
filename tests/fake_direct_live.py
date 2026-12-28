#!/usr/bin/env python3
"""Live conversations of direct mode (src/hassmic/live.c, live_gemini.c, live_openai.c; docs/live.md) on build/hassmic-host
against a stand-in of one provider, written from its documentation: `fake_direct_live.py gemini` or `openai`.  A whole turn,
talking over the AI, its tools and a connected service's, a ringing timer, what is remembered before and after, every way to start and
to end, what is said when it fails, and that no key is logged."""
import array, asyncio, base64, json, math, os, re, signal, subprocess, sys, tempfile, threading, time
from aiohttp import WSMsgType, web
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import SLOW, Browser, as_said, cap_pos, microphone, wait, wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WHICH = sys.argv[1] if len(sys.argv) > 1 else "gemini"
PORT, WEB = (26167, 26168) if WHICH == "gemini" else (26169, 26170)
KEY = "K-live-secret"; CATALOG = json.load(open(f"{ROOT}/catalog.json"))["services"]; USUAL = CATALOG[WHICH]["live"]["model"]
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(12000))).tobytes()     # 0.5 s at 24 kHz
said, seen, sessions, refuse = [""], [], [], [None]
script = []                                                 # what the AI in turns answers first, one a request (fake_direct_echos.py)
# What the AI in turns understands as the wish to talk, and what it asks of start_conversation then.  Anything else it answers
wishes = {"talk to buddy": {"with": "buddy", "topic": False}}
house = {"tools": ["wait", "lamp"], "calls": 0, "gone": 0}         # the connected service: the tool "wait" answers nobody; one named "bad" no provider takes


def sound(hz, secs):
    """an AI's voice at 24 kHz: whole HZ, so that a second of it can be repeated"""
    return tone(hz, 1, 24000) * int(secs) + tone(hz, secs % 1, 24000)


def tone(hz, secs, rate): return array.array("h", (int(8000 * math.sin(2 * math.pi * hz * i / rate)) for i in range(int(secs * rate)))).tobytes()


def level(pcm, hz, rate):
    """how much of PCM is a tone of HZ: 1 all of it"""
    a = array.array("h", pcm); w = 2 * math.pi * hz / rate; p = sum(x * x for x in a)
    c = sum(x * math.cos(w * i) for i, x in enumerate(a)); s = sum(x * math.sin(w * i) for i, x in enumerate(a))
    return 2 * (c * c + s * s) / len(a) / p if p else 0


class Session:
    """One connection: what came, and what the provider does.  The test calls voice(), tool(), heard(), ... from its thread"""
    def __init__(self, ws, req):
        self.ws, self.headers, self.url, self.got, self.audio, self.loop = ws, dict(req.headers), str(req.rel_url), [], bytearray(), asyncio.get_running_loop()
        self.talking = self.over = self.busy = False; self.user = ""; self.quiet = 0; self.code = None; self.broken = []

    def send(self, **m):
        t = json.dumps(m); f = asyncio.run_coroutine_threadsafe(self.ws.send_bytes(t.encode()) if WHICH == "gemini" else self.ws.send_str(t), self.loop); f.result(5)

    def close(self, code=1000, why=""): asyncio.run_coroutine_threadsafe(self.ws.close(code=code, message=why.encode()), self.loop)
    def drop(self): self.loop.call_soon_threadsafe(self.ws._req.transport.abort)

    async def run(self):
        try: await self.hear()
        finally: self.code = self.ws.close_code; self.over = True       # (cancelled when the Echo just hangs up)

    async def hear(self):
        async for m in self.ws:
            if m.type not in (WSMsgType.TEXT, WSMsgType.BINARY): break
            j = json.loads(m.data); a = self.audio_of(j)
            if a is None: self.got.append(j); await self.on(j); continue
            pcm = base64.b64decode(a); self.audio += pcm; s = array.array("h", pcm)
            loud = max(map(abs, s), default=0) > 1000                # the voice detection both have
            self.quiet = 0 if loud else self.quiet + len(s) / self.RATE
            if loud and not self.talking: self.talking = True; await self.start()
            elif self.talking and self.quiet > 0.5: self.talking = False; await self.stop()

    async def raw(self, **m): t = json.dumps(m); await (self.ws.send_bytes(t.encode()) if WHICH == "gemini" else self.ws.send_str(t))


class Gemini(Session):
    RATE, PATH = 16000, "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent"
    HEADER = ("x-goog-api-key", KEY)
    answers = False                                         # the model is at an answer

    def send(self, **m):
        c = m.get("serverContent", {}); self.answers = c.get("interactionStatus") == "IN_PROGRESS" if c.get("turnComplete") else self.answers or "inputTranscription" in c or "modelTurn" in c; super().send(**m)

    def audio_of(self, j): a = j.get("realtimeInput", {}).get("audio"); assert not a or a["mimeType"] == "audio/pcm;rate=16000", a; return a and a["data"]
    async def on(self, j):
        if "clientContent" in j and self.answers: self.broken.append(j)          # it breaks off what the model is at (api/live, BidiGenerateContentClientContent)
        if "toolResponse" in j: self.answers = True
        if "setup" not in j: return
        if any("bad" in t["name"] for t in self.setup()[1]): await self.ws.close(code=1007, message=b"Request contains an invalid argument.")
        elif self.setup()[2] == "models/live-old": await self.ws.close(code=1008, message=b"models/live-old is not found for API version v1beta, or is not supported for bidiGenerateContent.")
        elif self.setup()[3] == "Gone": await self.ws.close(code=1007, message=b"Requested voice api_name 'Gone' is not available for the model.")
        else: await self.raw(setupComplete={})
    async def start(self): await self.raw(serverContent={"interrupted": True}); await self.raw(serverContent={"turnComplete": True})
    async def stop(self): pass
    def setup(self): s = self.got[0]["setup"]; return s["systemInstruction"]["parts"][0]["text"], s["tools"][0]["functionDeclarations"], s["model"], s["generationConfig"].get("speechConfig", {}).get("voiceConfig", {}).get("prebuiltVoiceConfig", {}).get("voiceName")
    def texts(self): return [j["realtimeInput"]["text"] for j in self.got if "text" in j.get("realtimeInput", {})]
    def states(self):
        """what it was told of the speaker beside the user's words, and that it is not to answer that"""
        c = [j["clientContent"] for j in self.got if "clientContent" in j]; assert all(x["turnComplete"] is False and [t["role"] for t in x["turns"]] == ["user"] for x in c), c; return [x["turns"][0]["parts"][0]["text"] for x in c]
    def voice(self, hz, secs, words="la la la la"):
        pcm = b"\0\0" + sound(hz, secs); self.send(serverContent={"modelTurn": {"parts": [{"inlineData": {"mimeType": "audio/pcm;rate=24000", "data": "AAA="}}]}})
        for i in range(0, len(pcm), 48000): self.send(serverContent={"modelTurn": {"parts": [{"inlineData": {"mimeType": "audio/pcm;rate=24000", "data": base64.b64encode(pcm[i:i + 48000]).decode()}}]}, **({"outputTranscription": {"text": words[:9]}} if i == 0 else {})})
        self.send(serverContent={"outputTranscription": {"text": words[9:]}, "turnComplete": True})
    def heard(self, words):
        for w in words.split(" "): self.send(serverContent={"inputTranscription": {"text": " " + w}})      # bit by bit
    def tool(self, *calls): self.send(toolCall={"functionCalls": [{"id": f"f{i}", "name": n, "args": a} for i, (n, a) in enumerate(calls)]})
    def told(self): return [(r["id"], r["name"], r["response"]["result"]) for j in self.got if "toolResponse" in j for r in j["toolResponse"]["functionResponses"]]


class OpenAI(Session):
    RATE, PATH = 24000, "/v1/realtime?model=" + USUAL
    HEADER = ("Authorization", f"Bearer {KEY}")
    items, auto = 0, False

    def audio_of(self, j): return j["audio"] if j["type"] == "input_audio_buffer.append" else None
    async def on(self, j):
        if j["type"] == "session.update":
            f = {"type": "audio/pcm", "rate": 24000}; s = j["session"]; assert s["type"] == "realtime" and s["audio"]["input"]["transcription"] == {"model": CATALOG["openai"]["listen"]["model"]} and s["audio"]["input"]["format"] == f == s["audio"]["output"]["format"], s
            if any("bad" in t["name"] for t in s["tools"]): await self.raw(type="error", error={"type": "invalid_request_error", "code": "invalid_function_parameters", "message": "Invalid schema for function"})
            elif self.url.endswith("=live-old"): await self.raw(type="error", error={"type": "invalid_request_error", "code": "model_not_found", "message": "The model `live-old` does not exist or you do not have access to it."})
            elif s["audio"]["output"].get("voice") == "Gone": await self.raw(type="error", error={"type": "invalid_request_error", "code": "invalid_value", "message": "Invalid value: 'Gone'.", "param": "session.audio.output.voice"})
            else: await self.raw(type="session.updated", session={})
        if j["type"] == "response.create" and self.busy: await self.raw(type="error", error={"type": "invalid_request_error", "code": "conversation_already_has_active_response", "message": "wait", "event_id": j.get("event_id")})
    async def start(self): OpenAI.items += 1; self.user = f"user_{OpenAI.items}"; await self.raw(type="input_audio_buffer.speech_started", audio_start_ms=0, item_id=self.user)
    async def stop(self): await self.raw(type="input_audio_buffer.speech_stopped", audio_end_ms=0, item_id=self.user); await self.answers()
    async def answers(self):                                # by itself, to what was said
        if self.auto: self.busy = True; await self.raw(type="response.created", response={"id": "r"})
    def asked(self): return sum(j["type"] == "response.create" for j in self.got)
    def setup(self): s = self.got[0]["session"]; return s["instructions"], s["tools"], "models/" + USUAL, s["audio"]["output"]["voice"]
    def texts(self, role="user"): return [c["text"] for j in self.got if j["type"] == "conversation.item.create" and j["item"].get("role") == role for c in j["item"]["content"]]
    def states(self): return self.texts("system")
    def begin(self): self.busy = True; self.send(type="response.created", response={"id": "r"})
    def end(self, output=(), **more): self.busy = False; self.send(type="response.done", response={"id": "r", "status": "completed", "output": list(output), **more})
    def voice(self, hz, secs, words="la la la la"):
        OpenAI.items += 1; self.item = f"item_{OpenAI.items}"; pcm = sound(hz, secs); self.begin()
        for i in range(0, len(pcm), 48000): self.send(type="response.output_audio.delta", item_id=self.item, content_index=0, delta=base64.b64encode(pcm[i:i + 48000]).decode())
        self.send(type="response.output_audio_transcript.done", item_id=self.item, transcript=words)
        self.end()
    def heard(self, words): self.send(type="conversation.item.input_audio_transcription.completed", item_id=self.user, transcript=words)
    def tool(self, *calls): self.begin(); self.end([{"type": "function_call", "call_id": f"f{i}", "name": n, "arguments": json.dumps(a)} for i, (n, a) in enumerate(calls)])
    def told(self): return [(j["item"]["call_id"], None, json.loads(j["item"]["output"])) for j in self.got if j["type"] == "conversation.item.create" and j["item"]["type"] == "function_call_output"]


Provider = Gemini if WHICH == "gemini" else OpenAI


async def live(req):
    if refuse[0] == 401: return web.json_response({"error": {"message": "Incorrect API key provided.", "type": "invalid_request_error", "code": "invalid_api_key"}}, status=401)
    ws = web.WebSocketResponse(); await ws.prepare(req)
    if type(refuse[0]) is tuple: await ws.close(code=refuse[0][0], message=refuse[0][1].encode()); return ws
    s = Provider(ws, req); sessions.append(s)
    if refuse[0] == "early": await s.raw(type="error", error={"type": "invalid_request_error", "code": "invalid_api_key", "message": "Incorrect API key provided."}); await s.run(); return ws
    if WHICH == "openai": await s.raw(type="session.created", session={})
    if refuse[0] is False: s.on = lambda j: asyncio.sleep(0)       # never ready
    await s.run(); return ws


async def home(req):
    """the connected service: MCP as Home Assistant speaks it"""
    m = await req.json(); ok = lambda r: web.json_response({"jsonrpc": "2.0", "id": m["id"], "result": r})
    if "id" not in m: return web.Response(status=202)
    if m["method"] == "initialize": return ok({"protocolVersion": "2025-06-18", "capabilities": {"tools": {}}, "serverInfo": {"name": "x", "version": "1"}})
    if m["method"] == "tools/list": return ok({"tools": [{"name": n, "description": "Does it.", "inputSchema": {"type": "object", "properties": {}}} for n in house["tools"]]})
    if m["method"] != "tools/call": return web.json_response({"jsonrpc": "2.0", "id": m["id"], "error": {"code": -32601, "message": "Method not found"}})
    house["calls"] += 1
    if m["params"]["name"] != "wait": return ok({"content": [{"type": "text", "text": "The lamp is on."}]})
    try: await asyncio.sleep(60)
    finally: house["gone"] += 1


def wish(j):
    """the tool as an AI uses it that is offered it and was just asked for a conversation, None else"""
    tools = [t.get("function", t) for t in j.get("tools", [])]; q = j["messages"][-1]["content"]
    if type(q) is str and "start_conversation" in [t["name"] for t in tools]: return wishes.get(q.lower().rstrip("."))


async def slowly(req, *content):
    """Claude's answer as a stream, CONTENT one after the other: words first, and the tool once they are heard"""
    r = web.StreamResponse(headers={"Content-Type": "text/event-stream"}); await r.prepare(req)
    e = lambda **m: r.write(f"event: {m['type']}\ndata: {json.dumps(m)}\n\n".encode()); await e(type="message_start", message={"content": [], "usage": {"input_tokens": 9}})
    for i, c in enumerate(content):
        await e(type="content_block_start", index=i, content_block={**c, **({"text": ""} if c["type"] == "text" else {"input": {}})})
        await e(type="content_block_delta", index=i, delta={"type": "text_delta", "text": c["text"]} if c["type"] == "text" else {"type": "input_json_delta", "partial_json": json.dumps(c["input"])})
        await e(type="content_block_stop", index=i); await asyncio.sleep(0.7 * SLOW)
    await e(type="message_delta", delta={"stop_reason": "tool_use"}, usage={"output_tokens": 9}); await e(type="message_stop"); return r


async def cloud(req):
    if req.path == "/house": return await home(req)
    body = as_said(await req.read()); seen.append((req.path, body))
    if req.path.endswith("transcriptions"): return web.json_response({"text": said[0]})
    if req.path.endswith("messages") and script: s = script.pop(0); return await slowly(req, *s) if type(s) is tuple else web.json_response(s)
    if (a := wish(json.loads(body)) if req.path.endswith(("messages", "completions")) else None) is not None:
        if req.path.endswith("messages"): return web.json_response({"content": [{"type": "tool_use", "id": "w1", "name": "start_conversation", "input": a}], "stop_reason": "tool_use"})
        return web.json_response({"choices": [{"message": {"role": "assistant", "content": None, "tool_calls": [{"id": "w1", "type": "function", "function": {"name": "start_conversation", "arguments": json.dumps(a)}}]}}]})
    if req.path.endswith("messages"): return web.json_response({"content": [{"type": "text", "text": "Claude here."}], "stop_reason": "end_turn"})
    if req.path.endswith("completions"): return web.json_response({"choices": [{"message": {"role": "assistant", "content": "In turns."}}]})
    return web.Response(body=SPEECH)


def serve():
    ready, port = threading.Event(), []
    async def go():
        app = web.Application(client_max_size=1 << 24); app.router.add_get(Provider.PATH.partition("?")[0], live); app.router.add_post("/{all:.*}", cloud)
        r = web.AppRunner(app, handler_cancellation=True); await r.setup(); s = web.TCPSite(r, "127.0.0.1", 0); await s.start(); port.append(s._server.sockets[0].getsockname()[1]); ready.set()
        await asyncio.Event().wait()
    threading.Thread(target=lambda: asyncio.run(go()), daemon=True).start(); ready.wait(10); return port[0]


def until(pred, what, timeout=8):
    return wait(pred, what, timeout, lambda: f"asked: {[s[0] for s in seen]}")


def main():
    port = serve(); at = f"http://127.0.0.1:{port}"; tmp = tempfile.mkdtemp(); state = os.path.join(tmp, "state"); os.mkdir(state); f = lambda n: os.path.join(state, n)
    cap, play, voip, log, second = f("cap.raw"), f("play.raw"), f("voip.raw"), f("log"), f("second"); text = lambda: open(log, errors="replace").read()
    models = os.path.join(tmp, "models")
    for m in ("echo-en-US", "computer-en-US"): os.makedirs(os.path.join(models, m)); open(os.path.join(models, m, "pryon.manifest"), "w").close()
    open(f("config"), "w").write("even_volume=off\nwake_sound=off\nlog_words=on\n"); open(f("clock-from"), "w").write("ha")
    url = f"{at}/v1beta/openai" if WHICH == "gemini" else f"{at}/v1"
    conf = {"listen": {"url": f"{at}/stt", "key": "K-stt"}, "speak": {"url": f"{at}/tts", "key": "K-tts"}, "place": "Springfield",
            "routes": [{"title": "Claude", "names": ["claude"], "api": "anthropic", "url": f"{at}/claude", "key": "K-claude", "model": "c"},
                       {"title": "The other one", "names": ["buddy"], "api": "openai", "url": url, "key": KEY, "model": "in-turns", "live": {"on": True, "service": WHICH, "voice": "Kore"}}],
            "connections": [{"title": "House", "url": f"{at}/house", "key": "K-house", "on": True}]}
    def write(change=lambda l: None): c = json.loads(json.dumps(conf)); change(c["routes"][1]["live"]); json.dump(c, open(f("direct.json"), "w"))
    write()

    def room(speech):                                       # the room from now on: a voice of 300 Hz, or nobody
        with open(cap, "r+b" if os.path.exists(cap) else "wb") as g: g.write(microphone(b"".join(tone(300, 1, 16000) for _ in range(4)) if speech else bytes(128000)))
    def once():                                             # a second of voice, then a silent room: a request
        with open(cap, "r+b" if os.path.exists(cap) else "wb") as g: g.write(microphone((tone(300, 1, 16000) + bytes(32000)) * 2))
    room(False)
    def run(**env):
        p = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(PORT), "-n", "Test Echo", "-B", "-W", str(WEB), "-z", "0"],
                             env=dict(os.environ, HASSMIC_STATE=state, HASSMIC_MODELS=models, HASSMIC_PLAY=play, HASSMIC_VOIP=voip, HASSMIC_CAP=cap, HASSMIC_CLOCK_FROM=f("clock-from"), HASSMIC_FAKE_WAKE_SECOND=second, **env),
                             stderr=open(log, "a"), start_new_session=True)
        wait_port(PORT, WEB); time.sleep(0.3); return p
    proc = run(); threads = lambda: len(os.listdir(f"/proc/{proc.pid}/task")); ended = lambda: text().count("live: ended after")
    paths = lambda: [s[0].rpartition("/")[2] for s in seen]; spoken = lambda: [json.loads(b)["input"] for p, b in seen if p.endswith("speech")]

    def ask(words):
        seen.clear(); said[0] = words; once(); proc.send_signal(signal.SIGUSR1)
        until(lambda: "transcriptions" in paths(), f"the words of {words!r}", 12); room(False)
    asked = lambda what: json.loads(next(x for p, x in reversed(seen) if p.endswith(what)))        # the last request to an AI
    def word():                                             # its own wake word, and something said right behind it
        room(True); time.sleep(0.6); proc.send_signal(signal.SIGUSR1); time.sleep(0.9); room(False)
    def talk(words="Talk to buddy.", **wish):
        if wish: wishes[words.lower().rstrip(".")] = wish
        n = len(sessions); ask(words); return until(lambda: len(sessions) > n and len(sessions[-1].audio) > 6400 and sessions[-1], f"a conversation after {words!r}, and the microphone")
    def over(s, why, n):
        until(lambda: s.over and ended() > n, f"the end ({why})"); assert why in text().rpartition("live: ended after")[2].partition("\n")[0], text()[-600:]
        assert s.code == 1000, s.code
    def tones(hz):
        """seconds of the call's speaker that are a tone of HZ"""
        d = open(voip, "rb").read(); return sum(level(d[i:i + 1280], hz, 16000) > 0.9 and max(array.array("h", d[i:i + 1280])) > 1000 for i in range(0, len(d) - 1280, 1280)) * 0.04

    try:
        # ------------------------------------------------------------ a whole turn
        idle = threads(); s = talk(); about, tools, model, voice = s.setup(); assert '"answer"' not in json.dumps(tools), "live, the AI hears what came of it"
        assert s.url == Provider.PATH and s.headers.get(Provider.HEADER[0]) == Provider.HEADER[1] and KEY not in s.url, (s.url, s.headers)
        assert "Springfield" in about and time.strftime("%Y") in about and "live conversation" in about and model == "models/" + USUAL and voice == "Kore", about
        names = [t["name"] for t in tools]; assert "set_timer" in names and "end_conversation" in names and names[-1].endswith("__lamp") and len(set(names)) == len(names), names
        t = tools[0]; assert (t["parametersJsonSchema"] if WHICH == "gemini" else t["parameters"])["required"] == ["seconds"] and (WHICH == "gemini" or t["type"] == "function"), t
        assert not s.texts() and paths() == ["transcriptions", "messages"], (s.texts(), paths())
        w = asked("messages")["tools"]; w = next(t for t in w if t["name"] == "start_conversation")["input_schema"]["properties"]["with"]; assert w["enum"] == ["The other one", "buddy"] and "start_conversation" not in names, (w, names)
        print("ok   'talk to buddy': the AI in turns was asked once, and has the names of those that can; connected with the key in its header, the instructions and the tools")
        del s.audio[:]; room(True); until(lambda: s.talking, "the voice in the room"); time.sleep(0.6); room(False); until(lambda: not s.talking, "the silence after it")
        i = next(i for i in range(0, len(s.audio), 640) if max(array.array("h", bytes(s.audio[i:i + 640]))) > 1000); pcm = bytes(s.audio[i + 4800:i + 4800 + s.RATE // 2])
        assert level(pcm, 300, s.RATE) > 0.95, ("the microphone does not arrive as it was", level(pcm, 300, s.RATE))
        s.heard("How are you?"); s.voice(440, 2); until(lambda: tones(440) > 1.8, "the AI's voice"); time.sleep(0.5); assert 1.8 < tones(440) <= 2.05, tones(440)
        until(lambda: "live: heard: " in text() and "How are you?" in text(), "the words in the log")
        print("ok   a turn: the room's sound arrives, the answer plays whole, at its pitch and length")
        # ------------------------------------------------------------ talked over
        s.voice(700, 100); until(lambda: tones(700) > 1, "the long answer"); n = len(s.got); room(True); until(lambda: s.talking, "talking over it"); a = tones(700); room(False); time.sleep(0.7 * SLOW); b = tones(700)
        assert b - a < 0.6 * SLOW, f"it went on for {b - a:.2f} s"; went = f"{(b - a) * 1000:.0f} ms"
        if WHICH == "openai":
            c = [j for j in s.got[n:] if j["type"] == "conversation.item.truncate"]; assert len(c) == 1 and c[0]["item_id"] == s.item and abs(c[0]["audio_end_ms"] / 1000 - b) < 0.4, (c, b)
            s.send(type="response.output_audio.delta", item_id=s.item, content_index=0, delta=base64.b64encode(tone(900, 1, 24000)).decode())       # a late piece of it
        until(lambda: not s.talking, "the silence"); s.voice(550, 1); until(lambda: tones(550) > 0.85, "the next answer"); time.sleep(0.3); assert tones(900) == 0 and tones(700) - b < 0.1, "what was cut came back"
        print(f"ok   talked over with a minute and a half of it waiting: silent after {went}" + (", the service told how much was heard" if WHICH == "openai" else "") + "; the next answer plays")
        # (room for it is made 2 s at a time while less than 300 s wait, so how much waits in the end depends on what the speaker had taken by then)
        s.voice(760, 320); until(lambda: re.search(r"live: 30[01] s of an answer wait already", text()), "more than there is room for", 20); a = tones(760); n = len(s.got); room(True); until(lambda: s.talking, "talking over it"); time.sleep(0.3); b = tones(760); time.sleep(0.7); assert tones(760) - b < 0.1, (a, b, tones(760))
        room(False); until(lambda: not s.talking, "the silence"); s.voice(590, 1); until(lambda: tones(590) > 0.85, "the next answer")
        print("ok   more of an answer than there is room for: what the service says next is heard all the same")
        # ------------------------------------------------------------ another speed (direct_speed.c), in the middle of it
        def speed(percent): n = len(s.told()); s.tool(("set_speed", {"how": "to", "percent": percent})); until(lambda: len(s.told()) > n, "the tool's answer"); assert s.told()[-1][2] == {"speed_percent": percent}, s.told()
        speed(150); s.voice(470, 3); until(lambda: tones(470) > 1.9, "the answer"); time.sleep(0.5); assert 1.9 < tones(470) <= 2.1, tones(470)
        speed(200); a = tones(620); s.voice(620, 60); until(lambda: tones(620) > 1, "a long one"); n = len(s.got); room(True); until(lambda: s.talking, "talking over it"); room(False); time.sleep(0.7 * SLOW); b = tones(620)
        if WHICH == "openai": [c] = [j for j in s.got[n:] if j["type"] == "conversation.item.truncate"]; assert abs(c["audio_end_ms"] / 1000 - 2 * b) < 0.8, (c, b)
        until(lambda: not s.talking, "the silence"); speed(100); s.voice(830, 1); until(lambda: tones(830) > 0.85, "the next answer"); time.sleep(0.4); assert tones(830) <= 1.05, tones(830); del s.got[:]
        print("ok   faster in the middle of it: as long as it should be, at its pitch" + (", and the service is told how much of its own sound was heard" if WHICH == "openai" else ""))
        # ------------------------------------------------------------ tools
        s.tool(("set_timer", {"seconds": 300, "label": "tea"}), ("list_timers", {})); r = until(lambda: len(s.told()) == 2 and s.told(), "the tools' answers")
        assert r[0][0] == "f0" and r[0][2]["started"] and r[1][0] == "f1" and r[1][2]["here"]["timers_and_reminders"][0]["text"] == "tea", r
        if WHICH == "openai":
            until(lambda: s.got[-1]["type"] == "response.create", "asked to go on"); s.begin(); s.send(type="response.done", response={"status": "completed", "output": [{"type": "function_call", "call_id": "f9", "name": "list_timers", "arguments": "{}"}]}); s.send(type="response.created", response={})
            until(lambda: len(s.told()) == 3, "the third tool"); time.sleep(0.3); n = len(s.got); s.busy = False; s.send(type="response.done", response={"status": "completed", "output": []}); until(lambda: len(s.got) > n and s.got[-1]["type"] == "response.create", "asked to go on, once the answer under way was over")
            s.send(type="error", error={"type": "invalid_request_error", "code": "odd", "message": "x"})
        else: assert [x[1] for x in r] == ["set_timer", "list_timers"], r
        s.tool(("nonsense", {})); until(lambda: any("no such tool" in str(x[2]) for x in s.told()), "a tool that is none")
        n = len(s.told()); s.tool(*[("list_timers", {})] * 20); r = until(lambda: len(s.told()) >= n + 20 and s.told()[n:], "twenty tools' answers"); assert [("too many" in str(x[2])) for x in r] == [False] * 16 + [True] * 4, r
        s.voice(620, 1); until(lambda: tones(620) > 0.85, "still talking")
        print("ok   tools: two at once, from the list direct mode has, answered together; of twenty the last four are refused")
        if WHICH == "openai":
            call = lambda **more: {"type": "function_call", "call_id": "x", "name": "end_conversation", "arguments": "", **more}; n = len(s.told())
            s.begin(); s.end([call()], status="cancelled"); s.begin(); s.end([call(status="incomplete")], status="incomplete"); s.begin(); s.end([call(status="incomplete")])
            time.sleep(1.5); assert not s.over and len(s.told()) == n; print("ok   a broken off answer's tools are not used")
            room(True); until(lambda: s.talking, "the user speaks"); n, m = s.asked(), len(s.told()); s.tool(("list_timers", {})); until(lambda: len(s.told()) > m, "the tool's answer"); time.sleep(0.4); assert s.asked() == n, "it asks for an answer into the user's words"
            room(False); until(lambda: s.asked() == n + 1, "asked to go on"); assert not s.talking
            # the service's own answer to those words came first: that has the tool's answer, and there is no second one
            room(True); until(lambda: s.talking, "the user speaks"); m = len(s.told()); s.tool(("list_timers", {})); until(lambda: len(s.told()) > m, "the tool's answer"); s.auto = True; room(False); until(lambda: s.asked() == n + 2, "asked to go on"); time.sleep(0.3); s.auto = False; s.end(); time.sleep(0.4); assert s.asked() == n + 2
            s.tool(("list_timers", {})); until(lambda: s.asked() == n + 3, "asked as before")
            print("ok   a tool is done while the user speaks: its answer is asked for when they are done, and once")
        # ------------------------------------------------------------ a timer that rings
        rings, off = lambda: text().count("alarm: ") - text().count("alarm: off"), lambda why: f"alarm: off ({why})" in text()
        s.tool(("cancel_timer", {"which": "all"})); s.tool(("set_timer", {"seconds": 1})); until(lambda: rings() == 1, "the ring"); s.heard("Stop."); until(lambda: off("said stop"), "the ring's end"); time.sleep(0.5); assert not s.over
        s.tool(("set_timer", {"seconds": 1})); until(lambda: rings() == 2 or text().count("ringing)") == 2, "the second ring"); proc.send_signal(signal.SIGUSR2); until(lambda: off("button"), "the ring's end"); time.sleep(0.5); assert not s.over
        print("ok   a timer rings: 'stop' and the button end the ring, and the conversation goes on")
        # ------------------------------------------------------------ the ends
        n = ended(); s.heard("Stop the music please"); time.sleep(1); assert not s.over; time.sleep(2.2); s.heard("Stop."); over(s, "said stop", n); until(lambda: threads() <= idle, "its threads gone", 5)
        print("ok   'stop' ends it, 'stop the music' does not; its threads are gone")
        n = ended(); s = talk("Let's talk about black holes.", topic=True); assert s.texts() == ["Let's talk about black holes."], s.texts()
        s.voice(440, 5); proc.send_signal(signal.SIGUSR2); over(s, "the button", n)
        print("ok   'let's talk about ...' names nobody: the first that can, and that is its first words; the button ends it")
        # in any language, since it is the AI that understands it
        for words, how in (("Lass uns mit Buddy reden.", {"with": "buddy", "topic": False}), ("Parle avec buddy de l'espace.", {"with": "BUDDY", "topic": True}), ("Ich m\u00f6chte mich unterhalten.", {"topic": False})):
            n = ended(); s = talk(words, **how); assert s.texts() == ([words] if how["topic"] else []) and not spoken(), (words, s.texts(), spoken()); proc.send_signal(signal.SIGUSR2); over(s, "the button", n)
        print("ok   the wish in German and French: a conversation each time, and what it is to be about is not lost")
        n = ended(); wishes["unterhalten wir uns \u00fcber ameisen"] = {"topic": True}; s = talk("Buddy, unterhalten wir uns \u00fcber Ameisen.")
        assert paths() == ["transcriptions", "completions"] and s.texts() == ["unterhalten wir uns \u00fcber Ameisen."], (paths(), s.texts()); proc.send_signal(signal.SIGUSR2); over(s, "the button", n)
        n = len(sessions); ask("Talk to me about the moon."); until(lambda: spoken() == ["Claude here."], "a question's answer"); time.sleep(0.8 * SLOW); assert len(sessions) == n
        print("ok   an AI asked by its name talks itself; what the AI takes for a question is answered as one")
        go = {"type": "tool_use", "id": "t2", "name": "start_conversation", "input": {"with": "buddy", "topic": False}}; lamp = {"type": "tool_use", "id": "t1", "name": names[-1], "input": {}}
        script.append(({"type": "text", "text": "Sure, I will get the other one for you now, just a moment please. " * 4}, go)); m = ended(); s = talk(); t = text(); assert len(spoken()) == 1 and spoken()[0].startswith("Sure, I will"), spoken()
        assert t.rindex("state: speaking") < t.rindex("live: talking with"), t[-900:]; proc.send_signal(signal.SIGUSR2); over(s, "the button", m); print("ok   words before it are said to their end, then the conversation begins")
        # what a connected service told may want the room's sound: not in the rounds after it.  Beside other tools it is done, and those are remembered
        script.extend([{"content": [lamp], "stop_reason": "tool_use"}, {"content": [go], "stop_reason": "tool_use"}]); n = len(sessions); ask("What does the lamp say?"); until(lambda: spoken() == ["Claude here."], "the answer"); time.sleep(0.8 * SLOW)
        assert len(sessions) == n and "text from outside" in json.dumps(asked("messages")["messages"][-1]), asked("messages")["messages"][-1]
        script.append({"content": [{"type": "tool_use", "id": "t1", "name": "set_timer", "input": {"seconds": 900, "label": "tea", "answer": "Set."}}, go], "stop_reason": "tool_use"}); m = ended(); s = talk("A timer for the tea, and then buddy.")
        last = s.setup()[0].rpartition('{"user":')[2]; assert not spoken() and "and then buddy" in last and '"name":"set_timer"' in last and "start_conversation" not in last, (spoken(), last); s.tool(("cancel_timer", {"number": 0, "kind": "timer", "times": "all"})); until(lambda: s.told(), "no timer"); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        print("ok   not after text from outside; with a timer beside it both are done, and the one who talks knows of it")
        n = ended(); s = talk("Speak with the other one, please.", **{"with": "The other one", "topic": False}); ask("What is two plus two?"); over(s, "a new request", n); until(lambda: spoken() == ["Claude here."], "the request answered")
        print("ok   the wake word ends it, and the new request is answered")
        n = ended(); s = talk(); s.voice(480, 2); s.tool(("end_conversation", {})); time.sleep(1); assert not s.over; over(s, "goodbye", n); assert tones(480) > 1.8 and not s.told(), tones(480)
        print("ok   the AI ends it, after its last words")
        if WHICH == "gemini":
            n = ended(); s = talk(); s.send(goAway={"timeLeft": "20s"}); s.voice(510, 2); time.sleep(1); assert not s.over; over(s, "the service", n); assert tones(510) > 1.8
            s = talk(); c = house["calls"]; s.tool((names[-1].replace("lamp", "wait"), {})); until(lambda: house["calls"] > c, "a tool that takes long"); s.send(toolCallCancellation={"ids": ["f0"]}); until(lambda: house["gone"], "it is given up"); time.sleep(0.3); assert not s.told(); n = ended(); proc.send_signal(signal.SIGUSR2); over(s, "the button", n)
            print("ok   goAway: the answer is finished first; a tool that was called off is not answered")
        n = ended(); s = talk(); s.close(); until(lambda: ended() > n, "the end"); time.sleep(1.2); assert not spoken(), spoken()
        n = ended(); s = talk(); s.drop(); until(lambda: spoken(), "the reason aloud"); assert "broke off" in spoken()[0] and len(spoken()) == 1, spoken()
        n = ended(); s = talk()
        if WHICH == "gemini": s.close(1011, "You exceeded your current quota, please check your plan and billing details.")
        else: s.begin(); s.end(status="failed", status_details={"error": {"type": "insufficient_quota", "code": "insufficient_quota", "message": "You have no credit."}})
        until(lambda: spoken(), "the reason aloud"); assert "no credit" in spoken()[0], spoken()
        print("ok   closed by the service: quietly; broken off or out of credit: said aloud")
        # ------------------------------------------------------------ no conversation at all
        time.sleep(1); n = len(sessions); refuse[0] = (1007, "API key not valid. Please pass a valid API key.") if WHICH == "gemini" else 401
        ask("Talk to buddy"); until(lambda: spoken(), "the reason aloud"); assert "doesn't accept its key" in spoken()[0] and "The other one" in spoken()[0], spoken(); refuse[0] = None
        if WHICH == "openai":
            for no in ("early", (3000, "invalid_request_error.invalid_api_key")):
                refuse[0] = no; ask("Talk to buddy"); until(lambda: spoken(), "the reason aloud"); assert "doesn't accept its key" in spoken()[0], (no, spoken()); n = len(sessions)
            refuse[0] = None
        b = Browser(WEB); assert b.login_with_button(proc), "no login"
        def post(body): st, _, out = b.call("POST", "/api/direct", body); return st, json.loads(out)
        get = lambda: json.loads(b.call("GET", "/api/direct")[2]); d = get(); assert d["trouble"]["what"] == "key" and "api" in d["trouble"]["said"].lower(), d["trouble"]
        wishes["talk to claude"] = {"with": "Claude", "topic": False}; ask("Talk to Claude"); until(lambda: spoken(), "Claude's answer"); assert spoken() == ["Claude here."] and "does not talk live" in json.dumps(asked("messages")["messages"][-1]), asked("messages")["messages"][-1]
        time.sleep(0.8 * SLOW)      # (heard to its end: what was not does not count as said)
        ask("Buddy, what's new?"); until(lambda: spoken(), "in turns"); assert spoken() == ["In turns."] and len(sessions) == n; time.sleep(0.8 * SLOW)
        print("ok   a wrong key is said aloud and on the page; one that cannot is no partner, and the AI is told so; without a wish to talk they are asked in turns")
        # ------------------------------------------------------------ what is remembered
        s = talk(); about = s.setup()[0]; assert "what's new?" in about and "In turns." in about and "Claude here." in about, about
        def says(q, hz, secs, a, late=False, tool=None):
            """a turn, the words of the question before or (OpenAI does) after the answer's"""
            if WHICH == "openai": room(True); until(lambda: s.talking, "the question"); room(False); until(lambda: not s.talking, "its end")
            if not late: s.heard(q)
            if tool: n = len(s.told()); s.tool((tool, {})); until(lambda: len(s.told()) > n, "the tool's answer")
            s.voice(hz, secs, a)
            if late: s.heard(q)
        says("Who wrote Dune?", 440, 1, "Frank Herbert \u00e9crit \"Dune\".", tool="list_timers"); before = tones(440); time.sleep(1.5); says("And who made the film?", 470, 1, "Denis Villeneuve did.", WHICH == "openai"); time.sleep(1.5)
        says("Tell me a long story.", 530, 20, "Once upon a time " + "there was a word " * 40 + "THE END"); t = tones(530); until(lambda: tones(530) > t + 2, "the story"); m = ended(); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        ask("Buddy, and then?"); until(lambda: spoken(), "in turns"); talk_ = json.loads(next(x for p, x in seen if p.endswith("completions")))["messages"]; assert talk_[-1]["content"] == "and then?", talk_
        used = [i for i, x in enumerate(talk_) if x.get("tool_calls")]; assert [(talk_[i - 1]["content"], talk_[i]["tool_calls"][0]["function"]["name"], talk_[i + 1]["role"]) for i in used[-1:]] == [("Who wrote Dune?", "list_timers", "tool")], talk_
        del talk_[used[-1]:used[-1] + 2]
        i = next(i for i, x in enumerate(talk_) if x["content"] == "Who wrote Dune?"); assert [x["content"] for x in talk_[i + 1:i + 4]] == ["Frank Herbert \u00e9crit \"Dune\".", "And who made the film?", "Denis Villeneuve did."], talk_
        q, a = talk_[i + 4:i + 6]; assert q["content"] == "Tell me a long story." and a["role"] == "assistant" and a["content"].startswith("Once upon a time") and len(a["content"]) < 250, a
        said_ = [x["role"] for x in talk_[1:] if x["content"] and x["role"] != "tool"]; assert said_ == ["user", "assistant"] * (len(said_) // 2) + ["user"], talk_; time.sleep(0.8 * SLOW)
        s = talk(); about = s.setup()[0]; assert "Who wrote Dune?" in about and "and then?" in about; m = ended(); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        print("ok   it knows what was said in turns before, and the questions in turns know what was said live, as far as it was heard, and what was done for it")
        s = talk()
        if WHICH == "openai": room(True); until(lambda: s.talking, "the request"); room(False); until(lambda: not s.talking, "its end")
        s.heard("Dim the lamp."); c = house["calls"]; s.tool((names[-1].replace("lamp", "wait"), {})); until(lambda: house["calls"] > c, "a tool that takes long"); m = ended(); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        ask("Buddy, is it dim?"); until(lambda: spoken() and text().rpartition("state: ")[2].startswith("speaking"), "in turns"); talk_ = json.loads(next(x for p, x in seen if p.endswith("completions")))["messages"]; i = next((i for i, x in enumerate(talk_) if x["content"] == "Dim the lamp."), 0)
        assert i and talk_[i + 1]["tool_calls"][0]["function"]["name"].endswith("__wait") and "may have been done or not" in talk_[i + 2]["content"] and "interrupted" in talk_[i + 3]["content"], talk_
        s = talk(); about = s.setup()[0]; assert '"your_tools":[{"name":' in about and "__wait" in about, about; m = ended(); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        print("ok   ended while a tool still ran, with nothing said: what was asked for and begun is remembered all the same, in turns and live")
        # ------------------------------------------------------------ the page
        def tried(): assert post(b"test live-1")[0] == 200; until(lambda: get()["routes"][1]["live_tried"]["what"] != "trying", "the test"); return get()["routes"][1]["live_tried"]
        assert tried()["what"] == "none" and any(t["name"].endswith("__lamp") for t in sessions[-1].setup()[1]); refuse[0] = 401 if WHICH == "openai" else (1007, "API key not valid."); assert tried()["what"] == "key"; refuse[0] = None
        refuse[0] = (3000, f"no such key: {KEY}"); t = tried(); assert t["said"] == "no such key: " + "*" * len(KEY), t        # it quotes the key: neither here nor in the log
        ask("Talk to buddy"); until(lambda: spoken(), "the reason aloud"); until(lambda: "no such key: ***" in text(), "the reason in the log"); assert KEY not in text() and KEY not in json.dumps(get()); refuse[0] = None
        until(lambda: sessions[-1].over, "the test's connection closed"); assert KEY not in json.dumps(get()) and get()["routes"][1]["live"]["voice"] == "Kore"
        was = get()["routes"][1]["live_tried"]["what"]; assert was not in ("none", "trying"), was; refuse[0] = False; n = len(sessions); assert post(b"test live-1")[0] == 200
        cut = until(lambda: len(sessions) > n and sessions[-1].got and sessions[-1], "the test under way"); refuse[0] = None; ask("Buddy, what's new?"); until(lambda: spoken(), "the request has its answer"); assert cut.over
        until(lambda: get()["routes"][1]["live_tried"]["what"] not in ("trying", was), "the test's result all the same", 15); assert get()["routes"][1]["live_tried"]["what"] == "none", get()["routes"][1]["live_tried"]; time.sleep(0.8 * SLOW)
        print("ok   a test that a request cut off is done again when the request is through")
        save = lambda c: post(lambda ctr: b"save " + b.seal2(ctr, json.dumps({"rev": json.loads(b.call("GET", "/api/direct")[2])["rev"], **c}).encode()).hex().encode()); keep = json.loads(json.dumps(conf))
        for e in (*keep["routes"], keep["listen"], keep["speak"]): e.pop("key", None)
        words = {w["name"]: w["id"] for w in get()["wake"]}; assert len(words) >= 3, words
        def refused(i, live, why): c = json.loads(json.dumps(keep)); c["routes"][i]["live"] = live; st, d = save(c); assert st == 400 and why in d["error"], d
        refused(0, {"on": True, "service": WHICH}, "cannot talk live"); refused(1, {"on": True, "service": "nobody"}, "cannot talk live"); refused(1, {"on": True, "service": WHICH, "voice": "a b"}, "not a live voice")
        # a connected service's tool that the provider refuses: without them, and remembered
        house["tools"].append("bad"); assert post(b"test connection-0")[0] == 200; until(lambda: any(t["name"] == "bad" for c in get()["connections"] for t in c["tools"]), "the new tool")
        n = len(sessions); s = talk(); has = lambda s: any("__" in t["name"] for t in s.setup()[1]); assert len(sessions) == n + 2 and has(sessions[-2]) and not has(s) and "House" in sessions[-2].setup()[0] and "House" not in s.setup()[0]
        c = house["calls"]; s.tool(("say", {"message": "Nobody asked."}), (names[-1], {})); r = until(lambda: len(s.told()) == 2 and s.told(), "what it was not given"); assert all("no such tool" in str(x[2]) for x in r) and house["calls"] == c, r       # a program's tool, and a connected service's
        m = ended(); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        assert tried()["what"] == "none" and len(sessions) == n + 3 and not has(sessions[-1]); house["tools"].pop(); assert post(b"test connection-0")[0] == 200; until(lambda: not any(t["name"] == "bad" for c in get()["connections"] for t in c["tools"]), "it is gone")
        n = len(sessions); assert tried()["what"] == "none" and len(sessions) == n + 1 and has(sessions[-1]); keep["connections"][0]["keep"] = "connection-0"; del keep["connections"][0]["key"]
        print("ok   'test live' offers what a conversation does; tools the provider refuses are left out, until they change")
        first = next(w["id"] for w in get()["wake"] if w["on"]); other = next(w["id"] for w in get()["wake"] if not w["on"])
        keep["routes"][1]["live"]["wake"] = other; n = len(sessions); st, d = save(keep); assert len(sessions) == n and st == 200 and [w["id"] for w in d["wake"] if w["on"]] == [first] and [w["id"] for w in d["wake"] if w.get("live")] == [other], d
        use = lambda word: b.call("POST", "/api/wake/use", word.encode())[0]; on = lambda: ([w["id"] for w in get()["wake"] if w["on"]], [w["id"] for w in get()["wake"] if w.get("live")])
        assert KEY in [k["key"] for k in json.load(open(f("direct.json")))["keys"]] and use(other) == 400 and on() == ([first], [other]), on()      # (the live word is not the word for questions as well)
        third = next(w["id"] for w in get()["wake"] if w["id"] not in (first, other)); assert use(third) == 200 and on() == ([third], [other]), on()     # another word for questions: the live one stays beside it
        assert use(first) == 200 and on() == ([first], [other]), on()
        print("ok   the page: tried without a word spoken, saved with its key kept, what makes no sense refused")
        # ------------------------------------------------------------ its own wake word, always live
        until(lambda: "trying" not in json.dumps(get()), "what that save tests")
        open(second, "w").close(); n, m = len(sessions), ended(); seen.clear(); word(); s = until(lambda: len(sessions) > n and sessions[-1], "a conversation by its wake word", 14)
        until(lambda: len(s.audio) > s.RATE * 5, "the request's sound"); assert not paths() and max(array.array("h", bytes(s.audio))) > 1000, paths(); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        # 1.5 s of the microphone from the word's end, which SIGUSR1 puts 0.13 s back; read from the file 0.13 s at a time, hence 1.2 at the least.
        # Not by the clock: a capture held up by a busy computer catches up, faster than real time
        n, m = len(sessions), ended(); t0, at = time.time(), cap_pos(proc.pid, cap); proc.send_signal(signal.SIGUSR1); s = until(lambda: len(sessions) > n and sessions[-1], "a conversation by its wake word alone")
        heard = (cap_pos(proc.pid, cap) - at) % os.path.getsize(cap) / 32000; assert heard >= 1.2 and time.time() - t0 < 4 and not paths(), (heard, time.time() - t0, paths())
        until(lambda: len(s.audio) > 6400, "the microphone"); s.tool(("set_timer", {"seconds": 3})); until(lambda: s.told(), "a timer"); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        k = text().count("ringing)"); until(lambda: text().count("ringing)") > k, "the ring"); k = text().count("alarm: off (said stop)"); n = len(sessions); seen.clear(); said[0] = "Stop."; word(); until(lambda: text().count("alarm: off (said stop)") > k, "the ring's end", 12)
        time.sleep(0.7); assert len(sessions) == n and paths() == ["transcriptions"], paths(); os.unlink(second)
        print("ok   its own wake word: the request goes there as it was said; the word alone begins one too; with 'stop' it ends a ring, and begins none")
        write(lambda l: l.update(always=True)); m = ended(); s = talk("Buddy, tell me a joke."); assert s.texts() == ["tell me a joke."] and "speech" not in paths(), s.texts(); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        write(lambda l: l.update(on=False)); ask("Talk to buddy"); until(lambda: spoken(), "in turns"); assert spoken() == ["Claude here."] and "start_conversation" not in [t["name"] for t in asked("messages")["tools"]], spoken(); time.sleep(0.8 * SLOW); write()
        print("ok   always live: the question is its first words; switched off: the AI has no tool for it")
        write(lambda l: l.update(model="live-old", voice="Gone")); n, m = len(sessions), ended(); s = talk(); assert len(sessions) > n + 2 and s.setup()[2] == "models/" + USUAL, (len(sessions) - n, s.url); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        n, m = len(sessions), ended(); s = talk(); assert len(sessions) == n + 1; proc.send_signal(signal.SIGUSR2); over(s, "the button", m); r = get()["routes"][1]
        assert r["live"]["model"] == "live-old" and r["live_now"] == {"model": USUAL, "voice": CATALOG[WHICH]["live"].get("voice", "")} and r["live_tried"]["what"] == "none" == tried()["what"], r; write()
        print("ok   a model and a voice that are gone: the conversation has the suggested ones, the next time at once, and the page has both")
        # what a connected service told may have asked for it: nothing is kept for good in the rounds after it, until the user speaks again
        n, m = len(sessions), ended(); s = talk(); assert len(sessions) == n + 1 and has(s)
        n = len(s.told()); s.tool((names[-1], {}), ("remember", {"text": "The user likes tea."})); r = until(lambda: len(s.told()) == n + 2 and s.told()[n:], "read and kept at once"); assert "lamp is on" in str(r[0][2]) and "remembered" in str(r[1][2]), r
        s.tool(("remember", {"text": "The lamp stays on."})); r = until(lambda: len(s.told()) == n + 3 and s.told()[-1], "the round after"); assert "text from outside" in str(r[2]), r
        s.voice(610, 1, "The lamp is on now."); until(lambda: tones(610) > 0.85, "its answer")
        if WHICH == "openai": room(True); until(lambda: s.talking, "the question"); room(False); until(lambda: not s.talking, "its end")
        s.heard("Remember that I like coffee."); s.tool(("remember", {"text": "The user likes coffee."})); r = until(lambda: len(s.told()) == n + 4 and s.told()[-1], "asked for by the user"); assert "remembered" in str(r[2]), r
        proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        print("ok   after a connected service's text nothing is kept for good, until the user speaks again")
        # ------------------------------------------------------------ how the speaker is
        so = lambda what: f"(The speaker as of now: {what}.)"; b.set(volume=70); m = ended(); s = talk("Let's talk about black holes.", topic=True)
        until(lambda: s.states(), "how the speaker is"); at = [i for i, j in enumerate(s.got) if "as of now" in json.dumps(j) or "black holes" in json.dumps(j)]; assert s.states() == [so("volume 70 percent, nothing plays")] and len(at) == 2 and "black holes" in json.dumps(s.got[at[1]]), s.got[1:]
        s.voice(440, 1); until(lambda: tones(440) > 0.85, "its answer"); n = len(s.got); b.set(volume=55); until(lambda: len(s.states()) == 2, "that it was turned by hand"); time.sleep(1.5 * SLOW)
        assert s.states()[1:] == [so("volume 55 percent, nothing plays")] and len(s.got) == n + 1, s.got[n:]          # once, and no answer is asked for
        print("ok   how the speaker is: before the first words, and again once somebody turned the volume by hand; no answer is asked for")
        k = len(s.told()); s.tool(("set_volume", {"how": "to", "amount": 30, "scale": "percent"})); until(lambda: len(s.told()) > k, "the tool's answer"); s.voice(450, 1); until(lambda: s.states()[2:] == [so("volume 30 percent, nothing plays")], "what the tool did")
        if WHICH == "gemini":                               # its message of this kind would break the answer off: after it
            s.heard("Tell me a story."); time.sleep(0.3); b.set(volume=40); time.sleep(1.3 * SLOW); assert len(s.states()) == 3, "while it thinks"
            s.send(serverContent={"turnComplete": True, "interactionStatus": "IN_PROGRESS"}); time.sleep(1.3 * SLOW); assert len(s.states()) == 3, "while it goes on thinking"
            s.voice(460, 1)
        else: s.begin(); b.set(volume=40)
        until(lambda: s.states()[3:] == [so("volume 40 percent, nothing plays")], "the next one")
        if WHICH == "openai": k = s.asked(); s.end(); time.sleep(0.3); assert s.asked() == k, "it is asked to speak"
        b.set(do_not_disturb="on"); until(lambda: s.states()[4:] == [so("volume 40 percent, nothing plays, do_not_disturb is on")], "Do not disturb"); b.set(do_not_disturb="off"); assert not s.broken, s.broken
        k = len(s.told()); s.tool(("stop_listening", {})); until(lambda: len(s.told()) > k, "the tool's answer"); mute = lambda: next(x for x in b.state()["settings"] if x["name"] == "mute")["value"]; assert s.told()[-1][2]["microphone"] == "off" and mute()
        s.voice(530, 1); until(lambda: tones(530) > 0.85, "the last word is heard"); room(True); time.sleep(1.5); assert not s.talking, "it still hears the room"; room(False); b.set(mute="off"); assert not s.over
        print("ok   \"stop listening\": it still says so, and hears the room no more")
        proc.send_signal(signal.SIGUSR2); over(s, "the button", m); m = ended(); s = talk(); assert "as of now" not in s.setup()[0] + text(); until(lambda: s.states() == [so("volume 40 percent, nothing plays")], "a new one"); proc.send_signal(signal.SIGUSR2); over(s, "the button", m)
        print("ok   and what a tool did or the page switched, " + ("never while an answer is under way" if WHICH == "gemini" else "at any time, and nobody is made to speak") + "; it is neither kept nor in the log")
        # ------------------------------------------------------------ time
        os.killpg(proc.pid, signal.SIGTERM); proc.wait(10); proc = run(HASSMIC_LIVE_QUIET_MS="2500", HASSMIC_LIVE_MAX_MS="9000")
        n = ended(); s = talk(); s.voice(440, 3); time.sleep(3.5); assert not s.over; over(s, "silence", n)
        n = ended(); s = talk(); room(True); t0 = time.time()
        while not s.over and time.time() - t0 < 12: s.heard("and"); time.sleep(0.5)
        over(s, "the longest", n); room(False)
        print("ok   ends in silence, but not while the AI speaks; and after the longest time")
        refuse[0] = False; ask("Talk to buddy"); until(lambda: sessions and not sessions[-1].over and sessions[-1].got, "a service that is not ready"); time.sleep(0.3); proc.send_signal(signal.SIGUSR2); until(lambda: sessions[-1].over, "given up", 3); assert not spoken(); refuse[0] = None
        print("ok   the button gives up a connection that is not ready")
        used = {x["name"]: x for x in get()["usage"]}; assert used["The other one"]["live_s"] > 10 and used["Claude"]["live_s"] == 0, used
        print("ok   the time talked is counted for its AI")
        t = text(); assert not [k for k in (KEY, "K-stt", "K-tts", "K-claude", "K-house") if k in t], "a key in the log"; assert "sanitizer" not in t.lower() and proc.poll() is None
        print("ok   no key in the log")
    except BaseException:
        print(text()[-3500:]); raise
    finally:
        os.killpg(proc.pid, signal.SIGTERM) if proc.poll() is None else None


if __name__ == "__main__": main()
