#!/bin/sh
# Speech on this computer for Echo Direct: installs helper/speech.py as a service.  Run again to update it.
#   sudo helper/install.sh            needs a Linux with systemd, 3 GB of disk and 2 GB of memory; no graphics card
#   sudo helper/install.sh remove     takes all of it away again
# Downloads uv (GitHub), with it Python and the packages of requirements.txt (PyPI), and the models (Hugging Face).
# This runs as root, so every file is named with its SHA-256, here or in requirements.txt, and one that is another
# file is deleted and nothing of it unpacked or run: whoever changes it on the way or where it lies gets nothing onto
# this computer.  Python itself uv checks the same way, against the list it comes with.
# A newer uv, model or package: its version (the models: their repository's commit) and checksums here, and
#   uv pip compile --generate-hashes --python-platform linux --python-version 3.12 requirements.in -o requirements.txt
# Afterwards the service has no way to the internet: echo-direct-speech.service allows it the home network only.
set -e
D=/opt/echo-direct UNIT=echo-direct-speech.service
UV=https://github.com/astral-sh/uv/releases/download/0.14.0
PARAKEET=https://huggingface.co/istupakov/parakeet-tdt-0.6b-v3-onnx/resolve/14bad591109f9512ad41f964d38c55b3c5d4a67e
VOICES=https://huggingface.co/rhasspy/piper-voices/resolve/6992629d6fdfcf57cbf19cae34e747a532a390f6/en/en_US
[ "$(id -u)" = 0 ] || { echo "run it with sudo"; exit 1; }
cd "$(dirname "$0")"
if [ "$1" = remove ]; then
    systemctl disable --now $UNIT || true
    rm -rf $D /etc/systemd/system/$UNIT; systemctl daemon-reload
    echo "removed"; exit 0
fi
# get SHA256 URL FILE: the file with that checksum, from there unless it is here already
get() {
    [ -f "$3" ] && [ "$(sha256sum < "$3" | cut -c1-64)" = "$1" ] && return 0
    echo "  ${3##*/}"
    curl -fsSL --retry 3 -o "$3.part" "$2"
    [ "$(sha256sum < "$3.part" | cut -c1-64)" = "$1" ] ||
        { rm -f "$3.part"; echo "$2 is not the file this installer knows (SHA-256 $1): deleted, nothing installed from it" >&2; exit 1; }
    mv "$3.part" "$3"
}

case $(uname -m) in
x86_64) uv=uv-x86_64-unknown-linux-gnu sum=5ef099434875a9c9178db4c6d058b829f9b0619aaf9258ee38dec848acc216b9;;
aarch64) uv=uv-aarch64-unknown-linux-gnu sum=8c02faed8eca1fba99194a9ee56c4795ff78d894bb28559cc2898257d7a88fef;;
*) echo "this needs a PC with an x86_64 or aarch64 processor, this one is $(uname -m)"; exit 1;;
esac
mkdir -p $D/bin $D/models/parakeet $D/models/voices
get $sum $UV/$uv.tar.gz $D/$uv.tar.gz
tar -xzf $D/$uv.tar.gz -C $D/bin --strip-components=1 --no-same-owner       # root's, not the user's it was packed by
export UV_PYTHON_INSTALL_DIR=$D/python UV_CACHE_DIR=$D/cache
$D/bin/uv venv -q --allow-existing --managed-python --python 3.12 $D/venv
# wheels only: a package that came as source would run its own build as root
$D/bin/uv pip install -q --python $D/venv/bin/python --require-hashes --only-binary :all: -r requirements.txt
rm -rf $D/cache

echo "models (once, about 900 MB):"
while read -r sum from file; do get $sum $from $D/models/$file; done << EOF
eaab520009b972fb278a2ecdadb80661031aac7d14cda8b23b6a89eefe1ddd1c $PARAKEET/config.json parakeet/config.json
d58544679ea4bc6ac563d1f545eb7d474bd6cfa467f0a6e2c1dc1c7d37e3c35d $PARAKEET/vocab.txt parakeet/vocab.txt
9aae7296cc0207f48dab8f983a8a359ec21cf7bdc224d0e70af1a817681cc441 $PARAKEET/encoder-model.int8.onnx parakeet/encoder-model.int8.onnx
4a4a463225c6fb65618ce2d26b4a38e825a372a170b7dcbc1cd23a3e6d6dc5b0 $PARAKEET/decoder_joint-model.int8.onnx parakeet/decoder_joint-model.int8.onnx
8c7ed7408e7a37602ad6aff4785f44ecb69616b0153ec6a23e920713eba51fac $VOICES/hfc_female/medium/en_US-hfc_female-medium.onnx.json voices/hfc_female.onnx.json
5b3d6e36a33a1eb0e50b54900c229127e3059400885eb5e8f128ff04b31cd73c $VOICES/hfc_female/medium/en_US-hfc_female-medium.onnx voices/hfc_female.onnx
d29061675e660113d51f81650e922134d94cab750271f9ce2bcb05121f925a60 $VOICES/ryan/medium/en_US-ryan-medium.onnx.json voices/ryan.onnx.json
33b53106e049f68a51f014e4fa10bf5a04e0f7d6668692dc05228cc4554c1d71 $VOICES/ryan/medium/en_US-ryan-medium.onnx voices/ryan.onnx
EOF

install -m 644 speech.py $D/speech.py
install -m 644 $UNIT /etc/systemd/system/$UNIT
chmod -R a+rX $D
systemctl daemon-reload
systemctl enable -q $UNIT; systemctl restart $UNIT
for i in $(seq 60); do curl -fs -o /dev/null http://127.0.0.1:8790/v1/models && break; sleep 1; done
curl -fs http://127.0.0.1:8790/v1/models > /dev/null || { journalctl -u $UNIT -n 20 --no-pager; exit 1; }
echo "ready: http://$(hostname -I | cut -d' ' -f1):8790/v1 is the address for the Echo's AI page"
