#!/usr/bin/env python3
"""Where Echo Direct's files and echo-dot-assist's meet: docs/seam.txt, made from the C code and held to it (stdlib only).

  tools/seam.py            docs/seam.txt says what is in src/hassmic; if not, what changed (make unit-seam, CI)
  tools/seam.py --write    renews it
  tools/seam.py --show     how many of our files each one calls and is called by

Two of its lists may only get shorter: our files that all reach each other (a cycle: none of them can be built or tested
without the rest), and our files that call main.c.  --write takes names out of them and adds none: a new one is added by
hand, with the reason in the commit.

It does not compile the code but reads its layout: a function begins at the start of a line, and a file uses one when it
writes its name and includes a header that has it, written with its bracket.  Not seen, on purpose: a service behind its contract (the ways that
ai.c, speech.c and live.c list), variables, and what a macro of a header calls (json_each)."""
import collections
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# The files that we added to src/hassmic (git diff --diff-filter=A --name-only upstream/main -- src/hassmic)
OURS = re.compile(r"(proto_direct|direct(_\w+)?|ai(_\w+)?|live(_\w+)?|speech(_\w+)?|ical|trust|monocond)\.[ch]$")

HEAD = """\
# Where Echo Direct's files and echo-dot-assist's meet (docs/architecture.md, "Rules").  Made by tools/seam.py --write
# and checked by make unit-seam and CI: a change of this file is a change of what we depend on.
"""
CYCLE, MAIN, DOWN, UP = PARTS = (
    "our files that all reach each other: may only get shorter",
    "our files that call main.c: may only get shorter",
    "their functions that ours call",
    "our functions that theirs call",
)

QUOTED = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", re.S)
INCLUDE = re.compile(r"^#\s*include\s*\"([^\"]+)\"", re.M)
# at the start of a line: its words, its name, what it takes; then { where it is, or ; where it is only named
FUNCTION = re.compile(r"^(?!typedef\b|else\b|return\b)([A-Za-z_][\w \t*]*?[ \t*])(\w+)[ \t]*\((?:[^(){};]|\([^(){};]*\))*\)"
                      r"\s*(?:__attribute__\s*\(\(.*?\)\)\s*)?([{;,])", re.M)
NAME = re.compile(r"(?<![\w.])(?<!->)(?<!struct )([A-Za-z_]\w*)\b")
BEFORE_BRACKET = re.compile(NAME.pattern + r"[ \t]*\(")       # in a header: a function, not a member or an argument of that name
BY_TYPE = re.compile(r"^\w+_fn ([\w, ]+);", re.M)             # and those that a type declares: tool_fn a, b;


def read(src):
    """{function that other files can call: its file}, {file: the functions of other files that it uses}"""
    where, own, named, names, includes = {}, {}, {}, {}, {}
    for f in sorted(os.listdir(src)):
        if not f.endswith((".c", ".h")):
            continue
        with open(os.path.join(src, f), encoding="utf-8", errors="replace") as fh:
            text = fh.read()
        includes[f] = set(INCLUDE.findall(text))
        text = QUOTED.sub(lambda m: " " if m.group()[0] == "/" else '""', text)
        found = [(m.group(2), "static" in m.group(1).split(), m.group(3) == "{") for m in FUNCTION.finditer(text)]
        own[f] = {n for n, _, here in found if here}
        named[f] = set(BEFORE_BRACKET.findall(text)) | set(NAME.findall(" ".join(BY_TYPE.findall(text)))) if f.endswith(".h") else {n for n, _, _ in found}
        names[f] = set(NAME.findall(FUNCTION.sub(lambda m: m.group(3), text)))
        for n, static, here in found:
            if here and (not static or f.endswith(".h")):
                where.setdefault(n, f)
    uses = {}
    for f in names:             # only what F or a header that it includes names: a variable called as a function elsewhere is none
        seen, todo = set(), [f]
        while todo:
            h = todo.pop()
            if h in names and h not in seen:
                seen.add(h)
                todo += includes[h]
        uses[f] = {n for h in seen for n in named[h] & names[f] if n in where and n not in own[f]}
    return where, uses


def module(f):
    """a header belongs to its .c"""
    return f[:-2]


def graph(where, uses):
    """{our module: {our module that it calls: the functions}}"""
    g = {module(f): collections.defaultdict(set) for f in filter(OURS.match, uses)}
    for f in filter(OURS.match, uses):
        for n in uses[f]:
            if OURS.match(where[n]) and module(where[n]) != module(f):
                g[module(f)][module(where[n])].add(n)
    return g


