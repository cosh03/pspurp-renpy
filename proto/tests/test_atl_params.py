#!/usr/bin/env python3
"""Transforms with parameters, `transform tcommon(x=640, z=0.80): ... on replace: easein .25 xcenter x zoom z*1.00` used as `t11: tcommon(640)`.
Before, every line with a parameter in it was dropped: the pictures stood at the left edge in their full size. `python3 -I proto/tests/test_atl_params.py`"""
import pathlib, sys
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
import convert as cv
SRC = '''
define gui.side = 300
transform tcommon(x=640, z=0.80):
    yanchor 1.0 subpixel True
    on show:
        ypos 1.03
        zoom z*0.95 alpha 0.00
        xcenter x yoffset -20
        easein .25 yoffset 0 zoom z*1.00 alpha 1.00
    on replace:
        alpha 1.00
        parallel:
            easein .25 xcenter x zoom z*1.00
        parallel:
            easein .15 yoffset 0 ypos 1.03
    on hide:
        easeout .25 xcenter -300
transform t41:
    tcommon(200)
transform t42:
    tcommon(gui.side, z=1.0)
transform sway(x, zoom=1.5):
    xpos x zoom zoom
    linear 1.0 xpos x + 50
    linear 1.0 xpos (x - 50)
    repeat
transform plain:
    sway(100)
'''
def setup():
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear(); cv.G.screen_w, cv.G.screen_h = 1280, 720; cv.collect(cv.blocks(SRC, 's.rpy'))

def test_static_place():
    setup(); T = cv.G.transforms
    for n, x, z in (('t41', 200, .8), ('t42', 300, 1.0), ('tcommon', 640, .8)):
        assert T[n] == dict(yanchor=1.0, ypos=1.03, zoom=z, alpha=1.0, xpos=x, xanchor=0.5, yoffset=0), (n, T[n])

def show(t):
    toks = cv.lex(t); return cv.parse_show(toks[1:], t.split(None, 1)[1])[1]
def test_at_with_arguments():
    setup(); assert show('show eileen at t41')['xpos'] == 200 and not cv.G.last_anim
    for t, x, z in (('tcommon(400)', 400, .8), ('tcommon(z=1.5, x=-50)', -50, 1.5), ('tcommon()', 640, .8)):
        assert show('show eileen at %s zorder 2' % t) == {} and len(cv.G.last_anim) == 1                      # (it has animated lines: runs in the player)
        w = cv.atl_compile(cv.G.last_anim[0]); p = [(a & 255, f) for a, f in zip(w[2::2], w[3::2])]
        sets = {}; i = 0
        while i < len(w):
            assert w[i] == cv.A_SET, w; n = w[i + 1]; sets.update((a & 255, v) for a, v in zip(w[i + 2:i + 2 + 2 * n:2], w[i + 3:i + 2 + 2 * n:2])); i += 2 + 2 * n
        sc = cv.geom()[0]; assert sets[cv.APROP['xpos']] == cv.fbits(x * sc) and sets[cv.APROP['zoom']] == cv.fbits(z), (t, sets)
    assert 'transform arguments (defaults used)' not in cv.LOG, dict(cv.LOG)
    show('show eileen at tcommon(somewhere)'); assert cv.LOG['transform arguments (defaults used)'] == 1        # known only in the running game

def test_animation():
    setup(); sc = cv.geom()[0]; w = cv.atl_compile(cv.blocks('sway(100)\n', 'x')); f = lambda v: cv.fbits(v * sc)
    assert f(100) in w and f(150) in w and f(50) in w and cv.fbits(1.5) in w, w

def test_fold():
    for a, b in (('zoom 0.8*0.95 alpha 0.00', 'zoom 0.76 alpha 0.00'), ('xoffset 0 -20', 'xoffset 0 -20'), ('xpos (640 + 2*3)', 'xpos 646'), ('xpos 100-50-20', 'xpos 30'),
                 ('align (0.5, 1.0)', 'align (0.5, 1.0)'), ('xpos 2*(3+4)', 'xpos 14'), ('rotate(5)', 'rotate(5)')): assert cv.atl_fold(a) == b, (a, cv.atl_fold(a))

def test_never_ending_and_impossible():
    """a transform that uses itself with other values, numbers no float holds: reported, the conversion goes on"""
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear(); cv.G.screen_w, cv.G.screen_h = 1280, 720
    cv.collect(cv.blocks('transform t(x=1):\n    t(x + 1)\n    t(x * 2)\n    linear 1 xpos x\ntransform u(x=1):\n    xpos x*2\n', 's.rpy'))
    show('show eileen at t(5)'); [cv.atl_compile(k) for k in cv.G.last_anim]; assert cv.LOG['transform that uses itself'], dict(cv.LOG)
    for v in ('1e999', '9' * 400, '1e308*10', '-1e999', '"a"'): show('show eileen at u(%s)' % v)
    for t in ('xpos 1e14*1e14*1e14', 'xpos ' + '9' * 400 + '*0.5', 'xpos 007*2', 'xpos 1e200*1e200'): cv.atl_fold(t)

if __name__ == '__main__':
    bad = 0
    for k, f in list(globals().items()):
        if k.startswith('test_'):
            try: f(); print('ok', k)
            except AssertionError as e: bad += 1; print('FAIL', k, 'line', e.__traceback__.tb_next.tb_lineno if e.__traceback__.tb_next else '?', e)
    sys.exit(bad > 0)
