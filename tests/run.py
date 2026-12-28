#!/usr/bin/env python3
"""Runs the PC tests, each in a network namespace of its own, and prints the log of each one that fails.

    tests/run.py [-j N] [-t secs] [--strict] [--skip name]... [--shard K/N] [--unit K/N] [--repeat N] [--at WHEN] [name ...]
                                                     names: see TESTS (default all); -l lists them

The tests mostly wait (audio at real time, timers of hassmic's), so they overlap well beyond the CPUs.  Each one gets a
loopback of its own (unshare -rn, then a user namespace again with the caller's uid, so files and permissions look as
they do outside): the tests bind fixed ports, hassmic its defaults (28928-28932) and the arbitration beacons go to
127.255.255.255, which would otherwise reach the Echos of every other test.  Each also gets a TMPDIR of its own,
whose text files go into build/test-logs/<name>.files when it fails.  Logs in build/test-logs/<name>.log, the time
each took in build/test-logs/times.json (to keep DURATIONS true).
Ubuntu 24.04 lets only programs with an AppArmor profile make user namespaces: sysctl
kernel.apparmor_restrict_unprivileged_userns=0 (CI does).
The time zone is UTC, as on CI's runners: a test that means another one says so.

--shard K/N runs the K-th of N shards: the tests packed by DURATIONS onto -j
lanes, longest first, so every shard ends at about the same time.  CI runs ten shards, two at a time each, with
--strict (2026-12-08): before, all 70 ran at once on one runner's four cores and a test that failed under that load
ran again alone and counted as flaky when it passed; in 100 runs that hid three races of hassmic's own among ~20
tests whose checks ran ahead of what they checked, and every run had some.  At two at a time a failure is a failure.

A test that fails without --strict runs again alone afterwards (up to RETRY_MAX of them, one after the other): passing
alone, it is named as flaky, with its first log (<name>.first.log).  That says where to look, not that all is well: the
run fails all the same, as it would in CI.  The fault is the test's (it looks before what it looks for can be there) or
a race of hassmic's.  -j is half the CPUs, as crowded as CI's runners (two on four).  --unit K/N runs every
N-th of make's unit tests from the K-th on (`make unit-list`) in place of `make unit`, for CI's two unit jobs.

--at WHEN runs the tests as if they began then: the clock of a test and of all it starts is put forward
(tests/clockstep.c).  WHEN is the next "23:30", "12-31 23:30" or "forward 01:50 Europe/Berlin" (the day the clocks go
forward there, or "back"); a zone named is the tests' own too.  So a test that is right at noon only is found on purpose
(nightly.yml), not by whoever pushes at midnight.  All but `unit`, whose make goes by the files' times.

--repeat N hunts the unsteady ones: all of it N times, no reruns, the logs of the failures only
(<name>.<round>.log), and a table of how often each failed and with what (hunt.json; --table DIR puts together those
found under DIR: CI's hunt, DEVELOPMENT.md "CI and releases")."""
import argparse, datetime, glob, json, os, re, shlex, shutil, subprocess, sys, tempfile, time, zoneinfo
from concurrent.futures import ThreadPoolExecutor, as_completed

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PY = os.path.join(ROOT, ".venv", "bin", "python")

