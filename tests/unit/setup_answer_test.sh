#!/bin/bash
# How the installed Echo answers (scripts/lib/setup.sh answer_ask, answer_set, done_screen), with a stand-in adb, and
# install.sh against a repository made here: the release it takes, the folders it refuses, a second run.
cd "$(dirname "$0")/../.."; ROOT=$PWD; Q=$(mktemp -d); trap 'rm -rf "$Q"' EXIT; fail=0
ok_() { if [ "$1" = 0 ]; then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi; }
. scripts/lib/setup.sh > /dev/null 2>&1
OUT=$Q DRY= DAEMON_USER=puffin TTY= MODEL_NAME="Echo 2" DEVICE=radar

menu() { printf -v "$1" %s "$PICK"; }
adb() { echo "$*" >> $Q/calls; }
PICK=0; answer_ask > /dev/null; [ "$ANSWER/$(cat $Q/setup.answer)" = direct/direct ]; ok_ $? "an AI: direct mode"
PICK=1; ANSWER=; answer_ask > /dev/null; [ "$ANSWER" = direct ]; ok_ $? "a run that goes on: not asked again"
answer_set; grep -q "echo direct > /data/local/hassmic/state/connect && chown puffin .*state/connect" $Q/calls; ok_ $? "written as the settings page does, hassmic's own file"
grep -q "echo connection > /data/local/hassmic/state/restart && chown puffin .*state/restart\"\?$" $Q/calls && ! grep -q kill $Q/calls; ok_ $? "a restart asked of main.sh, which reads the file then: no kill, which kept the old way"
adb() { case "$*" in *cmdline*) printf '%s\n' "$CMDLINE";; esac; }
CMDLINE="/data/local/hassmic/hassmic -P esphome -n x"; ! satellite_answers_over direct; ok_ $? "still Home Assistant's: not taken for the AI"
CMDLINE="/data/local/hassmic/hassmic -P direct -n x"; satellite_answers_over direct; ok_ $? "started over direct: taken"
CMDLINE="/data/local/hassmic/hassmic -P direct -S"; ! satellite_answers_over direct; ok_ $? "the avahi run (-S) is not the satellite"
adb() { echo "$*" >> $Q/calls; }
printf 'SAT_NAME=Kitchen\nSAT_IP=192.168.1.9\n' > $Q/setup.env; done_screen > $Q/end
grep -q "give it an AI" $Q/end && grep -q "http://192.168.1.9:28931/" $Q/end && ! grep -q "Add it in Home Assistant" $Q/end; ok_ $? "the last screen: the AI page, nothing of Home Assistant"
[ -z "$(grep -L "Coding agents" $Q/end README.md docs/start.md)" ]; ok_ $? "the way ends at the coding agents: the last screen, the README and the first day name where to connect them"
grep -q "press the action button" $Q/end && ! grep -q "Music Assistant" $Q/end; ok_ $? "short: nothing of music or adb, the button to log in"
SCREEN_BAND=1; done_screen | grep -q "press both volume keys"; ok_ $? "an Echo Show, which has no action button: its two volume keys"; SCREEN_BAND=
echo 'SAT_NODE=echo-2-5695c4' >> $Q/setup.env; done_screen | grep -q "http://echo-2-5695c4.local:28931/"; ok_ $? "the address that stays"
rm $Q/setup.answer; answer_ask > /dev/null; done_screen > $Q/end
[ "$ANSWER" = home-assistant ] && grep -q "Add it in Home Assistant" $Q/end && ! grep -q "give it an AI" $Q/end; ok_ $? "Home Assistant: its last screen"
rm $Q/setup.answer; done_screen | grep -q "Add it in Home Assistant"; ok_ $? "an Echo set up before the question: as it was"

