"""What the program does on Windows, in ways a person or an agent uses it. Run on Windows after a release build:

    python -I tools/windows_app.py commands OUT      shot, pdf, inspect, patch and paths as Windows writes them
    python -I tools/windows_app.py server OUT        serve, api, mcp, a file that changes on disk, and what must be refused
    python -I tools/windows_app.py window OUT        the window, with real input (SendInput) and pictures of the screen

OUT is a folder for pictures and logs. Everything else is made in a scratch folder with a home of its own. The mouse and the
keyboard of the session are used: do not run `window` while somebody works on the machine.
"""
import base64, json, os, re, shutil, socket, subprocess, sys, tempfile, time, urllib.error, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / "target" / "release" / "napkin.exe"
failures = []


def check(what, ok, more=""):
    print(("ok    " if ok else "FAIL  ") + what + (f"  {more}" if more != "" and not ok else ""), flush=True)
    if not ok:
        failures.append(what)
    return ok


def wait(what, ask, seconds=20.0, every=0.1):
    end = time.monotonic() + seconds
    last = None
    while time.monotonic() < end:
        last = ask()
        if last:
            check(what, True)
            return last
        time.sleep(every)
    check(what, False, "timed out")
    return last


class Scratch:
    def __init__(self, out):
        self.out = Path(out).resolve()
        self.out.mkdir(parents=True, exist_ok=True)
        self.dir = Path(tempfile.mkdtemp(prefix="napkin test ")).resolve()
        self.deck = self.dir / "Übersicht 日本"
        shutil.copytree(ROOT / "examples" / "demo-deck", self.deck, ignore=shutil.ignore_patterns(".canvas-data"))
        self.env = dict(os.environ, USERPROFILE=str(self.dir), NAPKIN_HOME=str(self.dir / ".napkin"), NAPKIN_NO_UPDATE_CHECK="1")

    def run(self, *args, cwd=None, given=None):
        done = subprocess.run([str(EXE), *map(str, args)], cwd=cwd or self.deck, env=self.env, input=given, capture_output=True, timeout=120)
        return done.returncode, done.stdout.decode("utf-8", "replace"), done.stderr.decode("utf-8", "replace")

    def close(self):
        shutil.rmtree(self.dir, ignore_errors=True)


def size_of_png(path):
    head = Path(path).read_bytes()[:24]
    return (int.from_bytes(head[16:20], "big"), int.from_bytes(head[20:24], "big")) if head[:4] == b"\x89PNG" else None


# -- commands ----------------------------------------------------------------------------------


