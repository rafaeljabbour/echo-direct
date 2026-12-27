#!/bin/sh
# Brings the commit checked out here to main once CI has passed it: pushes it to a branch of its own name, waits for the
# build workflow there, and moves main to that very commit (never a merge or a force: main must be behind it).  main
# then builds and publishes the beta without testing again.
# Jobs that fail run once more, on another runner: what passes there is unsteady, is named here and stays on the list of
# tools/unsteady.py, and wants a fix all the same.
#   tools/land.sh [<target, default main>]        on a branch other than main and release; needs gh, logged in
set -e
to=${1:-main}
b=$(git branch --show-current) c=$(git rev-parse HEAD)
case "$b" in ''|main|release|"$to") echo "land: make a branch first (git switch -c <name>)" >&2; exit 1;; esac
[ -z "$(git status --porcelain -uno)" ] || { echo "land: there are changes that are not committed" >&2; exit 1; }
repo=$(git remote get-url origin | sed 's|.*github.com[:/]||; s|\.git$||')
behind() { git fetch -q origin "$to" && git merge-base --is-ancestor FETCH_HEAD "$c"; }
behind || { echo "land: $to has commits this branch lacks: git rebase origin/$to, then again" >&2; exit 1; }
git push origin "$c:refs/heads/$b"
echo "land: waiting for CI on $b"
run= n=0
while [ -z "$run" ]; do
    run=$(gh run list -R "$repo" -w build -b "$b" -c "$c" -e push -L 1 --json databaseId -q '.[].databaseId')
    [ -n "$run" ] || { n=$((n + 1)); [ $n -lt 24 ] || { echo "land: no build of $c on GitHub" >&2; exit 1; }; sleep 5; }
done
passes() { gh run watch "$run" -R "$repo" --exit-status -i 20 > /dev/null; }
passes || {
    echo "land: failed, and runs once more:"
    gh run view "$run" -R "$repo" --json jobs -q '.jobs[] | select(.conclusion == "failure") | "  \(.name)  \(.url)"'
    gh run rerun "$run" -R "$repo" --failed && sleep 20 && passes ||
        { echo "land: CI failed, $to stays as it is: gh run view $run -R $repo --log-failed" >&2; exit 1; }
    echo "land: passed the second time.  To repair, the unsteady ones of the last two weeks:"
    py=python3; $py -c "" 2> /dev/null || py=python       # (on Windows python3 is not there, or only the Store's stand-in, which fails)
    $py tools/unsteady.py 14 -R "$repo" || :
}
behind || { echo "land: $to moved meanwhile: git rebase origin/$to, then again" >&2; exit 1; }
git push origin "$c:refs/heads/$to"
