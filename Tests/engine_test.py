"""Talks to the engine the way the plug-in does: python engine_test.py <engine command...>; the voices of make_voice.py"""
import sys, socket, subprocess, json, struct, time, math
s = socket.create_server(('127.0.0.1', 0)); t0 = time.time()
p = subprocess.Popen(sys.argv[1:] + [str(s.getsockname()[1]), 'tok']); s.settimeout(60); c, _ = s.accept(); c.settimeout(60)
def rx(n):
    b = b''
    while len(b) < n:
        d = c.recv(n - len(b)); assert d, 'engine gone'; b += d
    return b
def frame():
    n, k = struct.unpack('<iB', rx(5)); b = rx(n - 1)
    return json.loads(b) if k == 74 else ('audio', f"{struct.unpack('<Q', b[:8])[0]:016x}", struct.unpack(f'<{len(b)//4-2}f', b[8:]))
def tx(m): b = json.dumps(m).encode(); c.sendall(struct.pack('<iB', len(b) + 1, 74) + b)
def song(m, until='done'):
    tx(dict(type='song', **m)); got = []
    while True:
        f = frame(); got.append(f)
        if isinstance(f, dict) and f['type'] in (until, 'error') and f.get('seq') == m['seq']: return got
def pitch(x, sr=44100):
    r = {l: sum(x[i] * x[i + l] for i in range(0, 3000, 2)) for l in range(60, 400)}; top = max(r.values())
    best = next(l for l in range(61, 399) if r[l] > .85 * top and r[l] >= r[l - 1] and r[l] >= r[l + 1])
    return sr / best
assert frame() == {'type': 'hello', 'token': 'tok'}
v = frame(); print('voices', [(x['name'], x['id']) for x in v['voices']], len(v['phonemizers']), round(time.time() - t0, 1), 's')
assert len(v['voices']) == 2
def notes(text, at=0.0, length=.4, pitches=(60, 64, 67)):
    return [dict(s=at + i * length, e=at + (i + 1) * length, p=pitches[i % len(pitches)], v=100, l=l) for i, l in enumerate(text)]
def rms(x): return math.sqrt(sum(a * a for a in x) / max(1, len(x)))
keep = {}
for q, vid in enumerate([x['id'] for x in v['voices']]):
    t = time.time()
    got = song(dict(seq=10 + q, singer=vid, bpm=140, notes=notes('からき', 0) + notes(['か', '+', 'ら'], 3)))
    plan = next(g for g in got if isinstance(g, dict) and g['type'] == 'plan'); audio = {g[1]: g[2] for g in got if isinstance(g, tuple)}
    print(vid, plan['phonemizer'], plan['renderer'], 'bad', plan['bad'], [(round(x['start'], 3), round(x['length'], 2), round(rms(audio[x['hash']]), 3)) for x in plan['phrases']], round(time.time() - t, 2), 's')
    assert plan['bad'] == [] and len(plan['phrases']) == 2 and all(rms(audio[x['hash']]) > .01 for x in plan['phrases'])
    ph = plan['phrases'][0]; x = audio[ph['hash']]
    for i, want in enumerate((60, 64, 67)):
        a = int((.15 + .4 * i - ph['start']) * 44100); hz = pitch(x[a:a + 4000]); want = 440 * 2 ** ((want - 69) / 12)
        print('  note', i, round(hz, 1), 'Hz, wanted', round(want, 1)); assert abs(hz / want - 1) < .03
    keep[vid] = audio
one = v['voices'][0]['id']
song(dict(seq=19, singer=one, bpm=140, notes=notes('からき', 0) + notes(['か', '+', 'ら'], 3)))       # (only the last song is kept)
got = song(dict(seq=20, singer=one, bpm=140, notes=notes('からき', 0) + notes(['か', 'ら', 'ら'], 3)))
n = sum(isinstance(g, tuple) for g in got); print('after one changed lyric:', n, 'phrase(s) sung'); assert n == 1
got = song(dict(seq=21, singer=one, bpm=140, notes=notes(['か', '漢', 'ら'])))
plan = next(g for g in got if isinstance(g, dict) and g['type'] == 'plan'); print('bad', plan['bad']); assert plan['bad'] == [1]
for i, x in enumerate([dict(gender=40), dict(vibrato=60), dict(breath=60)]):
    got = song(dict(seq=30 + i, singer=one, bpm=140, notes=notes('からき'), **x)); a = [g for g in got if isinstance(g, tuple)]
    print(x, 'new audio', len(a)); assert len(a) == 1
got = song(dict(seq=33, singer=one, bpm=140, notes=notes('からき', 100))); print('moved:', sum(isinstance(g, tuple) for g in got), 'sung again')
long = notes('からきくけこさしすせそ' * 20, 0, .25)
for i in range(6): tx(dict(type='song', seq=40 + i, singer=one, bpm=140, notes=long[:200 + i]))
t = time.time(); got = song(dict(seq=50, singer=one, bpm=140, notes=long)); print('220 notes', round(time.time() - t, 1), 's', [g for g in got if isinstance(g, dict) and g['type'] == 'error'])
c.close(); p.wait(10); print('engine ended with the connection: ok')
