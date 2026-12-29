"""test_position.py [-v] : where `at Position(...)`, Transform(...), crops and positions of both put a picture, on a new tag and
on one already shown. WANT is what Ren'Py 8.6.2 draws (box of the picture in game pixels, 'm' = mirrored), measured from its own
frames: `test_position.py --write <folder>` writes the game and the renpyref.sh scenario, `--measure <folder with the shots>` prints
WANT. The rule: a Position() is no transform, so on a new tag the default transform (bottom centre) goes around it and fills
in what it leaves unset; a transform as the last thing of the list gets 0 instead; a tag already shown keeps its old place."""
import pathlib, re, struct, subprocess, sys, tempfile, zlib
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent
W, H, BW, BH = 1280, 720, 320, 180
BLOCK = '{size=80}{color=#f800f8}BB{/color}{/size}'.replace('BB', '\u2588\u2588'); TXT = 'show text "%s"' % BLOCK     # (a text whose box can be measured)
CASES = dict(
    plain='show box', ypos='show box at Position(ypos=600)', xpos='show box at Position(xpos=200)', xposf='show box at Position(xpos=0.25)',
    ytop='show box at Position(ypos=400, yanchor=0.0)', yanchor='show box at Position(yanchor=0.5)', xalign='show box at Position(xalign=0.25)',
    pos='show box at Position(pos=(300, 300))', anchor='show box at Position(anchor=(0.5, 0.5))', offset='show box at Position(xoffset=40)',
    offset2='show box at Position(offset=(40, -30))', xcenter='show box at Position(xcenter=300)',
    pixels='show box at Position(xpos=300, ypos=300, xanchor=100, yanchor=50)', pixels1='show box at Position(yanchor=50)',
    flip='show box at flip', flip_pos='show box at flip, Position(ypos=600)', pos_flip='show box at Position(ypos=600), flip',
    left_pos='show box at left, Position(ypos=500)', pos_left='show box at Position(ypos=500), left', half_pos='show box at half, Position(xpos=300)',
    tr='show box at Transform(ypos=600)', tr4='show box at Transform(xpos=200, ypos=300, xanchor=0.5, yanchor=0.5)',
    tr_pos='show box at Transform(xpos=200), Position(ypos=600)', pos_tr='show box at Position(ypos=600), Transform(xpos=200)',
    block='show box at Position(ypos=600):\n        zoom 0.5',
    crop='show box at cropped', crop_pos='show box at cropped, Position(xpos=400)',
    crop_pos4='show box at cropped, Position(xpos=400, ypos=300, xanchor=0.5, yanchor=0.5)',
    again='show box at left\n    show box at Position(ypos=500)', again2='show box at Position(ypos=400)\n    pause 0.1\n    show box at Position(xpos=200)',
    again3='show box at Position(ypos=500)\n    pause 0.1\n    show box', again4='show box at topleft\n    show box at flip, Position(ypos=500)',
    again5='show box at flip\n    show box at Position(xpos=300)', hidden='show box at left\n    hide box\n    show box at Position(ypos=500)',
    paren='show box at (Position(ypos=600))', nested='show box at Position(offset=(40, 0)), Position(ypos=600, offset=(20, -10))',
    big='scene big at flip, Position(ypos=750)', named='show box at mypos', named2='show box at flip, mypos', named3='show box at mycut',
    crop_tr='show box at Transform(crop=(0, 0, 200, 90)), Position(xpos=400)',
    slide='show box at slide, Position(ypos=500)', slide_x='show box at slide, Position(xpos=300)', slide_tr='show box at slide, Transform(xpos=300, ypos=200)', cond='show box at mycond',
    behind='show big at topleft\n    show box behind big at Position(ypos=600)\n    hide big',
    # pictures with a place of their own: what the at list leaves unset is theirs, not the default place or the tag's old one
    t_plain=TXT, t_ypos=TXT + ' at Position(ypos=500)', t_xpos=TXT + ' at Position(xpos=300)', t_yanchor=TXT + ' at Position(ypos=500, yanchor=1.0)',
    t_tr=TXT + ' at Transform(ypos=500)', t_flip=TXT + ' at flip', t_slide=TXT + ' at slide', t_left=TXT + ' at left',
    t_paren=TXT + ' at (Position(ypos=500))', t_old=TXT + ' at topleft\n    pause 0.1\n    ' + TXT + ' at Position(ypos=500)',
    t_again=TXT + ' at Position(ypos=500)\n    pause 0.1\n    ' + TXT.replace('\u2588', '\u2588\u2588'), t_as=TXT + ' as other at Position(ypos=500)',
    o_plain='show own', o_ypos='show own at Position(ypos=500)', o_tr='show own at Transform(ypos=500)', o_px='show ownpx', o_px_ypos='show ownpx at Position(ypos=600)',
    o_style='show ownstyle at Position(ypos=500)', o_none='show ownnone at Position(ypos=500)', o_atl='show ownatl at Position(ypos=500)', o_ref='show ownref at Position(ypos=500)',
    o_other='show pair one\n    pause 0.1\n    show pair two', o_other_at='show pair one at Position(ypos=500)\n    pause 0.1\n    show pair two',
    o_box='show pair one\n    pause 0.1\n    show pair box', o_left='show pair one at left\n    pause 0.1\n    show pair two',
    t_zoom=TXT + ' at Transform(ypos=500, zoom=0.5)\n    pause 0.1\n    ' + TXT.replace('80', '81'), t_slide2=TXT + ' at slide\n    pause 0.2\n    ' + TXT.replace('80', '81'),
    t_after='show box as text at left\n    pause 0.1\n    ' + TXT + ' at Position(ypos=500)',
    o_other4='show pair one at Position(pos=(300, 300), anchor=(0.5, 0.5))\n    pause 0.1\n    show pair two', o_half='show pair one\n    pause 0.1\n    show pair x',
    t_tr2=TXT + ' at Transform(xpos=100, ypos=100)\n    pause 0.1\n    ' + TXT + ' at Transform(ypos=500)',
    o_pic='show ownpic', o_pic_xpos='show ownpic at Position(xpos=300)', o_at='show ownat at Position(ypos=500)')
