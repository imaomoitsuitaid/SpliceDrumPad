# Windows: real REAPER, "WAV x lanes" is dragged from the plug-in onto the timeline with the mouse.
#   run.py <reaper.exe> <setup.exe> <work dir>
import ctypes, math, os, pathlib, random, struct, subprocess, sys, time, wave
from ctypes import wintypes
reaper, setup, work = sys.argv[1:4]
here = pathlib.Path(__file__).parent
work = pathlib.Path(work).resolve(); work.mkdir(parents=True, exist_ok=True)
u = ctypes.windll.user32
u.SetProcessDPIAware()

def shot(name):
    subprocess.run(["powershell", "-NoProfile", "-Command",
        "Add-Type -A System.Windows.Forms,System.Drawing; $b=[Windows.Forms.Screen]::PrimaryScreen.Bounds; $i=New-Object Drawing.Bitmap $b.Width,$b.Height;"
        f"[Drawing.Graphics]::FromImage($i).CopyFromScreen(0,0,0,0,$i.Size); $i.Save('{work / name}')"])

def describe():             # what is on the screen, for the log
    for h, title, cls in windows():
        if title and cls not in ("Progman", "Shell_TrayWnd"):
            print("  window:", repr(title), cls, [c[1] for c in windows(h) if c[1]][:14], flush=True)

def answer():               # REAPER's own questions on a fresh install
    wanted = ["&Yes"], ["Still Evaluating", "OK", "&OK", "Close", "Cancel", "&No"]
    for h, title, cls in windows():
        if cls != "#32770" or "Render" in title: continue
        if title.startswith("About REAPER"): u.ShowWindow(h, 0); continue        # its countdown stands still, so it is hidden
        buttons = [c for c in windows(h) if c[2] == "Button"]
        for name in wanted[0 if "Portable" in title else 1]:
            hit = [b for b in buttons if b[1] == name]
            if hit:
                print("  answering", repr(title), "with", name, flush=True)
                u.PostMessageW(hit[0][0], 0x00F5, 0, 0)
                break

def install(setup): subprocess.run([setup, "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"], check=True)

def windows(parent=None):
    found = []
    cb = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)(lambda h, _: found.append(h) or True)
    u.EnumWindows(cb, 0) if parent is None else u.EnumChildWindows(parent, cb, 0)
    def text(f, h): b = ctypes.create_unicode_buffer(300); f(h, b, 300); return b.value
    return [(h, text(u.GetWindowTextW, h), text(u.GetClassNameW, h)) for h in found if u.IsWindowVisible(h)]


# ---- sounds and a project for the plug-in ----
def sound(name, seconds, hits, decay):
    n = int(seconds * 44100); d = [0.0] * n; rnd = random.Random(1)
    for h in hits:
        for i in range(int(h * 44100), n): d[i] += .7 * math.exp(-(i / 44100 - h) / decay) * rnd.uniform(-1, 1)
    f = work / name
    with wave.open(str(f), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, x)) * 32000)) for x in d))
    return f
kick = sound("kick.wav", .2, [0], .05)
snare = sound("snare.wav", .15, [0], .05)
loop = sound("top loop 100.wav", 2.4, [i * .15 for i in range(16)], .03)      # has to be stretched to 120
riser = work / "riser.wav"                                                    # one second, louder and louder
with wave.open(str(riser), "wb") as w:
    rnd = random.Random(2)
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100)
    w.writeframes(b"".join(struct.pack("<h", int((.1 + .8 * i / 44100) * rnd.uniform(-1, 1) * 32000)) for i in range(44100)))
(work / "riser.xml").write_text('<?xml version="1.0" encoding="UTF-8"?> <SpliceDrumPad version="1" bpm="120" followHost="1" onlyOnMidi="1" hear_drums="0" hear_fill="0" hear_cymbals="0" hear_risers="1">'
    + '<Risers upToLine="1" every="4"><Row kind="FX" path="%s" length="1" steps="%s7f"/></Risers></SpliceDrumPad>' % (riser, "00" * 15), encoding="utf-8")
def steps(on): return "".join("%02x%x" % on[i] if i in on else "001" for i in range(64))
def cuts(on): return "".join("%02x%x%x%03x" % on[i] if i in on else "0010000" for i in range(32))
(work / "onlyfill.xml").write_text('<?xml version="1.0" encoding="UTF-8"?> <SpliceDrumPad version="1" bpm="120" followHost="1" onlyOnMidi="1" hear_drums="0" hear_fill="1" hear_cymbals="0" hear_risers="0">'
    + '<Fill stopDrums="1" every="4" length="8"><Layer kind="Fill" path="%s" loop="1" length="1" cuts="%s"/></Fill></SpliceDrumPad>' % (loop, cuts({24: (127, 1, 0, 0), 28: (127, 1, 0, 4), 31: (127, 1, 0, 7)})), encoding="utf-8")
