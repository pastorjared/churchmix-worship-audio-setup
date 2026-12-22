#!/usr/bin/env python3
"""Talk to the running ChurchMix program on this Mac. Run with no arguments for help.
Only talks to ChurchMix at 127.0.0.1. Every change is written down and can be undone."""
import sys, json, time, math, os, difflib, urllib.request
URL = 'http://127.0.0.1:8032'
HERE = os.path.dirname(os.path.abspath(__file__))
LOG = os.path.join(HERE, 'changes.jsonl')
HELP = """python3 tools/mix.py COMMAND
 LOOK
  status                      what is going on right now, every live channel
  listen [seconds]            average levels over a few seconds (default 6). Use this before and after a change
 CHANGE (small steps; ch is a channel number or name, e.g. 5 or "EG L")
  louder CH DB                nudge a channel up or down, stays automatic (-12..12, adds to what is there)
  tone CH KNOB VALUE          KNOB: lowcut(Hz) low mud pres air comp   (-12..12, sets the value)
  send CH EFFECT DB           EFFECT: drums2 verb1 verb2 verb3 slap delay1 delay3   (-60 = off .. 6). CH can be "all vocals"
  bus NAME DB                 shared fader: drums drums2 vox verb1 verb2 verb3 slap delay1 delay3 band vocals extra (-60 = off .. 12)
  bustone NAME KNOB VALUE     KNOB: low mud pres air (-12..12)  comp exc (0..10)  len (reverb %, or echo time in ms)
  forget CH                   forget what Auto learned about one channel
  ideal save|load|undo        teach Auto the whole balance | go back to it | take that back
  mix list | mix use NAME | mix save NAME   named mixes to start from
  whole KNOB VALUE            band(-6..6) under(-12..9) verb(-20..10) match(0..100) loud(-24..-12)
                              wide(0..100: guitars, keys and pads)
  fader CH DB | auto CH       take a fader by hand | give it back (Auto learns from where it was)
  pan CH VALUE | panauto CH   -1 left .. 1 right
  mute CH | unmute CH
  type CH TYPE                what the channel is, e.g. type 5 "Electric guitar" (names: types)
  lead CH                     this singer leads now, every other singer backs up (fine during a service)
  scene auto|worship|preaching|altar
  mode live|rehearsal         live locks solo. Going back to rehearsal needs --sure
  undo                        take back the last change (repeat for more)
 RECORD
  record on|off               full recording
  save                        keep the last 90 seconds in small files
 SHARE
  note TEXT                   write down what the person said or decided
  handoff                     make the text to paste into the other Claude chat
 RISKY, needs --sure and the person's yes: solo CH, unsolo, stream-mute, stream-unmute
 (solo needs no --sure when a listening device is set in Setup: it is then heard only there)"""
BUS = ['drums', 'drums2', 'vox', 'verb1', 'verb2', 'verb3', 'slap', 'delay1', 'delay3', 'band', 'vocals', 'extra', 'master']
TW = ['lowcut', 'low', 'mud', 'pres', 'air', 'comp']
SEND = ['drums2', 'verb1', 'verb2', 'verb3', 'slap', 'delay1', 'delay3']
BV = ['low', 'mud', 'pres', 'air', 'comp', 'exc']
WHOLE = {'band': (-6, 6), 'under': (-12, 9), 'verb': (-20, 10), 'match': (0, 100), 'wide': (0, 100), 'loud': (-24, -12)}
SC = ['listening', 'worship', 'preaching', 'altar']


def call(path, body=None):
    req = urllib.request.Request(URL + path, None if body is None else body.encode(), {'X-ChurchMix': '1'})
    try:
        return urllib.request.build_opener(urllib.request.ProxyHandler({})).open(req, timeout=20).read().decode()  # never through a proxy
    except OSError:
        sys.exit('ChurchMix is not open on this Mac. Open the ChurchMix app and press Start, then try again.')


def state():
    return json.loads(call('/state'))


def types():
    return json.loads(call('/devices'))['roles']


