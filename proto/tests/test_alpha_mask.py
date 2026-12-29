#!/usr/bin/env python3
"""AlphaMask / im.AlphaMask, moving particles, and expressions as layeredimage layers. Before: AlphaMask(<snow>, "mask.png") showed the
mask picture itself (a white sheet over the windscreen and over the figure in the door: one game), SnowBlossom-like
functions one still flake, and `attribute head ConditionSwitch(...)` of a shown layeredimage was taken as a file name (no head).
`python3 -I proto/tests/test_alpha_mask.py`"""
import io, pathlib, sys, tempfile
import numpy as np
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
import convert as cv, initimg as IMG
IMG.cv = cv; cv.PY.cv = cv

def pic(w, h, c, box=None, c2=None):
    im = Image.new('RGBA', (w, h), c)
    if box: im.paste(c2, box)
    b = io.BytesIO(); im.save(b, 'PNG'); return b.getvalue()
PICS = {'child.png': pic(100, 50, (200, 100, 40, 255)), 'half.png': pic(100, 50, (0, 0, 0, 0), (50, 0, 100, 50), (255, 255, 255, 255)),
        'red.png': pic(100, 50, (0, 9, 9, 255), (50, 0, 100, 50), (255, 0, 0, 255)), 'small.png': pic(20, 20, (255, 255, 255, 255)),
        'full.png': pic(1280, 720, (255, 255, 255, 128)), 'flake.png': pic(8, 8, (255, 255, 255, 255)),
        'h1.png': pic(10, 10, (1, 1, 1, 255)), 'h2.png': pic(10, 10, (2, 2, 2, 255))}

def setup(src=''):
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear(); IMG._PIC_SIZE.clear(); cv.G.screen_w, cv.G.screen_h = 1280, 720
    class V:
        def find(self, n, d=('',)): return n if n in PICS else None
        def read(self, n): return PICS[n]
        def ident(self, n): return None
        def names(self): return list(PICS)
    cv.VFSI = V()
    if src:
        cv.collect(cv.blocks(src, 't.rpy'))
        for tag, kids in cv.G.layered_src.items(): cv.parse_layered(tag, kids)