lane = '<Lane kind="{}" path="{}" loop="{}" length="1"/>'
(work / "state.xml").write_text('<?xml version="1.0" encoding="UTF-8"?> <SpliceDrumPad version="1" bpm="120" followHost="1">'
    + lane.format("Kick", kick, 0) + lane.format("Snare", snare, 0).replace("/>", ' pitch="12" volume="-6"/>') + lane.format("Top loop", loop, 1)
    + '<Pattern bars="1" lane0="%s" lane1="%s" lane2="%s"/>' % (steps({0: (127, 1), 4: (127, 1), 8: (127, 1), 12: (127, 1)}), steps({4: (127, 1), 12: (64, 2)}), steps({i: (127, 1) for i in range(16) if i != 8}))
    + '<Fill on="1" stopDrums="1" every="1" length="4"><Layer kind="Fill" path="%s" loop="1" length="1" cuts="%s"/></Fill></SpliceDrumPad>' % (loop, cuts({28: (127, 1, 0, 0), 29: (127, 1, 0, 0), 30: (127, 1, 1, 5)})), encoding="utf-8")

subprocess.run([setup, "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"], check=True)
W, H = u.GetSystemMetrics(0), u.GetSystemMetrics(1)
print("screen", W, H)
p = subprocess.Popen([reaper, "-nosplash", "-newinst", str(here / "drop.lua")], env=dict(os.environ, SDP_DIR=str(work).replace("\\", "/")))

def editor():
    """The editor, moved so that its top edge sits at the bottom of the screen and the timeline stays free."""
    for h, title, _ in windows():
        juce = [c for c in windows(h) if c[2].startswith("JUCE")]
        if "Splice Drum Pad" not in title or not juce: continue
        r, o = wintypes.RECT(), wintypes.RECT()
        u.GetWindowRect(juce[0][0], ctypes.byref(r)); u.GetWindowRect(h, ctypes.byref(o))
        u.SetWindowPos(h, 0, W - (r.right - o.left) - 5, H - 170 - (r.top - o.top), 0, 0, 0x0001 | 0x0004)
        time.sleep(.7)
        u.SetForegroundWindow(h); time.sleep(.3)
        u.GetWindowRect(juce[0][0], ctypes.byref(r))
        print("editor", r.left, r.top, r.right, r.bottom, flush=True)
        return r
