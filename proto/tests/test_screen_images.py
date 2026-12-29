#!/usr/bin/env python3
"""Screen pictures and defaults (PIG dice screen): `if c: default x = a / else: default x = b` picks by the condition;
`add var` (a store variable holding image paths) and `$ n = "d[i]" if c else None` + `add n` are run-time pictures
(EXT dimg candidates, zoom applied to each); Transform(img, xsize=, fit=) / xysize= are baked zooms; `add <ATL image>
at t: zoom z` gets the zoom as an ATL part. `python3 -I proto/tests/test_screen_images.py`"""
import ast, os, pathlib, subprocess, sys, tempfile, shutil
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent

GAME = '''
default turn = True
default eye = "eye_a.png"
default face = 2
image d1 = "d1.png"
image d2 = "d2.png"
image spin:
    "d1.png"
    pause .1
    "d2.png"
    pause .1
    repeat
transform lowmid:
    align (0.5, 0.8)
screen t():
    if turn:
        default msg = "mine"
    else:
        default msg = "yours"
    default once = 0.5
    text "[msg]"
    add eye zoom .5
    imagebutton idle Transform("big.png", xsize=100, fit="contain") action NullAction()
    add Transform("big.png", xysize=(50, 20))
    $ nm = "d[face]" if face >= 1 else None
    add nm
    add "spin" at lowmid:
        zoom 0.3
    add "spin" at lowmid
label start:
    $ eye = "eye_b.png"
    show screen t
    "x"
    return
'''

def convert():
    tmp = pathlib.Path(tempfile.mkdtemp())
    g = tmp / 'game'; g.mkdir(); (g / 'script.rpy').write_text(GAME)
    for nm, sz in (('eye_a', (40, 40)), ('eye_b', (40, 40)), ('d1', (60, 60)), ('d2', (60, 60)), ('big', (400, 200))):
        Image.new('RGBA', sz, (200, 30, 30, 255)).save(g / (nm + '.png'))
    env = dict(os.environ, DUMP_SCR='t')
    r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')], env=env,
                       capture_output=True, text=True)
    return tmp, r

def test_screen_images():
    tmp, r = convert()
    try:
        assert r.returncode == 0, r.stderr[-2000:]
        rep = (tmp / 'out' / 'report.txt').read_text()
        nodes, dflt = [], None
        for l in r.stderr.splitlines():
            if l.startswith('DUMP_SCR_DEFAULTS '): dflt = dict(ast.literal_eval(l.split(' ', 1)[1]))
            elif l.startswith('DUMP_SCR '):
                kw, rest = l[9:].split(' ', 1); nodes.append((kw, ast.literal_eval(rest)))
        # defaults: the else branch's value when its condition holds, else the if branch's; a lone one stays plain
        assert dflt['msg'] == '("yours") if (not (turn)) else ("mine")', dflt
        assert dflt['once'] == '0.5', dflt
        adds = [d for k, d in nodes if k == 'add']
        eye = adds[0]['_x']
        assert len(eye['dcands']) == 2 and 'dimg' in eye, eye                        # eye_a.png, eye_b.png
        nm = adds[2]['_x']
        assert len(nm['dcands']) == 2 and 'dimg' in nm, nm                          # d1, d2 (the [face] pattern)
        assert adds[3]['_x']['atl'] != adds[4]['_x']['atl'], adds[3:]                  # spin: zoom as an ATL part
        for bad in ('displayable eye', 'image: Transform(eye', 'transform dropped', 'displayable nm', 'image: nm'):
            assert bad not in rep, (bad, rep)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

def test_fit_math():
    sys.path.insert(0, str(HERE))
    import convert as cv, initimg as IMG
    IMG.cv = cv
    cv.G = cv.Game.__new__(cv.Game); cv.G.screen_w, cv.G.screen_h = 1920, 1080
    real = cv.disp_file, IMG.pic_size
    try:
        cv.disp_file = lambda d, depth=0: ('file', 'big.png')
        IMG.pic_size = lambda f: (400.0, 200.0) if f and f[0] == 'file' else None
        kw = lambda s: {k.arg: k.value for k in ast.parse('f(%s)' % s, mode='eval').body.keywords}
        child = ast.parse('"big.png"', mode='eval').body
        z = lambda s: IMG.fit_file(child, kw(s), 0)
        assert z('xsize=100, fit="contain"') == ('file', ('img', 'big.png', -1, 0.25))
        assert z('xysize=(100, 100), fit="contain"') == ('file', ('img', 'big.png', -1, 0.25))
        assert z('xysize=(100, 100), fit="cover"') == ('file', ('img', 'big.png', -1, 0.5))
        assert z('xsize=800, fit="scale-down"') is None or z('xsize=800, fit="scale-down"') == ('file', 'big.png')   # zoom 1
        assert z('xysize=(50, 20)') == ('file', ('img', 'big.png', -1, (0.125, 0.1)))   # fill: stretched
        assert z('xysize=(100, 50)') == ('file', ('img', 'big.png', -1, 0.25))           # fill, same ratio
        assert z('xsize=100') is False                                                 # one-sided fill: undecided
        assert z('xsize=w, fit="contain"') is False                                    # unknown value
    finally:
        cv.disp_file, IMG.pic_size = real

if __name__ == '__main__':
    test_fit_math(); test_screen_images(); print('ok')
