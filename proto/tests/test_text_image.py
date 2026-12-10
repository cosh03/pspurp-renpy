#!/usr/bin/env python3
"""Literal Text() pictures (`image x = Text("...")`, ATL children, screen add) are rendered at convert time with the
game's font and text tags ({font} {size=+N} {color} {b} ...), instead of being dropped (a black screen when a game
shows only such pictures). `python3 -I proto/tests/test_text_image.py`"""
import os, pathlib, re, subprocess, sys, tempfile, shutil
HERE = pathlib.Path(__file__).resolve().parent.parent

GAME = '''
image t1 = Text("{color=#cf3131}{b}{size=+30}Two hears One's cry...\\nThe Alleyman rolls.{/color}{/size}{/b}", text_align=0)
style big_green:
    size 60
    color "#00ff00"
image t2 = Text("plain {=big_green}styled{/=big_green}", style="big_green")
label start:
    scene black
    image t3 = Text("{font=DejaVuSans.ttf}inside a label{p}second line")
    show t1:
        yoffset 160 xoffset 370
    show t2
    show t3
    "x"
    return
'''

def test_text_pictures():
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        g = tmp / 'game'; g.mkdir(); (g / 'script.rpy').write_text(GAME)
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')],
                           capture_output=True, text=True)
        assert r.returncode == 0, r.stderr[-2000:]
        rep = (tmp / 'out' / 'report.txt').read_text()
        assert 'displayable Text' not in rep, rep
        ent = dict(re.findall(r'\b(t\d)\((\d+)\)', rep))
        assert ent == {'t1': '1', 't2': '1', 't3': '1'}, ent
        sys.path.insert(0, str(HERE))
        import ast, convert as cv
        cv.G = cv.Game.__new__(cv.Game); cv.G.defines = {}; cv.G.screen_w = 1920
        cv.VFSI = type('V', (), {'find': lambda *a, **k: None})()
        call = lambda s: ast.parse(s, mode='eval').body
        a = cv.text_image(call('Text("AB")')); b = cv.text_image(call('Text("{size=+30}AB")'))
        assert b.height > a.height and b.width > a.width                  # relative size tag applies
        two = cv.text_image(call('Text("AB\\\\nAB")')); assert two.height > 1.8 * a.height   # \\n: two lines
        red = cv.text_image(call('Text("{color=#ff0000}X{/color}Y")'))
        import numpy as np; px = [tuple(p) for p in np.asarray(red).reshape(-1, 4) if p[3] > 200]
        assert any(p[0] > 200 and p[1] < 60 for p in px) and any(min(p[:3]) > 200 for p in px)   # per-run colours
        assert cv.text_image(call('Text("[name] here")')) is None        # interpolation: not a fixed picture
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

if __name__ == '__main__':
    test_text_pictures(); print('ok')
