#!/usr/bin/env python3
"""catalog.json is the only place that names a model: none of its names is in src/ or web/ outside a comment.  (Voices are not looked
for: "echo" and "sage" are words as well.)"""
import json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
# A string is kept, a comment goes: https:// in a string begins none
CODE = re.compile(r'''("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|`(?:\\.|[^`\\])*`)|/\*.*?\*/|<!--.*?-->|(?<!:)//[^\n]*''', re.S)
def bare(text): return CODE.sub(lambda m: m[1] or re.sub(r"[^\n]", "", m[0]), text)


def main():
    assert bare('a = "https://x-1"; // y-1\n/* z-1\n*/ b') == 'a = "https://x-1"; \n\n b'
    jobs = [j for s in json.load(open(f"{ROOT}/catalog.json", encoding="utf-8"))["services"].values() for j in s.values()]
    names = sorted({n for j in jobs for n in [j["model"], *j.get("models", [])]}); assert len(names) > 5, names
    found = []
    for top in ("src/hassmic", "web"):
        for folder, _, files in os.walk(f"{ROOT}/{top}"):
            for f in files:
                if not f.endswith((".c", ".h", ".js", ".html")): continue
                path = os.path.join(folder, f)
                for i, line in enumerate(bare(open(path, encoding="utf-8").read()).split("\n"), 1): found += [f"{os.path.relpath(path, ROOT)}:{i}: {n}" for n in names if n in line]
    if found: sys.exit("a model is named in the code: only catalog.json does that\n" + "\n".join(found))
    print(f"catalog: none of its {len(names)} models is named in the code")


if __name__ == "__main__": main()
