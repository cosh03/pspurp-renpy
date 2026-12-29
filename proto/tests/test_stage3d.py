#!/usr/bin/env python3
"""3D stage + PIG follow-ups (branch pig-cam): matrixtransform / matrixanchor / perspective values, gui.init fov ->
z11, layeredimage `"img" default` inside the attribute block, a game `transform center` overriding the built-in,
`show a as b`, sized Solid(colour, xsize=) boxes in an HBox (pillarbox bars), screen `outlines [(absolute(2), ...)]`.
`python3 -I proto/tests/test_stage3d.py`"""
import json, os, pathlib, subprocess, sys, tempfile, shutil
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

GAME = '''
init python:
    gui.init(1920, 1080, fov=75)
define gui.black = "#000"
image bg room = "room.png"
image ui_border = HBox(
    Solid(gui.black, xsize=285),
    Solid("#0000", xsize=1350),
    Solid(gui.black, xsize=285)
)
image bar = Solid("#f00", xsize=100, ysize=50)
layeredimage guy:
    group body:
        attribute torso:
            "torso.png" default
    group face:
        attribute smile:
            "smile.png"
transform center:
    xalign 0.5 yalign 0.25
transform zoomin:
    perspective True
    matrixtransform ScaleMatrix(1.2, 1.2, 1.0) * OffsetMatrix(-10, 0, 0)
    matrixanchor (position(absolute=0.0, relative=0.5), 0.5)
    linear 1.0 zpos -200
screen hud():
    add "ui_border"
    text "turn" outlines [ (absolute(2), "#00000094", absolute(0), absolute(0)) ]
label start:
    scene bg room
    camera at zoomin
    show guy at center
    show bg room as backdrop
    show bar
    show screen hud
    "x"
    return
'''

INSPECT = r'''
import sys, json, os
sys.path.insert(0, sys.argv[3]); sys.argv = ['convert.py', sys.argv[1], sys.argv[2]]
import convert as cv
cv.main()
G = cv.G
boxes = {f['id']: list(f['src']) for f in G.files if isinstance(f.get('src'), tuple) and f['src'] and f['src'][0] == 'box'}
groups = [[list(k) for k in G.groups[f['src']][2]] for f in G.files if f['kind'] == 'group']
print('JSON' + json.dumps(dict(boxes=boxes, groups=groups, z11=cv.z11_default(),
    tags=sorted(t['name'] for t in G.tags), guy_defaults=[e[3] for e in G.tags[G.tagidx['guy']]['ent']] if 'guy' in G.tagidx else None,
    center=G.transforms.get('center') is not None or 'center' in G.atl_src)))
'''

def convert():
    tmp = pathlib.Path(tempfile.mkdtemp())
    g = tmp / 'game'; g.mkdir(); (g / 'script.rpy').write_text(GAME)
    for nm, sz in (('room', (1920, 1080)), ('torso', (300, 600)), ('smile', (300, 600))):
        Image.new('RGBA', sz, (200, 30, 30, 255)).save(g / (nm + '.png'))
    (tmp / 'insp.py').write_text(INSPECT)
    r = subprocess.run([sys.executable, '-I', str(tmp / 'insp.py'), str(tmp), str(tmp / 'out'), str(HERE)],
                       capture_output=True, text=True)
    return tmp, r

def test_values():
    import convert as cv
    toks = ['ScaleMatrix', '(', '1.2', ',', '1.2', ',', '1.0', ')', 'OffsetMatrix', '(', '-10', ',', '0', ',', '0', ')']
    m, i = cv.matrix_value(toks, 0)
    assert i == len(toks) and abs(m['msx'] - 0.2) < 1e-9 and abs(m['mox'] + 12.0) < 1e-9, m   # S * O: offset scaled
    assert cv.matrix_value(['RotateMatrix', '(', '0', ',', '0', ',', '45', ')'], 0)[0] is None
    a, _ = cv.matrix_anchor(['(', 'position', '(', 'absolute', '0.0', ',', 'relative', '0.5', ')', ',', '0.5', ')'], 0)
    assert a == dict(manchorx=0.5, manchory=0.5), a
    assert cv.perspective_value((100, 1500, 100000)) == 1500.0 and cv.perspective_value(False) == 0.0
    assert cv.parse_outlines('[ ( absolute ( 2 ) , "#00000094" , absolute ( 0 ) , absolute ( 0 ) ) ]') is not None
    assert cv.parse_outlines('[]') == (0, 0)

def test_stage_game():
    tmp, r = convert()
    try:
        assert r.returncode == 0, (r.stdout + r.stderr)[-2000:]
        rep = (tmp / 'out' / 'report.txt').read_text()
        for bad in ('displayable Solid', 'displayable HBox', 'text outlines', 'unknown image tag', 'matrixtransform',
                    'matrixanchor', 'perspective', 'zpos', 'screen: image'):
            assert bad not in rep, (bad, rep[rep.find('unsupported'):][:1500])
        d = json.loads(next(l for l in r.stdout.splitlines() if l.startswith('JSON'))[4:])
        assert abs(d['z11'] - 960 / 0.7673269879789604) < 0.5, d['z11']       # (w/2) / tan(37.5 deg) = 1251
        box = {tuple(v) for v in d['boxes'].values()}
        assert ('box', 285, 1080, 0xff000000) in box and ('box', 100, 50, 0xff0000ff) in box, box
        bid = next(int(k) for k, v in d['boxes'].items() if v[1] == 285)
        assert [[0.0, 0.0, bid], [1635.0, 0.0, bid]] in d['groups'], d['groups']   # the clear gap is only an offset
        assert d['guy_defaults'] and any(d['guy_defaults']), d                     # torso is a default layer
        assert 'backdrop' in d['tags'] and d['center'], d
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

if __name__ == '__main__':
    test_values(); test_stage_game(); print('ok')
