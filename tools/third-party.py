#!/usr/bin/env python3
"""Others' code that is built into hassmic (src/third_party/): is there a newer one of any of it?

A fault that its authors mended reaches the Echos only once the copy here is replaced, and nobody tells us of it:
.github/workflows/versions.yml asks every month and keeps one issue open while something is newer than OURS says.

    tools/third-party.py          what is newer, and what changed there; exit 0 nothing, 3 something
    --report FILE                 the same words as Markdown, for the monthly issue
    --api URL                     another place than GitHub's API (the test's)

Taking one: its files from that release or commit, unchanged (Mbed TLS: tools/mbedtls-vendor.sh), then its line in
OURS and the tests.  Leaving one: its newest in the line's last place, and nothing is said until there is a newer one.
GH_TOKEN or GITHUB_TOKEN if set (60 requests an hour without).  Stdlib only.
"""
import argparse, json, os, sys, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
API = 'https://api.github.com'
ATTENTION = 3


def mbedtls():
    with open(os.path.join(HERE, '..', 'src', 'third_party', 'mbedtls', 'VERSION')) as f:   # (tools/mbedtls-vendor.sh writes it)
        return 'mbedtls-' + f.read().split()[0]


# name, its repository on GitHub, how a newer one shows there, what we have, the newest somebody here looked at and left
#   release PREFIX   the newest release whose tag begins so (Mbed TLS: its long-term line)
#   file PATH        the newest commit that changed that file (no releases: we have the file of a commit)
#   tag              the newest tag
OURS = [
    ('Mbed TLS', 'Mbed-TLS/mbedtls', 'release mbedtls-3.6.', mbedtls, None),
    ('Monocypher', 'LoupVaillant/Monocypher', 'release', '4.0.3', None),
    ('minimp3', 'lieff/minimp3', 'file minimp3.h', '43ca0d8b20ff6a03c69de11f355364fc290c0cb7', None),
    ('dr_flac', 'mackron/dr_libs', 'file dr_flac.h', 'dfe8377631000664666519fdb83da193fd8037f4', None),
    ('libfreeaptx', 'regularhunter/libfreeaptx', 'tag', '0.2.2', None),
    ('RNNoise', 'xiph/rnnoise', 'tag', 'v0.1.1', 'v0.2'),       # 0.2 is another, larger model: not what micdenoise.c is tuned to
    ('QR Code generator', 'nayuki/QR-Code-generator', 'tag', 'v1.8.0', None),
]


def get(url):
    req = urllib.request.Request(url, headers={'User-Agent': 'hassmic-tools', 'Accept': 'application/vnd.github+json'})
    token = os.environ.get('GH_TOKEN') or os.environ.get('GITHUB_TOKEN')
    if token and url.startswith(API + '/'):
        req.add_header('Authorization', f'Bearer {token}')
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.load(r)


def quoted(lines):
    """their words, as a code block: nothing in them is a link, a mention or Markdown here"""
    return ['    ' + l.replace('\t', ' ')[:160] for l in lines if l.strip()][:30]


def newer(api, repo, how, have, looked):
    """-> lines about what is newer there than HAVE and LOOKED, or []"""
    kind, _, arg = how.partition(' ')
    at = f'https://github.com/{repo}'
    if kind == 'release':
        rel = [r for r in get(f'{api}/repos/{repo}/releases?per_page=50')
               if r['tag_name'].startswith(arg) and not r['draft'] and not r['prerelease']]
        if not rel:
            raise SystemExit(f'{repo}: no release whose tag begins "{arg}"')
        new = max(rel, key=lambda r: r['published_at'])
        if new['tag_name'] in (have, looked):
            return []
        return [f'we have `{have}`, [{new["tag_name"]}]({at}/releases/tag/{new["tag_name"]}) is out since {new["published_at"][:10]}:', '',
                *quoted((new.get('body') or '').splitlines())]
    if kind == 'file':
        commits = get(f'{api}/repos/{repo}/commits?path={arg}&per_page=50')
        since = []
        for c in commits:
            if c['sha'] in (have, looked):
                break
            since.append(c)
        if not since:
            return []
        more = '' if len(since) < len(commits) else ' or more'
        return [f'`{arg}` here is of {have[:8]}; [{len(since)}{more} changes]({at}/commits/{since[0]["sha"]}/{arg}) since:', '',
                *quoted(f'{c["commit"]["committer"]["date"][:10]} {c["sha"][:8]} {c["commit"]["message"].splitlines()[0]}' for c in since)]
    tags = get(f'{api}/repos/{repo}/tags?per_page=1')
    if not tags:
        raise SystemExit(f'{repo}: no tags')
    new = tags[0]['name']
    return [] if new in (have, looked) else [f'we have `{have}`, the newest tag is [{new}]({at}/releases/tag/{new}).']


def main(argv=None, ours=OURS):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--report', metavar='FILE')
    ap.add_argument('--api', default=API, metavar='URL')
    a = ap.parse_args(argv)
    out = []
    for name, repo, how, have, looked in ours:
        have = have() if callable(have) else have
        said = newer(a.api, repo, how, have, looked)
        print(f'{name}: {"NEWER" if said else "current"} ({have if len(have) < 40 else have[:8]})')
        if said:
            out += [f'**{name}**: {said[0]}', *said[1:], '']
    text = ''
    if out:
        text = '\n'.join(['Code of others that is built into hassmic (`src/third_party/`) has a newer version. A fault mended there '
                          'is not mended on the Echos until the copy here is replaced.', '', *out,
                          'Taking one or leaving it: `tools/third-party.py` says how.']) + '\n'
        sys.stdout.write('\n' + text)
    if a.report:
        with open(a.report, 'w', encoding='utf-8') as f:
            f.write(text)
    return ATTENTION if text else 0


if __name__ == '__main__':
    sys.exit(main())