# slowest first: with fewer slots than tests the long ones must not start last
TESTS = [
    ("arbitration", [PY, "tests/fake_ha_arbitration.py"]),
    ("arb-window", [PY, "tests/fake_ha_arbitration_window.py"]),
    ("arb-kiosk", [PY, "tests/fake_ha_arbitration_kiosk.py"]),
    ("arb-rounds", [PY, "tests/fake_ha_arbitration_rounds.py"]),
    ("arb-ring", [PY, "tests/fake_ha_arbitration_ring.py"]),
    ("arb-join", [PY, "tests/fake_ha_arbitration_join.py"]),
    ("arb-afe", [PY, "tests/fake_ha_arbitration_afe.py"]),
    ("arb-duck", [PY, "tests/fake_ha_arbitration_duck.py"]),
    ("arb-ringstop", [PY, "tests/fake_ha_arbitration_ringstop.py"]),
    ("stop-word", [PY, "tests/fake_ha_stop_word.py"]),
    ("esphome-features", [PY, "tests/fake_ha_esphome_features.py"]),
    ("bt-chime", [PY, "tests/fake_ha_bt_chime.py"]),
    ("esphome-address", [PY, "tests/fake_ha_esphome_address.py"]),
    ("radio", [PY, "tests/fake_radio.py"]),
    ("zigbee", [PY, "tests/fake_zigbee.py"]),
    ("zigbee-z2m", [PY, "tests/fake_zigbee_z2m.py"]),
    ("zigbee-choice", [PY, "tests/fake_zigbee_choice.py"]),
    ("zigbee-rejoin", [PY, "tests/fake_zigbee_rejoin.py"]),
    ("esphome", [PY, "tests/fake_ha_esphome.py"]),
    ("log-detail", [PY, "tests/fake_log_detail.py"]),
    ("esphome-buttons", [PY, "tests/fake_ha_esphome_buttons.py"]),
    ("esphome-timers", [PY, "tests/fake_ha_esphome_timers.py"]),
    ("end-of-request", [PY, "tests/fake_ha_end.py"]),
    ("wakealign", [PY, "tests/fake_ha_wakealign.py"]),
    ("sendspin", [PY, "tests/fake_ma_sendspin.py"]),
    ("sendspin-9", [PY, "tests/fake_ma_sendspin.py", "--legacy"]),
    ("sendspin-14", [PY, "tests/fake_ma_sendspin.py", "--v14"]),
    ("wifi", [PY, "tests/fake_web_wifi.py"]),
    ("time", [PY, "tests/fake_web_time.py"]),
    ("clock-step", [PY, "tests/fake_clock_step.py"]),
    ("wifi-join", [PY, "tests/fake_wifi_join.py"]),
    ("wifi-roam", [PY, "tests/fake_wifi_roam.py"]),
    ("volumes", [PY, "tests/fake_ha_volumes.py"]),
    ("night", [PY, "tests/fake_ha_night.py"]),
    ("timer-sound", [PY, "tests/fake_ha_timer_sound.py"]),
    ("sounds", [PY, "tests/fake_web_sounds.py"]),
    ("wake-clips", [PY, "tests/fake_web_wakeclips.py"]),
    ("improv", [PY, "tests/fake_improv.py"]),
    ("bt-proxy", [PY, "tests/fake_ha_bt_proxy.py"]),
    ("dropin", [PY, "tests/fake_ha_dropin.py"]),
    ("hfp", [PY, "tests/fake_hfp.py"]),
    ("bt-reconnect", [PY, "tests/fake_bt_reconnect.py"]),
    ("unit", ["make", "-s", "-j4", "unit"]),
    ("mww", [PY, "tests/fake_web_mww.py"]),
    ("wake-page", [PY, "tests/fake_web_wake.py"]),
    ("plugins", [PY, "tests/fake_plugins.py"]),
    ("plugins-ha", [PY, "tests/fake_plugins_ha.py"]),
    ("plugins-fetch", [PY, "tests/fake_plugins_fetch.py"]),
    ("plugins-race", [PY, "tests/fake_plugins_race.py"]),
    ("plugins-sync", [PY, "tests/fake_plugins_sync.py"]),
    ("plugins-selftest", [PY, "tests/fake_plugins_selftest.py"]),
    ("plugins-net", [PY, "tests/fake_plugins_net.py"]),
    ("plugins-lan", [PY, "tests/fake_plugins_lan.py"]),
    ("plugins-listen", [PY, "tests/fake_plugins_listen.py"]),
    ("plugins-music", [PY, "tests/fake_plugins_music.py"]),
    ("plugins-call", [PY, "tests/fake_plugins_call.py"]),
    ("plugins-request", [PY, "tests/fake_plugins_request.py"]),
    ("plugins-button", [PY, "tests/fake_plugins_button.py"]),
    ("plugins-community", [PY, "tests/fake_plugins_community.py"]),
    ("mww-migrate", [PY, "tests/fake_mww_migrate.py"]),
    ("web", [PY, "tests/fake_web.py"]),
    ("web-conns", [PY, "tests/fake_web_conns.py"]),
    ("update", [PY, "tests/fake_ha_update.py"]),
    ("sources", [PY, "tests/fake_ha_sources.py"]),
    ("wakesound", [PY, "tests/fake_ha_wakesound.py"]),
    ("wake-sound-auto", [PY, "tests/fake_ha_wake_sound.py"]),
    ("remote-bargein", [PY, "tests/fake_ha_remote_bargein.py"]),
    ("remote-followup", [PY, "tests/fake_ha_remote_followup.py"]),
    ("remote-retry", [PY, "tests/fake_ha_remote_retry.py"]),
    ("davs", [PY, "tests/fake_web_davs.py"]),
    ("ota-push", ["sh", "tests/ota_push_test.sh"]),
    ("ota-port", [PY, "tests/fake_ota_port.py"]),
    ("ring", [PY, "tests/fake_ha_ring.py"]),
    ("ring-acs", [PY, "tests/fake_ha_ring_acs.py"]),
    ("ring-designs", [PY, "tests/fake_web_ring.py"]),
    ("ring-live", [PY, "tests/fake_ha_ring_live.py"]),
    ("ring-live-acs", [PY, "tests/fake_ha_ring_live_acs.py"]),
    ("artifacts", [PY, "tests/fake_web_artifacts.py"]),
    ("wyoming", [PY, "tests/fake_ha.py"]),
    ("direct", [PY, "tests/fake_direct.py"]),
    ("direct-faults", [PY, "tests/fake_direct_faults.py"]),
    ("direct-alarm", [PY, "tests/fake_direct_alarm.py"]),
    ("direct-ai", [PY, "tests/fake_direct_ai.py"]),
    ("direct-own", [PY, "tests/fake_direct_own.py"]),
    ("direct-models", [PY, "tests/fake_direct_models.py"]),
    ("direct-speak", [PY, "tests/fake_direct_speak.py"]),
    ("direct-long", [PY, "tests/fake_direct_long.py"]),
    ("direct-along", [PY, "tests/fake_direct_along.py"]),
    ("direct-connect", [PY, "tests/fake_direct_connect.py"]),
    ("direct-radio", [PY, "tests/fake_direct_radio.py"]),
    ("direct-music", [PY, "tests/fake_direct_music.py"]),
    ("direct-senses", [PY, "tests/fake_direct_senses.py"]),
    ("direct-phone", [PY, "tests/fake_direct_phone.py"]),
    ("direct-call", [PY, "tests/fake_direct_call.py"]),
    ("direct-page", [PY, "tests/fake_direct_page.py"]),
    ("direct-update", [PY, "tests/fake_direct_update.py"]),
    ("direct-memory", [PY, "tests/fake_direct_memory.py"]),
    ("direct-early", [PY, "tests/fake_direct_early.py"]),
    ("direct-goes-on", [PY, "tests/fake_direct_goes_on.py"]),
    ("direct-lossy", [PY, "tests/fake_direct_lossy.py"]),
    ("direct-echos", [PY, "tests/fake_direct_echos.py"]),
    ("direct-serve", [PY, "tests/fake_direct_serve.py"]),
    ("direct-hostile", [PY, "tests/fake_direct_hostile.py"]),
    ("direct-desk", [PY, "tests/fake_direct_desk.py"]),
    ("direct-outside", [PY, "tests/fake_direct_outside.py"]),
    ("direct-home", [PY, "tests/fake_direct_home.py"]),
    ("direct-words", [PY, "tests/fake_direct_words.py"]),
    ("everyday", [PY, "tests/everyday.py", "--skip", "coding agents", "--skip", "conversations", "--skip", "conversations with agents"]),
    ("everyday-agents", [PY, "tests/everyday.py", "--jobs", "10", "--out", "build/everyday-agents", "coding agents"]),
    ("everyday-talks", [PY, "tests/everyday.py", "--jobs", "10", "--out", "build/everyday-talks", "conversations"]),
    ("everyday-agents-talks", [PY, "tests/everyday.py", "--jobs", "10", "--out", "build/everyday-agents-talks", "conversations with agents"]),
    ("direct-live-gemini", [PY, "tests/fake_direct_live.py", "gemini"]),
    ("direct-live-openai", [PY, "tests/fake_direct_live.py", "openai"]),
    ("month", [PY, "tests/fake_direct_month.py"]),
    ("direct-parts", [PY, "tests/fake_direct_parts.py"]),
    ("talk-duplex", [PY, "tests/fake_talk_duplex.py"]),
    ("screen", [PY, "tests/fake_screen.py"]),
    ("screen-9", [PY, "tests/fake_screen.py", "--legacy"]),
    ("screen-words", [PY, "tests/fake_screen_words.py"]),
    ("ma-api", [PY, "tests/fake_ma_api.py"]),
    ("otatool", ["sh", "tests/otatool_test.sh"]),
    ("overlay", [PY, "tests/overlay_test.py"]),
]
# The part of a test that goes by the time of day, with every run as if it were these times as well (--at): it was wrong
# around midnight three times in a day, each time for whoever pushed then.  All tests at other times: nightly.yml
HOURS = {f"direct-alarm-{t.replace(':', '')}": t for t in ("22:30", "23:30", "00:06", "00:59")}
TESTS += [(name, [PY, "tests/fake_direct_alarm.py", "clocks", "missed"]) for name in HOURS]
# what a test needs from the network, made here before the namespaces (each a no-op once done); a test whose setup
# failed says so itself
SETUP = {"sendspin-9": [PY, "tests/fake_ma_sendspin.py", "--setup"],      # aiosendspin 9.1.1 and 14.0.0 beside .venv's
         "sendspin-14": [PY, "tests/fake_ma_sendspin.py", "--setup"],
         "screen-9": [PY, "tests/fake_ma_sendspin.py", "--setup"]}
