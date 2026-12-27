#!/usr/bin/env python3
"""Do the names of a home help the services that hear, and do they do harm?  Each sound is asked twice: without the names, and with them as the Echo
sends them (src/hassmic/speech.c).

  1. names_measure.py make FOLDER [voices]   the sounds, by Piper (pip install piper-tts scipy numpy; its voice en_US-libritts_r-medium in PIPER_VOICE).
                                             voices: how many people say each sentence, 2 unless said
  2. names_measure.py ask FOLDER > names.csv  needs nothing but Python.  Only services with a key are asked:
       OPENAI_API_KEY  GEMINI_API_KEY  ELEVENLABS_API_KEY  GROQ_API_KEY  MISTRAL_API_KEY  TOGETHER_API_KEY
       and another model than catalog.json's with OPENAI_MODEL, GEMINI_MODEL, ...
       WHISPER=<model or folder>: faster-whisper on this computer, too (pip install faster-whisper).  It is slow: "ask FOLDER 1/4" does a quarter
  3. names_measure.py sum names*.csv         the summary of several parts; ask ends with its own

Counted, without and with the names:
  names    sentences with a name in them: how many have it right
  plain    sentences without one, many that sound like it: how many have a name that nobody said, and how many other wrong words of all
  nothing  silence, noise, and "Alexa" with nothing after it: how many came back with words
With two voices about five minutes of sound for each service, twice.  No key is printed."""
import base64, collections, concurrent.futures, csv, http.client, json, os, re, sys, threading, time, urllib.parse, uuid, wave

RATE = 16000; HERE = os.path.dirname(os.path.abspath(__file__)); env = os.environ.get
NAMES = ["shop", "blog", "echo-direct", "Claude", "Jarvis", "Nyx", "Kitchen", "Study", "Lidl", "groceries", "FIP", "Radio Paradise", "Desk", "Home Assistant"]
SAID = [("Tell shop to also update the read me.", "shop"), ("Ask shop to fix the failing test.", "shop"), ("Stop the agent in shop.", "shop"), ("Tell blog to write a post about the release.", "blog"),
        ("Ask blog to check the links.", "blog"), ("Ask echo direct to run the tests.", "echo-direct"), ("Jarvis, how tall is the Eiffel Tower?", "Jarvis"), ("Ask Nyx what the weather is like.", "Nyx"), ("Nyx, tell me a joke.", "Nyx"),
        ("Let me talk to Claude.", "Claude"), ("Put milk on the Lidl list.", "Lidl"), ("What is on my Lidl list?", "Lidl"), ("Play FIP.", "FIP"), ("Tell the study that dinner is ready.", "Study")]
PLAIN = ["Stop the music.", "Let's chat about the moon.", "Next song, please.", "Turn off the light in the hall.", "Set a timer for ten minutes.", "What is the capital of Australia?", "Skip to the next one.", "What sleeps under a rock?",
         "How do I chop an onion?", "Is there a little rain tomorrow?", "Play something by the Clash.", "Wake me up at half past six.", "What is a synonym for steady?", "How deep is the ocean?"]


def write(path, x):
    import numpy as np
    with wave.open(path, "wb") as w: w.setparams((1, 2, RATE, 0, "NONE", "")); w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