def alpha(expr):
    """expr's drawn picture: alpha of the left / right half"""
    setup(); f = cv.disp_file(expr); assert f and f[0] == 'file' and not cv.LOG, (expr, f, dict(cv.LOG))
    im = cv.src_picture(f[1]); y = im.height // 4
    return im.size, im.getpixel((im.width // 5, y))[3], im.getpixel((im.width * 4 // 5, y))[3]

def test_still_child():
    assert alpha('AlphaMask("child.png", "half.png")') == ((100, 50), 0, 255)
    assert alpha('AlphaMask("child.png", "half.png", invert=True)') == ((100, 50), 255, 0)
    assert alpha('AlphaMask(child="child.png", mask="small.png")') == ((100, 50), 0, 0)       # as big as the child, nothing past the mask
    assert alpha('AlphaMask("child.png", Transform("small.png", zoom=2.0))')[1] == 255
    assert alpha('AlphaMask(Transform("child.png", zoom=0.5), "half.png")') == ((50, 25), 0, 0)      # the mask keeps its own size
    assert alpha('im.AlphaMask("child.png", "red.png")') == ((100, 50), 0, 255)                # im: the red channel
    assert alpha('im.MatrixColor(AlphaMask("child.png", "half.png"), im.matrix.opacity(.5))') == ((100, 50), 0, 128)

def test_colour_and_groups():
    setup(); f = cv.disp_file('AlphaMask(Solid("#ff0000"), "full.png")')
    assert cv.src_picture(f[1]).getpixel((5, 5)) == (255, 0, 0, 128)
    setup(); f = cv.disp_file('AlphaMask(Composite((100, 50), (0, 0), "child.png", (40, 0), "small.png"), "half.png")')
    w, h, kids = cv.G.groups[f[1]]; a, b = (cv.src_picture(cv.G.files[i]['src']) for _x, _y, i in kids)
    assert (a.getpixel((49, 5))[3], a.getpixel((50, 5))[3]) == (0, 255) and (b.getpixel((9, 5))[3], b.getpixel((10, 5))[3]) == (0, 255)

def test_cropped_child():
    """Transform(sprite, crop=, zoom=) of a picture and of a layered sprite: cut out first, then zoomed, then masked"""
    assert alpha('Transform("half.png", crop=(40, 0, 20, 20))') == ((20, 20), 0, 255)
    assert alpha('Transform("half.png", crop=(40, 0, 20, 20), zoom=2.0)') == ((40, 40), 0, 255)
    assert alpha('AlphaMask(Transform("half.png", crop=(-10, 0, 100, 50)), "child.png")') == ((100, 50), 0, 255)
    setup(); f = cv.disp_file('AlphaMask(Transform(Composite((100, 50), (0, 0), "half.png", (45, 0), "small.png"), crop=(40, 0, 20, 20)), "small.png")')
    w, h, kids = cv.G.groups[f[1]]; a, b = (cv.src_picture(cv.G.files[i]['src']) for _x, _y, i in kids)
    assert (w, h) == (20, 20) and a.size == b.size == (20, 20) and not cv.LOG, dict(cv.LOG)
    assert (a.getpixel((9, 5))[3], a.getpixel((10, 5))[3], b.getpixel((4, 5))[3], b.getpixel((5, 5))[3]) == (0, 255, 0, 255)

SNOW = '''init python:
    def Snow(image):
        return Particles(SnowFactory(image))
    def MoreSnow(image):
        return Snow(image)
    def Still(image):
        return Transform(image, zoom=2)
image snow = MoreSnow("flake.png")
image masked = AlphaMask("snow", "half.png")
image own = AlphaMask(Unknown(), "half.png")
image petals = SnowBlossom("flake.png")
'''
def test_snow_never_shows_its_mask():
    setup(SNOW)
    if 'Snow' not in cv.G.pyfuncs:      # (filled by the script pass)
        import ast
        cv.G.pyfuncs.update({f.name: f for f in ast.parse('def Snow(i):\n return Particles(F(i))\ndef MoreSnow(i):\n return Snow(i)\ndef Still(i):\n return Transform(i, zoom=2)').body})
    for n in ('snow', 'masked', 'own'): assert cv.disp_file(repr(n)) == IMG.null_file(), n
    assert cv.disp_file('"petals"')[0] == 'flakes' and cv.LOG and IMG.is_particles('MoreSnow') and not IMG.is_particles('Still')

LAYERED = '''layeredimage jim:
    attribute heads default ConditionSwitch('head1', "h1.png", 'head2', "h2.png", 'True', Null())
    attribute eyes:
        ConditionSwitch("head1", "h2.png", "True", Null())
    always ConditionSwitch("hat", "h1.png", "True", Null())
    always:
        Transform("h1.png", zoom=2.0)
    if hat:
        Transform("h2.png", zoom=3.0)
    group body:
        attribute front default
        attribute back dict(mid_eye_frames=["closed"])
    attribute plain "h1.png" default
'''
def test_layer_expressions():
    setup(LAYERED); cv.G.images[('jim_body_front',)] = '"child.png"'; cv.G.images[('jim_body_back',)] = '"half.png"'
    for v in ('head1', 'head2', 'hat'): cv.G.vars[v] = 'False'
    t = cv.G.tags[cv.tag_id('jim')]; fs = [cv.G.files[f] for _a, _g, f, _d in t['ent']]
    assert not cv.LOG, dict(cv.EXAMPLES)
    assert [f['kind'] for f in fs] == ['cswitch', 'cswitch', 'cswitch', 'file', 'cswitch', 'file', 'file', 'file'], fs
    assert [cv.G.files[i]['src'] for _e, i in cv.G.cswitches[fs[0]['src']]] == ['h1.png', 'h2.png', 0]
    assert fs[3]['src'][3] == 2.0 and fs[5]['src'] == 'child.png' and fs[6]['src'] == 'half.png' and fs[7]['src'] == 'h1.png'
    assert [d for *_x, d in t['ent']] == [1, 0, 0, 0, 0, 1, 0, 1]

def test_picture_from_a_pattern():
    """EasyBlink(path="eyes_{img}", img="bored"): the eyes, still, instead of a face without eyes (PIG)"""
    setup(); cv.G.images[('eyes_bored',)] = '"h1.png"'
    assert cv.disp_file('EasyBlink(path="eyes_{img}", img="bored", mid_eye_frames=["closed"])') == ('file', 'h1.png')
    assert cv.disp_file('EasyBlink(path="h{n}.png", n=2)') == ('file', 'h2.png')
    assert cv.disp_file('EasyBlink(path="eyes_{img}", img="none")') is None and cv.disp_file('Own("eyes_{img}")') is None

def nested(expr, fan, deep, leaf):
    """image n0 made of `fan` n1 at other places, ... `deep` levels"""
    for i in range(deep):
        cv.G.images[('n%d' % i,)] = 'Composite((9, 9), %s)' % ', '.join('(%d, %d), "%s"' % (j * fan ** i, i, 'n%d' % (i + 1) if i < deep - 1 else leaf) for j in range(fan))
    return cv.disp_file(expr)

def test_work_limits():
    """masks and cuts of nested groups: each place gives another picture, so they are limited, not only remembered"""
    for expr in ('AlphaMask("n0", "half.png")', 'im.Crop("n0", (0, 0, 5, 5))', 'Transform("n0", crop=(0, 0, 5, 5), zoom=2.0)'):
        setup(); f = nested(expr, 3, 3, 'child.png')
        assert f[0] == 'group' and not cv.LOG and len(cv.G.files) < 400, (expr, f, dict(cv.LOG), len(cv.G.files))
        setup(); f = nested(expr, 20, 3, 'child.png')
        assert f is None and cv.LOG and len(cv.G.files) < 10000, (expr, f, dict(cv.LOG), len(cv.G.files))
        assert IMG._WORK == [0, 0, 0] and cv.disp_file('"child.png"') == ('file', 'child.png')
    setup(); real = cv.disp_file_; n = [0]                      # switches in switches (no Composite in between)
    def look(*a): n[0] += 1; return real(*a)
    cv.disp_file_ = look
    for i in range(7): cv.G.images[('s%d' % i,)] = 'ConditionSwitch(%s)' % ', '.join('"x == %d", "%s"' % (j, 's%d' % (i + 1) if i < 6 else 'child.png') for j in range(20))
    try: f = cv.disp_file('"s0"')
    finally: cv.disp_file_ = real
    assert f is None and n[0] <= IMG.MAX_LOOKS and cv.LOG, (f, n)

def test_same_mask_once():
    setup(); f = cv.disp_file('AlphaMask(Composite((99, 99), (3, 3), "child.png", (3, 3), "child.png"), "half.png")')
    ks = cv.G.groups[f[1]][2]; assert ks[0] == ks[1]

def test_particles_in_circles():
    import ast
    setup(); fs = cv.G.pyfuncs = {}
    for i in range(300): fs['f%d' % i] = ast.parse('def f%d():\n if x: return f%d()\n return f%d()' % (i, (i + 1) % 300, (i + 2) % 300)).body[0]
    assert not IMG.is_particles('f0')
    fs['f299'] = ast.parse('def f299(): return SnowBlossom("a.png")').body[0]; assert IMG.is_particles('f0')

def test_impossible_masks():
    setup(); f = cv.disp_file('AlphaMask(Transform("child.png", zoom=0.0000001), "half.png")')
    assert f and cv.LOG and not (isinstance(f[1], tuple) and len(f[1]) > 4), f          # (reported, without the mask)
    im = Image.new('RGBA', (100, 50), (9, 9, 9, 255))
    big = cv.src_ops(im, (('mask', 'half.png', 90000.0, 90000.0, -5000000.0, 0.0, 'A', False),))
    a = np.array(big)[..., 3]; assert a.min() == 255, a            # the mask's right half, blown up 90000 times
    for k in (30.0, 100.0):                                       # the same as the whole mask scaled
        m = Image.open(io.BytesIO(PICS['red.png'])).getchannel('R'); m = m.resize((round(100 * k), round(50 * k)), Image.LANCZOS)
        x = -50 * k + 40; full = Image.new('L', im.size, 0); full.paste(m, (round(x), -7))
        b = np.array(cv.src_ops(im, (('mask', 'red.png', k, k, x, -7.0, 'R', False),)))[..., 3]
        assert abs(b.astype(int) - np.array(full)).max() <= 2, k

def test_pattern_sizes():
    setup(); assert cv.disp_file('Own("%s", a="%s")' % ('{a}' * 9999, 'y' * 9999)) is None
    assert cv.disp_file('Own("e_{n}", n=%s)' % ('0x' + 'f' * 9000)) is None

def test_written_texture():
    setup(); cv.G.screen_w, cv.G.screen_h = 480, 272; fid = cv.file_id(*cv.disp_file('AlphaMask("child.png", "half.png")'))
    with tempfile.TemporaryDirectory() as td:
        cv.convert_assets(pathlib.Path(td) / 'o'); r = cv.G.files[fid]
        assert (r['w'], r['ox'], r['ow'], r['oh']) == (50, 50, 100, 50), r

if __name__ == '__main__':
    for k, f in list(globals().items()):
        if k.startswith('test_'): f(); print('ok', k)
