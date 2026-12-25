#!/usr/bin/env python3
"""helper/speech.py's side of OpenAI's audio API, with stand-ins for the models: what it takes, answers and refuses."""
import http.client, importlib.util, io, json, os, pathlib, sys, tempfile, threading, types, urllib.error, urllib.request, wave
import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]; heard = []
class Hearing:
    def recognize(self, pcm, sample_rate): heard.append((len(pcm), sample_rate, float(abs(pcm).max()))); return "why is the sky blue"
class Voice:
    @staticmethod
    def load(path): v = Voice(); v.level = 0.25 if path.stem == "a" else 0.5; return v
    def synthesize(self, text):
        for _ in text.split("."): yield types.SimpleNamespace(audio_float_array=np.full(2205, self.level, np.float32), sample_rate=22050)
def stand_in(name, **has): sys.modules[name] = types.SimpleNamespace(**has)
stand_in("onnx_asr", load_model=lambda *a, **k: Hearing()); stand_in("piper_tts", PiperVoice=Voice); told = []
stand_in("onnxruntime", disable_telemetry_events=lambda: told.append(1)); stand_in("soxr", resample=lambda x, a, b: np.resize(x, len(x) * b // a))

with tempfile.TemporaryDirectory() as d:
    os.mkdir(f"{d}/voices"); [open(f"{d}/voices/{n}.onnx", "w").close() for n in "ab"]
    sys.argv = ["speech.py", d]
    spec = importlib.util.spec_from_file_location("speech", ROOT / "helper/speech.py"); speech = importlib.util.module_from_spec(spec); spec.loader.exec_module(speech)
assert told, "the library's telemetry is on"
server = speech.ThreadingHTTPServer(("127.0.0.1", 0), speech.Handler); threading.Thread(target=server.serve_forever, daemon=True).start()

def post(path, body, kind="application/json"):
    try: r = urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{server.server_port}/v1{path}", body, {"Content-Type": kind}), timeout=10); return r.status, r.read()
    except urllib.error.HTTPError as e: return e.code, e.read()
def form(data): return b'--x\r\nContent-Disposition: form-data; name="model"\r\n\r\nm\r\n--x\r\nContent-Disposition: form-data; name="file"; filename="r.wav"\r\nContent-Type: audio/wav\r\n\r\n' + data + b"\r\n--x--\r\n"
f = io.BytesIO()
with wave.open(f, "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000); w.writeframes(b"\x0d\x0a\x00\x40" * 8000)
FORM = "multipart/form-data; boundary=x"
st, out = post("/audio/transcriptions", form(f.getvalue()), FORM)
assert st == 200 and json.loads(out) == {"text": "why is the sky blue"} and heard == [(16000, 16000, 0.5)], (st, out, heard)
for bad in (form(b"no wav"), b"junk", b""): st, out = post("/audio/transcriptions", bad, FORM); assert st == 400 and json.loads(out)["error"]["message"], (bad, st, out)
st, one = post("/audio/speech", b'{"input": "Hi", "voice": "a"}'); st2, two = post("/audio/speech", b'{"input": "Hi. You", "voice": "b"}')
assert st == st2 == 200 and len(one) == (2400 + 4000) * 2 and len(two) == 2 * len(one) and np.frombuffer(one, "<i2")[0] == 8191 and np.frombuffer(two, "<i2")[0] == 16383, (len(one), len(two))
assert post("/audio/speech", b'{"input": "Hi", "voice": "alloy"}')[1] == one, "a voice it does not have: the first one"
for bad in (b"{}", b"[]", b"x"): assert post("/audio/speech", bad)[0] == 400, bad
assert post("/other", b"")[0] == 404
c = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=10); c.putrequest("POST", "/v1/audio/speech"); c.putheader("Content-Length", str((8 << 20) + 1)); c.endheaders()
assert c.getresponse().status == 413, "too much: refused before it is read"
print("helper speech: PASS")