def make(folder, voices=2):
    import numpy as np
    from piper import PiperVoice, SynthesisConfig
    from scipy.signal import resample_poly
    os.makedirs(folder, exist_ok=True); v = PiperVoice.load(env("PIPER_VOICE", "en_US-libritts_r-medium.onnx")); rng = np.random.default_rng(1); rows = []
    def said(text, who): x = resample_poly(np.concatenate([c.audio_float_array for c in v.synthesize(text, SynthesisConfig(speaker_id=who))]), 320, 441).astype(np.float32); return x / np.abs(x).max() * 0.3
    def noise(n, level):                    # as a room has it: more of it below
        f = np.fft.rfft(rng.standard_normal(n)); f /= np.maximum(np.arange(len(f)), n * 60 / RATE) ** 0.7; x = np.fft.irfft(f, n); return (x / np.sqrt((x ** 2).mean()) * level).astype(np.float32)
    gap = lambda s: np.zeros(int(s * RATE), np.float32)
    def add(kind, text, name, x): f = f"{len(rows):03d}-{kind}.wav"; write(os.path.join(folder, f), x); rows.append({"file": f, "kind": kind, "text": text, "name": name})
    for who in (11, 85, 307, 500, 640, 777)[:voices]:
        for text, name in SAID + [(t, "") for t in PLAIN]:
            x = np.concatenate([gap(.3), said("Alexa.", who), gap(.3), said(text, who), gap(.4)]); loud = np.sqrt((x ** 2).mean())
            for snr in (None, 8): add("name" if name else "plain", text, name, x if snr is None else x + noise(len(x), loud * 10 ** (-snr / 20)))
        alone = np.concatenate([gap(.3), said("Alexa.", who), gap(3)])
        for level in (0, .003, .02): add("nothing", "", "", alone + noise(len(alone), level) if level else alone)
    for seconds in (1, 3, 6):
        for level in (0, .003, .02, .08): add("nothing", "", "", noise(seconds * RATE, level) if level else gap(seconds))
    hum = np.arange(4 * RATE) / RATE; add("nothing", "", "", (0.05 * np.sin(2 * np.pi * 100 * hum) + 0.03 * np.sin(2 * np.pi * 150 * hum)).astype(np.float32))
    json.dump(rows, open(os.path.join(folder, "list.json"), "w"), indent=1); print(len(rows), "sounds in", folder)


# ---------------------------------------------------------------- the services

mine = threading.local()                    # each thread's connections
def post(url, headers, body, words):
    u = urllib.parse.urlsplit(url)
    lines = mine.__dict__.setdefault("lines", {})
    for wait in (0, 0, 5, 20, 60):
        time.sleep(wait); c = lines.setdefault(u.netloc, http.client.HTTPSConnection(u.netloc, timeout=60))
        try: c.request("POST", u.path, body, headers); r = c.getresponse(); data = r.read()
        except (http.client.HTTPException, OSError): c.close(); continue
        if r.status == 429 or r.status >= 500: continue
        if r.status != 200: raise RuntimeError(f"{r.status} {data[:300]!r}")
        return words(json.loads(data))
    raise RuntimeError("it does not answer, or only says that it was asked too much")
def form(url, auth, fields, sound):
    edge = uuid.uuid4().hex; b = b"".join(f'--{edge}\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'.encode() for k, v in fields)
    b += f'--{edge}\r\nContent-Disposition: form-data; name="file"; filename="request.wav"\r\nContent-Type: audio/wav\r\n\r\n'.encode() + sound + f"\r\n--{edge}--\r\n".encode()
    return post(url, {**auth, "Content-Type": "multipart/form-data; boundary=" + edge}, b, lambda j: j["text"])
def openai_like(url, as_):                  # AS_: the field that takes the names; one for each, or "prompt" for all of them
    def hear(key, model, sound, names):
        extra = [] if not names else [("prompt", ", ".join(names))] if as_ == "prompt" else [(as_, n) for n in names]
        return form(url + "/audio/transcriptions", {"Authorization": "Bearer " + key}, [("model", model), ("response_format", "json"), *extra], sound)
    return hear
def elevenlabs(key, model, sound, names):
    return form("https://api.elevenlabs.io/v1/speech-to-text", {"xi-api-key": key}, [("model_id", model), ("tag_audio_events", "false"), *(("keyterms", n) for n in names)], sound)
def gemini(key, model, sound, names):
    j = {"contents": [{"role": "user", "parts": [{"inlineData": {"mimeType": "audio/wav", "data": base64.b64encode(sound).decode()}}]}]}
    if names: j["generationConfig"] = {"audioTranscriptionConfig": {"customVocabulary": names}}
    return post(f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent", {"x-goog-api-key": key, "Content-Type": "application/json"}, json.dumps(j),
                lambda j: "".join(p.get("text", "") for c in j.get("candidates", [])[:1] for p in c.get("content", {}).get("parts", [])))
def whisper(key, model, sound, names):
    import numpy as np
    global local
    if "local" not in globals():
        from faster_whisper import WhisperModel
        local = WhisperModel(env("WHISPER"), device="cpu", compute_type="int8", cpu_threads=2)
    return "".join(s.text for s in local.transcribe(np.frombuffer(sound[44:], "<i2").astype(np.float32) / 32768, language="en", beam_size=5, initial_prompt=", ".join(names) or None)[0])