def chan(s, who):
    ch = s['ch']
    if who.isdigit() and 1 <= int(who) <= len(ch):
        return int(who) - 1
    w = who.lower().strip()
    hit = [i for i, c in enumerate(ch) if c['n'].lower().strip() == w] or [i for i, c in enumerate(ch) if w in c['n'].lower()]
    if len(hit) != 1:
        sys.exit('No channel called "%s".' % who if not hit else 'Which one? ' + ', '.join('%d %s' % (i + 1, ch[i]['n']) for i in hit))
    return hit[0]


def num(v, lo, hi):
    try:
        x = float(v)
    except ValueError:
        sys.exit('"%s" is not a number.' % v)
    if not math.isfinite(x) or x < lo or x > hi:
        sys.exit('Out of range: %s to %s.' % (lo, hi))
    return round(x, 2)


def write(row):
    row['at'] = time.strftime('%Y-%m-%d %H:%M:%S')
    with open(LOG, 'a') as f:
        f.write(json.dumps(row) + '\n')


def rows():
    try:
        with open(LOG) as f:
            return [json.loads(x) for x in f if x.strip()]
    except OSError:
        return []


def change(what, do, back):
    for line in do:
        call('/cmd', line)
    write({'what': what, 'do': do, 'back': back})
    print('Done: ' + what)


def show(s, name, i, inp, out):
    c = s['ch'][i]
    flags = ' '.join(x for x, y in (('BY HAND', c['man']), ('MUTED', c['m']), ('muted on X32', c['dm']), ('SOLO', c['so']), ('stopping a ring', c['k'])) if y)
    print('%2d %-16s %-18s in %6.1f  fader %6.1f  out %6.1f  %s' % (i + 1, c['n'][:16], name[c['r']][:18], inp, c['f'], out, flags))


def head(s):
    print('LIVE (solo locked) |' if s.get('live') else 'REHEARSAL |', 'Running' if s['running'] else 'NOT RUNNING (press Start)', '| moment:', SC[s['scene']], '| loudness %.1f' % s['lufs'], '| recording' if s['rec'] else '| not recording', '| auto mix', 'on' if s['auto'] else 'OFF', '| stream MUTED' if s['outmute'] else '')
    print('whole mix:', ' '.join('%s=%g' % (k, s[k]) for k in WHOLE), '| shared faders:', ' '.join('%s=%g' % (b, g['f']) for b, g in zip(BUS, s['bus'])))


def listen(secs):
    n, names = max(2, int(secs * 5)), types()
    acc, s, moments, loud = {}, None, {}, []
    for _ in range(n):
        s = state()
        moments[s['scene']] = moments.get(s['scene'], 0) + 1
        loud.append(s['lufs'])
        for i, c in enumerate(s['ch']):
            a = acc.setdefault(i, [0.0, 0.0])
            a[0] += 10 ** (c['i'] / 10)
            a[1] += 10 ** (c['o'] / 10)
        time.sleep(.2)
    head(s)
    db = lambda x: 10 * math.log10(x / n + 1e-12)
    speech = lead = rest = 0.0
    for i, c in enumerate(s['ch']):
        if not c['r'] or db(acc[i][0]) < -65:
            continue
        show(s, names, i, db(acc[i][0]), db(acc[i][1]))
        t = names[c['r']].lower()
        if any(k in t for k in ('pastor', 'speech', 'baptism')):
            speech += acc[i][1]
        elif 'lead' in t:
            lead += acc[i][1]
        elif not any(k in t for k in ('room', 'background', 'choir', 'video')):
            rest += acc[i][1]
    print('average over %.0f s: loudness %.1f, moments heard: %s' % (secs, sum(loud) / n, ', '.join(SC[k] for k in moments)))
    if rest and lead:
        print('lead singer compared with the band: %+.1f dB (about -4 in the mix the person liked)' % (db(lead) - db(rest)))
    if rest and speech > rest * .05:
        print('speaker compared with the band: %+.1f dB before the extra dip under speech (which adds up to 9 more)' % (db(speech) - db(rest)))


