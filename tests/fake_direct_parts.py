#!/usr/bin/env python3
"""The parts of an answer in direct mode, on build/hassmic-host against stand-ins of the services: where the seconds of the wait for the first word go
(direct_usage.c), and what becomes of an answer that the wake word cut when nobody says anything after it (proto_direct.c, direct_reply.c).
Each scene has an Echo of its own, and they run at the same time: `fake_direct_parts.py [scene ...]`."""
import json, os, re, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_direct_faults import SPEECH, Echo, play, text, use


def give(h, pcm):
    try: h.send_response(200); h.send_header("Content-Length", str(len(pcm))); h.end_headers(); h.wfile.write(pcm)
    except OSError: pass


def seconds(port):
    """The words take 0.4 s, the AI a second and the voice 0.6 s: each is known by itself, with the service that it was"""
    script = []; echo = Echo(port, lambda service, j: (time.sleep(1), script.pop(0) if script else text("Fine."))[1]); echo.hear = lambda: time.sleep(0.4); echo.voice = lambda h: (time.sleep(0.6), give(h, SPEECH))
    month = lambda: (time.sleep(1.5), echo.page()["month"])[1]; parts = lambda m: {(x["part"], x.get("by", "")): x["usual_ms"] for x in m["wait_parts"]}
    whole = ("end_of_request_pause", ""), ("speech_to_text", "home"), ("ai_first_sentence", "Haiku"), ("voice_first_sound", "home")
    try:
        assert month()["wait_parts"] == [], month()
        echo.ask("Zanzibar?"); m = month(); p = parts(m); pause, words, ai, voice = (p[k] for k in whole)
        assert set(p) == {*whole, ("upload_of_recording", "home"), ("speaker_start", "")} and [x["part"] for x in m["wait_parts"]][1] == "upload_of_recording", m["wait_parts"]
        assert 400 <= words < 1000 and 1000 <= ai < 1700 and 600 <= voice < 1300 and 0 <= pause < 1500 and 0 < p["upload_of_recording", "home"] <= words and p["speaker_start", ""] < 500, p
        assert abs(pause + words + ai + voice - m["last"][0]) <= 30 and all(x["times"] == 1 for x in m["wait_parts"]), (p, m["last"])
        yield f"a question: the pause {pause} ms, its words {words}, the AI's first sentence {ai} and the voice's first sound {voice} are the whole wait of {m['last'][0]} ms"
        up = re.findall(r"direct: /audio/transcriptions: the upload of (\d+) kB took (\d+) ms", echo.log()); assert up and all(20 < int(kb) < 400 for kb, _ in up), echo.log()[-2000:]
        yield f"the upload of the recording is logged by itself ({up[-1][0]} kB in {up[-1][1]} ms here, where the service is this computer)"
        script[:] = [use("speaker_state"), text("Fine.")]; asked, _ = echo.ask("Why are you slow?"); told = json.loads(asked[1]["messages"][-1]["content"][0]["content"])["this_month"]
        assert {"part": "ai_first_sentence", "by": "Haiku", "usual_ms": ai, "times": 1} in told["wait_parts"] and len(told["wait_parts"]) == 6, told
        yield "an AI that is asked why the Echo is slow gets the parts"
        kept = open(echo.f("direct-usage")).read(); assert "zanzibar" not in kept.lower() and "http" not in kept and kept.count("\ntook ") == 6, kept
        m = month(); echo.again(); assert month()["wait_parts"] == m["wait_parts"] and m["wait_parts"][2]["times"] == 2, (m, month())
        yield "kept over a restart, as numbers and the services' names"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__": play([seconds], 26980)
