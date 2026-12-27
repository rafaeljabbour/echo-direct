#!/usr/bin/env python3
"""docs/add-a-service.md: the voice in it, which has only what a voice must have, is built from that page into an Echo, and speaks.
`add_service_test.py prepare`: its three parts to where they belong, in copies in build/example; without: the test, on build/hassmic-example."""
import json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.."); OUT = f"{ROOT}/build/example"
def write(name, text):
    os.makedirs(OUT, exist_ok=True); open(f"{OUT}/{name}", "w", encoding="utf-8").write(text)
def once(text, old, new): assert text.count(old) == 1, old; return text.replace(old, new)


def prepare():
    page = open(f"{ROOT}/docs/add-a-service.md", encoding="utf-8").read(); code, row = re.findall(r"```c\n(.*?)```", page, re.S); data, entry = [json.loads("{" + x + "}") for x in re.findall(r"```json\n(.*?)```", page, re.S)]
    catalog = json.load(open(f"{ROOT}/catalog.json", encoding="utf-8")); ours = catalog["services"]["groq"]; assert data["groq"].keys() == ours.keys(), "the page's Groq is not as in catalog.json"
    table = open(f"{ROOT}/src/hassmic/speech.c", encoding="utf-8").read()
    write("speech_example.c", code); write("speech.c", once(once(table, "speech_elevenlabs;", "speech_elevenlabs, speech_example;"), "    { NULL, speech_http_hear", row + "    { NULL, speech_http_hear"))
    catalog["services"] = {**entry, **catalog["services"]}; write("catalog.json", json.dumps(catalog))


def speaks():
    os.environ["HASSMIC"] = f"{ROOT}/build/hassmic-example"; sys.path.insert(0, f"{ROOT}/tests")
    from fake_direct_faults import Echo, SPEECH, text
    asked = []
    def brain(service, j):
        if service != "example": return text("Fine.")
        asked.append(j); return 200, SPEECH
    echo = Echo(27480, brain, HASSMIC_EXAMPLE="http://127.0.0.1:1")
    try:
        echo.stop(); echo.env["HASSMIC_EXAMPLE"] = at = echo.at("example"); echo.conf["speak"] = {"url": at, "key": "K-example"}; echo.configure(); echo.start()
        echo.begin("Hello?"); echo.until(lambda: os.path.exists(echo.f("play.raw")) and SPEECH in open(echo.f("play.raw"), "rb").read(), "its sound"); assert asked == [{"say": "Fine."}], asked
        d = echo.page(); assert d["services"]["example"]["speak"]["voice"] == "ada" == d["speak"]["now"]["voice"] and d["speak"]["tried"]["what"] == "none", d["speak"]
        echo.conf["listen"] = {"url": at}; echo.configure(); echo.idle(); echo.browser.call("POST", "/api/direct", b"test listen")
        echo.until(lambda: (t := echo.page()["listen"]["tried"]) and t["what"] != "trying" and "only speaks" in t["said"], "that it does not listen")
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()
    print("add a service: the page's example speaks, and says that it does not listen")


if __name__ == "__main__": prepare() if sys.argv[1:] == ["prepare"] else speaks()
