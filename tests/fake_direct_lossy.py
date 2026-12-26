#!/usr/bin/env python3
"""Direct mode in a network that loses what is sent, on build/hassmic-host: a connection over which nothing gets through any more, and a name that
nobody answers for, cost a moment and not seconds, and a service that has a question and thinks is not asked again (http.c, struct http's race).
It needs a name server of its own, and makes itself a network and a resolv.conf for it (unshare)."""
import array, ctypes, datetime, math, os, re, signal, socket, struct, sys, tempfile, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from esphome_common import tls_files
from fake_direct_faults import Echo, now, play, text

OWN = "HASSMIC_LOSSY"
SETUP = """ip link set lo multicast on up && ip route add 224.0.0.0/4 dev lo && mount --make-rprivate / &&
echo "nameserver 127.0.0.1" > "$1" && mount --bind "$1" /etc/resolv.conf && shift && exec "$@" """
NAME = "services.example"


def lose(echo, port):
    """nothing that the Echo sends from PORT arrives any more, and nobody tells it: a filter at the service's end that drops all"""
    drop = ctypes.create_string_buffer(struct.pack("HBBI", 6, 0, 0, 0)); echo.lines[port].setsockopt(socket.SOL_SOCKET, 26, struct.pack("HP", 1, ctypes.addressof(drop)))       # SO_ATTACH_FILTER
def standing(echo):
    rows = [line.split() for line in open(f"/proc/{echo.proc.pid}/net/tcp").read().splitlines()[1:]]
    return [int(r[1].split(":")[1], 16) for r in rows if int(r[2].split(":")[1], 16) == echo.server.server_port and r[3] == "01"]
def alone(echo): echo.until(lambda: not standing(echo), "the connections closed", 25); echo.seen.clear(); echo.opened.clear(); echo.over.clear()
def paces(echo): return [[int(n) for n in m] for m in re.findall(r"the first sound (\d+) ms after the request: its words (\d+), the answer (\d+), the voice (\d+)", echo.log())]
def slow(echo): return [line for line in echo.log().splitlines() if "direct: slow:" in line and "/models" not in line]        # (of a question: the lists of models come at the start, with every other scene's)
def speak(echo, seconds=0.8):
    """the wake word and a short question"""
    echo.proc.send_signal(signal.SIGUSR1); echo.write("cap.raw", array.array("h", (int(9000 * math.sin(i * 0.15)) if i < 16000 * seconds else 0 for i in range(64000))).tobytes())
def answered(echo, timeout=40): echo.until(echo.said, "an answer", timeout); time.sleep(0.3); return paces(echo)[-1]


def lost(port):
    """The connection dies under each step of a question in turn"""
    ca, pem, _ = tls_files(tempfile.mkdtemp()); echo = Echo(port, lambda service, j: text("Fine."), tls=pem, HASSMIC_CA_FILE=ca)
    kinds = lambda: [s[0] for s in echo.seen]; using = lambda: lose(echo, echo.over[-1][1])
    try:
        echo.ask(); alone(echo); speak(echo); echo.until(lambda: standing(echo), "a connection")
        time.sleep(0.2)
        for p in standing(echo): lose(echo, p)
        total, words, _, _ = answered(echo); assert total < 2000 and kinds() == ["heard", "asked", "said"], (total, words, kinds()); said = slow(echo)
        assert len(said) == 1 and "/audio/transcriptions" in said[0] and "asked again 1 times" in said[0] and "over a new connection" in said[0], said
        yield "the connection that was made ahead is dead: the words go over another at once, and the log says so"
        alone(echo); echo.hear = using; speak(echo); _, _, answer, _ = answered(echo); echo.hear = lambda: None
        assert 200 < answer < 2000 and kinds() == ["heard", "asked", "said"], (answer, kinds()); yield "it dies before the AI is asked: asked over another, once"
        alone(echo); echo.brain = lambda service, j: (using(), text("Fine."))[1]; speak(echo); _, _, _, voice = answered(echo); echo.brain = lambda service, j: text("Fine.")
        assert 200 < voice < 2000 and kinds() == ["heard", "asked", "said"], (voice, kinds()); yield "it dies before the voice: the same"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def thinks(port):
    """An AI that takes four seconds, after quick ones"""
    ca, pem, _ = tls_files(tempfile.mkdtemp()); echo = Echo(port, lambda service, j: text("Fine."), tls=pem, HASSMIC_CA_FILE=ca)
    try:
        echo.ask(); echo.ask(); alone(echo); assert not slow(echo), slow(echo)
        echo.brain = lambda service, j: (time.sleep(4), text("Fine."))[1]; speak(echo); _, _, answer, _ = answered(echo)
        assert answer >= 4000 and len(echo.asked()) == 1 and len(echo.opened) == 1, (answer, len(echo.asked()), echo.opened)
        said = slow(echo); assert len(said) == 1 and re.search(r"/messages: an answer after 4\d\d\d ms \(usually \d+\): over a kept connection, 0 packets sent again", said[0]), said
        yield "an AI that thinks for long: asked once, over one connection, and the log says that it was not the network"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


