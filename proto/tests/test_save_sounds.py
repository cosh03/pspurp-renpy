#!/usr/bin/env python3
"""Saves keep their music when the game is converted again: a sound's name comes from its source (audio_ids.py), and --old-pak brings
the file numbers in saves of older builds along. Converts small games and loads real saves on the host build; needs gcc, zlib, ffmpeg.
`python3 -I proto/tests/test_save_sounds.py`"""
import hashlib, pathlib, re, shutil, struct, subprocess, sys, tempfile
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(HERE), str(HERE / 'tests')]
import audio_ids as AID
from test_many_shown import host, play
SOUNDS = {'early.ogg': 3.1, 'theme.ogg': 7.4, 'night.ogg': 5.2, 'wind.ogg': 4.3, 'new1.ogg': 2.2, 'new2.ogg': 6.6, 'line.ogg': 1.7, 'hit.ogg': .4}
SCRIPT = '''define e = Character("Eve")
image bg = Solid("#204060")
%slabel start:
    scene bg
    play sound "hit.ogg"
    play music "early.ogg"
    e "One."
    play music %s
    play audio "wind.ogg" loop
    voice "line.ogg"
    e "Two."
    $ renpy.save("1")
    e "Three."
    play music "night.ogg"
    e "Four."
    return
'''
# a conversion as it was before: numbered names, no --old-pak
NUMBERS = '''import sys, runpy; sys.path.insert(0, %r); import audio_ids
n = {}
def name(f): return 'aud/%%04d.%%s' %% (f['id'], 'pcm' if f['kind'] == 'pcm' else 'mp3')
audio_ids.name = name; sys.argv = sys.argv[1:]; runpy.run_path(sys.argv[0], run_name='__main__')'''
ADDED = 'label before:\n    play sound "new1.ogg"\n    play music "new2.ogg"\n    return\n'      # (a label of its own: the save's stays the same)

def convert(d, name, script, *args, numbers=False):
    g = d / name / 'game'; g.mkdir(parents=True); (g / 'script.rpy').write_text(script)
    for f, s in SOUNDS.items(): shutil.copy(d / 'snd' / f, g / f)
    out = d / (name + '-out'); r = subprocess.run([sys.executable, '-I'] + (['-c', NUMBERS % str(HERE)] if numbers else []) + [str(HERE / 'convert.py'), str(d / name), str(out), *map(str, args)], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-2000:]
    for p in [*out.glob('*.bin'), *out.glob('*.txt'), out / 'aud']:        # only data.pak, as on the card (the player also takes loose files)
        shutil.rmtree(p) if p.is_dir() else p.unlink()
    (out / 'saves').mkdir(); (out / 'debug.txt').write_text('128'); return out
def key(kind, src): AID.reset(); return AID.name({'kind': kind, 'src': src})
def load(exe, d, game, save, n=[0]):
    """-> what plays after loading the save: (music, all sounds asked for), the log"""
    n[0] += 1; shutil.copy(save, game / 'saves' / save.name); (game / 'load.txt').write_text(re.search(r'\d+', save.name)[0])
    _, log = play(exe, game, d / ('load%d' % n[0]), ['wait 200']); (game / 'load.txt').unlink(missing_ok=True)
    assert re.search(r'load.*slot=\d+ status=\d+', log), log[-3000:]
    req = re.findall(r'stream=(\d+) kind=(\d+) (.*)', log); return [x[2].strip() for x in req if x[0] == '0'][-1:], [x[2].strip() for x in req], log

def test_names():
    a = key('mp3', 'bgm/a.ogg'); assert re.fullmatch(r'aud/[0-9a-f]{8}\.mp3', a) and a == key('mp3', 'bgm/a.ogg') != key('voice', 'bgm/a.ogg') and key('pcm', 'x').endswith('.pcm')
    AID.reset(); assert len({AID.name({'kind': 'pcm', 'src': 'x', 'ss': s, 'to': -1}) for s in range(500)}) == 500
    AID.reset(); h = key('mp3', 'x')[4:12]; AID._taken['aud/%s.mp3' % h] = 'another'; assert re.fullmatch(r'aud/%s[0-9a-f]\.mp3' % h, AID.name({'kind': 'mp3', 'src': 'x'})); AID.reset()