SERVICES = {"openai": openai_like("https://api.openai.com/v1", "keywords[]"), "gemini": gemini, "elevenlabs": elevenlabs, "groq": openai_like("https://api.groq.com/openai/v1", "prompt"),
            "mistral": openai_like("https://api.mistral.ai/v1", "context_bias"), "together": openai_like("https://api.together.ai/v1", "prompt")}

# ---------------------------------------------------------------- what came of it

def words(s): return re.sub(r"[^\w ]", "", re.sub(r"[-–—]", " ", s.lower())).split()
def bare(s): return [w for i, w in enumerate(words(s)) if i or w not in ("alexa", "alexis", "alexia", "alex")]
def has(s, name): return f" {' '.join(words(name))} " in f" {' '.join(words(s))} "
def wrong(a, b):                            # words to change to make A of B
    d = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        last, d[0] = d[0], i
        for k, y in enumerate(b, 1): last, d[k] = d[k], min(d[k] + 1, d[k - 1] + 1, last + (x != y))
    return d[-1]
def ask(folder, part="1/1"):
    part, of = map(int, part.split("/")); rows = json.load(open(os.path.join(folder, "list.json")))[part - 1::of]; catalog = json.load(open(os.path.join(HERE, "../catalog.json"), encoding="utf-8"))["services"]
    todo = [(n, f, env(n.upper() + "_API_KEY"), env(n.upper() + "_MODEL") or catalog[n]["listen"]["model"]) for n, f in SERVICES.items() if env(n.upper() + "_API_KEY")]
    if env("WHISPER"): todo.append(("whisper", whisper, "", "local"))
    if not todo: sys.exit(__doc__)
    out = csv.writer(sys.stdout, lineterminator="\n"); out.writerow(HEAD); all_ = []
    for service, hear, key, model in todo:
        def one(job):
            r, names = job
            if len(failed) >= 5: return None
            try: heard = hear(key, model, open(os.path.join(folder, r["file"]), "rb").read(), names).strip()
            except Exception as e: failed.append(1); print(f"{service}: {type(e).__name__}: {str(e).replace(key or chr(0), '***')[:300]}", file=sys.stderr); return None
            return [service, model, r["file"], r["kind"], r["text"], r["name"], int(bool(names)), " ".join(heard.split())]
        failed = []
        with concurrent.futures.ThreadPoolExecutor(6 if key else 1) as pool:
            for row in pool.map(one, [(r, names) for r in rows for names in ([], NAMES)]):
                if row: out.writerow(row); sys.stdout.flush(); all_.append(row)
        if len(failed) >= 5: print(f"{service}: given up", file=sys.stderr)
    tell(all_)
HEAD = ["service", "model", "file", "kind", "said", "name", "names", "heard"]
def tell(rows):
    n = collections.Counter(); services = list(dict.fromkeys((r[0], r[1]) for r in rows))
    for service, model, _, kind, said, name, w, heard in rows:
        k = (service, model, int(w)); n[k, kind] += 1; loud = any(has(heard, x) for x in NAMES)
        if kind == "name": n[k, "right"] += has(heard, name)
        elif kind == "plain": n[k, "leak"] += loud; n[k, "off"] += wrong(bare(said), bare(heard)); n[k, "all"] += len(bare(said))
        else: n[k, "words"] += bool(bare(heard)); n[k, "loud"] += loud
    for s in services:
        for w in (0, 1):
            c = lambda what: n[(*s, w), what]
            print(f"{s[0]:22} {s[1]:24} {'with names' if w else 'without   '}  names right {c('right')}/{c('name')}   plain: a name not said {c('leak')}/{c('plain')}, words wrong {c('off')}/{c('all')}   "
                  f"nothing said: words {c('words')}/{c('nothing')}, names {c('loud')}", file=sys.stderr)


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "make": make(sys.argv[2], *map(int, sys.argv[3:4]))
    elif len(sys.argv) > 2 and sys.argv[1] == "ask": ask(*sys.argv[2:4])
    elif len(sys.argv) > 2 and sys.argv[1] == "sum": tell([r for f in sys.argv[2:] for r in csv.reader(open(f, encoding="utf-8")) if r != HEAD])
    else: sys.exit(__doc__)
