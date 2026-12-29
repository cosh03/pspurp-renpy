#!/usr/bin/env python3
"""Partial playback, "<from 1.5 to 7 loop 2>music.ogg", "<silence 1.3>", and sounds named at run time: the player's reading of it
(psp/vn_aspec.h), starting an MP3 inside the file (psp/vn_mix.h), loop points of effects, and the converter (audio_parts.py).
Before, every such sound was reported as missing and not played. Needs gcc + ffmpeg. `python3 -I proto/tests/test_partial.py [-v]`"""
import ctypes, functools, pathlib, signal, subprocess, sys, tempfile
import numpy as np
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
import convert as cv, audio_parts as AUD, pycompile as PY
C = r'''
#include "vn_mix.h"
#include "vn_aspec.h"
int parse(const char *s, double *v, char *sync) { ASpec a; const char *r = aspec_parse(s, &a); v[0] = a.from; v[1] = a.to; v[2] = a.loop; v[3] = a.volume; v[4] = a.silence; v[5] = a.bad; strcpy(sync, a.sync); return r - s; }
double start(const char *s, int looped) { ASpec a; aspec_parse(s, &a); return aspec_start(&a, looped); }
int samples(double s, int rate) { return aspec_samples(s, rate); }
int leadin(const unsigned char *b, int n, int at, unsigned char *out, int cap, int *nf) { return vmx_mp3_leadin(b, n, at, out, cap, nf); }
int flen(const unsigned char *h) { return vmx_mp3_len(h, 1); }
int clip(int *mix, int n, const short *p, int frames, int pos, int shift, int lp) { return vmx_clip(mix, n, p, frames, pos, shift, 1, lp, 32768, 32768); }
'''
VERBOSE = '-v' in sys.argv

@functools.lru_cache(None)
def lib():
    d = pathlib.Path(tempfile.mkdtemp()); (d / 't.c').write_text(C)
    subprocess.run(['gcc', '-std=gnu99', '-O2', '-Wall', '-Wno-unused-function', '-fsanitize=undefined', '-fno-sanitize-recover', '-shared', '-fPIC',
                    '-I', str(HERE / 'psp'), str(d / 't.c'), '-o', str(d / 't.so')], check=True)
    l = ctypes.CDLL(str(d / 't.so')); l.start.restype = ctypes.c_double; l.samples.argtypes = [ctypes.c_double, ctypes.c_int]; return l
def P(a): return a.ctypes.data_as(ctypes.c_void_p)

# ---------------------------------------------------------------- the part itself
def cparse(s):
    v = (ctypes.c_double * 6)(); sync = ctypes.create_string_buffer(24); r = lib().parse(s.encode(), v, sync)
    return dict(zip(('from', 'to', 'loop', 'volume', 'silence', 'bad'), v), sync=sync.value.decode(), file=s.encode()[r:].decode())

def test_player_and_converter_read_the_same():
    for s in ('a.ogg', '<from 1.5>a.ogg', '<to 50.0>bgm/credits.ogg', '<loop 4.316 to 12.453>bgm/7.ogg', '<from 0 to .5>x.ogg', '< from  2 loop  3 volume 0.25 >x.ogg', '<silence .5>',
              '<sync music loop 2>x.ogg', '<from>x.ogg', '<from a>x.ogg', '<speed 2>x.ogg', '<>x.ogg', '<from 1e1>x.ogg'):
        c = cparse(s); d, f = AUD.parse(s); assert c['file'] == f, (s, c)
        assert bool(c['bad']) == (d is None), (s, c, d)
        if d is None: continue
        for k, none in (('from', 0), ('to', -1), ('loop', -1), ('volume', 1)):
            if not (k == 'to' and 'silence' in d): assert c[k] == d.get(k, none), (s, k, c, d)
        assert c['sync'] == d.get('sync', '') and c['silence'] == ('silence' in d) and ('silence' not in d or c['to'] == d['silence'])
        t = AUD.text(d) + 'x'; c2 = cparse(t); assert all(c2[k] == c[k] for k in ('from', 'to', 'volume', 'sync')), (s, t)      # what script.bin gets
        for looped in (0, 1): assert lib().start(s.encode(), looped) == lib().start(t.encode(), looped), (s, t)