RETRY_MAX = 4           # more failing at once than load makes (at most 2 a run seen): something is broken, no reruns

# Seconds each takes, for --shard (CI: shards of the tests, each on a runner of its own).  The middle one of five runs on
# CI's runners, 2026-12-26; build/test-logs/times.json has every run's, to bring these up to date.  One missing counts as
# DEFAULT_SECS
DURATIONS = {
    "direct": 231, "plugins-request": 217, "improv": 210, "plugins": 201, "direct-desk": 48, "plugins-sync": 148, "direct-memory": 140,
    "web": 137, "direct-echos": 144, "direct-live-openai": 126, "direct-live-gemini": 120, "wifi": 98,
    "plugins-selftest": 97, "plugins-net": 96, "screen": 96, "zigbee-z2m": 87, "plugins-call": 82, "arb-window": 80,
    "direct-ai": 80, "zigbee": 79, "wifi-roam": 78, "direct-along": 77, "ma-api": 76, "screen-9": 75,
    "direct-faults": 74, "direct-speak": 73, "ota-port": 68, "direct-alarm": 71, "plugins-fetch": 63,
    "zigbee-rejoin": 63, "direct-early": 62, "direct-goes-on": 45, "esphome": 61, "plugins-community": 61, "screen-words": 58,
    "sources": 58, "dropin": 56, "direct-own": 75, "remote-retry": 55, "wifi-join": 55, "arb-duck": 54,
    "direct-connect": 52, "direct-senses": 52, "esphome-features": 52, "direct-radio": 80, "direct-music": 60, "month": 50,
    "arb-ringstop": 49, "plugins-race": 46, "plugins-music": 45, "direct-phone": 43, "ring-live": 50, "wakealign": 40, "web-conns": 25,
    "bt-reconnect": 42, "log-detail": 36, "stop-word": 35, "hfp": 34, "bt-chime": 32, "esphome-timers": 32,
    "zigbee-choice": 31, "ring-acs": 28, "direct-long": 27, "wake-clips": 26, "end-of-request": 52, "ota-push": 25,
    "esphome-address": 24, "arbitration": 23, "plugins-lan": 22, "sendspin": 22, "sendspin-14": 22, "sendspin-9": 22,
    "sounds": 22, "arb-rounds": 20, "arb-kiosk": 19, "wakesound": 19, "mww": 18, "wake-sound-auto": 18,
    "esphome-buttons": 17, "time": 17, "update": 17, "arb-afe": 16, "direct-alarm-0006": 16, "direct-alarm-0059": 16,
    "direct-alarm-2230": 16, "direct-alarm-2330": 16, "night": 16, "plugins-button": 16, "direct-lossy": 15,
    "plugins-ha": 14, "direct-parts": 30, "timer-sound": 13, "plugins-listen": 12, "talk-duplex": 12, "volumes": 15, "direct-models": 11,
    "radio": 25, "arb-join": 10, "arb-ring": 10, "davs": 10, "direct-words": 10, "clock-step": 9, "direct-serve": 51, "direct-hostile": 19, "direct-outside": 32, "direct-home": 45, "everyday": 150, "everyday-agents": 150, "everyday-talks": 100, "everyday-agents-talks": 120,
    "remote-bargein": 7, "bt-proxy": 6, "direct-update": 6, "ring-designs": 6, "ring-live-acs": 6, "ring": 5,
    "wyoming": 4, "artifacts": 2, "remote-followup": 2, "direct-page": 1, "mww-migrate": 42, "otatool": 1, "overlay": 1
}
DEFAULT_SECS = 60


