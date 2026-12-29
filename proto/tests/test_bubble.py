#!/usr/bin/env python3
"""Ren'Py speech bubbles (00speechbubble): Character(kind=bubble, image=tag) speaks through the game's `bubble` screen;
the line's translation id (label_md5) picks its game/bubble.json entry (area, properties); the window gets one arm per
bubble.properties key (window_background / window_*_padding) and the computed area; flipped Frame backgrounds keep
mirrored borders. `start_95a73c05` is the id real Ren'Py gave this line in PIG. `python3 -I proto/tests/test_bubble.py`"""
import json, pathlib, subprocess, sys, tempfile, shutil
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent

GAME = '''
init python:
    gui.init(1920, 1080)
define alleyman = Character("ALLEYMAN", image="alleyman", kind=bubble)
image alleyman = "guy.png"
screen bubble(who, what):
    zorder 95
    style_prefix "bubble"
    window:
        id "window"
        text what:
            id "what"
style bubble_window is empty:
    xpadding 40
    top_padding 15
    bottom_padding 55
style bubble_what is default:
    size 35
    align (0.5, 0.30)
    color "#fff"
define bubble.frame = Frame("box.png", 55, 55, 50, bottom=150)
define bubble.properties = {
    "bottom_left" : {
        "window_background" : Transform(bubble.frame, xzoom=1, yzoom=1),
        "window_bottom_padding" : 27,
    },
    "bottom_right" : {
        "window_background" : Transform(bubble.frame, xzoom=-1, yzoom=1),
        "window_bottom_padding" : 70,
    },
}
define bubble.expand_area = {
    "bottom_left" : (20, 20, 50, 102),
    "bottom_right" : (0, 0, 0, 22),
}
label start:
    scene black
    show alleyman
    alleyman "Is One ready to make {b}the deal{/b}?"
    alleyman "Next."
    return
'''

INSPECT = r'''
import sys, json
sys.path.insert(0, sys.argv[3]); sys.argv = ['convert.py', sys.argv[1], sys.argv[2]]
import convert as cv
cv.main()
G = cv.G; S = cv.SCR
root = S.SCREENS['bubble'][1]
print('JSON' + json.dumps(dict(tlids=sorted(G.bubble['tlids']), order=G.bubble['order'], area=G.bubble['area'],
    arms=[k.text for k in root.kids if k.text.startswith(('if', 'elif'))],
    screen=[c.get('screen') for c in G.chars], vars=sorted(v for v in G.vars if v.startswith('pyc__bub_')),
    flip=S.norm_bg('Transform(bubble.frame, xzoom=-1, yzoom=1)'), plain=S.norm_bg('Transform(bubble.frame, xzoom=1, yzoom=1)'))))
'''

def convert():
    tmp = pathlib.Path(tempfile.mkdtemp())
    g = tmp / 'game'; g.mkdir(); (g / 'script.rpy').write_text(GAME)
    Image.new('RGBA', (300, 600), (200, 30, 30, 255)).save(g / 'guy.png')
    Image.new('RGBA', (200, 300), (60, 0, 0, 255)).save(g / 'box.png')
    (g / 'bubble.json').write_text(json.dumps({'start_95a73c05': {'area': [1200, 45, 640, 270], 'properties': 'bottom_right'}}))
    (tmp / 'insp.py').write_text(INSPECT)
    r = subprocess.run([sys.executable, '-I', str(tmp / 'insp.py'), str(tmp), str(tmp / 'out'), str(HERE)],
                       capture_output=True, text=True)
    return tmp, r

def test_bubble():
    tmp, r = convert()
    try:
        assert r.returncode == 0, (r.stdout + r.stderr)[-2000:]
        rep = (tmp / 'out' / 'report.txt').read_text()
        for bad in ('speech bubble', 'bubble.frame', 'screen: image', 'dynamic property', 'screen: Transform'):
            assert bad not in rep, (bad, rep[rep.find('unsupported'):][:1500])
        d = json.loads(next(l for l in r.stdout.splitlines() if l.startswith('JSON'))[4:])
        assert 'start_95a73c05' in d['tlids'], d['tlids']                    # Ren'Py's own id for this line
        assert d['order'] == ['bottom_left', 'bottom_right'] and d['area'] == [1200, 45, 640, 225], d
        assert d['arms'] == ["if pyc__bub_prop == 'bottom_left':", "elif pyc__bub_prop == 'bottom_right':"], d['arms']
        assert 'bubble' in d['screen'] and 'pyc__bub_p_alleyman' in d['vars'], d
        assert d['flip'] == "Frame(Transform('box.png', xzoom=-1.0, yzoom=1.0), 50, 55, 55, 150)", d['flip']
        assert d['plain'] == "Frame('box.png', 55, 55, 50, 150)", d['plain']
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

if __name__ == '__main__':
    test_bubble(); print('ok')
