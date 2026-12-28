#!/usr/bin/env python3
"""Signal through the bridge (bridged/cmd/kmessaging-bridged, called the
daemon here), tried on the real network: two accounts of signal-cli
(https://github.com/AsamK/signal-cli) and no phone.

  A  registered in signal-cli; the daemon is linked to it as a second device
  B  registered in signal-cli too, or linked to a phone: the one A talks with

  tests/signal-live.py numbers +48... +48...   # A and B, once
  tests/signal-live.py link                    # the daemon linked to A, once
  tests/signal-live.py run [name...]           # the tests (or those named)
  tests/signal-live.py list                    # their names

Everything is kept in ~/.local/share/kmessaging-signal-test (or
KMESSAGING_SIGNAL_TEST), apart from any Kmessaging and signal-cli of yours.

Registering a number in signal-cli logs its Signal out on a phone, so A has to
be a spare one. B can be one you use on a phone: signal-cli is then linked to
it as another device (a QR code), and the tests' messages show on that phone.
Either you do yourself; "numbers" prints the commands.

The daemon: KMESSAGING_BRIDGED, else build-dist/bridge/kmessaging-bridged (no
package has it; without one the script says how to build it). signal-cli: SIGNAL_CLI, else the one in the PATH; Signal turns
away versions older than about two months.
"""
import base64, hashlib, json, os, queue, re, shutil, socket, struct, subprocess, sys, threading, time, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOME = os.environ.get("KMESSAGING_SIGNAL_TEST") or os.path.expanduser("~/.local/share/kmessaging-signal-test")
CLI = os.environ.get("SIGNAL_CLI") or shutil.which("signal-cli")
CLI_DATA = os.path.join(HOME, "signal-cli")
NUMBERS = os.path.join(HOME, "numbers.json")
WAIT = 45   # seconds for something to cross the network


class Failed(Exception):
    pass


class Skipped(Exception):
    pass


def check(ok, what):
    if not ok:
        raise Failed(what)


class Lines:
    """JSON lines over a socket: requests with their answers, the rest kept in the order it came"""

    def __init__(self, path):
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.connect(path)
        self.answers, self.news, self.changed = {}, [], threading.Condition()
        self.lock, self.last = threading.Lock(), 0
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.sock.makefile(encoding="utf-8"):
            msg = json.loads(line)
            with self.changed:
                if msg.get("id") is not None and ("result" in msg or "error" in msg):
                    self.answers[str(msg["id"])] = msg
                else:
                    self.news.append(msg)
                self.changed.notify_all()

    def ask(self, request, timeout=WAIT):
        with self.lock:
            self.last += 1
            key = self.last
            self.sock.sendall(json.dumps({**request, "id": key}).encode() + b"\n")
        with self.changed:
            if not self.changed.wait_for(lambda: str(key) in self.answers, timeout):
                raise Failed(f"no answer to {request['method']} in {timeout} s")
            answer = self.answers.pop(str(key))
        if answer.get("error"):
            raise Failed(f"{request['method']}: {hidden(json.dumps(answer['error'], ensure_ascii=False))}")
        return answer.get("result") or {}

    def mark(self):
        with self.changed:
            return len(self.news)

    def wait(self, since, find, what, timeout=WAIT):
        """the first of what came after `since` for which find() gives something"""
        end, at = time.monotonic() + timeout, since
        with self.changed:
            while True:
                while at < len(self.news):
                    got = find(self.news[at])
                    if got:
                        return got
                    at += 1
                left = end - time.monotonic()
                if left <= 0:
                    raise Failed(f"{what}: did not come in {timeout} s")
                self.changed.wait(left)


def numbers():
    try:
        with open(NUMBERS) as f:
            return json.load(f)
    except FileNotFoundError:
        sys.exit("First: tests/signal-live.py numbers <A> <B>")


def accounts():
    """signal-cli's own list of its accounts: their numbers and ids"""
    with open(os.path.join(CLI_DATA, "data", "accounts.json")) as f:
        return [a for a in json.load(f)["accounts"] if a.get("uuid")]


def hidden(text):
    """phone numbers out of what is printed"""
    return re.sub(r"\+\d{5,}(\d{2})", r"+…\1", text)