def handoff():
    s, names, out = state(), types(), []
    say = out.append
    say('=== CHURCHMIX HANDOFF ' + time.strftime('%Y-%m-%d %H:%M') + ' ===')
    say('Made on the church Mac by tools/mix.py. Version: ' + version())
    say('whole: ' + ' '.join('%s=%g' % (k, s[k]) for k in WHOLE))
    say('shared: ' + ' | '.join(' '.join(['%s %g' % (b, g['f'])] + ['%s %g' % (k, v) for k, v in zip(BV, g['v']) if v] + (['len %g' % g['len']] if g['len'] else []) + (['MUTED'] if g['m'] else [])) for b, g in zip(BUS, s['bus'])))
    say('all vocals sends: ' + ' '.join('%s %g' % (k, v) for k, v in zip(SEND, s['vs']) if v > -59.5) + ' | Auto follows learning %g%%' % s['follow'])
    say('channels (number name | type | input | louder | tone | by hand, pan, mute):')
    for i, c in enumerate(s['ch'][:32]):
        x = ['%d %s' % (i + 1, c['n']), names[c['r']], 'in %d' % (c['s'] + 1)]
        if c['nu']:
            x.append('louder %+g' % c['nu'])
        x += ['%s %g' % (k, v) for k, v in zip(TW, c['t']) if v]
        x += ['send %s %g' % (k, v) for k, v in zip(SEND, c['sn']) if v > -59.5]
        if c['tn']:
            x.append('learned %+.1f (speaking %+.1f, %d times)' % (c['ta'], c['ts'], c['tn']))
        if c['man']:
            x.append('fader by hand %g' % c['f'])
        if not c['pa']:
            x.append('pan %g' % c['p'])
        if c['m']:
            x.append('muted')
        say(' | '.join(x))
    say('what happened:')
    for r in rows()[-300:]:
        say('%s %s%s' % (r['at'], r['what'], ' (undone)' if r.get('undone') else ''))
    say('changes to the program itself:')
    any_ = False
    for f in ('engine.h', 'logic.h', 'main.cpp', 'ui.html'):
        with open(os.path.join(HERE, 'base', f)) as a, open(os.path.join(HERE, '..', 'src', f)) as b:
            d = list(difflib.unified_diff(a.read().splitlines(), b.read().splitlines(), 'base/' + f, 'src/' + f, lineterm='', n=0))
        any_ |= bool(d)
        out.extend(d)
    if not any_:
        say('none')
    say('=== END ===')
    text = '\n'.join(out)
    p = os.path.join(HERE, '..', 'HANDOFF.txt')
    with open(p, 'w') as f:
        f.write(text + '\n')
    print(text)
    print('\nAlso saved as HANDOFF.txt in the churchmix folder.')


def version():
    with open(os.path.join(HERE, '..', 'install.command')) as f:
        t = f.read()
    return t.split('ShortVersionString</key><string>')[1].split('<')[0]


