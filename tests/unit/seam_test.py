#!/usr/bin/env python3
"""tools/seam.py on a few files made up here: what counts as a call, what is said when something changes, and that two of
its lists only get shorter."""
import contextlib
import importlib.util
import io
import os
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("seam", os.path.join(ROOT, "tools", "seam.py"))
seam = importlib.util.module_from_spec(spec)
spec.loader.exec_module(seam)

BODY = {
    # (a member and an argument called as a function of ours is: no use of it)
    "core.h": "void core_say(const char *s);\nint core_mute(int on);\nstruct core_way { int (*tidy)(int n); int idle; };\nvoid core_way(int tidy);\n",
    "main.c": '#include "core.h"\n#include "direct.h"\nvoid core_say(const char *s) { (void)s; }\nint core_mute(int on)\n{\n    return on;\n}\n'
              "int main(void)\n{\n    direct_start();\n}\n",
    "direct.h": "void direct_start(void);\nint tidy(int n);\n",
    "proto_direct.c": '#include "core.h"\n#include "direct.h"\n#include "direct_a.h"\nstatic void idle(void);\n'
                      'void direct_start(void) { core_say("core_mute()"); a_begin(idle); }\nstatic void idle(void) { }\nint tidy(int n) { return n; }\n',
    "direct_a.h": "void a_begin(void (*f)(void));\nstatic inline int a_two(void) { return 2; }\n",
    "direct_a.c": '#include "direct_a.h"\nvoid a_begin(void (*f)(void)) { f(); /* tidy(1) */ }\n',
    # no header of theirs: its core_say is a variable.  And a struct may be called as a function is
    "direct_b.c": '#include "direct_a.h"\nstruct a_begin { int n; };\nint b(void (*core_say)(int)) { core_say(a_two()); return 0; }\n',
}


def run(files, *argv):
    """(exit code, what it says) with FILES as src/hassmic"""
    for name, text in files.items():
        with open(os.path.join(seam.ROOT, "src", "hassmic", name), "w", encoding="utf-8") as fh:
            fh.write(text)
    said = io.StringIO()
    with contextlib.redirect_stdout(said):
        code = seam.main(list(argv))
    return code, said.getvalue()


def listed():
    with open(os.path.join(seam.ROOT, "docs", "seam.txt"), encoding="utf-8") as fh:
        return [line for line in fh.read().split("\n") if line and line[0] not in "#["]


with tempfile.TemporaryDirectory() as seam.ROOT:
    os.makedirs(os.path.join(seam.ROOT, "src", "hassmic"))
    os.makedirs(os.path.join(seam.ROOT, "docs"))
    code, said = run(BODY)
    assert code == 1 and "is missing" in said, said
    assert run(BODY, "--write")[0] == 0 and run(BODY)[0] == 0
    assert listed() == ["proto_direct.c", "main.c core_say", "main.c direct_start"], listed()

    # a new call: said, and taken over by --write
    more = {"proto_direct.c": BODY["proto_direct.c"] + "int quiet(void) { return core_mute(1); }\n"}
    code, said = run(more)
    assert code == 1 and "proto_direct.c calls their core_mute() in main.c" in said and "tools/seam.py --write" in said, said
    assert run(more, "--write")[0] == 0 and run(more)[0] == 0
    code, said = run({"proto_direct.c": more["proto_direct.c"] + "void tells(void) { core_tell(); }\n", "core.h": BODY["core.h"] + "typedef void core_fn(void);\ncore_fn core_hush, core_tell;\n",
                      "main.c": BODY["main.c"] + "void core_tell(void) { }\nvoid core_hush(void) { }\n"})
    assert code == 1 and "proto_direct.c calls their core_tell() in main.c" in said and "core_hush" not in said, said
    code, said = run({f: BODY[f] for f in ("proto_direct.c", "core.h", "main.c")})
    assert code == 1 and "ours no longer call their core_mute()" in said, said
    assert run({}, "--write")[0] == 0

    # one more that calls main.c, and a cycle: --write takes neither
    also = {"direct_a.c": '#include "core.h"\n#include "direct.h"\n' + BODY["direct_a.c"] + "void a_end(void) { core_mute(tidy(1)); }\n"}
    for argv in ([], ["--write"], []):
        code, said = run(also, *argv)
        assert code == 1 and "direct_a.c now calls main.c: core_mute" in said, said
        assert "direct_a.c is now one of" in said and "proto_direct.c (tidy)" in said and "proto_direct.c is now one of" in said, said
    # by hand they are in, also from the two sides of a merge; and gone they are to be taken out
    path = os.path.join(seam.ROOT, "docs", "seam.txt")
    with open(path, encoding="utf-8") as fh:
        text = fh.read()
    text = text.replace(f"[{seam.CYCLE}]\n", f"[{seam.CYCLE}]\n<<<<<<< ours\ndirect_a.c\n=======\nproto_direct.c\n>>>>>>> theirs\n").replace(f"[{seam.MAIN}]\n", f"[{seam.MAIN}]\ndirect_a.c\n")
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(text)
    assert run(also, "--write")[0] == 0 and run(also)[0] == 0 and listed()[:4] == ["direct_a.c", "proto_direct.c"] * 2, listed()
    code, said = run({"direct_a.c": BODY["direct_a.c"]})
    assert code == 1 and "direct_a.c is out of the cycle" in said and "direct_a.c no longer calls main.c" in said, said
    assert run({}, "--write")[0] == 0 and run({})[0] == 0 and listed()[0] == "proto_direct.c", listed()
print("ok   tools/seam.py: calls, changes, and lists that only get shorter")