def shard(tests, k, n, lanes=1):
    """the K-th of N shards (1-based), each running LANES tests at once: longest first, each to the shard whose lane
    frees first (deterministic: ties by name, then by shard number), so every shard ends near the same time and the
    long ones start first.  Returns the tests, in the order they should start, and each shard's expected end"""
    ends = [[0.0] * lanes for _ in range(n)]; out = [[] for _ in range(n)]
    for name, argv in sorted(tests, key=lambda t: (-DURATIONS.get(t[0], DEFAULT_SECS), t[0])):
        i = min(range(n), key=lambda j: (min(ends[j]), j)); lane = ends[i].index(min(ends[i]))
        ends[i][lane] += DURATIONS.get(name, DEFAULT_SECS); out[i].append((name, argv))
    return out[k - 1], [max(e) for e in ends]


# Tests that need other hosts (tests/fake_plugins_net.py, fake_plugins_lan.py, fake_plugins_music.py, fake_plugins_listen.py: plugins' sockets): a namespace of theirs behind a veth pair
# (tests/peerhost.py), 10.250.0.2 private and 198.51.100.7 outside the local network, the Echo's side 10.250.0.1.  Not
# addresses a "local" route delivers over lo, as before: hassmic refuses those now, as it must (a review of 08399dc)
PEER_TESTS = ("plugins-net", "plugins-lan", "plugins-music", "plugins-listen")
# their networks (names kept for the plugins' own repositories' tests, which may import them)
OTHER_HOSTS = ("10.250.0.0/24", "198.51.100.0/24")