def process(command, name, sock, **env):
    if os.path.exists(sock):
        os.unlink(sock)
    log = open(os.path.join(HOME, name + ".log"), "w")
    p = subprocess.Popen(command, stdout=log, stderr=log, stdin=subprocess.DEVNULL, env={**os.environ, **env})
    for _ in range(150):
        if os.path.exists(sock):
            time.sleep(0.3)
            return p
        if p.poll() is not None:
            break
        time.sleep(0.2)
    p.kill()
    sys.exit(f"{name} did not start: see {log.name}")


class World:
    """both accounts and the daemon, running"""

    def __init__(self):
        if not CLI:
            sys.exit("signal-cli is not installed (or give it in SIGNAL_CLI): https://github.com/AsamK/signal-cli#installation")
        n = numbers()
        self.a, self.b = n["A"], n["B"]
        self.running = []
        run = os.path.join(HOME, "run")
        os.makedirs(run, mode=0o700, exist_ok=True)
        cli_sock, sock = os.path.join(run, "signal-cli"), os.path.join(run, "bridged")
        self.running.append(process([CLI, "--config", CLI_DATA, "daemon", "--socket", cli_sock, "--no-receive-stdout",
                                     "--receive-mode", "on-connection"], "signal-cli", cli_sock))
        self.cli = Lines(cli_sock)
        # (a stranger's message comes without their number: known by the id)
        self.a_id = next(x["uuid"] for x in accounts() if x["number"] == self.a)
        self.running.append(process([daemon(), "--data", os.path.join(HOME, "bridged"), "--socket", sock], "bridged", sock))
        self.km = Lines(sock)

    def stop(self):
        for p in self.running:
            p.terminate()
        for p in self.running:
            try:
                p.wait(15)
            except subprocess.TimeoutExpired:
                p.kill()

    # ---- signal-cli
    def rpc(self, account, method, timeout=WAIT, **params):
        return self.cli.ask({"jsonrpc": "2.0", "method": method, "params": {"account": account, **params}}, timeout)

    def at_b(self, since, find, what):
        """an envelope B got from A"""
        def look(msg):
            p = msg.get("params") or {}
            p = p.get("result") or p
            e = p.get("envelope") or {}
            if p.get("account") == self.b and e.get("sourceUuid") == self.a_id:
                return find(e)
        return self.cli.wait(since, look, what + " at B")

    # ---- the daemon
    def ask(self, method, timeout=WAIT, **params):
        return self.km.ask({"method": method, "params": {"network": "signal", **params}}, timeout)

    def event(self, since, find, what):
        """an event in one of the daemon's chats"""
        def look(msg):
            u = msg.get("update")
            if u == "event" and msg.get("network") == "signal":
                e = msg["event"]
                return e if find(e, e.get("edited") or e.get("content") or {}) else None
        return self.km.wait(since, look, what + " in Kmessaging")

    def room(self):
        """A's chat with B, opened as the app does it"""
        if not getattr(self, "_room", None):
            found = self.ask("search_people", query=self.b)["people"]
            check(found, "B is not found by the phone number")
            self._room = found[0].get("room") or self.ask("start_chat", user=found[0]["id"])["room"]
        return self._room


def daemon():
    path = os.environ.get("KMESSAGING_BRIDGED")
    for p in [path] if path else [os.path.join(ROOT, "build-dist", "bridge", "kmessaging-bridged")]:
        if os.path.exists(p):
            return p
    sys.exit("No bridge program (or give it in KMESSAGING_BRIDGED). Build it, in bridged/:\n"
             "  CGO_LDFLAGS=-L$(../packaging/libsignal.sh ../build-dist/cache/libsignal | tail -1) \\\n"
             "    go build -tags signal -o ../build-dist/bridge/kmessaging-bridged ./cmd/kmessaging-bridged")


# ------------------------------------------------------------------ files

