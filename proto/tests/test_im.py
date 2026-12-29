#!/usr/bin/env python3
"""Ren'Py's im.* picture manipulators (im.Composite, Scale, FactorScale, Flip, MatrixColor, Crop, Grayscale ...). Before, each of them was
replaced by the first picture file named in it: every sprite of a game that builds them with im.Composite((w, h), (0, 0), "left.png",
(0, 0), "right.png", (0, 0), "face.png") was half a body without a head. `python3 -I proto/tests/test_im.py`"""
import io, pathlib, sys
import numpy as np
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
import convert as cv, initimg as IMG
IMG.cv = cv
PICS = {'a.png': (100, 50, (200, 100, 40, 255)), 'b.png': (40, 60, (10, 20, 30, 128)), 'c.png': (100, 50, (0, 255, 0, 255))}

def png(w, h, c): b = io.BytesIO(); Image.new('RGBA', (w, h), c).save(b, 'PNG'); return b.getvalue()

def setup():
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear(); IMG._PIC_SIZE.clear(); cv.G.screen_w, cv.G.screen_h = 1280, 720
    class V:
        def find(self, n, d=('',)): return n if n in PICS else None
        def read(self, n): return png(*PICS[n])
        def names(self): return list(PICS)
    cv.VFSI = V()

def kids(f): w, h, k = cv.G.groups[f[1]]; return w, h, [(x, y, cv.G.files[i]['src']) for x, y, i in k]

def test_composite_keeps_every_layer():
    for fn in ('im.Composite', 'LiveComposite', 'Composite', 'im.LiveComposite'):
        setup(); f = cv.disp_file(fn + '((960, 960), (0, 0), "a.png", (5, 7), "b.png", (0, 0), "c.png")')
        assert f[0] == 'group' and kids(f) == (960, 960, [(0.0, 0.0, 'a.png'), (5.0, 7.0, 'b.png'), (0.0, 0.0, 'c.png')]), (fn, f)
        assert not cv.LOG, dict(cv.LOG)

def test_sizes_and_mirrors():
    setup(); d = lambda s: cv.disp_file(s)
    assert d('im.FactorScale("a.png", 0.5)') == ('file', ('img', 'a.png', -1, 0.5))
    assert d('im.FactorScale("a.png", 0.5, 2)') == ('file', ('img', 'a.png', -1, (0.5, 2.0)))
    assert d('im.Scale("a.png", 200, 200)') == ('file', ('img', 'a.png', -1, (2.0, 4.0)))
    assert d('im.Flip("a.png", horizontal=True)') == ('file', ('img', 'a.png', -1, (-1.0, 1.0)))
    f = d('im.Flip(im.Composite((200, 100), (10, 0), "a.png", (0, 5), "b.png"), True)')         # a whole sprite turned round
    assert kids(f)[2] == [(90.0, 0.0, ('img', 'a.png', -1, (-1.0, 1.0))), (160.0, 5.0, ('img', 'b.png', -1, (-1.0, 1.0)))], kids(f)
    assert not cv.LOG, dict(cv.LOG)

def test_impossible_sizes():
    """a crop of 1.6 gigapixels, a zoom of 1e999, a box as wide: reported, the conversion goes on (each stopped it)"""
    for e in ('im.Crop("a.png", (0, 0, 40000, 40000))', 'im.FactorScale("a.png", 1e999)', 'im.Composite((1e999, 5), (0, 0), "a.png")', 'Composite((1e999, 5), (0, 0), "a.png")',
              'im.Composite((50, 50), (1e999, 5), "a.png")', 'im.FactorScale("a.png", 1' + '0' * 400 + ')', 'im.FactorScale(im.FactorScale("a.png", 1e5), 1e5)', 'im.Alpha("a.png", 1e999)', 'im.Crop("a.png", 1e999, 0, 5, 5)', 'im.Scale("a.png", 60000, 60000)', 'im.FactorScale("a.png", 5000)', 'im.FactorScale("a.png", 3000, 2)', 'im.Composite((None, 5), (0, 0), "a.png")', 'im.Composite((50, None), (0, 0), "a.png")', 'im.Composite(("a", 5), (0, 0), "a.png")', 'im.Composite((5,), (0, 0), "a.png")', 'im.Composite((5, 5), (x, 0), "a.png")', 'im.Composite((5, 5), 0, "a.png")'):
        setup(); f = cv.disp_file(e); assert (cv.LOG or 'None' in e) and (f is None or IMG.fits(f)), (e, f)
        for x in cv.G.files: x.update(ow=5, oh=5)
        if f: cv.file_id(*f)
        IMG.group_sizes(1.0)
    setup(); assert cv.disp_file('im.Crop("a.png", (0, 0, 4000, 4000))') and not cv.LOG
    setup(); cv.file_id(*cv.disp_file('im.Composite((-9, 900000), (0, 0), "a.png")')); IMG.group_sizes(1.0); assert [(f['ow'], f['oh']) for f in cv.G.files if f['kind'] == 'group'] == [(0, 65535)]     # 16 bits each

