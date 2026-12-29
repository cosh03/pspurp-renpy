#!/usr/bin/env python3
"""The say window as the game draws it: fonts and sizes chosen through gui.preference(name, default), and a textbox picture lower
than the window (an Image keeps its own height, only a Frame fills it). one game: a handwritten font became DejaVu Sans,
and the box stood 20 px too high. Needs gcc + zlib. `python3 -I proto/tests/test_say_look.py`"""
import ast, pathlib, sys, tempfile, subprocess, shutil
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(HERE), str(HERE / 'tests')]
import convert as cv
from test_many_shown import host, play, near
SCRIPT = '''init -2 python:
    gui.init(480, 270)
define gui.text_font = gui.preference("font_1", "my.ttf")
define gui.name_text_font = gui.preference("font_2", default="my.ttf")
define gui.interface_text_font = "DejaVuSans.ttf"
define gui.text_size = gui.preference("size", 14)
define gui.textbox_height = 90
define gui.textbox_yalign = 1.0
define gui.dialogue_ypos = 12
style window:
    xfill True
    yalign gui.textbox_yalign
    ysize gui.textbox_height
    background %s
label start:
    scene black
    "Hello."
    return
'''
def test_preference_default():
    p = cv.pref_default
    assert p('gui.preference("a", "x(1, 2).ttf")') == '"x(1, 2).ttf"' and p(' gui.preference("a", default=gui.b) ') == 'gui.b'
    assert p('gui.preference("size", 22) ') == '22' and p('gui.preference("é", ("é", 2))') == '("é", 2)'
    for same in ('22', 'gui.preference("a")', 'gui.preference("a", 1) + 2', 'gui.preference("a", 1', None): assert p(same) == same