def test_match():
    """by order and length: also at another bit rate, stereo instead of mono, equal lengths side by side, sounds added and dropped"""
    mp3 = lambda br, sec: (bytes([255, 251, AID.RATES[3].index(br) << 4, 0]), int(br * 125 * sec))
    L = lambda ext, x: AID.length(ext, *x)
    assert L('mp3', mp3(64, 60.0)) == L('mp3', mp3(128, 60.0)) != L('mp3', mp3(64, 61)) and L('pcm', (b'', 44100)) == L('pcm', (b'', 176400)) != L('pcm', (b'', 50000))
    assert L('pcm', (b'', 0)) == ('pcm', -1) and L('mp3', (b'', 0)) == L('mp3', (b'\xff\xfb\x00\x00', 4)) == L('mp3', (b'ID3\0\0\0\x7f\x7f\x7f\x7f\0', 11)) == ('mp3', -1)
    old = [('o%d' % i, ('mp3', x)) for i, x in enumerate((50, 70, 70, 90, 12, 33))]; new = [('n%d' % i, ('mp3', x)) for i, x in enumerate((5, 50, 70, 70, 6, 89, 33, 8))]
    m = AID.match(old, new); assert m['o0'] == 'n1' and m['o1'] == 'n2' and m['o2'] == 'n3' and m['o5'] == 'n6' and 'o4' not in m, m
    assert AID.match([('a', ('pcm', -1))], [('b', ('pcm', -1))]) == {}

def pak(path, members, sizes={}):
    """a data.pak of {name: bytes}; sizes: what the index says instead (a note)"""
    at = 12 + sum(10 + len(n) for n in members); idx = b''
    for n, b in members.items(): idx += struct.pack('<H', len(n)) + n.encode() + struct.pack('<II', at, sizes.get(n, len(b))); at += len(b)
    path.write_bytes(struct.pack('<4sII', b'RPK1', len(members), len(idx)) + idx + b''.join(members.values())); return path
def sweep(f, sec, *args):
    """a sound of its own per f, a bit different left and right"""
    return subprocess.run(['ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', 'aevalsrc=.4*sin(2*PI*(%d+90*t)*t)+.1*sin(2*PI*3*t)|.4*sin(2*PI*(%d+90*t)*t):d=%s:s=44100' % (f, f, sec), *args, '-'], check=True, stdout=subprocess.PIPE).stdout
def mp3(f, sec, br=64): return sweep(f, sec, '-ac', '2', '-b:a', '%dk' % br, '-f', 'mp3')
def pcm(f, sec, rate=22050, ch=2): return sweep(f, sec, '-ar', str(rate), '-ac', str(ch), '-f', 's16le')
def told(olds, new):
    """[data.pak], {new name: bytes or (bytes, fmt)} -> {build: {number: new name}}"""
    with tempfile.TemporaryDirectory() as td:
        rows = []
        for i, (n, b) in enumerate(new.items()):
            b, fmt = b if isinstance(b, tuple) else (b, 0); f = pathlib.Path(td) / str(i); f.write_bytes(b); rows.append((n, f, fmt))
        t = AID.old_names([AID.read_old(o) for o in olds], rows)
    return {int(b.split('\n')[0]): dict(x.split(' ') for x in b.split('\n')[1:] if x) for b in t.split('@')[1:]}
def numbered(ext, sounds, build=7): return {'script.bin': b'x' * build, **{'aud/%04d.%s' % (i, ext): b for i, b in enumerate(sounds)}}