def commands(s):
    code, out, err = s.run("--version")
    check("--version", code == 0 and re.search(r"\d+\.\d+\.\d+", out), out + err)
    code, out, err = s.run()
    check("a bare start in a terminal prints the help", "Usage: napkin <COMMAND>" in out + err, out + err)
    cover = s.out / "cover.png"
    code, out, err = s.run("shot", r".\01-cover.html", "-o", cover)
    check("shot, with a relative path and a drive", code == 0 and size_of_png(cover) is not None, out + err)
    code, out, err = s.run("shot", str(s.deck / "02-overview.html").upper(), "-o", s.out / "overview.png")
    check("shot, in other letters", code == 0 and size_of_png(s.out / "overview.png") is not None, out + err)
    code, out, err = s.run("shot", ROOT / "examples" / "tideline" / "01-brand.html", "-o", s.out / "brand.png")
    check("shot of a page with pictures", code == 0, out + err)
    code, out, err = s.run("shot", "01-cover.html", "-o", "out.png")
    check("shot into the current folder", code == 0 and (s.deck / "out.png").exists(), out + err)
    (s.deck / "out.png").unlink(missing_ok=True)
    pdf = s.out / "deck.pdf"
    code, out, err = s.run("pdf", ".", "-o", pdf)
    check("pdf", code == 0 and pdf.read_bytes()[:5] == b"%PDF-", out + err)
    code, out, err = s.run("inspect", "02-overview.html")
    (s.out / "inspect.txt").write_text(out + err, encoding="utf-8")
    check("inspect", code == 0 and len(out) > 200, err)

    page = s.dir / "page.html"
    page.write_bytes("<!doctype html>\r\n<body style='margin:0'>\r\n<h1 id=t>Before</h1>\r\n<p>日本</p>\r\n".encode())
    code, out, err = s.run("patch", "--help")
    code, out, err = s.run("patch", page, "--selector", "#t", "--text", "After")
    check("patch changes its own bytes only", page.read_bytes() == "<!doctype html>\r\n<body style='margin:0'>\r\n<h1 id=t>After</h1>\r\n<p>日本</p>\r\n".encode(), out + err)

    # A page of a stranger: none of this may be opened, and nothing may wait for a device or another machine.
    (s.dir / "secret.css").write_text("body{background:#f00}")
    page.write_text(
        '<!doctype html><meta name=viewport content="width=200,height=100"><body style="margin:0;background:#00f">'
        + "".join(f'<link rel=stylesheet href="{u}"><img src="{u}">' for u in [
            "//127.0.0.1/share/a.css", "file://127.0.0.1/share/a.css", "%5C%5C127.0.0.1%5Cshare%5Ca.css", "con", "aux.css", "nul", "com1",
            "file:///C|/x", "secret.css:x", "secret.css::$DATA", "secret.css.", "file:///%5C%5C.%5Cpipe%5Cx",
        ]), encoding="utf-8")
    began = time.monotonic()
    code, out, err = s.run("shot", page, "-o", s.out / "stranger.png")
    check("a page that names devices and other machines", code == 0 and time.monotonic() - began < 15, f"{time.monotonic() - began:.1f}s {out}{err}")
    code, out, err = s.run("boards", "--json")
    check("boards", code == 0 and isinstance(json.loads(out), dict), out + err)


# -- server ------------------------------------------------------------------------------------