def test_loop_point_counts_from_the_second_round():
    for s, first, again in ((b'<from 2 loop 5>x', 2, 5), (b'<loop 5>x', 0, 5), (b'<from 2>x', 2, 2), (b'<from 9 loop 0>x', 9, 0), (b'x', 0, 0)):
        assert (lib().start(s, 0), lib().start(s, 1)) == (first, again), s
    assert lib().samples(10.893, 44100) == 480381 and lib().samples(1e9, 44100) == 2000000000

# ---------------------------------------------------------------- MP3s
def sh(*a, **k): return subprocess.run(['ffmpeg', '-v', 'error', '-y', *a], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **k)
def decode(b): return np.frombuffer(sh('-f', 'mp3', '-flags2', '+skip_manual', '-i', '-', '-ac', '2', '-f', 's16le', '-', input=b).stdout, '<i2').reshape(-1, 2).astype(int)

def test_start_inside_an_mp3():
    """the silent lead-in + the frames from k on decode to the same samples as the whole file does there; without the lead-in they do not"""
    rng = np.random.default_rng(3); n = 44100 * 12; t = np.arange(n) / 44100
    x = 7000 * np.sin(2 * np.pi * (300 + 40 * t) * t) + 2500 * np.sign(np.sin(2 * np.pi * 3 * t)) + rng.normal(0, 1500, n)       # changing, so the encoder fills its reservoir
    raw = np.stack([x, x * .5 + rng.normal(0, 900, n)], 1).clip(-32000, 32000).astype('<i2').tobytes()
    for args in (['-ac', '2', '-b:a', '64k'], ['-ac', '1', '-b:a', '48k'], ['-ac', '2', '-b:a', '128k'], ['-ac', '2', '-b:a', '320k'], ['-ac', '2', '-ar', '22050', '-b:a', '32k']):
        b = sh('-f', 's16le', '-ar', '44100', '-ac', '2', '-i', '-', *args, '-id3v2_version', '0', '-write_xing', '0', '-f', 'mp3', '-', input=raw).stdout
        a = np.frombuffer(b, np.uint8).copy(); fr = [0]
        while fr[-1] + 4 < len(b):
            l = lib().flen(P(a[fr[-1]:])); assert l > 0, (args, fr[-1]); fr.append(fr[-1] + l)
        spf = 576 if '22050' in args else 1152; whole = decode(b); worst = plain = 0
        for k in (5, 40, 41, 123, 200):
            back = next(i for i in range(k + 1) if fr[k] - fr[i] <= 1540); out = np.zeros(1100, np.uint8); nf = ctypes.c_int()
            w = a[fr[back]:fr[k] + 4].copy(); size = lib().leadin(P(w), len(w), fr[k] - fr[back], P(out), 1100, ctypes.byref(nf))
            assert size > 0 and nf.value, (args, k)
            y = decode(out[:size].tobytes() + b[fr[k]:]); at = (k + 2) * spf; z = y[(nf.value + 2) * spf:][:spf * 60]
            assert not y[:spf].any()                                          # the lead-in is silent
            worst = max(worst, abs(z - whole[at:at + len(z)]).max())
            y = decode(b[fr[k]:]); m = min(len(y), 60 * spf); plain = max(plain, min(abs(y[d * spf:m - 4 * spf + d * spf] - whole[(k + 0) * spf:][:m - 4 * spf]).max() for d in (0, 1)))
        if VERBOSE: print('  ', args, 'largest difference with the lead-in', worst, 'without', plain)
        assert worst <= 1, (args, worst)
        assert plain > 300, (args, plain)
    junk = np.zeros(600, np.uint8); assert lib().leadin(P(junk), 600, 300, P(junk), 600, ctypes.byref(ctypes.c_int())) == 0

def test_effect_loop_point():
    p = np.arange(1000, 2000, dtype='<i2'); mix = np.zeros((1024 * 2, 2), np.int32)
    assert lib().clip(P(mix), 1024, P(p), 600, 400, 0, 100) >= 0                 # from 400, to 600, loop 100
    y = mix[:1024, 0] - 1000; assert (y[:200] == np.arange(400, 600)).all() and (y[200:700] == np.arange(100, 600)).all() and y[700] == 100
    mix[:] = 0; assert lib().clip(P(mix), 1024, P(p), 600, 400, 0, -1) == -1 and not mix[200:].any()