def own_name(d):
    """a certificate for NAME, and the CA's (itself): files"""
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization as s
    from cryptography.hazmat.primitives.asymmetric import ec
    key = ec.generate_private_key(ec.SECP256R1()); name = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, NAME)]); t = datetime.datetime.now(datetime.timezone.utc); day = datetime.timedelta(1)
    c = (x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(key.public_key()).serial_number(x509.random_serial_number()).not_valid_before(t - day).not_valid_after(t + 9 * day)
         .add_extension(x509.BasicConstraints(True, None), True).add_extension(x509.SubjectAlternativeName([x509.DNSName(NAME)]), False).sign(key, hashes.SHA256()))
    ca, pem = os.path.join(d, "ca"), os.path.join(d, "pem"); crt = c.public_bytes(s.Encoding.PEM)
    with open(ca, "wb") as f: f.write(crt)
    with open(pem, "wb") as f: f.write(crt + key.private_bytes(s.Encoding.PEM, s.PrivateFormat.PKCS8, s.NoEncryption()))
    return ca, pem


def names(port):
    """The lookup of the service's name gets lost"""
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.bind(("127.0.0.1", 53)); deaf = threading.Event(); unheard = []
    def server():
        while True:
            q, who = u.recvfrom(512); end = q.index(b"\0", 12) + 5; is_a = struct.unpack(">H", q[end - 4:end - 2])[0] == 1; ours = b"services" in q
            if ours and deaf.is_set(): unheard.append(now()); continue
            u.sendto(q[:2] + b"\x81\x80\0\1" + (b"\0\1" if ours and is_a else b"\0\0") + bytes(4) + q[12:end] + (b"\xc0\x0c\0\1\0\1\0\0\0\0\0\4\x7f\0\0\1" if ours and is_a else b""), who)
    threading.Thread(target=server, daemon=True).start(); ca, pem = own_name(tempfile.mkdtemp())
    class Named(Echo): at = lambda self, service, host=NAME, server=None: Echo.at(self, service, host, server)
    echo = Named(port, lambda service, j: text("Fine."), tls=pem, HASSMIC_CA_FILE=ca)
    try:
        echo.ask(); alone(echo); deaf.set(); speak(echo); total = answered(echo)[0]
        assert unheard and total < 1500, (len(unheard), total); yield "a name server that says nothing: the address of last time serves"
    except BaseException: print(echo.log()[-3000:]); raise
    finally: echo.proc.kill()


if __name__ == "__main__":
    if OWN not in os.environ:
        os.execvpe("unshare", ["unshare", "-rnm", "sh", "-c", SETUP, "sh", os.path.join(tempfile.mkdtemp(), "resolv.conf"), sys.executable, *sys.argv], dict(os.environ, **{OWN: "1"}))
    play([lost, thinks, names], 26780)
