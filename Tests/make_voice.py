"""Two made-up UTAU voices for the tests: python make_voice.py <OpenUtau folder>"""
import sys, os, wave, struct, math, random
F = {'a': (800, 1300), 'i': (300, 2300), 'u': (350, 1200), 'e': (500, 1900), 'o': (500, 900)}
KANA = dict(zip('あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもらりるれろわ',
                [c + v for c in ['', 'k', 's', 't', 'n', 'h', 'm', 'r'] for v in 'aiueo'] + ['wa']))
def sing(parts, hz):
    random.seed(1); out = []; phase = 0.0
    for kind, v, sec in parts:
        for i in range(int(sec * 44100)):
            phase += hz / 44100; x = 0
            if kind == 'v':
                f1, f2 = F[v]
                for h in range(1, 20):
                    f = h * hz; g = 1 / (1 + ((f - f1) / 120) ** 2) + 0.5 / (1 + ((f - f2) / 180) ** 2)
                    x += g * math.sin(2 * math.pi * phase * h)
                x *= 0.25
            elif kind == 'n': x = random.uniform(-.15, .15)
            out.append(x)
    return out
def save(path, x):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100)
        w.writeframes(b''.join(struct.pack('<h', int(max(-1, min(1, s)) * 30000)) for s in x))
def voice(root, name, vcv):
    d = os.path.join(root, 'Singers', name); os.makedirs(d, exist_ok=True)
    open(os.path.join(d, 'character.txt'), 'w', encoding='cp932').write(f'name={name}\n')
    oto = []
    for k, r in KANA.items():
        v = r[-1]
        if vcv and k not in 'あいうえおからき': continue
        cons = [('n', '', .06)] if len(r) > 1 else []
        if not vcv:
            save(os.path.join(d, k + '.wav'), sing([('s', '', .1)] + cons + [('v', v, .8)], 220))
            oto.append(f'{k}.wav={k},95,120,-700,{65 if cons else 10},10')
        else:
            for before in '-' + 'aiueo':
                f = f'{"x" if before == "-" else before}_{r}'
                save(os.path.join(d, f + '.wav'), sing([('s', '', .4) if before == '-' else ('v', before, .4)] + cons + [('v', v, .8)], 220))
                oto.append(f'{f}.wav={before} {k},150,350,-900,300,100')
    if not vcv:                     # a prefix.map without C4, as some real voices have; C4 must sing all the same
        names = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']
        open(os.path.join(d, 'prefix.map'), 'w', encoding='cp932').write(''.join(f'{names[t % 12]}{t // 12 - 1}\t\t\n' for t in range(107, 23, -1) if t != 60))
    open(os.path.join(d, 'oto.ini'), 'w', encoding='cp932').write('\n'.join(oto))
voice(sys.argv[1], 'テスト単独音', False); voice(sys.argv[1], 'テスト連続音', True)
