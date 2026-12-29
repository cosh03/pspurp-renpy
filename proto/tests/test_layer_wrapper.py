#!/usr/bin/env python3
"""A layer whose picture is a call the converter can't draw (WhileSpeaking("noah", "n_speak", "noah_mouth_wink"), any name): the image
names inside it, the last first, then the attribute's usual name (Stillwater's mouths). `python3 -I proto/tests/test_layer_wrapper.py`"""
import io, pathlib, sys
from PIL import Image
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import convert as cv, initimg as IMG
IMG.cv = cv; cv.PY.cv = cv; cv.SCR.cv = cv
PNG = io.BytesIO(); Image.new('RGBA', (4, 4), (9, 9, 9, 255)).save(PNG, 'PNG')
SRC = '''layeredimage noah:
    always "body.png"
    group mouth:
        attribute wink default:
            Talk("noah", "n_speak", "noah_mouth_wink")
        attribute shut:
            Talk("noah", "n_speak", "no_such")
        attribute gone Own.Thing(who, "no_such")
        attribute none:
            Null()
        attribute lost:
            Talk("noah", "nothing")
        attribute both:
            ConditionSwitch("a", Talk("n", "noah_mouth_shut"), "True", "black")
        attribute file:
            Talk("a.png", "noah_mouth_wink")
    attribute brow:
        Talk(who="noah", still="noah_mouth_wink")
'''
FILES = ['body.png', 'wink.png', 'n_speak.png', 'shut.png', 'gone.png', 'none.png', 'a.png', 'black.png']
def setup():
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear(); cv.G.screen_w, cv.G.screen_h = 480, 270
    cv.VFSI = type('V', (), dict(find=lambda s, n, d=('',): n if n in FILES else None, read=lambda s, n: PNG.getvalue(), names=lambda s: FILES))()
    for n, f in (('noah_mouth_wink', 'wink.png'), ('noah_mouth_shut', 'shut.png'), ('noah_mouth_gone', 'gone.png'), ('noah_mouth_none', 'none.png'), ('black', 'black.png')): cv.G.images[(n,)] = repr(f)
    for ln in cv.blocks(SRC, 'x.rpy'): cv.parse_layered(ln.text.split()[1].rstrip(':'), ln.kids)

def test_layers():
    setup(); t = cv.G.tags[cv.tag_id('noah')]; null = cv.file_id(*IMG.null_file())
    got = [f for _a, _g, f, _d in t['ent']]
    src = [None if f == null else cv.G.files[f]['src'] for f in got]
    rows = [cv.G.files[k]['src'] for _e, k in cv.G.cswitches[src[6]]]; assert rows == ['shut.png', 'black.png'], rows
    assert src[:6] + src[7:] == ['body.png', 'wink.png', 'shut.png', 'gone.png', None, None, 'a.png', 'wink.png'], src
    assert any('Talk' in str(k) for k in cv.LOG), 'still reported'

def test_named_with_attributes():
    setup(); f = IMG.layered_file(('noah', 'shut'), 0); assert [cv.G.files[k[2]]['src'] for k in cv.G.groups[f[1]][2]] == ['body.png', 'shut.png']
    f = IMG.layered_file(('noah',), 0); assert [cv.G.files[k[2]]['src'] for k in cv.G.groups[f[1]][2]] == ['body.png', 'wink.png']

def test_others_unchanged():
    setup(); assert cv.disp_file('Mask("#fff", "noah_mouth_wink", "black")') is None      # not a layer: may be a mask
    cv.tag_id('noah'); assert cv.disp_file('Mask("#fff", "black")') is None
    for d in ('Text("black")', 'Foo("nothing")', 'Foo()', 'Foo(black)', 'foo'): assert cv.disp_file(d) in (None, ('solid', 0)) or d.startswith('Text'), d
    cv.G.images[('x',)] = 'Foo("x", "x y", "y")'; cv.G.images[('y',)] = 'Foo("y", "x")'; assert cv.disp_file('"x"') is None     # in circles

if __name__ == '__main__':
    for k, f in list(globals().items()):
        if k.startswith('test_') and callable(f): f(); print('ok', k)
