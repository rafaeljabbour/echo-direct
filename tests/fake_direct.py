#!/usr/bin/env python3
"""Direct mode (src/hassmic/proto_direct.c) on build/hassmic-host against stand-ins of the cloud services: which AI a
request goes to, what each is sent, the reply on the speaker, and what never leaves the Echo."""
import array, json, math, os, signal, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from webclient import wait_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 26155
SPEECH = array.array("h", (int(6000 * math.sin(i * 0.1)) for i in range(12000))).tobytes()     # 0.5 s at 24 kHz
seen, said, delay, long_speech = [], [""], [0], [False]


class Cloud(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        service, _, path = self.path[1:].partition("/")
        seen.append((service, path, dict(self.headers), body))
        code, out = 200, b""
        if path == "audio/transcriptions": out = json.dumps({"text": said[0]}).encode()
        elif path == "messages":
            time.sleep(delay[0])
            out = json.dumps({"content": [{"type": "thinking", "thinking": ""}, {"type": "text", "text": 'It is "4".\nEasy.'}], "stop_reason": "end_turn"}).encode()
        elif path == "chat/completions": out = json.dumps({"choices": [{"message": {"role": "assistant", "content": "Gemini here."}}]}).encode()
        elif path == "audio/speech": out = SPEECH * (40 if long_speech[0] else 1)
        if service == "broken": code, out = 503, b'{"error":"down"}'
        try:
            self.send_response(code); self.send_header("Content-Length", str(len(out))); self.end_headers()
            for i in range(0, len(out), 4097): self.wfile.write(out[i:i + 4097])            # odd pieces: samples cut in two
        except OSError: pass


def until(pred, what, timeout=8):
    t = time.time() + timeout
    while time.time() < t:
        if pred(): return
        time.sleep(0.02)
    raise AssertionError(f"timeout: {what}; asked: {[s[:2] for s in seen]}")


def paths(): return [s[1] for s in seen]


def main():
    server = ThreadingHTTPServer(("127.0.0.1", 0), Cloud); threading.Thread(target=server.serve_forever, daemon=True).start()
    at = lambda s: f"http://127.0.0.1:{server.server_port}/{s}"
    state = tempfile.mkdtemp(); play = os.path.join(state, "play.raw"); cap = os.path.join(state, "cap.raw"); log = os.path.join(state, "log")
    with open(os.path.join(state, "config"), "w") as f: f.write("even_volume=off\nwake_sound=off\n")
    conf = {"listen": {"url": at("stt"), "key": "K-stt"}, "speak": {"url": at("tts"), "key": "K-tts", "voice": "nova"},
            "routes": [{"title": "Haiku", "names": [], "api": "anthropic", "url": at("claude"), "key": "K-claude", "model": "claude-haiku-5-5"},
                       {"title": "Sonnet", "names": ["smart", "think hard"], "api": "anthropic", "url": at("claude"), "key": "K-claude", "model": "claude-sonnet-5-6"},
                       {"title": "Gemini", "names": ["Paul"], "url": at("gemini") + "/", "key": "K-gemini", "model": "gemini-x"},
                       {"title": "the workstation", "names": ["local"], "url": at("broken"), "model": "qwen"}]}
    with open(os.path.join(state, "direct.json"), "w") as f: json.dump(conf, f)

    def talk(speech):                                       # a second of voice every four, or a silent room
        voice = array.array("h", (int(9000 * math.sin(i * 0.15) * (0.6 + 0.4 * math.sin(i * 0.002))) if speech and i < 24000 else 0 for i in range(64000)))
        with open(cap, "wb") as f: f.write(voice.tobytes())
    talk(True)
    def run():
        p = subprocess.Popen([f"{ROOT}/build/hassmic-host", "-P", "direct", "-p", str(PORT), "-n", "Test Echo", "-B", "-W", "0", "-z", "0"],
                             env=dict(os.environ, HASSMIC_STATE=state, HASSMIC_PLAY=play, HASSMIC_CAP=cap), stderr=open(log, "a"), start_new_session=True)
        wait_port(PORT, secs=20); time.sleep(0.3)
        return p
    proc = run()

    def request(words, service):
        seen.clear(); said[0] = words; open(play, "wb").close()
        proc.send_signal(signal.SIGUSR1)
        until(lambda: "audio/speech" in paths(), f"an answer to {words!r}", 14)
        until(lambda: os.path.getsize(play) >= len(SPEECH), "the reply on the speaker")
        time.sleep(0.4)
        got = [s for s in seen if s[1] in ("messages", "chat/completions")]
        assert len(got) == 1 and got[0][0] == service, [s[:2] for s in seen]
        spoken = json.loads(next(s for s in seen if s[1] == "audio/speech")[3])
        return got[0][2], json.loads(got[0][3]), spoken
    try:
        assert os.path.exists(os.path.join(state, "adopted")), "still in its setup"
        print("ok   set up without Home Assistant")
        h, b, s = request("Alexa, what is two plus two?", "claude")
        assert b["model"] == "claude-haiku-5-5" and h["x-api-key"] == "K-claude" and h["anthropic-version"] == "2026-10-21", (h, b)
        assert b["output_config"] == {"effort": "low"} and b["messages"][-1] == {"role": "user", "content": "Alexa, what is two plus two?"}, b
        assert s["input"] == 'It is "4". Easy.' and s["voice"] == "nova" and s["response_format"] == "pcm", s
        stt = seen[0]; wav = stt[3][stt[3].index(b"RIFF"):]
        assert stt[2]["Authorization"] == "Bearer K-stt" and wav[8:12] == b"WAVE" and int.from_bytes(wav[24:28], "little") == 16000
        assert 1.0 < int.from_bytes(wav[40:44], "little") / 32000 < 6, "the end of the request was not heard"
        assert SPEECH in open(play, "rb").read(), "the reply is not intact"
        print("ok   no name: Haiku, its key and headers, the reply spoken intact")
        _, b, _ = request("Smart, why is the sky blue?", "claude")
        assert b["model"] == "claude-sonnet-5-6" and b["messages"][-1]["content"] == "why is the sky blue?", b
        assert [m["role"] for m in b["messages"]] == ["user", "assistant", "user"], b
        print("ok   'smart': Sonnet, the name taken off, the last question sent along")
        _, b, _ = request("smartphones are what?", "claude")
        assert b["model"] == "claude-haiku-5-5", b
        _, b, _ = request("Alexa, think hard: is seven prime", "claude")
        assert b["model"] == "claude-sonnet-5-6" and b["messages"][-1]["content"] == "is seven prime", b
        print("ok   'smartphones' is no name; a name of two words is")
        h, b, s = request("Hey Paul, tell me a joke.", "gemini")
        assert h["Authorization"] == "Bearer K-gemini" and "x-api-key" not in h and b["messages"][0]["role"] == "system" and b["messages"][-1]["content"] == "tell me a joke.", (h, b)
        assert s["input"] == "Gemini here.", s
        print("ok   'Paul': Gemini, with its own key only")
        _, _, s = request("local what's up", "broken")
        assert s["input"] == "Sorry, I can't reach the workstation right now.", s
        print("ok   an AI that is off: said aloud")

        seen.clear(); said[0] = "a question"; delay[0] = 2; proc.send_signal(signal.SIGUSR1)
        until(lambda: "messages" in paths(), "the question", 14)
        proc.send_signal(signal.SIGUSR2); time.sleep(2.6); delay[0] = 0
        assert "audio/speech" not in paths(), paths()
        print("ok   the button while it thinks: nothing is said")

        long_speech[0] = True; seen.clear(); open(play, "wb").close(); proc.send_signal(signal.SIGUSR1)
        until(lambda: os.path.getsize(play) > 20000, "a long reply", 14); long_speech[0] = False; seen.clear()
        said[0] = "Paul again"; proc.send_signal(signal.SIGUSR1)
        until(lambda: any(s[0] == "gemini" for s in seen), "the request that cut the reply", 14)
        until(lambda: "audio/speech" in paths(), "its answer"); time.sleep(0.8)
        print("ok   the wake word during a reply: cut, and the next question answered")

        proc.terminate(); proc.wait(5); talk(False); proc = run()
        seen.clear(); proc.send_signal(signal.SIGUSR1); time.sleep(8)
        assert not seen, paths()
        print("ok   nobody speaks: nothing is uploaded")
        text = open(log).read()
        assert not any(k in text for k in ("K-stt", "K-tts", "K-claude", "K-gemini")), "a key in the log"
        print("ok   no key in the log\nPASS")
    except BaseException:
        print("".join(open(log).readlines()[-40:]), file=sys.stderr); raise
    finally:
        proc.kill()


main()