def test_only_sure_sounds():
    """a dropped sound next to one of the same length: silent, never the neighbour; the same bytes and other settings are found"""
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); f = [300, 520, 760, 1000]; fmt = {(22050, 1): 0, (11025, 1): 1, (22050, 2): 4, (44100, 2): 6}
        a = [mp3(x, 3) for x in f]; o = pak(d / 'a.pak', numbered('mp3', a))
        assert told([o], {'n%d.mp3' % i: a[i] for i in (0, 2, 3)}) == {7: {'0000': 'n0.mp3', '0002': 'n2.mp3', '0003': 'n3.mp3'}}
        assert told([o], {'n0.mp3': a[0], 'x.mp3': mp3(1300, 3), 'n2.mp3': a[2], 'n3.mp3': a[3]}) == {7: {'0000': 'n0.mp3', '0002': 'n2.mp3', '0003': 'n3.mp3'}}       # (another one in its place)
        assert told([o], {'n%d.mp3' % i: a[i] for i in (3, 1, 0)}) == {7: {'0000': 'n0.mp3', '0001': 'n1.mp3', '0003': 'n3.mp3'}}         # (moved)
        assert told([o], {'n%d.mp3' % i: mp3(f[i], 3, 128) for i in (0, 2, 3)}) == {7: {'0000': 'n0.mp3', '0002': 'n2.mp3', '0003': 'n3.mp3'}}
        e = [pcm(x, 1.5, 22050, 1) for x in f]; o = pak(d / 'e.pak', numbered('pcm', e))
        for s in fmt:
            if s == (11025, 1): continue
            assert told([o], {'n%d.pcm' % i: (pcm(f[i], 1.5, *s), fmt[s]) for i in (1, 2, 3)}) == {7: {'0001': 'n1.pcm', '0002': 'n2.pcm', '0003': 'n3.pcm'}}, s
        # nothing sure: silence, and the same length by chance
        assert not any(told([pak(d / 's.pak', numbered('pcm', [bytes(44100)]))], {'n.pcm': pcm(300, 1, 22050, 1)}).values())
        # two files with the same sound: each number its own, in order
        assert told([pak(d / 't.pak', numbered('mp3', [a[0], a[1], a[0]]))], {'p.mp3': a[0], 'q.mp3': a[1], 'r.mp3': a[0]}) == {7: {'0000': 'p.mp3', '0001': 'q.mp3', '0002': 'r.mp3'}}

def test_notes_and_several_paks():
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); a = [mp3(x, 2) for x in (300, 520, 760)]; new = {'n%d.mp3' % i: b for i, b in enumerate(a)}; full = {7: {'0000': 'n0.mp3', '0001': 'n1.mp3', '0002': 'n2.mp3'}}
        m = numbered('mp3', a); short = {n: b[:512] for n, b in m.items()}; sizes = {n: len(b) for n, b in m.items()}
        sums = ''.join('%s %s\n' % (n, hashlib.sha1(b).hexdigest()) for n, b in m.items() if n[:3] == 'aud').encode()
        assert told([pak(d / 'note.pak', {**short, 'audsum.txt': sums}, sizes)], new) == full
        assert not any(told([pak(d / 'nosum.pak', short, sizes)], new).values())       # (a start and a size are not sure)
        # an in-between build that had lost sounds does not hide what an older pak knows; a sound that is gone keeps its line
        old = pak(d / 'old.pak', m); part = pak(d / 'part.pak', {'script.bin': b'y' * 9, 'audold.txt': b'@7\n0001 n1.mp3\n0002 gone.mp3\n'})
        assert told([part, old], new) == full and told([part], new) == {7: {'0001': 'n1.mp3', '0002': 'gone.mp3'}}
        # cut in the last sound: the others count
        b = old.read_bytes(); (d / 'cut.pak').write_bytes(b[:-99]); assert told([d / 'cut.pak'], new) == {7: {'0000': 'n0.mp3', '0001': 'n1.mp3'}}