def post(url, op, body):
    ask = urllib.request.Request(f"{url}/api/{op}", json.dumps(body).encode(), {"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(ask, timeout=30) as answer:
            return answer.status, json.loads(answer.read())
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"{}")


def up(url):
    try:
        return urllib.request.urlopen(url + "/health", timeout=2).status == 200
    except OSError:
        return False


def server(s):
    url = "http://127.0.0.1:4401"
    log = open(s.out / "serve.log", "wb")
    # A group of its own, so that Ctrl+Break reaches it alone.
    p = subprocess.Popen([str(EXE), "serve", str(s.deck), "--port", "4401"], env=s.env, stdout=log, stderr=log, creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)
    try:
        if not wait("serve answers", lambda: up(url)):
            return
        code, out, err = s.run("api", "artboard.list", "{}", "--url", url)
        listed = json.loads(out) if code == 0 else {}
        boards = listed.get("artboards", [])
        check("api artboard.list", len(boards) >= 3, out + err)
        check("paths have slashes and the names on the disk", all("\\" not in b["path"] and Path(b["path"]).exists() and "Übersicht 日本" in b["path"] for b in boards), out)
        code, shot = post(url, "artboard.shot", {"cardId": "1A", "scale": 0.5})
        check("artboard.shot", code == 200 and len(json.dumps(shot)) > 1000, str(shot)[:300])
        code, made = post(url, "artboard.create", {"title": "Neu", "body": "<h1>Neu</h1>", "path": "neu.html"})
        check("artboard.create", code == 200 and (s.deck / "neu.html").exists(), made)
        code, made = post(url, "artboard.create", {"title": "Sub", "body": "<h1>Sub</h1>", "path": "sub\\two.html"})
        check("artboard.create, with a backslash", code == 200 and (s.deck / "sub" / "two.html").exists(), made)
        code, got = post(url, "file.write", {"path": "notes/a.txt", "content": "hello"})
        check("file.write", code == 200 and (s.deck / "notes" / "a.txt").read_text() == "hello", got)
        code, got = post(url, "file.read", {"path": str(s.deck).upper() + "\\NOTES\\A.TXT"})
        check("file.read of a full path in other letters", code == 200, got)

        (s.dir / "secret.txt").write_text("secret")
        inside = [".canvas-data/projects/default/board.json", ".CANVAS-DATA/projects/default/board.json", ".canvas-data\\projects\\default\\board.json", "CANVAS~1/projects/default/board.json",
                  ".canvas-data./projects/default/board.json", ".canvas-data::$INDEX_ALLOCATION/projects/default/board.json", ".canvas-data/projects/default/BOARD~1.JSO",
                  "..\\secret.txt", "../secret.txt", str(s.dir / "secret.txt"), "C:secret.txt", "\\\\127.0.0.1\\c$\\Windows\\win.ini", "//127.0.0.1/c$/Windows/win.ini",
                  "\\\\?\\C:\\Windows\\win.ini", "\\\\.\\C:\\Windows\\win.ini", "/Windows/win.ini", "C:\\Windows\\win.ini", "notes/a.txt:x", "con", "notes/nul.txt", "NUL"]
        for path in inside:
            for op, body in [("file.read", {}), ("file.write", {"content": "x"})]:
                code, got = post(url, op, dict(body, path=path))
                check(f"{op} refuses {path}", 400 <= code < 500, (code, got))
        for path in ["..\\x.html", "C:\\Windows\\Temp\\napkin-x.html", "\\\\127.0.0.1\\c$\\x.html", "con.html", "a.html:b.html", "x.html."]:
            code, got = post(url, "artboard.create", {"title": "x", "body": "x", "path": path})
            check(f"artboard.create refuses {path}", 400 <= code < 500, (code, got))

        links(s, url)

        def revision():
            for b in post(url, "artboard.list", {})[1].get("artboards", []):
                if b["path"].endswith("neu.html"):
                    return b.get("revision")
        before = revision()
        time.sleep(0.5)
        (s.deck / "neu.html").write_text("<!doctype html><h1>Changed outside</h1>", encoding="utf-8")
        wait("a file saved by another program is seen", lambda: revision() != before)
        (s.deck / "extra.html").write_text("<!doctype html><title>Extra</title><h1>Extra</h1>", encoding="utf-8")
        wait("a new file becomes an artboard", lambda: any(b["path"].endswith("/extra.html") and b.get("cardId") for b in post(url, "artboard.list", {})[1].get("artboards", [])))

        asks = [
            {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "test", "version": "1"}}},
            {"jsonrpc": "2.0", "method": "notifications/initialized"},
            {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
            {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "artboard_list", "arguments": {}}},
        ]
        bridge = subprocess.Popen([str(EXE), "mcp", "--url", url, "--agent", "Test"], env=s.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        answers = {}
        for ask in asks:
            bridge.stdin.write(json.dumps(ask).encode() + b"\n")
            bridge.stdin.flush()
            while "id" in ask and ask["id"] not in answers:
                line = bridge.stdout.readline()
                if not line:
                    break
                got = json.loads(line)
                answers[got.get("id")] = got
        bridge.stdin.close()
        check("mcp ends with its input", bridge.wait(20) == 0)
        check("mcp lists its tools", len(answers.get(2, {}).get("result", {}).get("tools", [])) > 10, answers.get(2))
        check("mcp calls one", "neu.html" in json.dumps(answers.get(3, {})), str(answers.get(3))[:300])
        behind(s)
    finally:
        if p.poll() is None:
            p.send_signal(__import__("signal").CTRL_BREAK_EVENT)
        try:
            check("serve ends in order on Ctrl+Break", p.wait(20) == 0, p.returncode)
        except subprocess.TimeoutExpired:
            check("serve ends in order on Ctrl+Break", False, "still running")
            p.kill()
        log.close()
        print((s.out / "serve.log").read_text("utf-8", "replace"))


def links(s, url):
    """A junction, which any account can make, and links to a file and a folder."""
    out = s.dir / "outside"
    out.mkdir()
    (out / "secret.html").write_text("<p>secret", encoding="utf-8")
    for name, how in {"way": "/J", "folder": "/D", "link.html": ""}.items():
        target = out / "secret.html" if name == "link.html" else out
        subprocess.run(f'mklink {how} "{s.deck / name}" "{target}"', shell=True, capture_output=True)
    for name in ["way/secret.html", "folder/secret.html", "link.html", "WAY\\secret.html"]:
        if not (s.deck / name).exists():
            print("      no link for", name)
            continue
        for op, body in [("file.read", {}), ("file.write", {"content": "x"})]:
            code, got = post(url, op, dict(body, path=name))
            check(f"{op} refuses {name}, a link out of the folder", 400 <= code < 500, (code, got))
    code, got = post(url, "artboard.create", {"title": "x", "body": "x", "path": "way/new.html"})
    check("artboard.create refuses a new file behind a junction", 400 <= code < 500 and not (out / "new.html").exists(), (code, got))
    page = s.deck / "frames.html"
    page.write_text("<iframe src='way/secret.html'></iframe><iframe src='link.html'></iframe>", encoding="utf-8")
    code, said, err = s.run("inspect", page)
    check("a frame shows nothing behind a link", code == 0 and said.count("only files in the folder of its board") == 2, said[-600:] + err)
    page.unlink()


def behind(s):
    """Servers without a window, which outlive what started them."""
    deck = s.dir / "deck two"
    shutil.copytree(s.deck, deck, ignore=shutil.ignore_patterns(".canvas-data"))
    before = processes()
    code, out, err = s.run("serve", deck, "--port", "0", "--background")
    url = out.strip()
    # Without it `--dir` would ask whatever is on the usual port.
    if not check("serve --background gives its address and lets go", code == 0 and url.startswith("http://127.0.0.1:"), out + err): return
    code, out, err = s.run("serve", str(deck).upper(), "--port", "0", "--background")
    check("a second start finds the first", code == 0 and out.strip() == url, out + err)
    code, out, err = s.run("api", "board.get", "--dir", deck)
    check("api --dir", code == 0 and "cards" in out, out[:300] + err)
    code, out, err = s.run("status", "--json")
    mine = [x for x in json.loads(out)["servers"] if x["url"] == url] if code == 0 else []
    check("status --json", len(mine) == 1 and Path(mine[0]["folder"]) == deck and mine[0]["pid"] in processes() - before, (out, err))
    check("it has no console window", not any(name == "conhost.exe" and parent == mine[0]["pid"] for name, parent in children()) if mine else False)
    code, got = post(url, "artboard.create", {"title": "Last", "body": "<h1>The last change</h1>", "path": "last.html"})
    code, out, err = s.run("stop", deck)
    check("stop", code == 0 and "Stopped" in out, out + err)
    wait("its process is gone", lambda: mine[0]["pid"] not in processes())
    check("the last change is on disk", "last.html" in (deck / ".canvas-data/projects/default/board.json").read_text("utf-8"))
    check("nothing is left in the folder of notes", not [f for f in (s.dir / ".napkin/servers").iterdir() if f.name.startswith(str(mine[0]["pid"]))])
    code, out, err = s.run("guide", "start")
    check("guide start", code == 0 and len(out) > 500, out + err)


def children():
    out = subprocess.run(["powershell", "-NoProfile", "-Command", "Get-CimInstance Win32_Process | % { \"$($_.ProcessId) $($_.ParentProcessId) $($_.Name)\" }"], capture_output=True, text=True, timeout=60).stdout
    rows = [line.split(" ", 2) for line in out.splitlines() if line.count(" ") >= 2]
    return [(name, int(parent)) for _, parent, name in rows]


def processes():
    out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq napkin.exe", "/FO", "CSV", "/NH"], capture_output=True, text=True, timeout=60).stdout
    return {int(line.split('","')[1]) for line in out.splitlines() if line.startswith('"')}


# -- window ------------------------------------------------------------------------------------

if sys.platform == "win32":
    import ctypes
    from ctypes import wintypes as w

    user = ctypes.WinDLL("user32", use_last_error=True)
    user.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))

    class Mouse(ctypes.Structure):
        _fields_ = [("dx", w.LONG), ("dy", w.LONG), ("data", w.DWORD), ("flags", w.DWORD), ("time", w.DWORD), ("extra", ctypes.c_size_t)]

    class Key(ctypes.Structure):
        _fields_ = [("vk", w.WORD), ("scan", w.WORD), ("flags", w.DWORD), ("time", w.DWORD), ("extra", ctypes.c_size_t)]

    class Either(ctypes.Union):
        _fields_ = [("mouse", Mouse), ("key", Key)]

    class Input(ctypes.Structure):
        _fields_ = [("type", w.DWORD), ("is_", Either)]

    def send(*inputs):
        many = (Input * len(inputs))(*inputs)
        n = user.SendInput(len(inputs), many, ctypes.sizeof(Input))
        if n != len(inputs):
            print("SendInput took", n, "of", len(inputs), "error", ctypes.get_last_error())

    def mouse(flags, data=0):
        send(Input(0, Either(mouse=Mouse(0, 0, data & 0xFFFFFFFF, flags, 0, 0))))

    def key(vk, up=False):
        flags = 2 if up else 0
        if vk in (0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x2D, 0x2E):
            flags |= 1
        send(Input(1, Either(key=Key(vk, user.MapVirtualKeyW(vk, 0), flags, 0, 0))))

    def press(*vks):
        for vk in vks:
            key(vk)
        for vk in reversed(vks):
            key(vk, True)
        time.sleep(0.15)

    def write(text):
        raw = text.encode("utf-16-le")
        for i in range(0, len(raw), 2):
            unit = int.from_bytes(raw[i:i + 2], "little")
            send(Input(1, Either(key=Key(0, unit, 4, 0, 0))), Input(1, Either(key=Key(0, unit, 6, 0, 0))))
        time.sleep(0.2)


