# Windows: a real REAPER. The lyric is typed into the plug-in's window with the keyboard. run.py <reaper.exe> <work dir>
import ctypes, math, os, pathlib, struct, subprocess, sys, time, wave
from ctypes import wintypes
reaper, work = sys.argv[1:3]
here = pathlib.Path(__file__).parent
work = pathlib.Path(work).resolve(); work.mkdir(parents=True, exist_ok=True)
u = ctypes.windll.user32; u.SetProcessDPIAware()
def shot(name):
    subprocess.run(["powershell", "-NoProfile", "-Command",
        "Add-Type -A System.Windows.Forms,System.Drawing; $b=[Windows.Forms.Screen]::PrimaryScreen.Bounds; $i=New-Object Drawing.Bitmap $b.Width,$b.Height;"
        f"[Drawing.Graphics]::FromImage($i).CopyFromScreen(0,0,0,0,$i.Size); $i.Save('{work / name}')"])
def windows(parent=None):
    found = []
    cb = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)(lambda h, _: found.append(h) or True)
    u.EnumWindows(cb, 0) if parent is None else u.EnumChildWindows(parent, cb, 0)
    def text(f, h): b = ctypes.create_unicode_buffer(300); f(h, b, 300); return b.value
    return [(h, text(u.GetWindowTextW, h), text(u.GetClassNameW, h)) for h in found if u.IsWindowVisible(h)]
def answer():               # REAPER's own questions on a fresh install
    for h, title, cls in windows():
        if cls != "#32770" or "Render" in title or "FX:" in title: continue
        if title.startswith("About REAPER"): u.ShowWindow(h, 0); continue
        for name in (["&Yes"] if "Portable" in title else ["Still Evaluating", "OK", "&OK", "Close", "Cancel", "&No"]):
            hit = [c for c in windows(h) if c[2] == "Button" and c[1] == name]
            if hit: print("  answering", repr(title), name, flush=True); u.PostMessageW(hit[0][0], 0x00F5, 0, 0); break
class KI(ctypes.Structure): _fields_ = [("vk", wintypes.WORD), ("scan", wintypes.WORD), ("flags", wintypes.DWORD), ("time", wintypes.DWORD), ("extra", ctypes.c_void_p), ("pad", ctypes.c_byte * 8)]
class IN(ctypes.Structure): _fields_ = [("type", wintypes.DWORD), ("ki", KI)]
def key(vk=0, char=None):
    for up in (0, 2):
        i = IN(1, KI(vk, ord(char) if char else 0, (4 if char else 0) | up, 0, None))
        u.SendInput(1, ctypes.byref(i), ctypes.sizeof(IN))
    time.sleep(.08)
def type_lyric(text):
    for h, title, _ in windows():
        juce = [c for c in windows(h) if c[2].startswith("JUCE")]
        if "UTAU Track" not in title or not juce: continue
        o = wintypes.RECT(); u.GetWindowRect(h, ctypes.byref(o)); u.SetWindowPos(h, 0, 2, 2, 0, 0, 5); time.sleep(.5)
        u.SetForegroundWindow(h); time.sleep(.3)
        r = wintypes.RECT(); u.GetWindowRect(juce[0][0], ctypes.byref(r)); print("window", r.left, r.top, r.right, r.bottom, flush=True)
        x, y = r.left + 300, r.top + 12 + 88 + 8 + int((r.bottom - r.top - 24 - 96) * .45) + 4 + 26 + 18
        u.SetCursorPos(x, y); time.sleep(.2); u.mouse_event(2, 0, 0, 0, 0); time.sleep(.1); u.mouse_event(4, 0, 0, 0, 0); time.sleep(.5)
        for c in text: key(char=c)
        time.sleep(3); shot("reaper.png"); return True
    return False
for n in ("ready", "typed", "done", "reaper.log"): (work / n).unlink(missing_ok=True)
p = subprocess.Popen([reaper, "-nosplash", "-newinst", str(here / "song.lua")], env=dict(os.environ, UT_DIR=str(work).replace("\\", "/")))
typed = None
for i in range(150):
    time.sleep(1); answer()
    if (work / "ready").exists() and typed is None and i > 5:
        time.sleep(5); answer(); typed = type_lyric("からき"); print("typed", typed); (work / "typed").touch()
    if (work / "done").exists() or p.poll() is not None: break
print("REAPER still running:", p.poll() is None); shot("end.png")
if p.poll() is None: p.kill()
print((work / "reaper.log").read_text() if (work / "reaper.log").exists() else "no log")
good = bool(typed)
def check(c, s):
    global good
    print("[OK]  " if c else "[FAIL]", s, flush=True); good = good and c
def load(name):
    with wave.open(str(work / name)) as w:
        assert w.getsampwidth() == 2, w.getsampwidth()
        d = struct.unpack("<%dh" % (w.getnframes() * w.getnchannels()), w.readframes(w.getnframes()))
        return [x / 32768 for x in d[::w.getnchannels()]]
def hz(x):
    r = {l: sum(x[i] * x[i + l] for i in range(0, 3000, 2)) for l in range(60, 400)}; top = max(r.values())
    return 48000 / next(l for l in range(61, 399) if r[l] > .85 * top and r[l] >= r[l - 1] and r[l] >= r[l + 1])
def near(x, t): return x[int(t * 48000):int(t * 48000) + 4000]
try:
    song = load("song.wav")
    for start in (1.0, 5.0):
        for i, n in enumerate((60, 64, 67)):
            f, want = hz(near(song, start + i * .5 + .2)), 440 * 2 ** ((n - 69) / 12)
            check(abs(f / want - 1) < .03, f"{start + i * .5} s: {f:.1f} Hz, wanted {want:.1f}")
    check(max(map(abs, song[int(3.2 * 48000):int(4.6 * 48000)])) < .001, "silent between the items")
    a = song[50000:110000]
    apart = {l: sum(abs(x - y) for x, y in zip(a, song[242000 + l:])) / sum(map(abs, a)) for l in range(-50, 51)}
    l = min(apart, key=apart.get)
    check(apart[l] < .05 and abs(l) <= 2, f"the copied item sings the same: difference {apart[l]:.4f}, {l} samples apart")
    again = load("again.wav")
    check(sum(abs(x - y) for x, y in zip(song, again)) < .02 * sum(map(abs, song)), "saved, loaded and rendered at once: the same")
except Exception as e: check(False, repr(e))
state = (work / "song.rpp").read_text(encoding="utf-8", errors="replace") if (work / "song.rpp").exists() else ""
import base64, re
blob = b"".join(base64.b64decode(l) for l in re.findall(r"^\s+([A-Za-z0-9+/=]{8,})\s*$", state, re.M) if len(l) % 4 == 0)
check(b"&#12365;" in blob, "the typed lyric is in the project")
for n in ("ready", "typed", "done", "song.wav", "again.wav", "song.rpp"): (work / n).unlink(missing_ok=True)
sys.exit(0 if good else 1)
