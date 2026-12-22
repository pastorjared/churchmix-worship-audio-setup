#!/usr/bin/env python3
"""Checks ChurchMix against MIXING STANDARD.md. Changes nothing, and is safe to run while ChurchMix is mixing.

  python3 tools/check_standard.py "FOLDER"        a folder made by "Save this part" (at least 40 seconds long)
  python3 tools/check_standard.py "FOLDER" PROGRAM    the same, with another build of ChurchMix

It mixes the recording with ChurchMix and measures the result. Needs nothing installed but Python 3."""
import csv, json, math, os, subprocess, sys, tempfile, wave
from array import array

HERE = os.path.dirname(os.path.abspath(__file__))
STD = json.load(open(os.path.join(HERE, 'standard.json')))
APP = os.path.expanduser('~/Applications/ChurchMix.app/Contents/MacOS/churchmix')
db = lambda x: 10 * math.log10(x + 1e-12)


def read(path, spans):
    w = wave.open(path)
    n, sr = w.getsampwidth(), w.getframerate()
    left, right = [], []
    for a, b in spans:
        w.setpos(min(w.getnframes(), int(a * sr)))
        raw = w.readframes(int((b - a) * sr))
        if n == 2:
            v = array('h', raw)
            if sys.byteorder == 'big':
                v.byteswap()
            k = 1 / 32768
        else:
            v = [int.from_bytes(raw[i:i + 3], 'little', signed=True) for i in range(0, len(raw) - 2, 3)]
            k = 1 / 8388608
        left += [x * k for x in v[0::2]]
        right += [x * k for x in v[1::2]]
    return left, right, sr


def band(x, f, sr):
    w = 2 * math.pi * f / sr
    al = math.sin(w) / 2.8
    b, a1, a2 = al / (1 + al), -2 * math.cos(w) / (1 + al), (1 - al) / (1 + al)
    x1 = x2 = y1 = y2 = s = 0.0
    for v in x:
        y = b * (v - x2) - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, v, y1, y
        s += y * y
    return s


def main():
    if len(sys.argv) < 2 or not os.path.isdir(sys.argv[1]):
        sys.exit(__doc__)
    folder, app = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else APP
    if not os.path.exists(app):
        sys.exit('ChurchMix was not found at ' + app)
    role = {}
    for f in ('channels.txt',):
        p = os.path.join(folder, f)
        if not os.path.exists(p):
            sys.exit('That folder has no channels.txt. Use one made by "Save this part".')
        for l in open(p):
            q = l.split()
            if len(q) == 3 and q[0] == 'role':
                role[int(q[1])] = int(q[2])
    out = os.path.join(tempfile.mkdtemp(), 'mix.wav')
    r = subprocess.run([app, '--render', folder, out], capture_output=True, text=True)
    if r.returncode or not os.path.exists(out):
        sys.exit('ChurchMix could not mix that folder.\n' + r.stdout[-400:] + r.stderr[-400:])
    rows = list(csv.reader(open(out + '.csv')))
    col = {h: i for i, h in enumerate(rows[0])}
    rows = [[float(v) for v in q] for q in rows[1:]]
    roles = sorted(role)
    bad = 0

    def show(name, v, lo, hi, unit='dB'):
        nonlocal bad
        ok = lo <= v <= hi
        bad += not ok
        print('%s  %-46s %6.1f   allowed %5.1f to %5.1f %s' % ('OK  ' if ok else 'LOOK', name, v, lo, hi, unit))

    def power(q, kinds):
        return sum(10 ** (q[col['out%d' % (i + 1)]] / 10) for i in roles if role[i] in kinds and 'out%d' % (i + 1) in col)
    SING, DRUM, BASS, REST, TALK = (1, 2, 3), (7, 8, 9, 10, 20, 21), (11,), (12, 13, 14, 15, 16, 18), (4, 5, 6, 22)

    song = [q for q in rows if q[0] > 20 and q[col['scene']] == 1]
    if len(song) > 100:
        spans, start = [], None
        for q in song:
            if start is None or q[0] - last > .3:
                if start is not None:
                    spans.append((start, last))
                start = q[0]
            last = q[0]
        spans.append((start, last))
        left, right, sr = read(out, spans)
        e = [band(left, f, sr) + band(right, f, sr) for f in STD['bands_hz']]
        for f, v, t in zip(STD['bands_hz'], e, STD['tone_db']):
            show('worship tone at %d Hz' % f, db(v / sum(e)), t - STD['tone_tolerance'], t + STD['tone_tolerance'])
        m = sum((a + b) ** 2 for a, b in zip(left, right))
        s = sum((a - b) ** 2 for a, b in zip(left, right))
        show('width of the whole mix (side against middle)', db(s / m), *STD['width_range'])
        mean = lambda kinds: sum(power(q, kinds) * (10 ** (q[col['duck']] / 10) if kinds != SING else 1) for q in song) / len(song)
        d, b, o, v = mean(DRUM), mean(BASS), mean(REST), mean(SING)
        full = all(x > 1e-7 for x in (d, b, o, v))
        if full:
            for n, x in (('singers against the band', v), ('drums against the band', d), ('bass against the band', b), ('guitars, keys and pads against the band', o)):
                show(n, db(x) - db(d + b + o), *STD['internal'][n])
        else:
            print('--    Not a full band (needs singers, drums, bass and guitars or keys), so the balance was not checked.')
    else:
        print('--    Less than 10 seconds of worship after the first 20 seconds, so the band was not checked.')
    dt = max(rows[1][0] - rows[0][0], 1e-3) if len(rows) > 1 else 1
    n, gaps = max(1, int(1 / dt)), []
    for k in range(0, len(song) - n, n):  # second by second, while the leader is singing
        a = sum(power(q, (1,)) for q in song[k:k + n]) / n
        z = sum(power(q, (2, 3)) for q in song[k:k + n]) / n
        if db(a) > -30:
            gaps.append(db(a) - db(z))
    if len(gaps) > 9 and min(gaps) < 60:
        gaps.sort()
        show('lead singer over all the backups together', min(60, gaps[len(gaps) // 2]), STD['lead_over_backups'], 60)
        show('time the backups are louder than the lead', 100 * sum(g < 0 for g in gaps) / len(gaps), 0, STD['backups_louder_percent'], '%')
    talk = [q for q in rows if q[0] > 20 and q[col['scene']] in (2, 3) and db(power(q, TALK)) > -32]
    if len(talk) > 50:
        t = sum(power(q, TALK) for q in talk)
        z = sum(power(q, DRUM + BASS + REST) * 10 ** (q[col['duck']] / 10) + power(q, SING) for q in talk)
        show('person speaking against everything else', min(60, db(t) - db(z)), STD['speech_min'], 60)
    print('\nMatches the standard.' if not bad else '\n%d to look at. This recording may simply be different (few players, a very bright room), so check with your ears and against another recording before changing anything.' % bad)
    sys.exit(1 if bad else 0)


main()