class App:
    def __init__(self, s, name, *args):
        self.s, self.name, self.sock = s, name, s.dir / f"{name}.qa"
        self.log = open(s.out / f"{name}.log", "wb")
        self.p = subprocess.Popen([str(EXE), "open", *map(str, args)], env=dict(s.env, NAPKIN_QA_SOCK=str(self.sock)), stdout=self.log, stderr=self.log)

    def ask(self, **command):
        port, secret = self.sock.read_text().split()
        with socket.create_connection(("127.0.0.1", int(port)), 20) as c:
            c.sendall(f"{secret}\n{json.dumps(command)}\n".encode())
            got = b""
            while part := c.recv(1 << 20):
                got += part
        return json.loads(got)

    def state(self):
        return self.ask(op="state")

    def up(self):
        try:
            return self.state()
        except (OSError, ValueError):
            return None

    @property
    def hwnd(self):
        return w.HWND(self.state()["window_id"])

    def to_screen(self, x, y, st=None):
        """Window coordinates of the QA socket, which count from under the tabs, as pixels of the screen."""
        st = st or self.state()
        at = w.POINT(round(x * st["scale_factor"]), round((y + st["window"]["height"]) * st["scale_factor"]))
        user.ClientToScreen(w.HWND(st["window_id"]), ctypes.byref(at))
        return at.x, at.y

    def go(self, x, y):
        user.SetCursorPos(*self.to_screen(x, y))
        mouse(1)
        time.sleep(0.1)

    def click(self, x, y, times=1):
        self.go(x, y)
        for _ in range(times):
            mouse(2)
            mouse(4)
        time.sleep(0.25)

    def picture(self, name):
        """What the screen shows where the window is."""
        r = w.RECT()
        user.GetWindowRect(self.hwnd, ctypes.byref(r))
        path = self.s.out / f"{name}.png"
        script = ("Add-Type -AssemblyName System.Drawing;$b=New-Object System.Drawing.Bitmap(%d,%d);$g=[System.Drawing.Graphics]::FromImage($b);"
                  "$g.CopyFromScreen(%d,%d,0,0,$b.Size);$b.Save('%s')") % (r.right - r.left, r.bottom - r.top, r.left, r.top, path)
        # With this process's idea of a pixel.
        subprocess.run(["powershell", "-NoProfile", "-Command",
                        "Add-Type -Name U -Namespace N -MemberDefinition '[DllImport(\"user32.dll\")] public static extern bool SetProcessDPIAware();';[void][N.U]::SetProcessDPIAware();" + script],
                       check=False, timeout=60)
        check(f"picture {name}", path.exists())
        return path

    def end(self):
        user.PostMessageW(self.hwnd, 0x0010, 0, 0)
        try:
            check(f"{self.name}: closing the window ends the program", self.p.wait(20) == 0, self.p.returncode)
        except subprocess.TimeoutExpired:
            check(f"{self.name}: closing the window ends the program", False, "still running")
            self.p.kill()
        self.log.close()
        print((self.s.out / f"{self.name}.log").read_text("utf-8", "replace")[-3000:])


