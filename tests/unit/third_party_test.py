#!/usr/bin/env python3
"""tools/third-party.py against a stand-in GitHub: when it asks for attention, and that their words stay words."""
import contextlib, importlib.util, io, os, sys, tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
spec = importlib.util.spec_from_file_location('third_party', os.path.join(ROOT, 'tools', 'third-party.py'))
tp = importlib.util.module_from_spec(spec); spec.loader.exec_module(tp)
fails = 0


def check(what, ok):
    global fails
    print(('ok   ' if ok else 'FAIL ') + what); fails += not ok


def rel(tag, when, body='', pre=False): return dict(tag_name=tag, published_at=when, body=body, draft=False, prerelease=pre)
def commit(sha, text): return dict(sha=sha * 40, commit=dict(committer=dict(date='2026-12-11T00:00:00Z'), message=text))


THERE = {
    'a/tls/releases': [rel('tls-4.3.0', '2026-11-16'), rel('tls-3.6.8', '2026-11-15'), rel('tls-3.6.7', '2026-07-07'), rel('tls-3.6.9', '2026-12-01', pre=True)],
    'a/sign/releases': [rel('4.0.2', '2023-09-03'), rel('4.0.3', '2026-06-15', '- Fixed timing leak.\n@somebody [x](http://evil)\n```\n# big')],
    'a/mp3/commits': [commit('c', 'Stop reads past the end\n\nmore'), commit('b', 'Fix UB'), commit('a', 'older')],
    'a/noise/tags': [dict(name='v0.2')],
}
tp.get = lambda url: THERE['/'.join(url.split('?')[0].split('/')[-3:])]


def run(*ours):
    out = io.StringIO()
    with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(out):
        rc = tp.main(['--report', os.path.join(d, 'r.md')], ours=list(ours))
        return rc, open(os.path.join(d, 'r.md')).read()


rc, text = run(('TLS', 'a/tls', 'release tls-3.6.', lambda: 'tls-3.6.8', None), ('Sign', 'a/sign', 'release', '4.0.3', None),
               ('MP3', 'a/mp3', 'file minimp3.h', 'c' * 40, None), ('Noise', 'a/noise', 'tag', 'v0.2', None))
check('all of it the newest: nothing said, exit 0 (another line\'s release and a prerelease do not count)', rc == 0 and text == '')
rc, text = run(('TLS', 'a/tls', 'release tls-3.6.', lambda: 'tls-3.6.7', None))
check('a newer release of our line: said, exit 3', rc == 3 and 'we have `tls-3.6.7`' in text and 'tls-3.6.8' in text and '4.3.0' not in text)
rc, text = run(('Sign', 'a/sign', 'release', '4.0.2', None))
check('its notes come along', rc == 3 and '    - Fixed timing leak.' in text)
check('as a code block: no mention, link or fence of theirs is one here', all(l.startswith('    ') for l in text.split('\n') if 'somebody' in l or '```' in l or '# big' in l))
rc, text = run(('MP3', 'a/mp3', 'file minimp3.h', 'a' * 40, None))
check('a file: the changes since ours, their first lines', rc == 3 and '2 changes' in text and 'Stop reads past the end' in text and 'Fix UB' in text and 'older' not in text and 'more' not in text.split('since:')[1])
rc, text = run(('MP3', 'a/mp3', 'file minimp3.h', 'f' * 40, None))
check('ours not among them: says there may be more', rc == 3 and '3 or more changes' in text)
rc, text = run(('Noise', 'a/noise', 'tag', 'v0.1.1', None))
check('a newer tag: said', rc == 3 and 'v0.2' in text)
rc, text = run(('Noise', 'a/noise', 'tag', 'v0.1.1', 'v0.2'), ('MP3', 'a/mp3', 'file minimp3.h', 'a' * 40, 'c' * 40), ('Sign', 'a/sign', 'release', '4.0.2', '4.0.3'))
check('looked at and left: quiet until there is a newer one', rc == 0 and text == '')
check('the list names what src/third_party holds', {r for _, r, *_ in tp.OURS} >= {'Mbed-TLS/mbedtls', 'LoupVaillant/Monocypher', 'lieff/minimp3', 'mackron/dr_libs'} and tp.mbedtls().startswith('mbedtls-3.'))
sys.exit(1 if fails else 0)