def other_socket(kind, host, port, backlog=4):
    """a server's socket on one of the other hosts ("udp" or "tcp", 10.250.0.2, 10.250.0.3 or 198.51.100.7), in a
    namespace made by netns(..., peer=True): the test uses it as its own (tests/peerhost.py peer_socket)"""
    sys.path.insert(0, os.path.join(ROOT, "tests")); import peerhost
    return peerhost.peer_socket(kind, host, port, backlog)


# What a test needs of its namespace that only the namespace's root may do, done here before the caller's uid comes
# back: an address on lo to send from one that is not on a local network (plugins-sync: a member's word from outside
# it, which plugin_fetch.c pf_message drops; direct-outside: a calendar there; direct-home: an AI there)
LO_ADDRS = {"plugins-sync": "ip addr add 198.51.100.9/32 dev lo && ", "direct-outside": "ip addr add 198.51.100.9/32 dev lo && ", "direct-home": "ip addr add 198.51.100.9/32 dev lo && ",
            "direct-desk": "ip addr add 192.168.250.1/32 dev lo && ",      # a home network with one address in it, the Echo's: the desk's setup looks at every address of it
            # PTP's ports, 319 and 320, for the caller's uid: root's launcher binds them on an Echo, here
            # plugrun-host does as the caller again (the sysctl is the namespace's own)
            "plugins-listen": "echo 319 > /proc/sys/net/ipv4/ip_unprivileged_port_start && "}


def netns(argv, peer=False, name=""):
    """argv in a network namespace of its own with lo up, as the caller's uid again; multicast on it for zeroconf
    (aiosendspin, avahi stand-ins), which fails without an interface that takes the mDNS group (ENODEV).  PEER: with
    the other hosts (tests/peerhost.py), whose socket's folder is the test's to remove"""
    pre = ""
    if peer:
        import tempfile
        sys.path.insert(0, os.path.join(ROOT, "tests")); import peerhost
        pre = peerhost.shell(os.path.join(tempfile.mkdtemp(prefix="hassmic-peer."), "peer"), PY)
    inner = ("ip link set lo multicast on up && ip route add 224.0.0.0/4 dev lo && " + pre + LO_ADDRS.get(name, "")
             + "exec unshare -U --map-user=%d --map-group=%d \"$@\"" % (os.getuid(), os.getgid()))
    return ["unshare", "-rn", "sh", "-c", inner, "sh", *argv]


def keep(tmp, dest):
    """a failed test's own temporary files (its Echos' state folders: boot logs, state/), the text ones up to 1 MB
    each, into DEST: what a test prints of hassmic's log is its last lines at most"""
    for d, _, files in os.walk(tmp):
        for f in files:
            src = os.path.join(d, f)
            try:
                if not os.path.isfile(src) or os.path.islink(src) or os.path.getsize(src) > 1 << 20: continue
                with open(src, "rb") as fh: head = fh.read(4096)
                if b"\0" in head: continue                      # audio, models, sockets' leftovers
                to = os.path.join(dest, os.path.relpath(src, tmp)); os.makedirs(os.path.dirname(to), exist_ok=True)
                shutil.copyfile(src, to)
            except OSError: pass