def card(st, i=0):
    return [c for c in st["cards"] if c["kind"] == "artboard"][i]


def middle(rect):
    return rect["x"] + rect["w"] / 2, rect["y"] + rect["h"] / 2


CTRL, SHIFT, ALT, ESC, ENTER = 0x11, 0x10, 0x12, 0x1B, 0x0D


def window(s):
    app = App(s, "board", s.deck, "--port", "4402")
    if not wait("the window opens", app.up, 40):
        print((s.out / "board.log").read_text("utf-8", "replace"))
        app.p.kill()
        return
    try:
        board(s, app)
    except Exception as e:
        check(f"the window's session runs to its end: {e!r}", False)
        app.picture("failed")
        raise
    finally:
        app.end()
    (s.dir / ".napkin" / "tabs.json").unlink(missing_ok=True)
    home = App(s, "home", "--port", "4403", "--light")
    if wait("the home screen opens", home.up, 40):
        time.sleep(1.5)
        st = home.state()
        check("the board is on the home screen", any(b["name"] == "Übersicht 日本" for b in st["boards"]), st["boards"])
        home.picture("home")
        home.end()


def board(s, app):
    time.sleep(2)
    st = app.state()
    print("viewport", st["viewport"], "scale", st["scale_factor"], "theme", st["theme"], "cards", len(st["cards"]))
    check("cards are on the board", len(st["cards"]) >= 3)
    check("the window is in front", user.GetForegroundWindow() == st["window_id"], user.GetForegroundWindow())
    app.picture("board")

    x, y = middle(card(st)["screen"])
    app.click(x, y)
    st = app.state()
    check("a real click selects a card", card(st)["id"] in st["selected_cards"], st["selected_cards"])

    before = st["camera"]
    app.go(x, y)
    mouse(0x0800, -120)
    time.sleep(0.6)
    st = app.state()
    check("the wheel moves the board", st["camera"]["y"] != before["y"] and st["camera"]["z"] == before["z"], (before, st["camera"]))
    before = st["camera"]
    mouse(0x01000, 120)
    time.sleep(0.6)
    st = app.state()
    check("the wheel's tilt moves it sideways", st["camera"]["x"] != before["x"], (before, st["camera"]))
    before = st["camera"]
    key(CTRL)
    mouse(0x0800, 120)
    time.sleep(0.6)
    key(CTRL, True)
    st = app.state()
    check("Ctrl and the wheel zoom", st["camera"]["z"] > before["z"], (before, st["camera"]))

    # Drag a card with the mouse held.
    r = card(st)["screen"]
    x, y = middle(r)
    app.go(x, y)
    mouse(2)
    for i in range(1, 9):
        user.SetCursorPos(*app.to_screen(x + 10 * i, y + 5 * i, st))
        mouse(1)
        time.sleep(0.03)
    mouse(4)
    time.sleep(0.4)
    st = app.state()
    check("dragging moves a card", abs(card(st)["screen"]["x"] - r["x"]) > 20, (r, card(st)["screen"]))
    press(CTRL, ord("Z"))
    time.sleep(0.3)
    st = app.state()
    check("Ctrl+Z puts it back", abs(card(st)["screen"]["x"] - r["x"]) < 1, (r, card(st)["screen"]))

    # A text in the artboard, edited in place.
    path = Path(card(st)["html_path"])
    text = path.read_bytes()
    app.click(*middle(card(st)["screen"]), times=2)
    time.sleep(0.8)
    st = app.state()
    check("a double click goes into the artboard", st["active_artboard_id"] == card(st)["id"], st["active_artboard_id"])
    hit = app.ask(op="element_rect", card_id=card(st)["id"], selector="h1")
    if check("the title is found", hit.get("ok"), hit):
        r = hit["screen"]
        app.click(r["x"] + min(r["w"] / 2, 60), r["y"] + min(r["h"] / 2, 20), times=2)
        time.sleep(0.5)
        st = app.state()
        if check("a double click on a text opens it", st["inline_editor"] is not None, st["toast"]):
            press(CTRL, ord("A"))
            key(SHIFT)
            press(ord("A"))
            key(SHIFT, True)
            for c in "BC":
                press(ord(c))
            write(" žя 日本 🎉")
            st = app.state()
            check("keys and Unicode arrive as text", (st["inline_editor"] or {}).get("text") == "Abc žя 日本 🎉", st["inline_editor"])
            app.picture("editing")
            press(CTRL, ord("A"))
            press(CTRL, ord("C"))
            press(0x23)  # End
            press(CTRL, ord("V"))
            st = app.state()
            check("copy and paste", (st["inline_editor"] or {}).get("text") == "Abc žя 日本 🎉" * 2, st["inline_editor"])
            got = subprocess.run(["powershell", "-NoProfile", "-Command", "[Console]::OutputEncoding=[Text.Encoding]::UTF8;Get-Clipboard -Raw"], capture_output=True, timeout=60).stdout.decode("utf-8").rstrip("\r\n")
            check("another program can paste it", got == "Abc žя 日本 🎉", got)
            press(CTRL, ENTER)
            wait("the text is written to the file", lambda: "Abc žя 日本 🎉" in path.read_text("utf-8"))
            check("and nothing else", len(path.read_bytes().splitlines()) == len(text.splitlines()))
    for _ in range(3):
        press(ESC)

    path.write_bytes(text.replace(b"</body>", b"<p>From outside</p></body>"))
    time.sleep(1)
    check("the program is there after a file changed outside", app.up() is not None)

    # A size of its own, the smallest and the largest.
    user.MoveWindow(app.hwnd, 20, 20, 900, 640, True)
    time.sleep(0.8)
    st = app.state()
    check("the window follows its size", abs(st["viewport"][0] * st["scale_factor"] - 900) < 40, st["viewport"])
    app.picture("small")
    user.ShowWindow(app.hwnd, 6)
    time.sleep(0.6)
    check("it answers while minimised", app.up() is not None)
    user.ShowWindow(app.hwnd, 9)
    time.sleep(0.6)
    user.ShowWindow(app.hwnd, 3)
    time.sleep(0.8)
    app.picture("largest")
    press(CTRL, SHIFT, ord("L"))
    time.sleep(0.5)
    check("Ctrl+Shift+L changes the theme", app.state()["theme"] == "light", app.state()["theme"])
    app.picture("light")
    check("nothing is left unsaved", app.state()["save_error"] is None, app.state()["save_error"])


if __name__ == "__main__":
    what, out = sys.argv[1], sys.argv[2]
    sys.stdout.reconfigure(encoding="utf-8")
    s = Scratch(out)
    try:
        {"commands": commands, "server": server, "window": window}[what](s)
    finally:
        s.close()
    print(f"{len(failures)} failed" if failures else "all ok")
    sys.exit(1 if failures else 0)