TEXTS = [n for n, s in CASES.items() if n[:2] in ('t_', 'o_')]       # (Ren'Py cuts the top of the block letter: only its other three sides count)
WANT = dict(
    plain=(480, 540, 800, 720), ypos=(480, 420, 800, 600), xpos=(40, 540, 360, 720), xposf=(160, 540, 480, 720), ytop=(480, 400, 800, 580),
    yanchor=(480, 630, 800, 720), xalign=(240, 540, 560, 720), pos=(140, 120, 460, 300), anchor=(480, 630, 800, 720), offset=(520, 540, 840, 720),
    offset2=(520, 510, 840, 690), xcenter=(140, 540, 460, 720), pixels=(200, 250, 520, 430), pixels1=(480, 670, 800, 720), flip=(0, 0, 320, 180, 'm'),
    flip_pos=(480, 420, 800, 600, 'm'), pos_flip=(0, 600, 320, 720, 'm'), left_pos=(0, 320, 320, 500), pos_left=(0, 540, 320, 720),
    half_pos=(220, 630, 380, 720), tr=(0, 600, 320, 720), tr4=(40, 210, 360, 390), tr_pos=(40, 420, 360, 600), pos_tr=(200, 600, 520, 720),
    block=(0, 600, 160, 690), slide=(608, 320, 928, 500), crop=(0, 0, 200, 90), crop_pos=(300, 630, 500, 720), crop_tr=(300, 630, 500, 720),
    crop_pos4=(300, 255, 500, 345), again=(0, 320, 320, 500), again2=(40, 220, 360, 400), again3=(480, 320, 800, 500), again4=(0, 500, 320, 680, 'm'),
    again5=(300, 0, 620, 180, 'm'), hidden=(480, 320, 800, 500), big=(0, 0, 1280, 720, 'm'), named=(40, 540, 360, 720),
    named2=(40, 540, 360, 720, 'm'),
    named3=(0, 300, 200, 390), paren=(480, 420, 800, 600), nested=(540, 410, 860, 590), slide_x=(140, 540, 460, 720), slide_tr=(300, 200, 620, 380),
    behind=(480, 420, 800, 600),
    t_plain=(577, 326, 702, 408), t_ypos=(577, 466, 702, 548), t_xpos=(237, 326, 362, 408), t_yanchor=(577, 419, 702, 501), t_tr=(577, 466, 702, 548),
    t_flip=(578, 326, 703, 408), t_slide=(705, 326, 830, 408), t_left=(0, 639, 124, 720), t_paren=(577, 466, 702, 548), t_old=(577, 466, 702, 548),
    t_again=(515, 326, 764, 408), t_as=(577, 466, 702, 548), o_plain=(288, 169, 413, 251), o_ypos=(288, 489, 413, 571), o_tr=(288, 489, 413, 571),
    o_px=(359, 313, 484, 395), o_px_ypos=(359, 613, 484, 695), o_style=(288, 419, 413, 501), o_none=(577, 419, 702, 501), o_atl=(288, 419, 413, 501),
    o_ref=(288, 489, 413, 571), o_other=(866, 482, 991, 564), o_other_at=(866, 482, 991, 564), o_box=(240, 135, 560, 315), o_left=(0, 639, 124, 720),
    t_zoom=(608, 483, 671, 524), t_slide2=(705, 325, 831, 408), t_after=(577, 466, 702, 548), o_other4=(866, 482, 991, 564), o_half=(866, 169, 991,
    251), t_tr2=(577, 466, 702, 548), o_pic=(480, 120, 800, 300), o_pic_xpos=(140, 120, 460, 300), o_at=(0, 320, 320, 500))