def test_a_note_with_prints():
    """the note of a build converted with other settings tells the same as the whole build; never another sound"""
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); f = [300, 520, 760, 1000]
        def note(o):
            m = AID.Pak(o); b = {n: m.read(n) for n in m.ents}; m.close(); w = AID.waves(o)
            sums = ''.join('%s %s\n' % (n, hashlib.sha1(x).hexdigest()) for n, x in b.items() if n[:3] == 'aud').encode()
            head = {n: x[:512] for n, x in b.items()}; size = {n: len(x) for n, x in b.items()}
            return pak(d / 'cut.pak', {**head, 'audsum.txt': sums, 'audwav.bin': w[:-9]}, size), pak(d / 'note.pak', {**head, 'audsum.txt': sums, 'audwav.bin': w}, size)
        o = pak(d / 'a.pak', numbered('mp3', [mp3(x, 3) for x in f])); cut, n = note(o)
        new = {'n%d.mp3' % i: mp3(f[i], 3, 128) for i in (3, 0, 2)}; new['x.mp3'] = mp3(1300, 3, 128); full = {7: {'0000': 'n0.mp3', '0002': 'n2.mp3', '0003': 'n3.mp3'}}
        assert told([n], new) == told([o], new) == full and told([cut], new) == {7: {'0000': 'n0.mp3', '0002': 'n2.mp3'}}
        o = pak(d / 'e.pak', numbered('pcm', [pcm(x, 1.5, 22050, 1) for x in f] + [bytes(66150)])); _, n = note(o)
        for s, fmt in {(22050, 2): 4, (44100, 2): 6, (11025, 1): 1}.items():
            new = {'n%d.pcm' % i: (pcm(f[i], 1.5, *s), fmt) for i in (1, 2, 3)}; assert told([n], new) == {7: {'%04d' % i: 'n%d.pcm' % i for i in (1, 2, 3)}}, s
        # a print correlates as the wave does: two takes of one track are two sounds, and a later start is the same one
        rnd = AID.np.random.RandomState(4); x, y = rnd.standard_normal((2, 90000)).astype('f4'); p = AID.print_of(x)
        assert AID.alike_print(p, x[200:], 480) > .99 < AID.alike_print(p, AID.np.concatenate([y[:200], x]), 480) and AID.alike_print(p, y, 480) < .3
        assert max(AID.alike_print(p, .91 * x + (1 - .91 ** 2) ** .5 * rnd.standard_normal(90000).astype('f4'), 480) for _ in range(40)) < AID.SURE
        # another onset before the same tail counts; and a steady beat every 64 ms * k (it filled a few sums only)
        np = AID.np; tail = rnd.standard_normal(5780) * np.exp(-np.arange(5780) / 1900); a, b = np.zeros((2, 6000), 'f4'); a[:5780] = tail; b[220:] = tail; b[:215] = rnd.standard_normal(215)
        b[:215] *= .5 * np.linalg.norm(tail) / np.linalg.norm(b[:215]); assert AID.alike(a, b, 220) < AID.SURE and abs(AID.alike_print(AID.print_of(a), b, 220) - AID.alike(a, b, 220)) < .03
        for per in (4096, 5120):
            for _ in range(30):
                a, b = np.zeros((2, 96000), 'f8'); env = np.exp(-np.arange(80) / 16)
                for s in range(80, 95000, per): a[s:s + 80] += rnd.standard_normal(80) * env; b[s:s + 80] += rnd.standard_normal(80) * env
                b -= a * np.dot(a, b) / np.dot(a, a); b = .9 * a / np.linalg.norm(a) + .436 * b / np.linalg.norm(b); assert AID.alike_print(AID.print_of(a.astype('f4')), b.astype('f4'), 480) < AID.SURE, per
        # the notes on people's PCs hold sums made with these places: another value here silences them all
        at, sign = AID._places(0, 5000); assert at[:6].tolist() == [95, 294, 415, 424, 358, 421] and (AID.FIRST, AID.PARTS, AID.PRINT) == (480, 512, 548)
        assert hashlib.sha1(at.astype('<i8').tobytes() + sign.astype('<f4').tobytes()).hexdigest() == '1a684af4b9acd545d76e02b4653429d8cbad7c21'
        assert not any(AID.print_of(AID.np.zeros(9000, 'f4'))) and AID.alike_print(bytes(AID.PRINT), x, 480) == 0