def picture(name, colour):
    """a small PNG of one colour"""
    path = os.path.join(HOME, "run", name)
    w = h = 64
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    rows = b"".join(b"\0" + bytes(colour) * w for _ in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    return path


def digest(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def cli_file(w, attachment):
    """the content of a file B got"""
    got = w.rpc(w.b, "getAttachment", id=attachment["id"], recipient=w.a)
    return hashlib.sha256(base64.b64decode(got["data"] if isinstance(got, dict) else got)).hexdigest()


# ------------------------------------------------------------------ tests

TESTS = {}


def test(f):
    TESTS[f.__name__] = f
    return f


def unique(text):
    return f"{text} {int(time.time() * 1000) % 100000000}"


def from_a(w, text=None):
    """a message sent in Kmessaging, as B got it: (its event here, its time)"""
    text = text or unique("from A")
    since = w.cli.mark()
    event = w.ask("send", room=w.room(), text=text)["event"]
    e = w.at_b(since, lambda e: e if (e.get("dataMessage") or {}).get("message") == text else None, "the message")
    return event, e["dataMessage"]["timestamp"]


def from_b(w, text=None):
    """a message B sent, as Kmessaging got it: (the event, its time)"""
    text = text or unique("from B")
    since = w.km.mark()
    ts = w.rpc(w.b, "send", recipient=[w.a], message=text)["timestamp"]
    return w.event(since, lambda e, c: not e["from_me"] and c.get("body") == text, "the message"), ts


@test
def text_out(w):
    from_a(w, unique("zażółć gęślą jaźń 😀"))


@test
def text_in(w):
    e, _ = from_b(w, unique("zażółć gęślą jaźń 😀"))
    check(e["sender_name"], "the sender has no name")


@test
def own_from_phone(w):
    """what A writes on the first device shows here as A's own"""
    w.room()
    text, since = unique("from the phone"), w.km.mark()
    w.rpc(w.a, "send", recipient=[w.b], message=text)
    e = w.event(since, lambda e, c: c.get("body") == text, "the message")
    check(e["from_me"], "it shows as someone else's")


@test
def long_text_out(w):
    """over 2 KB Signal takes the rest as a file"""
    from_a(w, unique("ż" * 3000))


@test
def reply_out(w):
    e, ts = from_b(w)
    text, since = unique("reply"), w.cli.mark()
    w.ask("send", room=e["room"], text=text, reply_to=e["id"])
    got = w.at_b(since, lambda e: e.get("dataMessage") if (e.get("dataMessage") or {}).get("message") == text else None, "the reply")
    check((got.get("quote") or {}).get("id") == ts, "the reply does not point at the message")


@test
def reply_in(w):
    event, ts = from_a(w)
    text, since = unique("reply"), w.km.mark()
    w.rpc(w.b, "send", recipient=[w.a], message=text, quoteTimestamp=ts, quoteAuthor=w.a, quoteMessage="x")
    e = w.event(since, lambda e, c: c.get("body") == text, "the reply")
    check((e.get("reply_to") or {}).get("id") == event, "the reply does not point at the message")


@test
def reaction_out(w):
    e, ts = from_b(w)
    since = w.cli.mark()
    w.ask("react", room=e["room"], event=e["id"], key="👍")
    find = lambda gone: lambda e: (lambda r: r.get("emoji") == "👍" and r.get("targetSentTimestamp") == ts
                                   and bool(r.get("isRemove")) == gone)((e.get("dataMessage") or {}).get("reaction") or {})
    w.at_b(since, find(False), "the reaction")
    w.ask("react", room=e["room"], event=e["id"], key="👍", remove=True)
    w.at_b(since, find(True), "taking the reaction back")


@test
def reaction_in(w):
    event, ts = from_a(w)
    since = w.km.mark()
    w.rpc(w.b, "sendReaction", recipient=[w.a], emoji="❤️", targetAuthor=w.a, targetTimestamp=ts)
    w.event(since, lambda e, c: e["id"] == event and e.get("reactions"), "the reaction")


@test
def edit_out(w):
    event, ts = from_a(w)
    text, since = unique("edited"), w.cli.mark()
    w.ask("edit", room=w.room(), event=event, text=text)
    got = w.at_b(since, lambda e: e.get("editMessage") if ((e.get("editMessage") or {}).get("dataMessage") or {}).get("message") == text else None, "the edit")
    check(got["targetSentTimestamp"] == ts, "another message was edited")


@test
def edit_in(w):
    e, ts = from_b(w)
    text, since = unique("edited"), w.km.mark()
    w.rpc(w.b, "send", recipient=[w.a], message=text, editTimestamp=ts)
    w.event(since, lambda x, c: x["id"] == e["id"] and c.get("body", "").endswith(text), "the edit")


@test
def delete_out(w):
    event, ts = from_a(w)
    since = w.cli.mark()
    w.ask("redact", room=w.room(), event=event)
    w.at_b(since, lambda e: ((e.get("dataMessage") or {}).get("remoteDelete") or {}).get("targetTimestamp") == ts, "the deletion")


@test
def delete_in(w):
    e, ts = from_b(w)
    since = w.km.mark()
    w.rpc(w.b, "remoteDelete", recipient=[w.a], targetTimestamp=ts)
    w.km.wait(since, lambda m: (m.get("update") == "event_removed" and m.get("event") == e["id"])
              or (m.get("update") == "event" and m["event"]["id"] == e["id"] and m["event"].get("redacted")), "the deletion in Kmessaging")


@test
def photo_out(w):
    path, since = picture("photo.png", (200, 80, 40)), w.cli.mark()
    w.ask("send_media", room=w.room(), path=path, mime="image/png", kind="image", caption="a photo", width=64, height=64)
    got = w.at_b(since, lambda e: (e.get("dataMessage") or {}) if (e.get("dataMessage") or {}).get("attachments") else None, "the photo")
    check(got.get("message") == "a photo", "the caption is lost")
    check(got["attachments"][0]["contentType"] == "image/png", "it is not a PNG any more")
    check(cli_file(w, got["attachments"][0]) == digest(path), "the file is not the same")


@test
def photo_in(w):
    w.room()
    path, since = picture("photo.png", (40, 80, 200)), w.km.mark()
    w.rpc(w.b, "send", recipient=[w.a], message="a photo", attachments=[path])
    e = w.event(since, lambda e, c: c.get("msgtype") == "m.image" and not e["from_me"], "the photo")
    check(e["content"].get("body") == "a photo", "the caption is lost")
    check(e.get("media_path") and digest(e["media_path"]) == digest(path), "the file is not the same")


@test
def file_out(w):
    path, since = os.path.join(HOME, "run", "notes.txt"), w.cli.mark()
    with open(path, "w") as f:
        f.write("notes\n" * 100)
    w.ask("send_media", room=w.room(), path=path, mime="text/plain", kind="file")
    got = w.at_b(since, lambda e: ((e.get("dataMessage") or {}).get("attachments") or [None])[0], "the file")
    check(got.get("filename") == "notes.txt", f"its name is {got.get('filename')}")
    check(cli_file(w, got) == digest(path), "the file is not the same")


@test
def album_out(w):
    """photos sent together are one message (internal/album/signal.go)"""
    paths, since = [picture(f"album{i}.png", (60 * i, 90, 120)) for i in range(4)], w.cli.mark()
    events = w.ask("send_album", room=w.room(), caption="an album",
                   files=[{"path": p, "mime": "image/png", "kind": "image"} for p in paths])["events"]
    check(len(events) == 4, "not four photos in the chat")
    got = w.at_b(since, lambda e: e.get("dataMessage") if (e.get("dataMessage") or {}).get("attachments") else None, "the album")
    check(len(got["attachments"]) == 4, f"{len(got['attachments'])} photos in the message, not 4")
    check(got.get("message") == "an album", "the caption is lost")
    check([cli_file(w, a) for a in got["attachments"]] == [digest(p) for p in paths], "not the same photos in the same order")
    # taking one back takes the message, its photos being one here
    w.ask("redact", room=w.room(), event=events[0])
    w.at_b(since, lambda e: ((e.get("dataMessage") or {}).get("remoteDelete") or {}).get("targetTimestamp") == got["timestamp"], "the album's deletion")


@test
def album_in(w):
    w.room()
    paths, since = [picture(f"album{i}.png", (90, 60 * i, 120)) for i in range(3)], w.km.mark()
    w.rpc(w.b, "send", recipient=[w.a], message="an album", attachments=paths)
    seen = {}
    def look(e, c):
        if c.get("msgtype") == "m.image" and not e["from_me"] and e.get("media_path"):
            seen[e["id"]] = digest(e["media_path"])
        return len(seen) == 3
    w.event(since, look, "the album")
    check(sorted(seen.values()) == sorted(digest(p) for p in paths), "not the same photos")


@test
def voice_out(w):
    """AAC, as the app makes it, marked as a voice message"""
    if not shutil.which("ffmpeg"):
        raise Skipped("needs the ffmpeg program to make a recording")
    path, since = os.path.join(HOME, "run", "voice.aac"), w.cli.mark()
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "sine=440:duration=2", "-c:a", "aac", path], check=True)
    w.ask("send_media", room=w.room(), path=path, mime="audio/aac", kind="voice")
    got = w.at_b(since, lambda e: ((e.get("dataMessage") or {}).get("attachments") or [None])[0], "the voice message")
    check(got["contentType"] == "audio/aac", f"it is {got['contentType']}")
    if "isVoiceNote" in got:
        check(got["isVoiceNote"], "it is not marked as a voice message")