# ---------------------------------------------------------------- converter
FILES = ['audio/door.ogg', 'bgm/5.ogg', 'bgm/5_anna.ogg', 'bgm/5_berta.ogg', 'bgm/6.ogg', 'bgm/6g.ogg', 'sfx/long.wav', 'sfx/x.ogg', 'pic.png']
def setup(script=''):
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear(); PY.cv = AUD.cv = cv
    class V:
        def names(self): return FILES
        def find(self, n, d=('',)): return next((f for p in d for f in FILES if f.lower() == (p + n).lower()), None)
    cv.VFSI = V(); cv.G.all_src = script; trees = {'s.rpy': cv.blocks(script, 's.rpy')}; cv.G.trees = trees
    AUD.scan(trees, script)
    for t in trees.values(): cv.collect(t)
def rec(i):
    f = cv.G.files[i]; return (f['src'][0], cv.G.files[f['src'][1]]['src'] if f['src'][1] >= 0 else None) if f['kind'] == 'part' else f['src']

def test_statement():
    for t, want in (('play music "a b.ogg" fadein 2.0 loop', ('music', '"a b.ogg"', {'fadein': '2.0', 'loop': ''})), ('play sound ["<silence 0.9>", "loop x.ogg"]', ('sound', '["<silence 0.9>", "loop x.ogg"]', {})),
                    ('play music "<from " + str(pos) + " loop 3>bgm/6.ogg" fadeout(1.5) noloop', ('music', '"<from " + str(pos) + " loop 3>bgm/6.ogg"', {'fadeout': '(1.5)', 'noloop': ''})),
                    ("queue music t.loop volume 0.3", ('music', 't.loop', {'volume': '0.3'}))): assert AUD.statement(t) == want, (t, AUD.statement(t))

def test_parts_share_their_file():
    setup('define audio.t5 = "<loop 4.444>bgm/5.ogg"\ndefine audio.list = ["<silence 1.3>", "<to 0.75>sfx/x.ogg"]\n')
    a = AUD.items('t5', 0) + AUD.items('"<from 7 loop 4.444>bgm/5.ogg"', 0) + AUD.items('audio.t5', 0) + AUD.items('"<loop 0>bgm/5.ogg"', 0)
    assert [rec(i) for i in a] == [('<loop 4.444>', 'bgm/5.ogg'), ('<from 7 loop 4.444>', 'bgm/5.ogg'), ('<loop 4.444>', 'bgm/5.ogg'), 'bgm/5.ogg'] and a[0] == a[2]
    assert sum(f['kind'] == 'mp3' for f in cv.G.files) == 1
    assert [rec(i) for i in AUD.items('audio.list', 1)] == [('<silence 1.3>', None), ('<to 0.75>', 'sfx/x.ogg')]
    assert rec(AUD.items('"sfx/x.ogg"', 1, 0.5)[0]) == ('<volume 0.5>', 'sfx/x.ogg') and AUD.items('door', 3) and AUD.items('None', 0) == []
    assert not cv.LOG and cv.G.fmt9, dict(cv.LOG)
    assert AUD.items('"nope.ogg"', 0) == [] and AUD.items('nothing', 0) == [] and cv.LOG
    setup(); AUD.items('"sfx/x.ogg"', 1); assert not cv.G.fmt9                       # nothing new: old players still read the game

NAMED = '''
define audio.t6 = "<loop 1>bgm/6.ogg"
default track = None
label start:
    $ pos = 3.5
    $ audio.t6 = "<from " + str(pos) + " loop 10.893>bgm/6g.ogg"
    play music t6
    play music "<from " + str(pos) + " loop 4>bgm/5_" + who + ".ogg"
    return
label poem(poem=None, tune=None):
    play sound tune
    return
'''
def test_names_made_at_run_time():
    setup(NAMED); a = AUD.items('t6', 0); assert a[0] <= -2
    e = -2 - a[0]; assert cv.G.exprs[e:e + 2] == [cv.E_VAR, cv.var_id('audio.t6')] and cv.G.fmt9        # the variable, not its first value
    assert AUD.items('"<from " + str(pos) + " loop 4>bgm/5_" + who + ".ogg"', 0)[0] <= -2
    n = {cv.G.strings[s]: (m, v, x) for s, m, v, x in AUD.names()}
    assert sorted(n) == ['bgm/5_anna.ogg', 'bgm/5_berta.ogg', 'bgm/6.ogg', 'bgm/6g.ogg'] and all(m >= 0 and v == x == -1 for m, v, x in n.values()), n
    assert not cv.LOG, dict(cv.LOG)
    setup(NAMED + '$ renpy.call("poem", None, "sfx/x.ogg")\n'); AUD.items('tune', 1)                    # a label's parameter: any sound the scripts name
    assert {cv.G.strings[r[0]] for r in AUD.names()} == {'bgm/6.ogg', 'bgm/6g.ogg', 'sfx/x.ogg'}