def test_window():
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); exe = host(d)
        for n, (bg, top) in enumerate((('Image("gui/textbox.png", xalign=0.5, yalign=1.0)', 210), ('Image("gui/textbox.png", yalign=0.5)', 195),
                                       ('"gui/textbox.png"', 180), ('Frame("gui/textbox.png", 5, 5)', None))):
            g = d / f's{n}' / 'game'; (g / 'gui').mkdir(parents=True); (g / 'fonts').mkdir(); (g / 'script.rpy').write_text(SCRIPT % bg)
            shutil.copy(HERE / 'DejaVuSans.ttf', g / 'fonts' / 'my.ttf'); (g / 'fonts' / 'my.ttf').open('ab').write(b'\0\0\0\0')
            Image.new('RGB', (480, 60), (0, 0, 248)).save(g / 'gui' / 'textbox.png')
            o = d / f'o{n}'; r = subprocess.run([sys.executable, str(HERE / 'convert.py'), str(g.parent), str(o)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT); assert r.returncode == 0, r.stdout[-3000:].decode()
            im, log = play(exe, o, d / f'p{n}', ['wait 100', 'press CROSS'] + [x for k in range(40) for x in (f'shot a{k:02d}', 'wait 4')])
            x = im[sorted(im)[-1]]; ys = [y for y in range(272) if near(x.getpixel((470, y)), (0, 0, 248))]
            assert ys, log[-2000:]
            want = (top + 1, top + 60) if top is not None else (181, 270)       # (270 lines centred in 272)
            assert abs(ys[0] - want[0]) <= 2 and abs(ys[-1] - want[1]) <= 2, (bg, ys[0], ys[-1], want)

def test_window_place():
    """a picture higher than the window keeps its height when our bigger text makes the window grow (Jester: 93 became 127 px), and
    stands where its xalign says, the text inside it (You're Just Imagining It: it covered a status panel)"""
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); exe = host(d)
        for n, (size, wh, bg, x, y) in enumerate((((480, 80), 50, 'Image("gui/textbox.png", yalign=1.0)', (0, 479), (191, 270)), ((240, 90), 90, 'Image("gui/textbox.png", xalign=0.0, yalign=1.0)', (0, 239), (181, 270)),
                                              ((240, 80), 90, 'Image("gui/textbox.png", xalign=1.0, yalign=1.0)', (240, 479), (191, 270)), ((240, 90), 90, '"gui/textbox.png"', (0, 239), (181, 270)),
                                              ((240, 90), 90, 'Image("gui/textbox.png", xalign=0.5)', (120, 359), (181, 270)))):
            g = d / f's{n}' / 'game'; (g / 'gui').mkdir(parents=True); (g / 'script.rpy').write_text((SCRIPT % bg).replace('textbox_height = 90', 'textbox_height = %d' % wh).replace('"my.ttf"', '"DejaVuSans.ttf"'))
            shutil.copy(HERE / 'DejaVuSans.ttf', g); Image.new('RGB', size, (0, 0, 248)).save(g / 'gui' / 'textbox.png')
            o = d / f'o{n}'; r = subprocess.run([sys.executable, str(HERE / 'convert.py'), str(g.parent), str(o)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT); assert r.returncode == 0, r.stdout[-3000:].decode()
            im, log = play(exe, o, d / f'p{n}', ['wait 100', 'press CROSS'] + [x for k in range(40) for x in (f'shot a{k:02d}', 'wait 4')])
            p = im[sorted(im)[-1]]; px = p.load(); blue = [(a, b) for b in range(272) for a in range(480) if near(px[a, b], (0, 0, 248))]; assert blue, log[-2000:]
            got = (min(a for a, _ in blue), max(a for a, _ in blue)), (min(b for _, b in blue), max(b for _, b in blue))
            assert all(abs(u - v) <= 2 for s, t in zip(got, (x, y)) for u, v in zip(s, t)), (bg, got, x, y)
            if wh == 50: t = min(b for b in range(150, 272) for a in range(400) if min(px[a, b]) > 180); assert 230 <= t <= 242, t      # (one line: where the game has it, not at the grown window's top)
            if x[0] == 240: assert all(px[a, b] == (0, 0, 0) for b in range(192, 268) for a in range(236)), bg

def test_window_pos():
    """style window: xpos / ypos without an align (The Devil's Details: the box stood at the left edge), text and picture with it"""
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); exe = host(d)
        for n, (style, x, y) in enumerate((('xpos 110\n    ypos 150', 110, 150), ('xalign 1.0\n    xsize 240\n    ypos 0.5', 240, 135), ('pos (100, 160)\n    xsize 240\n    anchor (0.5, 0)', -20, 160))):
            g = d / f's{n}' / 'game'; (g / 'gui').mkdir(parents=True); shutil.copy(HERE / 'DejaVuSans.ttf', g); Image.new('RGB', (240, 90), (0, 0, 248)).save(g / 'gui' / 'textbox.png')
            s = (SCRIPT % '"gui/textbox.png"').replace('"my.ttf"', '"DejaVuSans.ttf"').replace('    xfill True\n    yalign gui.textbox_yalign\n', '    ' + style + '\n'); assert style in s; (g / 'script.rpy').write_text(s)
            o = d / f'o{n}'; r = subprocess.run([sys.executable, str(HERE / 'convert.py'), str(g.parent), str(o)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT); assert r.returncode == 0, r.stdout[-3000:].decode()
            im, log = play(exe, o, d / f'p{n}', ['wait 100', 'press CROSS'] + [v for k in range(40) for v in (f'shot a{k:02d}', 'wait 4')]); px = im[sorted(im)[-1]].load()
            blue = [(a, b) for b in range(272) for a in range(480) if near(px[a, b], (0, 0, 248))]; assert blue, log[-2000:]
            got = min(a for a, _ in blue), max(a for a, _ in blue), min(b for _, b in blue); want = max(0, x), min(479, x + 239), y + 1
            assert all(abs(u - v) <= 2 for u, v in zip(got, want)), (style, got, want)
            t = [a for b in range(y, y + 60) for a in range(480) if min(px[a, b]) > 180]; assert t and want[0] <= min(t) and max(t) <= want[1], (style, min(t, default=0), want)

def test_text_aligned():
    """style say_dialogue: yalign 0.5 (no ypos): the page stands in the middle of the window, not at its top"""
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); exe = host(d); ys = []
        for n, how in enumerate(('yalign 0.5', 'ypos 0')):
            g = d / f's{n}' / 'game'; g.mkdir(parents=True); shutil.copy(HERE / 'DejaVuSans.ttf', g)
            (g / 'script.rpy').write_text((SCRIPT % '"#0000f8"').replace('"my.ttf"', '"DejaVuSans.ttf"').replace('label start:', f'style say_dialogue:\n    {how}\nlabel start:'))
            o = d / f'o{n}'; r = subprocess.run([sys.executable, str(HERE / 'convert.py'), str(g.parent), str(o)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT); assert r.returncode == 0, r.stdout[-3000:].decode()
            im, log = play(exe, o, d / f'p{n}', ['wait 100', 'press CROSS'] + [x for k in range(40) for x in (f'shot a{k:02d}', 'wait 4')]); px = im[sorted(im)[-1]].load()
            t = [b for b in range(150, 272) for a in range(400) if min(px[a, b]) > 180]; assert t, log[-2000:]; ys.append((min(t) + max(t)) / 2)
        assert abs(ys[0] - 226) <= 4 and ys[1] < 200, ys

def test_window_values():
    """places that can't be taken over stop nothing"""
    with tempfile.TemporaryDirectory() as td:
        g = pathlib.Path(td) / 'game'; g.mkdir(); Image.new('RGB', (240, 60)).save(g / 't.png')
        old = cv.IMG.pic_size, cv.geom; cv.IMG.pic_size = lambda f: (240, 60); cv.geom = lambda: (1.0, 480, 270, 0, 0)
        try:
            w = lambda bg: cv.window_picture(bg, 't.png', 0, 480, 90)
            assert w('Image("t.png", xalign=0.5, yalign=float("nan"))').get('textbox_pic_yalign') in (0, None) and w('Image("t.png", xalign=1e999, yalign=1)') == dict(textbox_pic_h=60, textbox_pic_yalign=0, textbox_pic_x=0)
            assert w('Image("t.png", pos=(1, 2))') == {} == w('Frame("t.png", 5, 5)') == w('Image("t.png"') and 'textbox_pic_x' not in w('Image("t.png", xpos=3)')
        finally: cv.IMG.pic_size, cv.geom = old

def look(d, bg, pic, size=(960, 120)):
    """the gui values and the textbox's file record for a window background"""
    g = d / 'game'; shutil.rmtree(d, ignore_errors=True); g.mkdir(parents=True); Image.new('RGB', size, '#48c').save(g / pic); (g / 'script.rpy').write_text((SCRIPT % bg).replace('gui.preference("font_1", "my.ttf")', '"DejaVuSans.ttf"').replace('gui.preference("font_2", default="my.ttf")', '"DejaVuSans.ttf"'))
    code = "import sys; sys.path.insert(0, %r); import convert as cv; cv.main(); k = cv.G.gui; f = cv.G.files[k['textbox']]; print('LOOK', (k.get('textbox_pic_h'), k.get('textbox_pic_yalign'), k.get('textbox_pic_x'), f['ow'], f['oh']))" % str(HERE)
    r = subprocess.run([sys.executable, '-I', '-c', code, str(d), str(d / 'o')], capture_output=True, text=True); assert r.returncode == 0, r.stderr[-2000:]
    return ast.literal_eval(r.stdout.split('LOOK ')[-1])

def test_oversampled_picture():
    """Image(oversample=2) and name@2.png: laid out at half the picture's pixels, as wide and as high as that"""
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td) / 's'; half = (60, 1000, None, 480, 60)
        assert look(d, 'Image("t.png", xalign=0.5, yalign=1.0, oversample=2)', 't.png') == half
        assert look(d, 'Image("t@2.png", xalign=0.5, yalign=1.0)', 't@2.png') == half
        assert look(d, 'Image("t@4.png", xalign=0.5, yalign=1.0, oversample=2)', 't@4.png') == half                # (the keyword counts)
        assert look(d, 'Image("t.png", xalign=0.5, yalign=1.0)', 't.png', (480, 60)) == half                    # (the same without)

