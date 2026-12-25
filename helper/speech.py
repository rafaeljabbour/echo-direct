#!/usr/bin/env python3
"""Speech on a computer of your own: turns the Echo's audio into words (Parakeet) and answers into sound (Piper).

Speaks the part of OpenAI's audio API that Echo Direct uses, so the Echo only needs its address (docs/helper.md):
    POST /v1/audio/transcriptions   a WAV file in a form    -> {"text": "..."}
    POST /v1/audio/speech           {"input", "voice"}      -> 24 kHz, 16 bit, mono samples, sentence by sentence
Nothing is written to disk, and the log has no words in it.
    speech.py MODELS [PORT]         the folder helper/install.sh fills
"""
import email.parser, email.policy, io, json, sys, threading, time, wave
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import numpy as np
import onnx_asr
import onnxruntime
import soxr
from piper_tts import PiperVoice

BODY_MAX = 8 << 20          # four minutes of what the Echo sends, which stops at 15 seconds
RATE = 24000                # what OpenAI's "pcm" is
onnxruntime.disable_telemetry_events()
models = Path(sys.argv[1])
hearing = onnx_asr.load_model("nemo-parakeet-tdt-0.6b-v3", models / "parakeet", quantization="int8")
voices = {p.stem: PiperVoice.load(p) for p in sorted((models / "voices").glob("*.onnx"))}
one = threading.Lock()      # one at a time: a second Echo waits less than two sharing the processor would


def samples_of(body, kind):
    """the form's file as numbers from -1 to 1, and their rate"""
    form = email.parser.BytesParser(policy=email.policy.HTTP).parsebytes(b"Content-Type: " + kind.encode() + b"\r\n\r\n" + body)
    for part in form.iter_parts():
        if part.get_param("name", header="content-disposition") == "file":
            with wave.open(io.BytesIO(part.get_payload(decode=True))) as w:
                if w.getsampwidth() != 2: raise ValueError("only 16 bit WAV files")
                pcm = np.frombuffer(w.readframes(w.getnframes()), "<i2").astype(np.float32) / 32768
                return pcm.reshape(-1, w.getnchannels()).mean(axis=1), w.getframerate()
    raise ValueError("no file in the form")


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    timeout = 30

    def log_message(self, *a): pass

    def answer(self, status, what):
        body = json.dumps(what).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        if status >= 400: self.close_connection = True; self.send_header("Connection", "close")
        self.end_headers(); self.wfile.write(body)

    def refuse(self, status, why): self.answer(status, {"error": {"message": why}})

    def do_GET(self):
        if self.path == "/v1/models": self.answer(200, {"data": [{"id": "parakeet"}, {"id": "piper"}], "voices": list(voices)})
        else: self.refuse(404, "nothing here")

    def do_POST(self):
        todo = {"/v1/audio/transcriptions": self.hear, "/v1/audio/speech": self.speak}.get(self.path)
        length = self.headers.get("Content-Length", "")
        if not todo: return self.refuse(404, "nothing here")
        if not length.isdigit() or int(length) > BODY_MAX: return self.refuse(413, "too long")
        todo(self.rfile.read(int(length)))

    def hear(self, body):
        try: pcm, rate = samples_of(body, self.headers.get("Content-Type", ""))
        except (ValueError, EOFError, wave.Error) as e: return self.refuse(400, str(e) or "not a WAV file")
        start = time.monotonic()
        with one: text = hearing.recognize(pcm, sample_rate=rate) if len(pcm) else ""
        print(f"heard {len(pcm) / rate:.1f} s in {time.monotonic() - start:.2f} s", flush=True)
        self.answer(200, {"text": text})

    def speak(self, body):
        try: ask = json.loads(body); text = str(ask["input"]); voice = voices.get(ask.get("voice")) or next(iter(voices.values()))
        except (ValueError, KeyError, TypeError, AttributeError): return self.refuse(400, "not understood")
        except StopIteration: return self.refuse(404, "no voice is installed")
        start, first, sent = time.monotonic(), 0, 0
        self.send_response(200)
        self.send_header("Content-Type", "audio/pcm"); self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        sentences = voice.synthesize(text)
        while True:
            with one: piece = next(sentences, None)
            if piece is None: break
            sound = soxr.resample(piece.audio_float_array, piece.sample_rate, RATE)
            data = (np.clip(np.append(sound, np.zeros(RATE // 6)), -1, 1) * 32767).astype("<i2").tobytes()
            first = first or time.monotonic() - start; sent += len(data)
            self.wfile.write(b"%x\r\n%s\r\n" % (len(data), data))
        self.wfile.write(b"0\r\n\r\n")
        print(f"spoke {sent / 2 / RATE:.1f} s, the first after {first:.2f} s", flush=True)


if __name__ == "__main__":
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 8790
    print(f"port {port}, voices: {', '.join(voices) or 'none'}", flush=True)
    ThreadingHTTPServer(("", port), Handler).serve_forever()