def first_failure(log):
    """the line of a failed test's log that says what failed: its first FAIL, else the exception or the kill"""
    lines = [l.strip() for l in open(log, errors="replace")][1:]
    for pat in (r"FAIL\b", r"\*\*\* killed", r"(\w+\.)*\w*(Error|Exception|Interrupt|Exit)\b", r"make.*\*\*\*"):
        for l in lines:
            if re.match(pat, l): return l
    return next((l for l in reversed(lines) if l), "(an empty log)")


def table(results):
    """hunts' results, {name: {"runs": n, "failures": [line, ...]}} each, as one Markdown table, the worst first"""
    total = {}
    for res in results:
        for name, r in res.items():
            t = total.setdefault(name, {"runs": 0, "failures": []}); t["runs"] += r["runs"]; t["failures"] += r["failures"]
    out = ["| test | runs | failures | first failing line |", "|---|---|---|---|"]
    for name, r in sorted(total.items(), key=lambda t: (-len(t[1]["failures"]), t[0])):
        whys = "<br>".join(f"{r['failures'].count(l)}x {l[:200]}".replace("|", "\\|") for l in dict.fromkeys(r["failures"]))
        out.append(f"| {name} | {r['runs']} | {len(r['failures'])} | {whys} |")
    return "\n".join(out)


def hunt(tests, rounds, jobs, timeout, logdir):
    """every test ROUNDS times, a round after the other (never one test twice at once: some share files in build/)"""
    res = {n: {"runs": 0, "failures": []} for n, _ in tests}
    for i in range(1, rounds + 1):
        with ThreadPoolExecutor(jobs) as ex:
            for fut in as_completed([ex.submit(run, n, argv, timeout, logdir, f".{i}") for n, argv in tests]):
                name, rc, secs, log = fut.result(); res[name]["runs"] += 1
                if rc == 0: os.remove(log); continue
                res[name]["failures"].append(first_failure(log))
                print(f"round {i}: FAIL {name:16} {secs:6.1f} s  {res[name]['failures'][-1]}", flush=True)
        print(f"round {i} of {rounds} done", flush=True)
    with open(os.path.join(logdir, "hunt.json"), "w") as f: json.dump(res, f, indent=0)
    print(table([res]))
    return any(r["failures"] for r in res.values())


AT = {}                 # --at: the environment that puts a test's clock elsewhere


def clock_at(when):
    """the environment for --at WHEN, and the time it stands for"""
    m = re.fullmatch(r"(?:(\d\d-\d\d|forward|back) )?(\d\d):(\d\d)(?: (\S+))?", when)
    if not m: sys.exit(f'--at "[MM-DD | forward | back] HH:MM [zone]": {when}')
    day, zone = m[1], zoneinfo.ZoneInfo(m[4] or "UTC"); now = datetime.datetime.now(zone)
    def longer(t):                                          # how much more than 24 hours the day of T has
        a = t.replace(hour=0, minute=0, tzinfo=None); at = [(a + datetime.timedelta(days=d)).replace(tzinfo=zone).timestamp() for d in (0, 1)]
        return at[1] - at[0] - 86400
    for d in range(1500):                                   # (February 29 as well)
        t = (now.replace(tzinfo=None) + datetime.timedelta(days=d)).replace(hour=int(m[2]), minute=int(m[3]), second=0, microsecond=0, tzinfo=zone)
        if t > now and (not day or t.strftime("%m-%d") == day or day == "forward" and longer(t) < 0 or day == "back" and longer(t) > 0): break
    else: sys.exit(f"--at {when}: there is no such day")
    return t, {"LD_PRELOAD": os.path.join(ROOT, "build", "clockstep.so"), "CLOCKBASE": str(int(t.timestamp() - time.time())), "TZ": m[4] or "UTC"}


def checkers(tmp):
    """for a build with GCC's checkers in it (make test-asan, test-tsan; no other build looks at these): where they
    write what they find"""
    to = f"log_path={tmp}/checker"
    # (verify_asan_link_order: a test's own clock, LD_PRELOAD=build/fasttime.so, comes before the checker's library, which
    # would not start then.  It still sees every call: the clock hands them on)
    return {"ASAN_OPTIONS": f"{to}:detect_leaks=0:handle_sigill=1:verify_asan_link_order=0",
            "TSAN_OPTIONS": f"{to}:suppressions={ROOT}/tests/tsan.supp:history_size=4"}