def press(x, y): u.SetCursorPos(x, y); time.sleep(.3); u.mouse_event(2, 0, 0, 0, 0); time.sleep(.2)
def release(): u.mouse_event(4, 0, 0, 0, 0); time.sleep(.3)
def drag(n):
    r = editor()
    if r is None:
        print("no editor for drag", n); describe(); shot(f"noeditor{n}.png"); return
    if n == 2:
        press(r.left + 475, r.top + 103); release()
        shot("fillpage.png")
    if n == 3:
        press(r.left + 380, r.top + 103); release()                                # back to the drums
        press(r.right - 310, r.top + 103); release(); shot("existing.png")
    if n == 5:
        press(r.right - 310, r.top + 103); release()                               # "On existing tracks" off again
        press(r.right - 203, r.top + 65); release(); time.sleep(1.5)               # "MIDI to tracks"
        shot("miditotracks.png"); return
    if n == 6:
        press(r.left + 385, r.top + 37); release(); time.sleep(1)                  # "Only on MIDI"
        shot("onlyonmidi.png"); return
    x, y, X, Y = r.right - (278 if n == 2 else 212), r.top + 27, int(W * .62), int(H * { 1: .45, 2: .25, 3: .25, 4: .33 }[n])        # below the tracks, then on the track of the plug-in
    press(x, y)
    for i in range(1, 21): u.SetCursorPos(x + (X - x) * i // 20, y + (Y - y) * i // 20); time.sleep(.03)
    shot(f"over{n}.png")
    release(); time.sleep(1.5)
    shot(f"dropped{n}.png")
    for h, title, _ in windows():      # what the plug-in says about it, at its lower edge
        if "Splice Drum Pad" in title and [c for c in windows(h) if c[2].startswith("JUCE")]:
            o = wintypes.RECT(); u.GetWindowRect(h, ctypes.byref(o))
            u.SetWindowPos(h, 0, o.left, H - 60 - (o.bottom - o.top), 0, 0, 0x0001 | 0x0004); time.sleep(.5); shot(f"said{n}.png")

done = set()
for i in range(220):
    time.sleep(1)
    answer()
    if i in (6, 20): describe(); shot(f"start{i}.png")
    for n in (1, 2, 3, 4, 5, 6):
        if (work / f"drag{n}").exists() and n not in done and not any(t.startswith("About REAPER") for _, t, _ in windows()):
            done.add(n); drag(n); (work / f"dropped{n}").touch()
    if (work / "done").exists() or p.poll() is not None: break
print("REAPER still running:", p.poll() is None)
shot("end.png")
if p.poll() is None: p.kill()
result = (work / "drop.log").read_text() if (work / "drop.log").exists() else "no drop.log"
print(result)

# what REAPER plays, rendered: where the loud and the quiet ends of the hits are
def level(name, a, b):
    with wave.open(str(work / name)) as w:
        ch, width, rate = w.getnchannels(), w.getsampwidth(), w.getframerate()
        w.setpos(int(a * rate)); d = w.readframes(int((b - a) * rate))
    assert width == 2
    v = struct.unpack("<%dh" % (len(d) // 2), d)
    return (sum(x * x for x in v) / max(1, len(v))) ** .5 / 32768
good = True
def check(c, s):
    global good
    print("[OK]  " if c else "[FAIL]", s); good = good and c
try:
    ends = [(round(level("loop.wav", 3 + i * .125 + .005, 3 + i * .125 + .035), 3), round(level("loop.wav", 3 + i * .125 + .085, 3 + i * .125 + .115), 3)) for i in range(16)]
    print("      ", ends)
    check(all(a > .1 and a > 3 * b for i, (a, b) in enumerate(ends) if i != 8) and ends[8][0] < .001, "the loop at the tempo of the project, every hit on its step")
    cells = [(round(level("fill.wav", 3 + i * .125 + .005, 3 + i * .125 + .035), 3), round(level("fill.wav", 3 + i * .125 + .09, 3 + i * .125 + .12), 3)) for i in range(3)]
    print("      ", cells)
    check(all(a > .1 and a > 3 * b for a, b in cells[:2]) and cells[2][1] > .1 and cells[2][1] > 3 * cells[2][0], "the third cut of the fill plays backwards")
    # fades of an even sound, C_FADEOUTSHAPE 0 to 5: the cuts of a fill use 2 for the square of what is left
    shapes = [[round(level("shapes.wav", n + x - .005, n + x + .005) / max(1e-9, level("shapes.wav", n + .001, n + .003)), 2) for x in (.25, .5, .75)] for n in range(6)]
    for n, x in enumerate(shapes): print("       fade shape", n, x)
    check(all(abs(a - b) < .03 for a, b in zip(shapes[2], (.5625, .25, .0625))), "shape 2 of a fade out falls like the fade of the cuts")
    # "Only on MIDI", one note from 2.3 s to 4.3 s
    def loud(name, length, offset=0): return [round(offset + i * .02, 2) for i in range(int(length / .02)) if level(name, i * .02, i * .02 + .02) > .02]
    a, b, c = loud("note.wav", 6), loud("note-middle.wav", 3.3, 2.65), loud("note-after.wav", 1.5, 4.4)
    print("       note:", a); print("       from its middle:", b); print("       after it:", c)
    check(a and 2.27 < a[0] < 2.33 and a[-1] < 4.33, "Only on MIDI: from the start of the note to its end")
    same = [(level("note.wav", t, t + .02), level("note-middle.wav", t - 2.65, t - 2.63)) for t in (2.8 + i * .02 for i in range(74))]
    print("       both:", [(round(x, 2), round(y, 2)) for x, y in same][:30])
    check(b and b[-1] < 4.33 and sum(abs(x - y) for x, y in same) < .1 * sum(x for x, _ in same), "from the middle of the note: in time with its start")
    check(not c, "silent after it")
    a = loud("fill-by-note.wav", 6)
    print("       fill:", a)
    check(a and all(any(abs(x - at) < .03 for x in a) for at in (3.3, 3.8, 4.175)) and 3.27 < a[0] and a[-1] < 4.32 and not any(3.45 < x < 3.77 or 3.95 < x < 4.15 for x in a), "the fill ends with the note")
    a, b = loud("rise.wav", 6), loud("rise-middle.wav", 2.2, 3.8)
    print("       riser:", a, "from its middle:", b)
    ends = [round(level("rise.wav", 3.3 + x, 3.34 + x), 3) for x in (0, .3, .6, .95)]
    print("      ", ends)
    check(a and 3.27 < a[0] < 3.35 and 4.26 <= a[-1] < 4.32 and ends == sorted(ends) and ends[3] > 3 * ends[0], "the riser ends with the note, at its loudest")
    check(b and b[0] < 3.83 and 4.26 <= b[-1] < 4.32 and abs(level("rise-middle.wav", .4, .44) - level("rise.wav", 4.2, 4.24)) < .02, "the same from its middle")
except Exception as e: check(False, "rendered sound: " + repr(e))
sys.exit(0 if "ALL PASSED" in result and good else 1)
