#!/usr/bin/env python3
"""catalog.json is the only place that names a model, or has a service's address: none of them is in src/ or web/ outside a comment.
(Voices are not looked for: "echo" and "sage" are words as well.)  And what it says of a service is whole."""
import json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
# A string is kept, a comment goes: https:// in a string begins none
CODE = re.compile(r'''("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|`(?:\\.|[^`\\])*`)|/\*.*?\*/|<!--.*?-->|(?<!:)//[^\n]*''', re.S)
def bare(text): return CODE.sub(lambda m: m[1] or re.sub(r"[^\n]", "", m[0]), text)


FACTS = {"name": str, "title": str, "names": str, "api": str, "url": str, "keys": str, "list": str, "note": str, "free": bool, "effort": str, "more": bool}
JOB, NAMES = {"model", "models", "voice", "voices"}, {"names", "names_most", "names_bytes"}
def whole(services):
    """What the page and the Echo count on (docs/add-a-service.md)"""
    for id, s in services.items():
        assert re.fullmatch(r"[a-z]{1,19}", id) and s.get("name"), id
        jobs = {k for k, v in s.items() if isinstance(v, dict)}; assert jobs and jobs <= {"think", "listen", "speak", "live"}, (id, jobs)
        for k in s.keys() - jobs: assert type(s[k]) is FACTS.get(k), f"{id}: what is {k}?"
        for j in jobs: assert not s[j].get("voices") or s[j].get("voice", s[j]["voices"][0]) in s[j]["voices"], f"{id}: its usual voice is not one of its voices"
        for j in jobs: assert s[j].keys() <= JOB | (NAMES if j == "listen" else set()), f"{id}: what is {s[j].keys() - JOB}?"
        told = s.get("listen", {}); assert not told.keys() & NAMES or (type(told.get("names")) is str and all(type(told.get(k, 1)) is int and told.get(k, 1) > 0 for k in NAMES - {"names"}) and "names_most" in told), f"{id}: how it is told names"
        if id == "other": continue
        assert all(s.get(k, "").startswith("https://") for k in ("url", "keys", "list")) and not s["url"].endswith("/"), f"{id}: an address and its links"
        if "think" in jobs: assert s.get("api") in ("openai", "anthropic") and s.get("title") and "names" in s, f"{id}: what a new AI of it is called"
        assert s.get("effort", "low") in ("none", "minimal", "low", "medium", "high"), id
        assert ("live" in jobs) == os.path.exists(f"{ROOT}/src/hassmic/live_{id}.c"), f"{id}: live is what src/hassmic/live_{id}.c does"
    assert len([s for s in services.values() if not s.get("more")]) <= 4, "a few to begin with: the others are \"more\""


def main():
    assert bare('a = "https://x-1"; // y-1\n/* z-1\n*/ b') == 'a = "https://x-1"; \n\n b'
    services = json.load(open(f"{ROOT}/catalog.json", encoding="utf-8"))["services"]; whole(services)
    jobs = [j for s in services.values() for j in s.values() if isinstance(j, dict)]
    names = sorted({n for j in jobs for n in [j["model"], *j.get("models", [])]} | {s["url"] for s in services.values() if "url" in s}); assert len(names) > 5, names
    found = []
    for top in ("src/hassmic", "web"):
        for folder, _, files in os.walk(f"{ROOT}/{top}"):
            for f in files:
                if not f.endswith((".c", ".h", ".js", ".html")): continue
                path = os.path.join(folder, f)
                for i, line in enumerate(bare(open(path, encoding="utf-8").read()).split("\n"), 1): found += [f"{os.path.relpath(path, ROOT)}:{i}: {n}" for n in names if n in line]
    if found: sys.exit("a model or an address is named in the code: only catalog.json does that\n" + "\n".join(found))
    print(f"catalog: none of its {len(names)} models and addresses is named in the code")


if __name__ == "__main__": main()