def test_pictures_of_pictures():
    """20 pictures each made of the same 20, seven deep"""
    setup(); real = IMG._disp_extra; n = [0]
    def counted(*a): n[0] += 1; return real(*a)
    IMG._disp_extra = counted
    for i in range(7): cv.G.images[('p%d' % i,)] = 'im.Composite((9, 9), %s)' % ', '.join(['(0, 0), "%s"' % ('p%d' % (i + 1) if i < 6 else 'a.png')] * 20)
    try: cv.disp_file('im.Flip("p0", True)')
    finally: IMG._disp_extra = real
    assert n[0] <= 50000 and cv.LOG, (n, dict(cv.LOG))        # (counted, not timed: a busy host is 20 times slower)

def px(expr):
    """the colour the converter bakes for im.* on a one-colour picture (a.png: 200 100 40)"""
    setup(); f = cv.disp_file(expr); assert f and f[0] == 'file' and not cv.LOG, (expr, f, dict(cv.LOG))
    im = Image.open(io.BytesIO(png(4, 4, PICS['a.png'][2]))).convert('RGBA')
    return cv.bake_ops(im, f[1][4]).getpixel((1, 1))

def test_matrix_colours():
    assert px('im.MatrixColor("a.png", im.matrix.brightness(0.1))') == (226, 126, 66, 255)
    assert px('im.MatrixColor("a.png", im.matrix.opacity(0.5))') == (200, 100, 40, 128)
    assert px('im.MatrixColor("a.png", im.matrix.tint(.5, 1, 0) * im.matrix.brightness(.1))') == (126, 126, 26, 255)      # the left one first
    assert px('im.MatrixColor("a.png", im.matrix.brightness(.1) * im.matrix.tint(.5, 1, 0))') == (113, 126, 0, 255)
    assert px('im.MatrixColor("a.png", im.matrix.invert())') == (55, 155, 215, 255)
    assert px('im.MatrixColor("a.png", im.matrix.contrast(2))') == (255, 73, 0, 255)
    assert px('im.MatrixColor("a.png", im.matrix.hue(0))') == (200, 100, 40, 255)
    assert px('im.MatrixColor("a.png", im.matrix.colorize("#000", "#f00"))') == (200, 0, 0, 255)
    g = round(200 * .2126 + 100 * .7152 + 40 * .0722)
    assert px('im.Grayscale("a.png")') == (g, g, g, 255) == px('im.MatrixColor("a.png", im.matrix.desaturate())')
    s = px('im.Sepia("a.png")'); assert s[0] == g and s[1] < g and s[2] < s[1]
    setup(); f = cv.disp_file('im.MatrixColor(im.Composite((9, 9), (0, 0), "a.png", (0, 0), "b.png"), im.matrix.brightness(0.1))')
    assert all(s[4][0][0] == 'm' for _x, _y, s in kids(f)[2])
    setup(); cv.disp_file('im.MatrixColor("a.png", some_matrix)'); assert cv.LOG         # unknown: reported

def test_crop_is_drawn(tmp=None):
    import tempfile
    PICS['wide.png'] = (100, 50, (0, 0, 0, 0))
    im = Image.new('RGBA', (100, 50), (255, 0, 0, 255)); im.paste((0, 0, 255, 255), (50, 0, 100, 50)); b = io.BytesIO(); im.save(b, 'PNG')
    setup(); old = cv.VFSI.read; cv.VFSI.read = lambda n: b.getvalue()
    f = cv.disp_file('im.Crop("wide.png", (50, 10, 40, 20))'); fid = cv.file_id(*f)
    with tempfile.TemporaryDirectory() as td:
        cv.G.screen_w, cv.G.screen_h = 480, 272; cv.convert_assets(pathlib.Path(td) / 'o'); r = cv.G.files[fid]
        assert (r['ow'], r['oh']) == (40, 20), r
    del PICS['wide.png']

if __name__ == '__main__':
    for k, f in list(globals().items()):
        if k.startswith('test_'): f(); print('ok', k)