def run(name, argv, timeout, logdir, tag=""):
    log = os.path.join(logdir, name + tag + ".log")
    # a temporary folder of its own (TMPDIR, which tempfile and mktemp take): kept as files beside the log if it
    # fails.  In memory: hassmic writes its settings under the core's lock (settings_save), and while others keep the disk
    # busy the fsync holds up its microphone and its calls, for 0.2 to 0.6 s here and once for 3.3.  Short: sockets go
    # in there, and a unix socket's path has 108 bytes
    tmp = tempfile.mkdtemp(prefix=f"hm-{name}-", dir="/dev/shm"); at = AT or (clock_at(HOURS[name])[1] if name in HOURS else {})
    t0 = time.monotonic()
    with open(log, "w") as f:
        f.write("$ " + shlex.join(argv) + "\n"); f.flush()
        try:
            rc = subprocess.run(netns(argv, peer=name in PEER_TESTS, name=name), cwd=ROOT, stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                timeout=timeout, env=dict(os.environ, **checkers(tmp), TMPDIR=tmp, HASSMIC_LOG_TOPICS="all", **{"TZ": "UTC", **at})).returncode
        except subprocess.TimeoutExpired:
            rc = "timeout"
            f.write(f"\n*** killed after {timeout} s\n")
        for found in sorted(glob.glob(os.path.join(tmp, "checker.*"))):         # a test may pass over a process that died of it
            f.write("\nFAIL: a checker found something\n" + open(found, errors="replace").read()); rc = "checker"
    if rc != 0:
        dest = os.path.join(logdir, name + tag + ".files"); shutil.rmtree(dest, ignore_errors=True); keep(tmp, dest)
    shutil.rmtree(tmp, ignore_errors=True)
    return name, rc, time.monotonic() - t0, log


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-j", type=int, default=max(2, (os.cpu_count() or 4) // 2), help="tests at once (default: half the CPUs, as in CI)")
    ap.add_argument("-t", type=int, default=300, help="seconds before a test is killed")
    ap.add_argument("-l", action="store_true", help="list the tests")
    ap.add_argument("--strict", action="store_true", help="no reruns: a test that fails with the others fails")
    ap.add_argument("--skip", action="append", default=[], metavar="NAME", help="leave this test out (again for more)")
    ap.add_argument("--shard", metavar="K/N", help="only the K-th of N shards (by DURATIONS; -l lists that shard's)")
    ap.add_argument("--unit", metavar="K/N", help="`unit` runs every N-th of make's UNIT_TESTS from the K-th on (CI: in halves)")
    ap.add_argument("--repeat", type=int, default=0, metavar="N", help="hunt: everything N times, and a table of what failed how often")
    ap.add_argument("--at", metavar="WHEN", help='as if it were then: "23:30", "12-31 23:30", "forward 01:50 Europe/Berlin" (needs build/clockstep.so)')
    ap.add_argument("--table", metavar="DIR", help="only the table of the hunts' hunt.json under DIR")
    ap.add_argument("names", nargs="*")
    a = ap.parse_args()
    if a.table:
        print(table([json.load(open(f)) for f in glob.glob(os.path.join(a.table, "**", "hunt.json"), recursive=True)])); return
    if a.at: t, env = clock_at(a.at); AT.update(env); a.skip += ["unit", *HOURS]; print(f"as if it were {t:%A %Y-%m-%d %H:%M %Z}", flush=True)
    known = TESTS
    if a.unit:
        try: k, n = (int(x) for x in a.unit.split("/")); assert 1 <= k <= n
        except (ValueError, AssertionError): sys.exit(f"--unit K/N, 1 <= K <= N: {a.unit}")
        names = subprocess.run(["make", "-s", "unit-list"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.split()
        part = ["unit-" + u for i, u in enumerate(names) if i % n == k - 1]
        print(f"unit {k} of {n}: {' '.join(part)}", flush=True)
        known = [(name, ["make", "-s", "-j4", "-k", *part] if name == "unit" else argv) for name, argv in TESTS]
    tests = [t for t in known if (not a.names or t[0] in a.names) and t[0] not in a.skip]
    unknown = (set(a.names) | set(a.skip)) - {n for n, _ in TESTS}
    if unknown: sys.exit(f"no such test: {' '.join(sorted(unknown))} (-l lists them)")
    if a.shard:
        try: k, n = (int(x) for x in a.shard.split("/")); assert 1 <= k <= n
        except (ValueError, AssertionError): sys.exit(f"--shard K/N, 1 <= K <= N: {a.shard}")
        tests, load = shard(tests, k, n, max(1, a.j))
        print(f"shard {k} of {n}: {' '.join(t[0] for t in tests)} (about {load[k - 1]:.0f} s; the longest shard {max(load):.0f} s)", flush=True)
    if a.l:
        for n, argv in tests: print(f"{n:16} {DURATIONS.get(n, DEFAULT_SECS):5.0f} s  {shlex.join(argv)}")
        return
    if subprocess.run(["unshare", "-rn", "true"], capture_output=True).returncode:
        sys.exit("unshare -rn is not allowed here (user namespaces; Ubuntu: sysctl kernel.apparmor_restrict_unprivileged_userns=0)")
    for n, argv in SETUP.items():
        if any(t[0] == n for t in tests) and subprocess.run(argv, cwd=ROOT).returncode:
            print(f"setup of {n} failed: {shlex.join(argv)}", flush=True)
    logdir = os.path.join(ROOT, "build", "test-logs")
    os.makedirs(logdir, exist_ok=True)
    for f in os.listdir(logdir):
        if f.endswith(".first.log"): os.remove(os.path.join(logdir, f))
    gh = os.environ.get("GITHUB_ACTIONS") == "true"
    for f in os.listdir(logdir):
        if f.endswith(".files"): shutil.rmtree(os.path.join(logdir, f), ignore_errors=True)
    tests.sort(key=lambda t: -DURATIONS.get(t[0], DEFAULT_SECS))       # the longest first: none is left alone at the end
    if a.repeat: sys.exit(hunt(tests, a.repeat, max(1, a.j), a.t, logdir))
    t0 = time.monotonic(); failed = []; flaky = []; times = {}
    with ThreadPoolExecutor(max(1, a.j)) as ex:
        for fut in as_completed([ex.submit(run, n, argv, a.t, logdir) for n, argv in tests]):
            name, rc, secs, log = fut.result()
            skip = rc == 0 and next((l[5:].strip() for l in open(log, errors="replace") if l.startswith("skip:")), "")
            print(f"{'skip' if skip else 'ok  ' if rc == 0 else 'FAIL'} {name:16} {secs:6.1f} s" + (f"  {skip}" if skip else "" if rc == 0 else f"  ({rc})"), flush=True)
            if rc != 0: failed.append((name, log))
            else: times[name] = round(secs, 1)
    with open(os.path.join(logdir, "times.json"), "w") as f: json.dump({"jobs": a.j, "times": times}, f, indent=0, sort_keys=True)
    if failed and not a.strict and len(failed) <= RETRY_MAX and len(tests) > 1:
        print(f"\nagain, alone: {' '.join(n for n, _ in failed)}", flush=True)
        argvs = dict(known); again = []
        for name, log in failed:
            first = log[:-len(".log")] + ".first.log"; os.replace(log, first)
            _, rc, secs, log = run(name, argvs[name], a.t, logdir)
            print(f"{'ok  ' if rc == 0 else 'FAIL'} {name:16} {secs:6.1f} s alone" + ("" if rc == 0 else f"  ({rc})"), flush=True)
            if rc == 0: flaky.append((name, first))
            else: again.append((name, log))
        failed = again
    for name, log in flaky:
        print(f"::group::{name} (flaky: its first run)" if gh else f"\n===== {name}, flaky: its first run ({os.path.relpath(log, ROOT)})")
        sys.stdout.write(open(log, errors="replace").read())
        if gh: print("::endgroup::"); print(f"::error title=flaky test::{name} failed with the others and passed alone (first log: test-logs/{name}.first.log)")
    for name, log in failed:
        print(f"::group::{name}" if gh else f"\n===== {name} ({os.path.relpath(log, ROOT)})")
        sys.stdout.write(open(log, errors="replace").read())
        if gh: print("::endgroup::"); print(f"::error title={name} failed::{first_failure(log)[:300]}")     # (tools/unsteady.py reads these)
    print(f"\n{len(tests) - len(failed) - len(flaky)} of {len(tests)} passed in {time.monotonic() - t0:.1f} s" +
          (f"; FLAKY (failed with the others, passed alone: CI will fail on it now and then): {' '.join(n for n, _ in flaky)}" if flaky else "") +
          (f"; failed: {' '.join(n for n, _ in failed)}" if failed else ""))
    sys.exit(1 if failed or flaky else 0)


if __name__ == "__main__":
    main()