@test
def voice_in(w):
    """a voice message from somebody plays in Kmessaging and is marked as one"""
    if not shutil.which("ffmpeg"):
        raise Skipped("needs the ffmpeg program to make a recording")
    w.room()
    path, since = os.path.join(HOME, "run", "voice-in.aac"), w.km.mark()
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "sine=660:duration=2", "-c:a", "aac", path], check=True)
    w.rpc(w.b, "send", recipient=[w.a], attachments=[path], voiceNote=True)
    e = w.event(since, lambda e, c: not e["from_me"] and c.get("msgtype") in ("m.audio", "m.file", "m.notice"), "the voice message")
    check(e["content"]["msgtype"] == "m.audio", f"it came as {e['content']['msgtype']}")
    check("org.matrix.msc3245.voice" in e["content"], "it is not marked as a voice message")
    # what the app plays: the whole recording, not only its start
    out = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", e["media_path"]],
                         capture_output=True, text=True, check=True).stdout
    check(1.8 < float(out) < 2.5, f"it lasts {out.strip()} s")


@test
def typing_out(w):
    since = w.cli.mark()
    w.ask("typing", room=w.room(), typing=True)
    w.at_b(since, lambda e: (e.get("typingMessage") or {}).get("action") == "STARTED", "typing")
    w.ask("typing", room=w.room(), typing=False)