UNREAD = dict(cond=(480, 540, 800, 720))        # Ren'Py: (40, 540, 360, 720). A define that is no plain call is reported, the picture keeps the default place
NEWER = ('offset2', 'xcenter', 'nested')      # their program in earlier converters lacked something
OLD_LIST = (238, 2239349156)       # words of the program list and their crc that the converter before this (b3441a6) made of the other cases
SCRIPT = '''init -2 python:
    gui.init(1280, 720)
transform flip:
    xzoom -1
transform half:
    zoom 0.5
transform cropped:
    crop (0, 0, 200, 90)
transform slide:
    xpos 0.2
    linear 0.1 xpos 0.6
define mypos = Position(xpos=200)
define mycond = Position(xpos=200) if True else Position(xpos=300)
define mycut = Transform(crop=(0, 0, 200, 90), ypos=300)
image black = Solid("#000")
''' + f'''style midstyle:
    xalign 0.25
    ypos 200
image own = Text("{BLOCK}", xalign=0.25, yalign=0.25)
image ownpx = Text("{BLOCK}", xpos=400, xanchor=40, ypos=300, yanchor=0.0)
image ownstyle = Text("{BLOCK}", style="midstyle")
image ownnone = Text("{BLOCK}")
image ownatl:
    Text("{BLOCK}", xalign=0.25)
image ownref = "own"
image pair one = Text("{BLOCK}", xalign=0.25, yalign=0.25)
image pair two = Text("{BLOCK}", xalign=0.75, yalign=0.75)
image pair x = Text("{BLOCK}", xalign=0.75)
image pair box = "images/box.png"
image ownpic = Transform("images/box.png", ypos=300)
image ownat = At("images/box.png", left)
''' + '''label start:
    scene black
    pause
''' + ''.join(f'''label c_{n}:
    scene black
    {s}
    pause
''' for n, s in CASES.items()) + '''    scene black
    pause
    return
'''
def write(d, script=SCRIPT):
    (d / 'game' / 'images').mkdir(parents=True, exist_ok=True); (d / 'game' / 'script.rpy').write_text(script)
    for n, w, h in (('box', BW, BH), ('big', W, 750)):
        im = Image.new('RGB', (w, h), (248, 0, 248)); im.paste((0, 248, 0), (w // 2, 0, w, h)); im.save(d / 'game' / 'images' / f'{n}.png')
def measure(im, sc=1.0, ox=0, oy=0):
    """the picture's box in game pixels, or None: nothing of it on the screen"""
    im = im.convert('RGB'); r, g, b = im.split()
    m, gr = (c.point(lambda v: 255 if v > 128 else 0) for c in (r, g)); bm, bg = m.getbbox(), gr.getbbox()
    if not bm and not bg: return None
    a = [x for x in (bm, bg) if x]; box = (min(x[0] for x in a), min(x[1] for x in a), max(x[2] for x in a), max(x[3] for x in a))
    return tuple(round((v - o) / sc) for v, o in zip(box, (ox, oy, ox, oy))) + (('m',) if bg and (not bm or bg[0] < bm[0]) else ())
def play(d):
    sys.path.insert(0, str(HERE / 'tests')); import test_many_shown as T
    subprocess.run([sys.executable, str(HERE / 'convert.py'), str(d / 'src'), str(d / 'out')], check=True, stdout=subprocess.PIPE)
    (d / 'out' / 'saves').mkdir(exist_ok=True); steps = ['wait 120', 'press CROSS', 'wait 20']           # (the title, then the first pause)
    for n in CASES: steps += ['press CROSS', 'wait 25', f'shot {n}']
    return T.play(T.host(d), d / 'out', d / 'a', steps)
def programs(d):
    sys.path.insert(0, str(HERE / 'tools')); from scrdis import Script; few = SCRIPT
    for n in NEWER: few = few.replace(f'label c_{n}:\n    scene black\n    {CASES[n]}\n', f'label c_{n}:\n    scene black\n')
    write(d / 'src2', few); subprocess.run([sys.executable, str(HERE / 'convert.py'), str(d / 'src2'), str(d / 'out2')], check=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    return Script((d / 'out2' / 'script.bin').read_bytes()).atl
def loads(d):
    """a load: pictures with their own place stand where they stood when the game was saved"""
    import test_many_shown as T
    for n in ('t_plain', 't_ypos', 't_tr', 'o_px_ypos', 'o_pic', 'o_other_at'):
        e = d / ('load_' + n); s = SCRIPT[:SCRIPT.index('label start:')] + f'''label start:
    scene black
    pause
    {CASES[n]}
    pause
    $ renpy.save("1-1")
    pause
    return
'''
        write(e / 'src', s); subprocess.run([sys.executable, str(HERE / 'convert.py'), str(e / 'src'), str(e / 'out')], check=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        (e / 'out/saves').mkdir(exist_ok=True); exe = d / 'vnhost' if (d / 'vnhost').exists() else T.host(d)
        a, _ = T.play(exe, e / 'out', e / 'a', ['wait 120', 'press CROSS', 'wait 20', 'press CROSS', 'wait 25', 'shot x', 'press CROSS', 'wait 40'])
        slot = next(int(re.search(r'\d+', f.name).group()) for f in (e / 'out/saves').iterdir() if re.match(r'save\d+\.bin', f.name)); (e / 'out/load.txt').write_text(str(slot))
        b, log = T.play(exe, e / 'out', e / 'b', ['wait 90', 'shot x']); x, y = (measure(i['x'], 0.375, 0, 1) for i in (a, b))
        assert x and x == y, (n, 'before the save', x, 'after loading', y)
def main():
    if sys.argv[1:2] == ['--write']:
        d = pathlib.Path(sys.argv[2]); write(d)
        (d / 'scen.txt').write_text('wait 2\n' + ''.join(f'jump c_{n}\nwait 0.8\nshot {n}\n' for n in CASES)); return
    if sys.argv[1:2] == ['--measure']:
        for n in CASES: print(f'    {n}={measure(Image.open(pathlib.Path(sys.argv[2]) / (n + ".png")))},')
        return
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); write(d / 'src'); shots, log = play(d); bad = []
        for n in CASES:
            got, want = measure(shots[n], 0.375, 0, 1), WANT.get(n, UNREAD.get(n))
            ok = got is not None and want is not None and got[4:] == want[4:] and all(abs(a - b) <= t for a, b, t in zip(got[:4], want[:4], (6, 20 if n in TEXTS else 6, 6, 6)))
            if not ok: bad.append(n)
            if not ok or '-v' in sys.argv: print('ok ' if ok else 'BAD', n, '| Ren\'Py', want, '| player', got)
        assert not bad, bad
        # a save finds its program by 16 words from its start: the list an earlier converter made is still there, new ones stand behind it
        a = programs(d); assert len(a) > OLD_LIST[0] and zlib.crc32(struct.pack('<%di' % OLD_LIST[0], *a[:OLD_LIST[0]])) == OLD_LIST[1], 'programs moved'
        loads(d)
    print('test_position ok')
if __name__ == '__main__': main()
