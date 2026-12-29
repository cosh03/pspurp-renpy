#!/usr/bin/env python3
"""Moving particles: SnowBlossom, a game's own factory, under an AlphaMask, sideways, in a screen; nothing in games without them.
Converts small games and plays them on the host build; needs gcc + zlib. `python3 -I proto/tests/test_particles.py`"""
import ast, io, pathlib, struct, subprocess, sys, tempfile, time
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(HERE), str(HERE / 'tests')]
import convert as cv, flakesim as SIM, initimg as IMG
from test_many_shown import host, play
IMG.cv = cv; cv.PY.cv = cv; IMG.PARTS.cv = cv; cv.SCR.cv = cv
OWN = '''
init python:
    import random
    class Bit:
        def __init__(self, image, st):
            speeds = (80, 160)
            self.size = random.uniform(0.9, 2.0)
            self.opacity = random.uniform(0.5, 0.9)
            self.fall_speed = random.uniform(*speeds)
            self.rot_speed = 5
    class BitFactory:
        def __init__(self, image, kind):
            self.max_particles = 60
            self.image = image
        def create(self, particles, st): return [Bit(self.image, st)]
        def predict(self): return []
    def Bits(image): return Particles(BitFactory(image, 'a'))
    def Fall(image, n=40): return SnowBlossom(image, count=n, yspeed=(100, 200), fast=True)
'''
SCRIPT = '''init -2 python:
    gui.init(480, 270)
%s
image fall = Fall("flake.png", n=80)
image cut = AlphaMask("fall", "half.png")
image side = SnowBlossom("flake.png", count=60, xspeed=(200, 300), yspeed=(-4, 4), fast=True, horizontal=True)
image bits = Bits("flake.png")
screen snowy():
    add "fall"
label start:
    scene black
    pause 1.0
    show %s
    pause 3.0
    hide %s
    pause 1.0
    "end"
    return
'''
def game(d, name, script):
    g = d / name / 'game'; (g / 'images').mkdir(parents=True); (g / 'script.rpy').write_text(script)
    Image.new('RGBA', (6, 6), (255, 255, 255, 255)).save(g / 'images' / 'flake.png')
    h = Image.new('RGBA', (480, 270), (0, 0, 0, 0)); h.paste((255, 255, 255, 255), (240, 0, 480, 270)); h.save(g / 'images' / 'half.png')
    r = subprocess.run([sys.executable, str(HERE / 'convert.py'), str(g.parent), str(d / (name + '-out'))], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert r.returncode == 0, r.stdout[-3000:].decode('utf8', 'replace'); return d / (name + '-out')

def test_falls_moves_goes():
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); exe = host(d)
        for tag, lo, hi in (('fall', 45, 90), ('cut', 15, 60), ('side', 30, 70), ('bits', 15, 70)):
            o = game(d, tag, SCRIPT % (OWN, tag, tag))
            im, log = play(exe, o, d / ('p-' + tag), ['wait 100', 'press CROSS'] + [x for k in range(100) for x in (f'shot a{k:03d}', 'wait 4')])
            def lit(x): return {(i % 480, i // 480) for i, p in enumerate(x.convert('L').tobytes()) if p > 40}
            ls = [lit(im[k]) for k in sorted(im)][:-15]; n = [len(l) / 36 for l in ls]; top = max(n)
            assert lo * .5 < top < hi * 2.2, (tag, top, n)
            on = [i for i, v in enumerate(n) if v > top * .6]; a, b = ls[on[-6]], ls[on[-1]]
            assert len(a & b) < .7 * len(a), (tag, 'stands still')
            if tag == 'cut': assert not any(x < 230 for l in ls[on[0]:on[-1]] for x, _y in l), 'snow outside its mask'
            if tag == 'fall': assert any(x < 230 for x, _y in b) and any(x > 250 for x, _y in b)
            assert any(v == 0 for v in n[on[-1]:]), (tag, 'still there after hide', n[on[-1]:])
            assert 'display list full' not in log

PNG = io.BytesIO(); Image.new('RGBA', (6, 6), (255, 255, 255, 255)).save(PNG, 'PNG'); PNG = PNG.getvalue()
def setup(src=''):
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear(); cv.G.screen_w, cv.G.screen_h = 1920, 1080
    cv.VFSI = type('V', (), dict(find=lambda s, n, d=('',): n if n == 'flake.png' else None, read=lambda s, n: PNG, names=lambda s: ['flake.png'], ident=lambda s, n: None))()
    for st in ast.parse(src).body: (cv.G.pyfuncs if isinstance(st, ast.FunctionDef) else cv.G.pyclasses)[getattr(st, 'name', '')] = st

def test_values():
    def row(e, src=''): setup(src); f = cv.disp_file(e); return cv.G.parts[f[1]] if f and f[0] == 'flakes' else f
    r = row('SnowBlossom("flake.png")'); assert r[1:8] == (10, 50.0, (20.0, 50.0), (100.0, 200.0), 0.0, False, False) and not cv.LOG, r
    r = row('SnowBlossom("flake.png", 7, 9, 3, (5, 6), start=2, horizontal=True)'); assert r[1:8] == (7, 9.0, (5.0, 6.0), (3.0, 3.0), 2.0, False, True), r
    r = row('Particles(SnowBlossomFactory(image="flake.png", count=3, xspeed=1, yspeed=2, border=4, rotate=True))'); assert r[1:8] == (3, 4.0, (1.0, 1.0), (2.0, 2.0), 0.0, False, True), r
    r = row('SnowBlossom("flake.png", count=5000)'); assert r[1] == 300 and cv.LOG
    for bad in ('SnowBlossom("flake.png", count=n)', 'SnowBlossom("flake.png", yspeed=1e999)', 'SnowBlossom("none.png")', 'SnowBlossom()', 'Particles(x)', 'SnowBlossom("flake.png", count=0)', 'Particles(Own("flake.png"))'):
        assert row(bad) == ('solid', 0) and (cv.LOG or 'count=0' in bad), bad

def test_variable():
    """init python: snow = SnowBlossom(...), then `add snow`"""
    setup(); cv.G.defines['snow'] = 'SnowBlossom("flake.png")'; cv.G.defines['loop'] = 'loop'; assert cv.disp_file('snow')[0] == 'flakes'; cv.disp_file('loop')

def test_own_class():
    src = OWN.replace('init python:', 'if 1:').strip()
    import textwrap
    src = textwrap.dedent(src.split('\n', 1)[1]); setup(src); f = cv.disp_file('Bits("flake.png")'); r = cv.G.parts[f[1]]
    assert r[1] == 60 and r[4] == (80.0, 160.0) and r[8] == (0.5, 0.9) and r[9] == (0.45, 1.0) and cv.G.files[r[0]]['src'] == ('img', 'flake.png', -1, 2.0) and cv.LOG, r      # (stored twice as large)
    setup(src.replace("self.rot_speed = 5", "self.x = random.uniform(-0.5 * renpy.config.screen_width, renpy.config.screen_width * 1.5)"))
    f = cv.disp_file('Bits("flake.png")'); assert cv.G.parts[f[1]][1] == 30, cv.G.parts          # half of them beside the screen

DRIFT = """
import random, math, time
import renpy.display.im as im
class Wind(object):
    def __init__(self): self.off = random.random() * 10
    def blow(self, st, y): return {'x': 60 + 40 * math.sin(st + self.off) + 0 * time.time(), 'y': math.cos(y * .02) * 5}
class Base:
    LOW = -40
    def __init__(self, st): self.last = st; self.y = self.LOW
class Drift(Base):
    def __init__(self, image, wind, st):
        super(Drift, self).__init__(st)
        self.wind, self.x, self.speed = wind, random.uniform(-200, 1900), random.uniform(150, 300)
        self.image = im.FactorScale(im.Alpha(image, random.choice([.5, 1.0])), random.uniform(1.0, 2.0))
    def update(self, st):
        dt = st - self.last; self.last = st; w = self.wind.blow(st, self.y)
        self.x += w['x'] * dt; self.y += (self.speed + w['y']) * dt
        if self.y > renpy.config.screen_height:
            if self.speed > 290: return None
            self.y = -40; self.x = random.uniform(-200, 1900)
        return int(self.x), int(self.y), st, self.image
class DriftFactory:
    def __init__(self, image, n=50): self.n, self.image, self.wind, self.all = n, image, Wind(), []
    def create(self, particles, st):
        if particles is None: self.all = []
        while len(self.all) < self.n:
            p = Drift(self.image, self.wind, st); self.all.append(p); return [p]
        return []
    def predict(self): return [self.image]
def Drifting(image, n=50): return Particles(DriftFactory(image, n))
"""

def test_recorded():
    """a game's own class is run at convert time: its flakes, wind and opacity; the loop has no seam; masked copies share it"""
    setup(DRIFT); f = cv.disp_file('Drifting("flake.png", 30)'); row = cv.G.parts[f[1]]; r, ids = cv.G.part_recs[row[11]]
    assert not cv.LOG and len(ids) == 1 and 20 <= row[1] <= 30 and r.once < 40 and r.loop >= 6 * SIM.RATE, (cv.LOG, row, r.once, r.loop)
    assert {(s[3], s[6]) for s in r.segs} == {(64, 128), (255, 255)} and r.pics == [('flake.png', True)] and cv.G.files[ids[0]]['src'][4] == (('soft',),) and .5 < min(s[5] for s in r.segs) and max(s[5] for s in r.segs) == 1 and 1.8 < cv.G.files[ids[0]]['src'][3] <= 2      # stored at the largest size it is drawn at
    a, b = SIM.at(r, 50), SIM.at(r, 51); d = [(q[0] - p[0], q[1] - p[1]) for p in a for q in b if p[2:] == q[2:] and 0 < q[1] - p[1] < 40 and abs(q[0] - p[0]) < 20]
    assert len(d) > 15 and all(1 < x < 11 and 14 < y < 31 for x, y in d), d
    for k in range(1, 4):                       # over the seam: everyone either goes on or leaves / enters at an edge
        t = r.once + k * r.loop; a, b = SIM.at(r, t - .01), SIM.at(r, t + .01)
        for p, o in [(p, b) for p in a] + [(p, a) for p in b]:
            assert any(p[2:] == q[2:] and abs(p[0] - q[0]) < 2 and abs(p[1] - q[1]) < 2 for q in o) or not (10 < p[0] < 1870 and 10 < p[1] < 1040), (k, p)
    n = [len(SIM.at(r, t)) for t in range(r.once, r.once + 3 * r.loop, 7)]; assert max(n) <= r.seen and min(n) > 15, (n, r.seen)
    g = cv.disp_file('Drifting("flake.png", 30)'); assert g == f and len(cv.G.part_recs) == 1
    m = IMG.PARTS.masked(f[1], ('m.png', 1, 1, 0, 0, 3, False)); assert cv.G.parts[m[1]][11] == row[11] and m != f
    setup(DRIFT); f = cv.disp_file('Drifting("flake.png", 700)'); r = cv.G.part_recs[0][0]; assert r.thin and r.seen <= 300 and cv.LOG, r.seen

def test_soft():
    """im.FactorScale: a half opaque white dot becomes a quarter opaque and half as bright, as in Ren'Py 8.3.4"""
    im = Image.new('RGBA', (2, 1), (255, 255, 255, 255)); im.putpixel((1, 0), (255, 200, 0, 128)); r = cv.src_ops(im, (('soft',),))
    assert r.getpixel((0, 0)) == (255,) * 4 and all(abs(a - b) < 2 for a, b in zip(r.getpixel((1, 0)), (128, 100, 0, 64))), r.getpixel((1, 0))

def test_recorded_plays():
    """the player shows the recorded flakes where the recording has them, also after the first loop"""
    small = DRIFT.replace('1900', '470').replace('= -40', '= -10').replace('[.5, 1.0]', '[.9, 1.0]')
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); exe = host(d)
        o = game(d, 'drift', SCRIPT.replace('Bits("flake.png")', 'Drifting("flake.png", 20)').replace('pause 3.0', 'pause 45.0') % ('init python:\n' + small.replace('\n', '\n    ') + OWN, 'bits', 'bits'))
        im, log = play(exe, o, d / 'p', ['wait 200', 'press CROSS'] + [x for k in range(50) for x in (f'shot a{k:03d}', 'wait 50')]); assert 'display list full' not in log
        setup(small); cv.G.screen_w, cv.G.screen_h = 480, 270; f = cv.disp_file('Drifting("flake.png", 20)'); r, ids = cv.G.part_recs[0]; hits = []; big = cv.G.files[ids[0]]['src'][3]
        for k in sorted(im)[8:40]:
            px = im[k].convert('L').load(); best = 0
            for t in range(0, (r.once + 3 * r.loop) * 5):
                c = [(int(x + 3 * z * big), int(y + 3 * z * big)) for x, y, al, _p, z in SIM.at(r, t / 5)]; c = [q for q in c if 2 < q[0] < 478 and 2 < q[1] < 268]
                if len(c) > 8: best = max(best, sum(px[q] > 60 for q in c) / len(c))
            hits.append(round(best, 2))
        assert sum(h >= .95 for h in hits) >= len(hits) - 2, hits

def test_recorder_locked():
    """what a hostile class can't do: reach Python, run for ever, fill the memory"""
    one = 'class P:\n    def __init__(self): self.x = 0\n    def update(self, st): return %s\nclass F:\n    def __init__(self, i): self.i = i\n    def create(self, ps, st):\n        %s\n        return [P()] if ps is None else []'
    ok = '(100, 100 + int(st), 0, "flake.png")'
    def run(up, body='pass'):
        setup(one % (up, body)); t = time.time()
        try: SIM.record(ast.parse('F("flake.png")', mode='eval').body, cv.G.pyclasses, cv.G.pyfuncs, lambda n: (_ for _ in ()).throw(SIM.No('name ' + n)), 1920, 1080, lambda s: (6, 6), 300000)
        except SIM.No as e: assert time.time() - t < 30; return str(e) or 'no'
    assert run(ok) is None
    for up in ('().__class__', 'self.__class__', 'self.update.__func__', 'open("/etc/passwd")', 'eval("1")', 'getattr(self, "x")', '__import__("os")', 'random.Random', 'random._os', 'math.__dict__', 'time.sleep(9)', 'renpy.config.basedir',
               '"%s" % self', '"{0.__class__}".format(self)', 'f"{self}"', '(lambda: 1)()', '9 ** 9 ** 9', '1 << 10 ** 9', '(1 << 60) * (1 << 60)', '[0] * 10 ** 9', '"a" * 10 ** 9', 'list(range(10 ** 9))', '(1e308 * 10, 0, 0, "flake.png")', '(1, 2)', '5', '1 / 0',
               '(0, 0, 0, im.FactorScale("flake.png", 1e9))', '(0, 0, 0, "/etc/passwd" + 1)', 'self.update(st)', 'type(self)', 'globals()', 'vars(self)'):
        assert run(up), up
    for body in ('while True: pass', 'for a in range(20000):\n            for b in range(20000): pass', 'l = []\n        while True: l.append([0] * 20000)', 'l = [0]\n        while True: l = l + l', 's = "aa"\n        while True: s = s + s',
                 'l = []\n        while True: l.append(P())', 'l = []\n        while True: l.append({1: 2})', 'n = 3\n        while True: n = n * n', 'import os', 'import subprocess', 'from os import system', 'import os as random', 'global x', 'del self.i', 'exec("1")', 'try: pass\n        except: pass',
                 'with open("x") as f: pass', 'self.i.x = 1', 'random.random = 1', 'math.pi = 3', 'self.__class__ = 1', 'class Q: pass', 'def q(): pass', 'yield 1'):
        assert run(ok, body), body
    deep = '(' * 80 + '1' + ')' * 80; assert run(ok, 'x = ' + '-' * 3000 + '1') and run(ok, 'x = ' + deep) is None

def test_work_paid():
    """whatever goes through a long list or keeps a copy of it uses up the steps, so it ends"""
    src = 'class P:\n    def update(self, st): return (100, 100 + int(st), 0, "flake.png")\n%sclass F:\n    def __init__(self, i):\n        self.l = list(range(20000)); self.k = []; self.d = {}\n        for i in range(3000): self.d[i] = i\n    def create(self, ps, st):\n        %s\n        return [P()] if ps is None else []'
    def run(body, extra=''):
        setup(src % (extra, body)); t = time.time()
        try: SIM.record(ast.parse('F("flake.png")', mode='eval').body, cv.G.pyclasses, cv.G.pyfuncs, lambda n: SIM.Sim.no(None, 'name'), 1920, 1080, lambda s: (6, 6), 300000)
        except SIM.No as e: assert time.time() - t < 20, (body, time.time() - t); return str(e)
    assert run('pass') is None
    for body in ('if -5 in self.l: pass', 'if -5 not in self.l: pass', 'self.l.remove(19999); self.l.append(19999)', 'random.shuffle(self.l)', 'self.d.keys()', 'self.d.values()', 'self.k.append(self.d.items())',
                 'self.k.append(enumerate(self.l))', 'self.k.append(zip(self.l, self.l))', 'max(self.l)', 'x = {}\n            self.k.append(self.l.append)'):
        assert run('for i in range(20000):\n            ' + body.replace('; ', '\n            ')) == 'takes too long', body
    long = '\n                '.join(['x = 1 + 2 + 3 + 4'] * 3000)
    assert run('for i in range(20000):\n            for j in range(20000):\n                ' + long) == 'takes too long'
    tree = 'class C0:\n    pass\nclass D0:\n    pass\n' + ''.join('class %s%d(C%d, D%d):\n    pass\n' % (c, i, i - 1, i - 1) for i in range(1, 15) for c in 'CD')
    assert run('for i in range(20000): C14()', tree) == 'takes too long'
    assert run('x = 0x' + 'f' * 5000) == 'number too big' and run('C()', 'class B:\n    pass\nclass C(B, B):\n    pass\n') == 'class C'
    old, SIM.MAX_TIME = SIM.MAX_TIME, -1
    try: assert run('for i in range(20000): pass') == 'takes too long'
    finally: SIM.MAX_TIME = old

def test_damaged():
    """a broken PART section is left out, not read past its end"""
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); exe = host(d); src = 'init python:\n' + ''.join('    ' + l + '\n' for l in DRIFT.strip().splitlines())
        o = game(d, 'bad', SCRIPT.replace('Bits("flake.png")', 'Drifting("flake.png", 20)') % (src, 'bits', 'bits')); f = next(p for p in o.iterdir() if p.is_file() and b'PART' in p.read_bytes()); b = f.read_bytes(); at = b.rindex(b'PART')
        n, h = at + 80, struct.unpack_from('<8i', b, at + 84); end = at + 84 + 32 + h[5] * 4 + h[6] * 16 + h[7] * 4; assert struct.unpack_from('<i', b, n)[0] == 1 and h[3:5] == (SIM.RATE, SIM.EVERY) and end <= len(b)
        segs = at + 84 + 32 + h[5] * 4; big = struct.pack('<i', 0x7FFFFFF0); neg = struct.pack('<i', -5)
        for k, (pos, new) in enumerate([(n, big), (n, neg)] + [(n + 4 + 4 * i, v) for i in range(9) for v in (big, neg)] + [(segs, neg), (segs + 4, big), (segs + 4, neg), (segs + 8, b'\xff\xff\xff\xff'), (segs + 12, b'\0\0\xff\xff')]
                                       + [(n + 4, bytes((i * m) & 255 for i in range(end - n - 4))) for m in (37, 101)]):
            f.write_bytes(b[:pos] + new + b[pos + len(new):]); im, log = play(exe, o, d / ('p%d' % k), ['wait 100', 'press CROSS', 'wait 120', 'shot a']); assert im, (k, log[-1500:])

def test_hostile():
    setup('def a(x): return b(x)\ndef b(x): return a(x)'); assert not IMG.is_particles('a')
    n = 40; setup('\n'.join(f'def f{i}(x): return f{i + 1}((x, x))' for i in range(n)) + f'\ndef f{n}(x): return SnowBlossom(x)')
    assert cv.disp_file('f0("flake.png")') == ('solid', 0) and cv.LOG
    setup(); big = '"flake.png", count=1, start='
    for i in range(200): cv.disp_file('SnowBlossom(%s%d)' % (big, i))
    assert len(cv.G.parts) == IMG.PARTS.MAX_EFFECTS

def test_nothing_without():
    setup(); assert IMG.PARTS.section(.25) == b''

if __name__ == '__main__':
    for k, f in list(globals().items()):
        if k.startswith('test_') and callable(f) and (not sys.argv[1:] or k in sys.argv): f(); print('ok', k)
