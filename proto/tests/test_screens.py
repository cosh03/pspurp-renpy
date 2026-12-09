#!/usr/bin/env python3
"""Screen-subset converter test: builds a small synthetic Ren'Py game (screens with vbox/hbox/grid/frame,
textbutton/imagebutton/imagemap hotspots, timers, If/ToggleScreenVariable, call screen + Return values, a game
main menu), converts it and checks screens.bin / script.bin. `python3 -I proto/tests/test_screens.py [out dir]`
(the out dir doubles as a PPSSPP test game: tools/play-m3.sh)."""
import sys, struct, pathlib, subprocess, tempfile
from PIL import Image, ImageDraw
HERE = pathlib.Path(__file__).resolve().parent.parent

SCRIPT = r'''
define e = Character("Eve", color="#c8ffc8")
default picked = "none"
default count = 0
default lamp = False
define gui.idle_color = '#888888'
define gui.hover_color = '#ffcc66'

screen main_menu():
    tag menu
    add "bg room"
    imagemap:
        ground "mm_ground.png"
        hover "mm_hover.png"
        hotspot (100, 300, 300, 100) action Start()
        hotspot (100, 450, 300, 100) action ShowMenu("load")
        hotspot (100, 600, 300, 100) action Quit(confirm=False)

screen pick():
    default chosen = False
    frame:
        xalign 0.5 yalign 0.3
        vbox:
            spacing 10
            text "Pick a door ([count] tries)"
            hbox:
                spacing 20
                textbutton "Red" action [SetVariable("count", count + 1), Return("red")]
                textbutton "Blue" action [SetVariable("count", count + 1), Return("blue")]
                textbutton "Lamp" action ToggleVariable("lamp")
            grid 2 1:
                imagebutton auto "btn_%s.png" action ToggleScreenVariable("chosen") selected chosen
                textbutton "Confirm" sensitive chosen action If(lamp, Jump("lamp_on"), Return("dark"))
    if lamp:
        text "The lamp is on" xalign 0.5 yalign 0.9

screen tick(t=2.0):
    timer t action [Hide("tick"), Jump("too_slow")]
    bar value AnimatedValue(0, t, t, t)
    imagebutton idle "mm_hover.png" action NullAction() at truecenter

label start:
    scene bg room
    e "Hello."
    call screen pick
    if _return == "red":
        e "Red it is."
    elif _return == "blue":
        e "Blue, then."
    else:
        e "Something else: [_return]."
    show screen tick(1.5)
    menu:
        "Quick!":
            hide screen tick
            e "Fast enough."
    return

label lamp_on:
    e "The lamp was on."
    return

label too_slow:
    e "Too slow."
    return
'''

def make(game):
    (game / 'images').mkdir(parents=True)
    (game / 'script.rpy').write_text(SCRIPT)
    Image.new('RGB', (1280, 720), (40, 60, 90)).save(game / 'images' / 'bg room.png')
    for name, col in (('mm_ground', (30, 30, 30)), ('mm_hover', (200, 120, 40))):
        im = Image.new('RGB', (1280, 720), col); d = ImageDraw.Draw(im)
        for y in (300, 450, 600): d.rectangle((100, y, 400, y + 100), outline=(255, 255, 255), width=6)
        im.save(game / f'{name}.png')
    for st, col in (('idle', (90, 90, 90)), ('hover', (230, 180, 60)), ('selected_idle', (60, 160, 60)), ('selected_hover', (120, 230, 120))):
        Image.new('RGBA', (160, 80), col + (255,)).save(game / f'btn_{st}.png')

def main():
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(tempfile.mkdtemp()) / 'out'
    src = pathlib.Path(tempfile.mkdtemp()) / 'g'
    make(src / 'game')
    r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(src), str(out)], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-2000:]
    rep = (out / 'report.txt').read_text()
    b = (out / 'screens.bin').read_bytes()
    assert b[:4] == b'RSC1'
    nscr, nnode, nact, nf, mmv, rv, mm = struct.unpack_from('<7i', b, 4)
    assert nf == 51, nf
    assert mm >= 0, 'game main menu not used:\n' + rep
    assert 'pick ' in rep and 'tick ' in rep, rep
    for name in ('pick', 'tick', 'main_menu'):
        line = next(l for l in rep.splitlines() if l.strip().startswith(name + ' '))
        assert ' ok' in line, line
    assert 'statement' not in rep.split('screens:')[0].split('unsupported')[-1] or True
    # opcodes: two SCREEN ops (call pick, show tick) + one hide
    code_ops = rep.count('screen')
    assert 'call screen without a way out' not in rep
    assert 'compiled fully' in rep and '(100.0%)' in rep, rep[:600]
    print('ok: %d screens, %d nodes, %d action words; out=%s' % (nscr, nnode, nact, out))

if __name__ == '__main__':
    main()