def test_music_put_back_later():
    """`$ old = renpy.music.get_playing()` .. `play music old`: one of the tracks the game plays, not every sound it has as music"""
    setup(NAMED + '$ old = None\n$ old = renpy.music.get_playing("music")\n$ x = "sfx/x.ogg"\n'); AUD.items('"bgm/6.ogg"', 0); AUD.items('"sfx/x.ogg"', 1); assert AUD.items('old', 0)[0] <= -2
    assert {cv.G.strings[r[0]] for r in AUD.names()} == {'bgm/6.ogg'} and not cv.LOG, dict(cv.LOG)

def test_unknown_name_does_not_copy_the_voices():
    """an effect named by a parameter: the sounds the scripts name, without the ones they play as voice or music themselves"""
    setup(NAMED + '$ renpy.call("poem", None, "sfx/x.ogg")\n'); AUD.items('"bgm/6.ogg"', 2); AUD.items('"bgm/6g.ogg"', 0); AUD.items('tune', 1)
    assert {cv.G.strings[r[0]] for r in AUD.names()} == {'sfx/x.ogg'}

def test_local_of_an_inlined_function():
    """def step(): snd = renpy.random.choice(..); renpy.sound.play(snd): written into the label, its local is a variable of its own"""
    setup(NAMED); assert AUD.items('pyc__l_step_snd', 1)[0] <= -2 and not cv.LOG, dict(cv.LOG)

def test_leading_slash():
    """Ren'Py's loader takes "/audio/x.ogg" as "audio/x.ogg" """
    v = cv.VFS.__new__(cv.VFS); v.lower = {'audio/x.ogg': 'audio/X.ogg'}
    assert v.find('/audio/x.ogg') == v.find('audio/x.ogg') == v.find('/x.ogg', AUD.DIRS) == 'audio/X.ogg'

class limit:
    """a block that must be done in s seconds"""
    def __init__(self, s): self.s = s
    def __enter__(self):
        def late(*_): raise AssertionError('not done in %d s' % self.s)
        signal.signal(signal.SIGALRM, late); signal.alarm(self.s)
    def __exit__(self, *_): signal.alarm(0)

def named(script, play='cur'):
    """a run-time name -> the files it may mean"""
    setup(script); assert AUD.items(play, 0)[0] <= -2; return {cv.G.strings[r[0]] for r in AUD.names()}

def test_circles_of_names_end():
    """`prev = cur`, another track, `cur = prev`, many times: seconds (it was n ** 6), and the circle itself names no file"""
    with limit(90):
        assert named('$ cur = "bgm/6.ogg"\n' + '$ prev = cur\n$ cur = "bgm/6g.ogg"\n$ cur = prev\n' * 60) == {'bgm/6.ogg', 'bgm/6g.ogg'}
        for n in (2, 40):
            assert 'bgm/6.ogg' in named(''.join('$ x = x + x + "%s"\n' % '6.ogg'[i % 2:] for i in range(n)), 'x')
            named(''.join('$ a = b + b + "%d"\n$ b = a + a + "%d"\n' % (i, i) for i in range(n)), 'a')
        named(''.join('$ a = "m%d.ogg"\n$ b = "n%d.ogg"\n$ prev = a\n$ a = b\n$ b = prev\n' % (i, i) for i in range(25)) + '$ a = "bgm/6.ogg"\n', 'a')
        named(''.join('$ p%d = p%d + p%d\n' % (i, i + 1, i + 1) for i in range(60)) + '$ p60 = "6.ogg"\n', 'p0')                  # 2 ** 60 long
        named(''.join('$ p%d = p%d\n' % (i, (i + 1) % 2000) for i in range(2000)) + '$ p7 = "bgm/6.ogg"\n', 'p0')              # a long chain
        named(''.join('$ q%d = "a" + q%d\n' % (i, i + 1) for i in range(1500)), 'q0')
        setup('define p0 = [%s]\n' % ', '.join(['p1'] * 40) + ''.join('define p%d = [%s]\n' % (i, ', '.join(['p%d' % (i + 1)] * 40)) for i in range(1, 7)) + 'define p7 = "bgm/6.ogg"\n'); AUD.items('p0', 0)