def reach(g, start):
    seen, todo = set(), [start]
    while todo:
        for to in g[todo.pop()]:
            if to not in seen:
                seen.add(to)
                todo.append(to)
    return seen


def measure(src):
    """{part of docs/seam.txt: {its line: who does it}}, and the graph of our modules"""
    where, uses = read(src)
    g, parts = graph(where, uses), {p: collections.defaultdict(set) for p in PARTS}
    for m in g:
        for to in list(g[m]):
            if m in reach(g, to):
                parts[CYCLE][m + ".c"].add(f"{to}.c ({', '.join(sorted(g[m][to]))})")
    for f in uses:
        for n in uses[f]:
            to = where[n]
            if OURS.match(f) and not OURS.match(to):
                parts[DOWN][f"{to} {n}"].add(f)
                if to == "main.c":
                    parts[MAIN][f].add(n)
            elif OURS.match(to) and not OURS.match(f):
                parts[UP][f"{f} {n}"].add(to)
    return parts, g


def load(path):
    """{part: its lines}; the marks of a merge that conflicted are passed over, so that --write mends one"""
    parts, part = {p: set() for p in PARTS}, None
    with open(path, encoding="utf-8") as fh:
        for line in fh.read().split("\n"):
            if line.startswith("[") and line[1:-1] in parts:
                part = line[1:-1]
            elif part and line and not line.startswith(("<<<<", "====", ">>>>", "||||")):
                parts[part].add(line)
    return parts


def dump(parts):
    return HEAD + "".join(f"\n[{p}]\n" + "".join(f"{line}\n" for line in sorted(parts[p])) for p in PARTS)


def check(now, was):
    """what is not as WAS says, for somebody who has never seen this file"""
    out, by_hand = [], []
    for p, who in now.items():
        for line in sorted(set(who) - was[p]):
            by = ", ".join(sorted(who[line]))
            if p == CYCLE:
                by_hand.append(f"  {line} is now one of our files that cannot do without each other: it calls {by},\n"
                               "      and they reach it again. Mostly a small helper lies in the wrong file: give it one of its own")
            elif p == MAIN:
                by_hand.append(f"  {line} now calls main.c: {by}.\n"
                               "      If one of the files that do so already can make the call, let it")
            elif p == DOWN:
                out.append(f"  new:  {by} calls their {line.split()[1]}() in {line.split()[0]}")
            else:
                out.append(f"  new:  their {line.split()[0]} calls our {line.split()[1]}() in {by}")
        for line in sorted(was[p] - set(who)):
            out.append({CYCLE: f"  good: {line} is out of the cycle of our files",
                        MAIN: f"  good: {line} no longer calls main.c",
                        DOWN: f"  gone: ours no longer call their {line.split()[-1]}() in {line.split()[0]}",
                        UP: f"  gone: their {line.split()[0]} no longer calls our {line.split()[-1]}()"}[p])
    return out, by_hand


def main(argv):
    path = os.path.join(ROOT, "docs", "seam.txt")
    now, g = measure(os.path.join(ROOT, "src", "hassmic"))
    if argv == ["--show"]:
        by = collections.Counter(to for m in g for to in g[m])
        for m in sorted(g, key=lambda m: (-by[m], m)):
            if by[m] or g[m]:
                print(f"{m + '.c':22} is called by {by[m]:2} of our files, calls {len(g[m]):2}")
        return 0
    if argv not in ([], ["--write"]):
        print(__doc__)
        return 2
    first = not os.path.exists(path)
    was = {p: set(now[p]) for p in PARTS} if first else load(path)
    out, by_hand = check(now, was)
    if argv:
        for p in (CYCLE, MAIN):
            now[p] = set(now[p]) & was[p]
        with open(path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(dump(now))
        out = []
    elif first:
        print("docs/seam.txt is missing: python3 tools/seam.py --write")
        return 1
    if out:
        print("What our code and echo-dot-assist's call of each other has changed (src/hassmic):\n" + "\n".join(out))
        print("If that is meant, renew the list and commit it too:  python3 tools/seam.py --write")
    if by_hand:
        print("These lists may only get shorter:\n" + "\n".join(by_hand))
        print("If it has to be, add the name to docs/seam.txt by hand and say why in the commit.")
    if not out and not by_hand:
        print("ok   docs/seam.txt: " + ", ".join(f"{len(now[p])} {p.split(':')[0]}" for p in PARTS))
    return 1 if out or by_hand else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