@test
def typing_in(w):
    room, since = w.room(), w.km.mark()
    w.rpc(w.b, "sendTyping", recipient=[w.a])
    w.km.wait(since, lambda m: m.get("update") == "typing" and m.get("room") == room, "typing in Kmessaging")


@test
def read_out(w):
    e, ts = from_b(w)
    since = w.cli.mark()
    w.ask("read", room=e["room"], event=e["id"])
    w.at_b(since, lambda e: (lambda r: r.get("isRead") and ts in (r.get("timestamps") or []))(e.get("receiptMessage") or {}), "the read receipt")


@test
def read_in(w):
    _, ts = from_a(w)
    room, since = w.room(), w.km.mark()
    w.rpc(w.b, "sendReceipt", recipient=w.a, targetTimestamp=ts, type="read")
    w.km.wait(since, lambda m: m.get("update") == "receipt" and m.get("room") == room, "the read receipt in Kmessaging")


@test
def group(w):
    """made in Kmessaging, written in from both sides, left by B"""
    name, since = unique("test"), w.cli.mark()
    b = w.ask("search_people", query=w.b)["people"][0]["id"]
    room = w.ask("create_group", users=[b], name=name)["room"]
    text = unique("to the group")
    w.ask("send", room=room, text=text)
    got = w.at_b(since, lambda e: e.get("dataMessage") if (e.get("dataMessage") or {}).get("message") == text else None, "the group's message")
    gid = got["groupInfo"]["groupId"]
    groups = {g["id"]: g for g in w.rpc(w.b, "listGroups")}
    check(groups[gid]["name"] == name, f"B sees the group as {groups[gid]['name']}")
    if not groups[gid]["isMember"]:
        w.rpc(w.b, "updateGroup", groupId=gid)   # the invitation taken
    text, since = unique("from the group"), w.km.mark()
    w.rpc(w.b, "send", groupId=gid, message=text)
    e = w.event(since, lambda e, c: c.get("body") == text, "the group's message")
    check(e["room"] == room, "it came to another chat")
    w.rpc(w.b, "quitGroup", groupId=gid)


# ------------------------------------------------------------------ commands

