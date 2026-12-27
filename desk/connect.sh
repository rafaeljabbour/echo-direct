#!/bin/sh
# Connects the coding agents on this computer to an Echo: fetches the desk and runs its "connect".  The Echo's page gives the line:
#
#   curl -fsSL <source>/desk/connect.sh | sh -s -- <source> <the Echo's address> <code>
#
# <source> is the Echo's own version on GitHub, by its commit, so the desk is the one that belongs to it.  Where there is no
# Python 3.8 or later, uv brings one, into ~/.echo-desk alone: its release from GitHub, checked against the checksum here.
set -eu
src=$1 at=$2 code=$3
home="$HOME/.echo-desk"; mkdir -p "$home"; chmod 700 "$home"
curl -fsSL "$src/desk/desk.py" -o "$home/desk.py.new"; mv "$home/desk.py.new" "$home/desk.py"

py=
for p in python3 python; do
    if command -v "$p" >/dev/null 2>&1 && "$p" -c 'import sys; sys.exit(sys.version_info < (3, 8))' 2>/dev/null; then py=$(command -v "$p"); break; fi
done
if [ -z "$py" ]; then
    uv=0.14.0
    case "$(uname -s) $(uname -m)" in
        "Linux x86_64") file=uv-x86_64-unknown-linux-musl sum=faea6f7a44be208b108a0356a889cad02491e558920276c8622cf8c9d2caca08 ;;
        "Linux aarch64" | "Linux arm64") file=uv-aarch64-unknown-linux-musl sum=b2e6fd5c9810c7a510850c23d53b673c46c38cbdf88c20c20a4e2f2fcc6c699c ;;
        "Darwin x86_64") file=uv-x86_64-apple-darwin sum=07fdb9ee2c47f75a690aa112499a47795d16f4d4c6003e1fb039d129a7f75f45 ;;
        "Darwin arm64") file=uv-aarch64-apple-darwin sum=9f29a3f22aff771cb5695eb5e3f77e359177e6d09ea0278b0aa3928ec6b63fb1 ;;
        *) echo "desk: there is no Python 3.8 or later here, and none that I can fetch for $(uname -s) $(uname -m). Install Python, then paste the line again." >&2; exit 1 ;;
    esac
    echo "desk: no Python here, so I fetch one into $home (with uv $uv, from GitHub)"
    curl -fsSL "${DESK_UV:-https://github.com/astral-sh/uv/releases/download}/$uv/$file.tar.gz" -o "$home/uv.tar.gz"
    got=$( (sha256sum "$home/uv.tar.gz" 2>/dev/null || shasum -a 256 "$home/uv.tar.gz") | cut -d' ' -f1)
    if [ "$got" != "$sum" ]; then rm -f "$home/uv.tar.gz"; echo "desk: what came is not uv $uv (its checksum differs). Nothing was run." >&2; exit 1; fi
    tar -xzf "$home/uv.tar.gz" -C "$home" --strip-components 1 "$file/uv"; rm -f "$home/uv.tar.gz"
    export UV_PYTHON_INSTALL_DIR="$home/python"         # (and nothing of it anywhere else: no cache, no command on the PATH)
    "$home/uv" python install -q --no-cache --no-bin 3.13
    py=$("$home/uv" python find --managed-python --no-project 3.13)
fi

export DESK_SOURCE="$src" DESK_CODE="$code"         # (not as an argument, which every user of this computer could read while the question stands)
# Its one question is answered at the keyboard, also when this script itself came through a pipe.  No keyboard: no answer, and nothing changes
if [ -t 0 ]; then exec "$py" "$home/desk.py" connect "$at"; fi
if (: </dev/tty) 2>/dev/null; then exec "$py" "$home/desk.py" connect "$at" </dev/tty; fi
exec "$py" "$home/desk.py" connect "$at" </dev/null