def test_old_pak_in_the_output_folder():
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); (d / 'g/game').mkdir(parents=True); (d / 'o').mkdir(); (d / 'g/game/script.rpy').write_text('label start:\n    play music "a.mp3"\n    "One."\n    return\n')
        (d / 'g/game/a.mp3').write_bytes(mp3(300, 4, 128)); old = pak(d / 'o/data.pak', numbered('mp3', [mp3(700, 4), mp3(300, 4, 96)]))       # (other settings: its bytes are read late)
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(d / 'g'), str(d / 'o'), '--old-pak', str(old)], capture_output=True, text=True); assert r.returncode == 0, r.stderr[-2000:]
        assert AID.Pak(d / 'o/data.pak').read(AID.OLD).decode() == '@7\n0001 %s\n' % key('mp3', 'a.mp3')
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(d / 'g'), str(d / 'o'), '--old-pak'], capture_output=True, text=True); assert r.returncode and 'Traceback' not in r.stderr and (d / 'o/data.pak').exists(), r.stderr

def test_saves():
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); (d / 'snd').mkdir(); exe = host(d)
        for i, (f, s) in enumerate(SOUNDS.items()): subprocess.run(['ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', 'sine=%d:d=%s:r=44100' % (300 + 70 * i, s), str(d / 'snd' / f)], check=True)
        for music, part in (('"theme.ogg"', ''), ('"<from 1.0 loop 2.0>theme.ogg"', '<from 1')):
            t = 'p' if part else 'w'; one = SCRIPT % ('', music); two = SCRIPT % (ADDED, music)
            old = convert(d, t + 'old', one, numbers=True); play(exe, old, d / (t + 'mk'), ['wait 60'] + ['press CROSS', 'wait 60'] * 6)
            save = next((old / 'saves').glob('save*.bin')); assert re.search(rb'aud/\d{4}\.mp3', save.read_bytes())
            theme = key('mp3', 'theme.ogg')
            new = convert(d, t + 'new', two, '--old-pak', old / 'data.pak'); mus, req, log = load(exe, d, new, save)
            assert len(mus) == 1 and mus[0].endswith(theme) and mus[0].startswith(part), (mus, log[-2500:])

            # without the old build: nothing, not another sound
            bare = convert(d, t + 'bare', two); mus, req, log = load(exe, d, bare, save); assert not mus and 'music=0' in log, (mus, log[-2500:]); assert AID.OLD not in AID.Pak(bare / 'data.pak').ents
            # a save of the new names loads in any later conversion; the old numbers are passed on
            (new / 'saves' / save.name).unlink(); play(exe, new, d / (t + 'mk2'), ['wait 60'] + ['press CROSS', 'wait 60'] * 7)
            s2 = next((new / 'saves').glob('save*.bin')); assert theme.encode() in s2.read_bytes()
            shutil.copy(s2, d / ('second-' + s2.name)); later = convert(d, t + 'later', one, '--old-pak', new / 'data.pak')
            mus, req, log = load(exe, d, later, s2); assert mus and mus[0].endswith(theme), log[-2500:]
            mus, req, log = load(exe, d, later, save); assert mus and mus[0].endswith(theme), log[-2500:]
        # an unreadable old pak is left out; the old pak may lie in the output folder
        (d / 'bad.pak').write_bytes(b'RPK2' + b'\xff' * 40); bad = convert(d, 'bad', one, '--old-pak', d / 'bad.pak', '--old-pak', d / 'none.pak'); assert AID.OLD not in AID.Pak(bad / 'data.pak').ents

if __name__ == '__main__':
    for k, f in list(globals().items()):
        if k.startswith('test_') and callable(f): f(); print('ok', k)
