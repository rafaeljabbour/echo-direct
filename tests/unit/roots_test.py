"""tools/cacert.py: what it says when Mozilla's list differs from ours, what it writes, and what it does not take."""
import contextlib, hashlib, importlib.util, io, pathlib, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("cacert", ROOT / "tools/cacert.py"); cacert = importlib.util.module_from_spec(spec); spec.loader.exec_module(cacert)
text = (ROOT / "src/third_party/cacert.pem").read_text(encoding="utf-8")
d = pathlib.Path(tempfile.mkdtemp()); ours, theirs, report = d / "ours.pem", d / "new.pem", d / "report.md"


def put(new, sum=None):
    theirs.write_bytes(new.encode()); (d / "new.pem.sha256").write_text(f"{sum or hashlib.sha256(new.encode()).hexdigest()}  cacert.pem\n")


def run(*args):
    with contextlib.redirect_stdout(io.StringIO()): return cacert.main(["--from", theirs.as_uri(), "--report", str(report), *args], path=str(ours))


def refused():
    try: run("--write")
    except SystemExit: return ours.read_text(encoding="utf-8") == text
    return False


gone = cacert.ROOT.search(text); less = text.replace(gone[0], "")
ours.write_text(text, encoding="utf-8", newline="\n"); put(text)
assert run() == 0 and report.read_text() == "", "the same list: nothing to do"
put(less); assert run() == 3 and f"- dropped: {gone[1]}" in report.read_text(encoding="utf-8"), "a root that Mozilla dropped is named"
put(less, sum="0" * 64); assert refused(), "a file that is not the one its .sha256 names"
put("<html>later</html>"); assert refused(), "no list at all"
put(text.replace(gone[0], gone[0].replace("\n=", "\n-", 1))); assert refused(), "a certificate that cannot be read is not left out silently"
put(less); assert run("--write") == 0 and ours.read_text(encoding="utf-8") == less, "taken as it is"
put(text); assert run() == 3 and f"- new: {gone[1]}" in report.read_text(encoding="utf-8"), "a new root is named"
print("cacert tool: ok")