def cmd_numbers(a, b):
    for n in (a, b):
        if not re.fullmatch(r"\+\d{8,15}", n):
            sys.exit(f"Not a number with its country code: {n}")
    if a == b:
        sys.exit("Two different numbers are needed")
    os.makedirs(CLI_DATA, mode=0o700, exist_ok=True)
    os.chmod(HOME, 0o700)
    with open(NUMBERS, "w") as f:
        json.dump({"A": a, "B": b}, f)
    c = f"{CLI or 'signal-cli'} --config {CLI_DATA}"
    print("Now register both. Each logs that number's Signal out on a phone, if it has one!\n"
          "Is B in use on a phone? Then do not register it, link it instead: this shows a QR code to scan\n"
          "in Signal > Settings > Linked devices. While the tests run, signal-cli also gets that\n"
          "account's other messages and files, into the folder of the tests:\n\n"
          # (its native build draws the code in question marks: qrencode does it)
          f"  {c} link -n 'Kmessaging test' | xargs -L1 qrencode -t ansiutf8\n\n"
          "The captcha: https://signalcaptchas.org/registration/generate.html, then the address of its\n"
          "\"Open Signal\" link (signalcaptcha://...).\n")
    for n in (a, b):
        c = f"{CLI or 'signal-cli'} --config {CLI_DATA} -a {n}"
        print(f"  {c} register --captcha 'signalcaptcha://...'\n  {c} verify <the code from the SMS>\n"
              f"  {c} updateProfile --given-name 'Test {'A' if n == a else 'B'}'\n")
    print("Then: tests/signal-live.py link")


def cmd_link(w):
    logins = [n for n in w.km.ask({"method": "hello"})["networks"] if n["name"] == "signal"]
    check(logins, "this daemon is built without Signal")
    check(not logins[0].get("failed"), f"Signal did not start: {logins[0].get('failed')}")
    if logins[0].get("logins"):
        print("Already linked.")
        return
    got = w.ask("login_start", flow=logins[0]["flows"][0]["id"])
    code = got["step"]["display_and_wait"]
    check(code["type"] == "qr" and code["data"].startswith("sgnl://"), "the login shows no QR code")
    done = queue.Queue()
    def wait():
        try:
            done.put(w.km.ask({"method": "login_wait", "params": {"process": got["process"]}}, 120))
        except Failed as e:
            done.put(e)
    threading.Thread(target=wait, daemon=True).start()
    w.rpc(w.a, "addDevice", uri=code["data"], timeout=60)
    end = done.get(timeout=130)
    if isinstance(end, Exception):
        raise end
    check(end["step"]["type"] == "complete", f"the login stopped at {end['step']['type']}")
    print("Linked. Now: tests/signal-live.py run")


def cmd_run(w, names):
    for n in names:
        if n not in TESTS:
            sys.exit(f"No test {n} (tests/signal-live.py list)")
    net = [n for n in w.km.ask({"method": "hello"})["networks"] if n["name"] == "signal"]
    check(net and net[0].get("logins"), "the daemon is not linked: tests/signal-live.py link")
    time.sleep(5)   # what waited on the server
    bad = 0
    for name in names or TESTS:
        start = time.monotonic()
        try:
            TESTS[name](w)
            say = "ok"
        except Skipped as e:
            say = f"skipped: {e}"
        except (Failed, KeyError, IndexError, TypeError) as e:
            bad += 1
            say = "FAILED: " + hidden(str(e) if isinstance(e, Failed) else repr(e))
        print(f"{name:16} {time.monotonic() - start:5.1f} s  {say}", flush=True)
        time.sleep(0.5)   # Signal slows down who writes too fast
    print(f"\n{'All passed' if not bad else str(bad) + ' failed'}; logs: {HOME}/*.log")
    return bad


def main(args):
    if args[:1] == ["list"]:
        for n, f in TESTS.items():
            print(f"{n:16} {(f.__doc__ or '').splitlines()[0] if f.__doc__ else ''}")
        return 0
    if args[:1] == ["numbers"] and len(args) == 3:
        cmd_numbers(*args[1:])
        return 0
    if args[:1] not in (["link"], ["run"]):
        sys.exit(__doc__)
    w = World()
    try:
        return cmd_link(w) or 0 if args[0] == "link" else min(cmd_run(w, args[1:]), 1)
    except Failed as e:
        print("FAILED: " + hidden(str(e)))
        return 1
    finally:
        w.stop()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