# --- a dry run: ends as the real one, says what it would install, and a single file is one
( ANSWER= DRY=1; answer_ask; done_screen > $Q/end; grep -q "Now give it an AI" $Q/end && ! grep -q "Home Assistant" $Q/end && [ ! -e $Q/setup.answer ] ); ok_ $? "dry run: the last screen speaks of the AI, nothing is written"
_have() { return 1; }; out=$(DRY=1 need_tools adb); [[ $out == *"would install: "* && $out != *\?* ]]; ok_ $? "dry run: which tools it would install, no question"
out=$(DRY=1 HOME=$Q need_files $Q/x.bin 00 "from A"); [[ $out == *"Download this file yourself"* ]]; ok_ $? "one file"
out=$(DRY=1 HOME=$Q need_files $Q/x.bin 00 "from A" $Q/y.bin 00 "from B"); [[ $out == *"Download these 2 files yourself"* ]]; ok_ $? "two files"

# --- install.sh: the newest release, not a newer beta
export GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@t GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@t GIT_CONFIG_GLOBAL=/dev/null
[ "$(id -u)" != 0 ] || id() { echo 1000; }; export -f id 2> /dev/null
mkdir -p $Q/src/scripts && cd $Q/src && git init -q -b main . && git config uploadpack.allowFilter true
commit() { printf 'echo "setup %s: $*"\n' "$1" > scripts/setup.sh; git add -A; git commit -qm "$1"; git tag "$1"; }
commit v2026.01.01.000000; commit v2026.02.01.000000; commit v2026.03.01.000000-beta
get() { ECHO_DIRECT_REPO=file://$Q/src ECHO_DIRECT_DIR=$1 bash $ROOT/install.sh "${@:2}" 2>&1; }
stat() { echo ${FSTYPE:-ext2/ext3}; }; export -f stat
get $Q/a radar --dry-run | grep -q "setup v2026.02.01.000000: radar --dry-run"; ok_ $? "the newest release, its setup with the words given"
[[ $(get $Q/ram0) != *"in this PC's memory"* ]]; ok_ $? "a folder on a disk: no warning"
[[ $(FSTYPE=overlayfs setsid -w bash -c "$(declare -f get); Q=$Q ROOT=$ROOT; get $Q/ram") == *"in this PC's memory"*ECHO_DIRECT_DIR=*"setup v2026.02.01"* ]]; ok_ $? "a live session's folder: says that a restart deletes it, and goes on"
commit v2026.04.01.000000; get $Q/a | grep -q "setup v2026.04.01.000000"; ok_ $? "run again: the newer release"
echo mine >> $Q/a/scripts/setup.sh; get $Q/a | grep -q "changes of yours" && grep -q mine $Q/a/scripts/setup.sh; ok_ $? "changed files: left alone"
mkdir $Q/b; echo x > $Q/b/f; get $Q/b | grep -q "not Echo Direct" && [ "$(ls $Q/b)" = f ]; ok_ $? "a folder with something else: left alone"
git init -q $Q/c; get $Q/c | grep -q "copy of something else"; ok_ $? "another repository: left alone"
# --- install.sh update: the Echo's own model, only with the key it knows
cd $Q/src && printf 'echo "push $DEVICE $PREBUILT $1"\n' > scripts/ota-push.sh && chmod +x scripts/ota-push.sh && commit v2026.05.01.000000
mkdir $Q/bin; printf '#!/bin/sh\ncase "$*" in *192.168.1.9:28931/api/hello*) echo "{\\"codename\\":\\"radar\\"}";; *) exit 7;; esac\n' > $Q/bin/curl; chmod +x $Q/bin/curl; PATH=$Q/bin:$PATH
get $Q/d update 192.168.1.9 | grep -q "no secrets/update.key"; ok_ $? "update without the key: says which file"
mkdir $Q/d/secrets && echo k > $Q/d/secrets/update.key
get $Q/d update 192.168.1.9 | grep -q "push radar 1 192.168.1.9"; ok_ $? "update: the release build for the model that answers"
get $Q/d update 192.168.1.8 | grep -q "No Echo answers at 192.168.1.8"; ok_ $? "nothing there: said so"
exit $fail