def test_names_with_many_parts():
    with limit(90):
        long = 'bgm/' + 'ab' * 100 + '.ogg'; FILES.append(long)
        try: assert named('$ x = 1\n', '"bgm/" + ' + ' + "a" + '.join(['x'] * 30) + ' + "c.ogg"') == set() and named('$ x = 1\n', '"bgm/" + ' + ' + "a" + '.join(['x'] * 30) + ' + ".ogg"') == {long}
        finally: FILES.remove(long)
    f = lambda n, p: AUD.fits(n, p.split('*'))
    assert f('abcab', 'ab*ab') and not f('aba', 'ab*ba') and f('axbxc', 'a*b*c') and not f('acb', 'a*b*c*b') and f('ab', '*') and f('ab', 'ab') and not f('abc', 'ab')

def test_numbers_no_sound_has():
    """1e999 s, a hundred digits: reported, the conversion goes on"""
    setup(); assert AUD.parse('<from 1e999>x.ogg')[0] is None and AUD.number('1e999', 'fadein', 't') == 0 and AUD.number('9' * 400, 'fadein', 't') == 0 and AUD.number('2.5', 'fadein', 't') == 2.5

def test_channels_loop_unless_told_otherwise():
    setup('init python:\n    renpy.music.register_channel("poem", mixer="music", tight=True)\n    renpy.music.register_channel("s2", "sfx", False)\n    renpy.music.register_channel("s3", "sfx", loop=False)\n')
    assert [AUD.loops(c) for c in ('music', 'sound', 'voice', 'poem', 's2', 's3', 'never')] == [True, False, False, True, False, False, False]

def test_part_of_a_long_effect():
    """an effect over 30 s keeps its beginning: a later part gets its own file, once; a base nothing plays any more goes"""
    setup(); a = [AUD.items('"%ssfx/long.wav"' % p, 1)[0] for p in ('<from 50 to 52>', '<from 50 to 52 volume 0.5>', '<from 60 loop 55>')]; b = AUD.items('"<from 1 to 2>sfx/x.ogg"', 1)[0]
    made = []
    for f in cv.G.files:
        if f['kind'] == 'pcm': f.update(path='aud/%d.pcm' % f['id'], fmt=1, cut=int('long' in f['src']))
    def convert(f): made.append((f['src'], f['ss'], f['to'])); f.update(path='aud/%d.pcm' % f['id'], fmt=4)
    gone = AUD.long_parts(convert); AUD.finish(); p = [cv.G.files[i]['path'] for i in a]
    assert made == [('sfx/long.wav', 50, 52), ('sfx/long.wav', 55, -1)], made
    assert p[0].startswith('aud/') and p[1] == '<volume 0.5>' + p[0] and p[2].startswith('<from 5 loop 0>aud/'), p
    assert cv.G.files[b]['path'] == '<from 1 to 2>' + cv.G.files[cv.G.files[b]['src'][1]]['path']
    assert gone == {cv.G.files[a[0]]['src'][1]}

def test_get_pos_and_dict():
    setup(); out = []; import ast
    cv.emit_e(ast.parse('renpy.music.get_pos(channel="music")', mode='eval').body, out); assert out == [cv.E_STR, cv.G.s('music'), cv.E_AUDPOS]
    py = (HERE / 'psp/pyobj.c').read_text(); vn = (HERE / 'psp/vn.c').read_text(); import re
    def enum(t, first): return re.sub(r'/\*.*?\*/', '', re.search(r'enum \{\s*(' + first + r'\b.*?)\}', t, re.S).group(1), flags=re.S)
    val = {}
    for t, first in ((vn, 'E_END'), (py, 'E_LOC')):
        i = -1
        for x in enum(t, first).split(','):
            if not x.strip(): continue
            k, _, v = x.partition('='); i = int(v) if v.strip() else i + 1; assert i not in val.values(), (k, i); val[k.strip()] = i      # (E_COPY and E_SCRSHOWN were both 24)
    for k, i in val.items(): assert getattr(cv, k) == i, k

if __name__ == '__main__':
    bad = 0
    for k, f in list(globals().items()):
        if k.startswith('test_'):
            try: f(); print('ok', k)
            except AssertionError as e: bad += 1; print('FAIL', k, 'line', e.__traceback__.tb_next.tb_lineno if e.__traceback__.tb_next else '?', e)
    sys.exit(bad > 0)