def main(a):
    sure = '--sure' in a
    a = [x for x in a if x != '--sure']
    if not a or a[0] in ('help', '-h', '--help'):
        return print(HELP)
    k, r = a[0], a[1:]
    need = {'louder': 2, 'tone': 3, 'bus': 2, 'bustone': 3, 'send': 3, 'forget': 1, 'ideal': 1, 'mix': 1, 'whole': 2, 'fader': 2, 'auto': 1, 'pan': 2, 'panauto': 1, 'mute': 1, 'unmute': 1, 'lead': 1, 'type': 2, 'scene': 1, 'mode': 1, 'record': 1, 'solo': 1, 'note': 1}
    if len(r) < need.get(k, 0):
        sys.exit('That command needs more words.\n' + HELP)
    if k == 'note':
        write({'what': 'NOTE: ' + ' '.join(r), 'do': [], 'back': []})
        return print('Noted.')
    if k == 'types':
        return print(', '.join(types()))
    if k == 'listen':
        return listen(num(r[0], 1, 60) if r else 6)
    if k == 'handoff':
        return handoff()
    s = state()
    if k == 'status':
        names = types()
        head(s)
        for i, c in enumerate(s['ch']):
            if c['r'] and (c['i'] > -60 or c['man'] or c['m']):
                show(s, names, i, c['i'], c['o'])
        return
    if k == 'undo':
        rs = rows()
        for x in reversed(rs):
            if x['back'] and not x.get('undone'):
                for line in x['back']:
                    call('/cmd', line)
                x['undone'] = True
                with open(LOG, 'w') as f:
                    f.writelines(json.dumps(y) + '\n' for y in rs)
                return print('Undone: ' + x['what'])
        return print('Nothing to undo.')
    if k == 'record':
        want = r[0] == 'on'
        if bool(s['rec']) == want:
            return print('Already ' + ('recording.' if want else 'stopped.'))
        return print(call('/rec', '') or ('Recording.' if want else 'Recording stopped.'))
    if k == 'save':
        m = call('/clip', '')
        for _ in range(40):
            if not m.startswith('Saving'):
                break
            time.sleep(.5)
            m = state()['clip'] or m
        return print(m)
    if k == 'whole':
        if r[0] not in WHOLE:
            sys.exit('Knobs: ' + ', '.join(WHOLE))
        v = num(r[1], *WHOLE[r[0]])
        return change('whole mix %s %g -> %g' % (r[0], s[r[0]], v), ['%s 0 %g' % (r[0], v)], ['%s 0 %g' % (r[0], s[r[0]])])
    if k == 'bus':
        if r[0] not in BUS:
            sys.exit('Buses: ' + ', '.join(BUS))
        i, v = BUS.index(r[0]), num(r[1], -60, 0 if r[0] == 'master' else 12)
        return change('shared fader %s %g -> %g' % (r[0], s['bus'][i]['f'], v), ['b_fader %d %g' % (i, v)], ['b_fader %d %g' % (i, s['bus'][i]['f'])])
    if k == 'bustone':
        if r[0] not in BUS or r[1] not in BV + ['len']:
            sys.exit('Names: ' + ', '.join(BUS) + '. Knobs: ' + ', '.join(BV + ['len']))
        i = BUS.index(r[0])
        old = s['bus'][i]['len'] if r[1] == 'len' else s['bus'][i]['v'][BV.index(r[1])]
        v = num(r[2], 30, 1000) if r[1] == 'len' else num(r[2], 0, 10) if r[1] in ('comp', 'exc') else num(r[2], -12, 12)
        return change('shared %s %s %g -> %g' % (r[0], r[1], old, v), ['b_%s %d %g' % (r[1], i, v)], ['b_%s %d %g' % (r[1], i, old)])
    if k == 'send' and r[0].lower() == 'all vocals':
        if r[1] not in SEND[1:]:
            sys.exit('Effects: ' + ', '.join(SEND[1:]))
        q, v = SEND.index(r[1]), num(r[2], -60, 6)
        return change('all vocals into %s %g -> %g' % (r[1], s['vs'][q], v), ['vsend %d %g' % (q, v)], ['vsend %d %g' % (q, s['vs'][q])])
    if k == 'mix':
        if r[0] == 'list':
            return print('\n'.join(('* ' if m['n'] == s.get('mix') else '  ') + m['n'] for m in json.loads(call('/mixes'))) or 'No saved mixes yet.')
        if r[0] not in ('use', 'save') or len(r) < 2:
            sys.exit('Choose: list, use NAME or save NAME')
        m = call('/mix', ' '.join(r))
        write({'what': 'mix ' + ' '.join(r) + ': ' + m, 'do': [], 'back': []})
        return print(m)
    if k == 'ideal':
        if r[0] not in ('save', 'load', 'undo'):
            sys.exit('Choose: save, load or undo')
        m = call('/ideal', r[0])
        write({'what': 'ideal mix ' + r[0] + ': ' + m, 'do': [], 'back': []})
        return print(m)
    if k == 'scene':
        names = ['auto'] + SC[1:]
        if r[0] not in names:
            sys.exit('Choose: ' + ', '.join(names))
        v = -1 if r[0] == 'auto' else SC.index(r[0])
        return change('moment set to ' + r[0], ['scene 0 %d' % v], ['scene 0 %d' % s['force']])
    if k == 'mode':
        if r[0] not in ('live', 'rehearsal'):
            sys.exit('Choose: live or rehearsal')
        if r[0] == 'rehearsal' and not sure:
            sys.exit('This unlocks solo, which the stream can hear. Ask the person first, then add --sure.')
        return change('switched to ' + r[0], ['live 0 %d' % (r[0] == 'live')], [])
    if k == 'solo' and s.get('lock'):
        sys.exit('Solo is locked because ChurchMix is set to Live.')
    if k in ('solo', 'unsolo', 'stream-mute', 'stream-unmute'):
        if not sure and not (k in ('solo', 'unsolo') and s.get('ph')):  # with a listening device set, solo never reaches the stream
            sys.exit('This changes what everyone watching hears. Ask the person first, then add --sure.')
        if k == 'solo':
            i = chan(s, r[0])
            return change('solo ' + s['ch'][i]['n'], ['solo %d 1' % i], ['solo %d 0' % i])
        line = {'unsolo': 'nosolo 0 0', 'stream-mute': 'outmute 0 1', 'stream-unmute': 'outmute 0 0'}[k]
        return change(k, [line], {'unsolo': [], 'stream-mute': ['outmute 0 0'], 'stream-unmute': ['outmute 0 1']}[k])
    if k not in need:
        sys.exit('Unknown command.\n' + HELP)
    i = chan(s, r[0])
    c, n = s['ch'][i], s['ch'][i]['n']
    if k == 'louder':
        d = num(r[1], -12, 12)
        v = max(-12, min(12, round(c['nu'] + d, 2)))
        return change('%s louder/softer %+g -> %+g dB' % (n, c['nu'], v), ['nudge %d %g' % (i, v)], ['nudge %d %g' % (i, c['nu'])])
    if k == 'send':
        if r[1] not in SEND:
            sys.exit('Effects: ' + ', '.join(SEND))
        q, v = SEND.index(r[1]), num(r[2], -60, 6)
        return change('%s into %s %g -> %g' % (n, r[1], c['sn'][q], v), ['s_%s %d %g' % (r[1], i, v)], ['s_%s %d %g' % (r[1], i, c['sn'][q])])
    if k == 'forget':
        return change('%s: forgot what Auto learned' % n, ['forget %d 0' % i], ['taste %d %g' % (i, c['ta']), 'tastes %d %g' % (i, c['ts']), 'tn %d %d' % (i, c['tn'])])
    if k == 'tone':
        if r[1] not in TW:
            sys.exit('Knobs: ' + ', '.join(TW))
        old, v = c['t'][TW.index(r[1])], num(r[2], 0, 400) if r[1] == 'lowcut' else num(r[2], -12, 12)
        return change('%s tone %s %g -> %g' % (n, r[1], old, v), ['%s %d %g' % (r[1], i, v)], ['%s %d %g' % (r[1], i, old)])
    if k in ('fader', 'auto'):
        back = ['fader %d %g' % (i, c['f'])] if c['man'] else ['release %d 0' % i]
        if k == 'auto':
            return change(n + ' fader back to automatic', ['auto %d 0' % i], back)
        v = num(r[1], -60, 12)
        return change('%s fader by hand %.1f -> %g' % (n, c['f'], v), ['fader %d %g' % (i, v)], back)
    if k in ('pan', 'panauto'):
        back = ['panauto %d 0' % i] if c['pa'] else ['pan %d %g' % (i, c['p'])]
        if k == 'panauto':
            return change(n + ' pan back to automatic', ['panauto %d 0' % i], back)
        v = num(r[1], -1, 1)
        return change('%s pan -> %g' % (n, v), ['pan %d %g' % (i, v)], back)
    if k in ('mute', 'unmute'):
        return change('%s %sd' % (n, k), ['mute %d %d' % (i, k == 'mute')], ['mute %d %d' % (i, bool(c['m']))])
    if k == 'lead':
        if c['r'] not in (1, 2, 3):
            sys.exit(n + ' is not a singer. Set its type to "Background vocal" first.')
        was = [j for j, x in enumerate(s['ch']) if x['r'] == 1]
        return change('%s is the lead singer now' % n, ['lead %d 1' % i], ['lead %d 1' % was[0]] if was else ['role %d %d' % (i, c['r'])])
    if k == 'type':
        t = types()
        hit = [j for j, x in enumerate(t) if x.lower() == r[1].lower()] or [j for j, x in enumerate(t) if r[1].lower() in x.lower()]
        if len(hit) != 1:
            sys.exit('Types: ' + ', '.join(t))
        return change('%s type %s -> %s' % (n, t[c['r']], t[hit[0]]), ['role %d %d' % (i, hit[0])], ['role %d %d' % (i, c['r'])])


main(sys.argv[1:])