def test_keyword_not_understood():
    """one that may change size or place: the picture fills the window, as before"""
    with tempfile.TemporaryDirectory() as td:
        for kw in ('oversample=some_name', 'xysize=(480, 30)', 'dpi=300', '**extra'):
            assert look(pathlib.Path(td) / 's', 'Image("t.png", yalign=1.0, %s)' % kw, 't.png', (480, 60))[:3] == (None, None, None), kw
        assert look(pathlib.Path(td) / 's', 'Image("t.png", xalign=0.5, yalign=1.0, optimize_bounds=False)', 't.png', (480, 60))[0] == 60

def test_fonts():
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); g = d / 's' / 'game'; (g / 'fonts').mkdir(parents=True); (g / 'script.rpy').write_text(SCRIPT % '"#000"')
        mine = (HERE / 'DejaVuSans.ttf').read_bytes() + b'\0\0\0\0'; (g / 'fonts' / 'my.ttf').write_bytes(mine); seen = []
        real = cv.gui_fonts; cv.gui_fonts = lambda: seen.append(real()) or seen[-1]
        old = sys.argv; sys.argv = ['convert.py', str(d / 's'), str(d / 'o')]
        try: cv.main()
        finally: sys.argv = old; cv.gui_fonts = real
        f = seen[0]; assert f[0][0] == mine and f[1][0] == mine and f[2][0] != mine and f[0][1] == 14, [(x[0] and len(x[0]), x[1]) for x in f]

if __name__ == '__main__':
    for k, f in list(globals().items()):
        if k.startswith('test_') and callable(f): f(); print('ok', k)
