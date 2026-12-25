#!/bin/sh
# Speech on this computer for Echo Direct: installs helper/speech.py as a service.  Run again to update it.
#   sudo helper/install.sh            needs a Linux with systemd, 3 GB of disk and 2 GB of memory; no graphics card
#   sudo helper/install.sh remove     takes all of it away again
# Downloads uv's Python, the packages of requirements.txt, and the models (Hugging Face).  Afterwards the service has
# no way to the internet: echo-direct-speech.service allows it the home network only.
set -e
D=/opt/echo-direct UNIT=echo-direct-speech.service PARAKEET=https://huggingface.co/istupakov/parakeet-tdt-0.6b-v3-onnx/resolve/main
VOICES=https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US
[ "$(id -u)" = 0 ] || { echo "run it with sudo"; exit 1; }
cd "$(dirname "$0")"
if [ "$1" = remove ]; then
    systemctl disable --now $UNIT || true
    rm -rf $D /etc/systemd/system/$UNIT; systemctl daemon-reload
    echo "removed"; exit 0
fi
get() { [ -s "$2" ] || { echo "  $(basename "$2")"; curl -fsSL --retry 3 -o "$2.part" "$1"; mv "$2.part" "$2"; }; }

mkdir -p $D/models/parakeet $D/models/voices
export UV_PYTHON_INSTALL_DIR=$D/python UV_CACHE_DIR=$D/cache UV_INSTALL_DIR=$D/bin UV_NO_MODIFY_PATH=1
[ -x $D/bin/uv ] || curl -fsSL https://astral.sh/uv/install.sh | sh
$D/bin/uv venv -q --allow-existing --managed-python --python 3.12 $D/venv
$D/bin/uv pip install -q --python $D/venv/bin/python -r requirements.txt
rm -rf $D/cache

echo "models (once, about 900 MB):"
for f in config.json vocab.txt encoder-model.int8.onnx decoder_joint-model.int8.onnx; do get $PARAKEET/$f $D/models/parakeet/$f; done
for v in hfc_female ryan; do for x in onnx.json onnx; do
    get $VOICES/$v/medium/en_US-$v-medium.$x $D/models/voices/$v.$x
done; done

install -m 644 speech.py $D/speech.py
install -m 644 $UNIT /etc/systemd/system/$UNIT
chmod -R a+rX $D
systemctl daemon-reload
systemctl enable -q $UNIT; systemctl restart $UNIT
for i in $(seq 60); do curl -fs -o /dev/null http://127.0.0.1:8790/v1/models && break; sleep 1; done
curl -fs http://127.0.0.1:8790/v1/models > /dev/null || { journalctl -u $UNIT -n 20 --no-pager; exit 1; }
echo "ready: http://$(hostname -I | cut -d' ' -f1):8790/v1 is the address for the Echo's AI page"
