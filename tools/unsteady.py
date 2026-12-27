#!/usr/bin/env python3
"""Which tests failed on GitHub lately, and which of them for no fault of the commit: the ledger of unsteady tests.

    tools/unsteady.py [days, default 14] [-R owner/repo]         needs gh, logged in

A job that failed and then passed for the same commit, run again or in another run, was unsteady: "passed later".  That is
a fault to repair (DEVELOPMENT.md "Unsteady tests"), and running it again does not take it off this list: GitHub keeps what
failed first.  Read from the build workflow's jobs and the errors tests/run.py leaves on them; hunts have a table of their own.
tools/land.sh shows it when something had to run again, nightly.yml puts it into its summary."""
import argparse, collections, datetime, json, re, statistics, subprocess, sys
from concurrent.futures import ThreadPoolExecutor


def gh(path):
    r = subprocess.run(["gh", "api", path], capture_output=True, encoding="utf-8")
    if r.returncode: sys.exit(f"unsteady: gh api {path}: {r.stderr.strip()}")
    return json.loads(r.stdout)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("days", nargs="?", type=float, default=14); ap.add_argument("-R", dest="repo", help="owner/repo (default: origin's)"); a = ap.parse_args()
    url = a.repo or subprocess.run(["git", "remote", "get-url", "origin"], capture_output=True, text=True, check=True).stdout
    repo = "repos/" + re.sub(r"\.git$", "", re.sub(r".*github\.com[:/]", "", url.strip()))
    since = (datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(days=a.days)).strftime("%Y-%m-%dT%H:%M:%SZ")
    runs = []
    for page in range(1, 11):                                # (GitHub lists no more than 1000)
        some = gh(f"{repo}/actions/workflows/build.yml/runs?event=push&status=completed&created=%3E{since}&per_page=100&page={page}")["workflow_runs"]
        runs += some
        if len(some) < 100: break
    runs = [r for r in runs if r["conclusion"] in ("success", "failure")]
    with ThreadPoolExecutor(8) as ex:
        tries = [(r, k) for r in runs for k in range(1, r["run_attempt"] + 1)]
        jobs = [(r, j) for (r, k), got in zip(tries, ex.map(lambda t: gh(f"{repo}/actions/runs/{t[0]['id']}/attempts/{t[1]}/jobs?per_page=100")["jobs"], tries)) for j in got]
        failed = [(r, j) for r, j in jobs if j["conclusion"] in ("failure", "timed_out")]
        errors = list(ex.map(lambda t: gh(f"{repo}/check-runs/{t[1]['id']}/annotations"), failed))
    passed = {(r["head_sha"], j["name"]) for r, j in jobs if j["conclusion"] == "success"}
    tests = collections.defaultdict(list)
    for (r, j), notes in zip(failed, errors):
        found = [(n["title"].removesuffix(" failed"), n["message"]) if (n["title"] or "").endswith(" failed") else (n["message"].removesuffix(" failed"), "")
                 for n in notes if n["annotation_level"] == "failure" and " failed" in (n["title"] or "") + n["message"]]
        for name, why in dict.fromkeys(found) or [(j["name"], "no test named: see the job")]:
            tests[name].append((r, j, (r["head_sha"], j["name"]) in passed, why))
    first = [r for r in runs if any(j["run_attempt"] == 1 and j["name"].startswith("test") and j["conclusion"] in ("success", "failure") for q, j in jobs if q is r)]
    red = {r["id"] for r, j in failed if j["run_attempt"] == 1}
    print(f"{len(first)} runs with tests in {a.days:g} days; {len([r for r in first if r['id'] in red])} red at first", end="")
    time = lambda s: datetime.datetime.fromisoformat(s.replace("Z", "+00:00"))
    took = [(max(time(j["completed_at"]) for j in js) - time(r["run_started_at"])).total_seconds() / 60
            for r in first if r["run_attempt"] == 1 and r["conclusion"] == "success" and (js := [j for q, j in jobs if q is r and j["conclusion"] == "success"])]
    print(f"; {statistics.median(took):.1f} minutes from the push to all green (the middle one)\n" if took else "\n")
    if not tests: print("No test failed."); return
    print("| test | failed | of them passed later | last | the newest one's first failing line |\n|---|---|---|---|---|")
    for name, f in sorted(tests.items(), key=lambda t: (-sum(x[2] for x in t[1]), -len(t[1]), t[0])):
        r, j, _, why = max(f, key=lambda x: x[1]["completed_at"])
        print(f"| {name} | {len(f)} | {sum(x[2] for x in f)} | [{j['completed_at'][:16].replace('T', ' ')}]({j['html_url']}) | {why[:200].replace('|', chr(92) + '|')} |")


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"): sys.stdout.reconfigure(encoding="utf-8")
    main()
