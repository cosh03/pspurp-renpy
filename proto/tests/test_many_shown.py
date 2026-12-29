#!/usr/bin/env python3
"""More shown pictures than the player's old 16: a flipbook of `show f01`, `pause .1`, `show f02` ... without a scene (each a tag
of its own, as in "Yes, I'm alone 2.") stood still at the 16th. Also what a covering picture may and may not hide, and saving /
loading with 40 pictures shown. Converts a small game and plays it on the host build; needs gcc + zlib. `python3 -I proto/tests/test_many_shown.py`"""
import pathlib, struct, subprocess, sys, tempfile
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent
N = 40; W, H = 480, 270
def col(i): return (8 * (i % 6) * 5, 8 * (i // 6) * 4, 248 if i % 2 else 0)
SCRIPT = '''init -2 python:
    gui.init(480, 270)
transform half:
    zoom 0.5
transform clear:
    alpha 0.5
transform wide:
    zoom 1.0
    linear 0.1 zoom 1.5
label start:
    scene black
    pause 2.0
%s
    pause 1.0
    hide f40
    pause 1.0
    show f40 at half
    pause 1.0
    hide f40
    show f40 at clear
    pause 1.0
    hide f40
    show small
    pause 1.0
    show holes
    pause 1.0
    show f01 at wide
    pause 1.0
    hide f01
    hide holes
    hide small
    $ renpy.save("1-1")
    pause 1.0
    hide f39
    pause 1.0
    "end"
    return
''' % '\n'.join(f'    show f{i:02d}\n    pause 0.1' for i in range(1, N + 1))
def host(d):
    exe = d / 'vnhost'
    subprocess.run(['gcc', '-O1', '-g', '-fsanitize=address', '-std=gnu99', '-w', f'-I{HERE}/host/include', '-DVN_VERSION="test"', '-DSCR_W=480', '-DSCR_H=272', '-DBUF_W=512',
                    f'{HERE}/psp/vn.c', f'{HERE}/host/psphost.c', f'{HERE}/host/host_stubs.c', '-lz', '-lm', '-lpthread', '-o', str(exe)], check=True)
    return exe
def play(exe, game, out, steps):
    out.mkdir(); (out / 's.txt').write_text('\n'.join(steps) + '\nquit\n')
    r = subprocess.run([str(exe), str(game)], env=dict(VNHOST_LOG='1', VNHOST_SCRIPT=str(out / 's.txt'), VNHOST_OUT=str(out), VNHOST_MAXFRAMES='6000', ASAN_OPTIONS='detect_leaks=0'), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert r.returncode == 0, r.stdout[-3000:].decode('utf8', 'replace')
    return {p.stem: Image.open(p).convert('RGB') for p in out.glob('*.png')}, r.stdout.decode('utf8', 'replace')
def near(a, b): return all(abs(x - y) <= 12 for x, y in zip(a, b))
def main():
    td = tempfile.TemporaryDirectory(); d = pathlib.Path(td.name); g = d / 'src' / 'game'; (g / 'images').mkdir(parents=True)
    (g / 'script.rpy').write_text(SCRIPT)
    for i in range(1, N + 1): Image.new('RGB', (W, H), col(i)).save(g / 'images' / f'f{i:02d}.png')
    Image.new('RGB', (100, 100), (248, 248, 248)).save(g / 'images' / 'small.png')
    h = Image.new('RGBA', (W, H), (248, 0, 0, 255)); h.paste((0, 0, 0, 0), (0, 0, 200, H)); h.save(g / 'images' / 'holes.png')
    subprocess.run([sys.executable, str(HERE / 'convert.py'), str(d / 'src'), str(d / 'out')], check=True, stdout=subprocess.PIPE)
    exe = host(d); game = d / 'out'; (game / 'saves').mkdir(exist_ok=True)
    # every picture of the flipbook gets its turn, then the steps after it: a shot every 3 frames
    im, log = play(exe, game, d / 'a', ['wait 100', 'press CROSS'] + [x for k in range(700) for x in (f'shot a{k:03d}', 'wait 3')])
    mid = [im[k].getpixel((470, 20)) for k in sorted(im)]; at = 0
    if '-v' in sys.argv: print([m for i, m in enumerate(mid) if not i or m != mid[i - 1]], *[l for l in log.splitlines() if ': shot ' not in l], sep='\n')
    for i in range(1, N + 1):
        at = next((k for k in range(at, len(mid)) if near(mid[k], col(i))), None); assert at is not None, f'picture {i} never shown'
    seq = []                                            # (left middle, centre, right top) of what follows, repeats dropped
    for k in sorted(im)[at:]:
        v = tuple(im[k].getpixel(p) for p in ((20, 135), (240, 250), (470, 20)))
        if not seq or not all(near(a, b) for a, b in zip(v, seq[-1])): seq.append(v)
    f39, f40, red, white = col(39), col(40), (248, 0, 0), (248, 248, 248); mix = tuple((a + b) // 2 for a, b in zip(f39, f40))
    want = [('f40', (f40,) * 3), ('hidden: the one below', (f39,) * 3), ('see-through', (mix,) * 3), ('holes', (f39, red, red))]
    pos = 0
    for what, w in want:
        pos = next((k for k in range(pos, len(seq)) if all(near(a, b) for a, b in zip(seq[k], w))), None); assert pos is not None, (what, w, seq)
    grid = [(a, b) for a in (20, 240, 460) for b in (20, 135, 250)]
    def split(x): c = [near(x.getpixel(p), f40) for p in grid]; return any(c) and all(q or near(x.getpixel(p), f39) for p, q in zip(grid, c)) and not all(c)
    assert any(split(im[k]) for k in sorted(im)[at:]), 'a picture at half size hides only its place'
    assert any(near(x.getpixel((240, 220)), white) and near(x.getpixel((20, 20)), f39) for x in im.values()), 'a small opaque picture hides only its place'

    # the save made with 39 pictures: loaded, the picture below the last one is there too
    slot = next((game / 'saves').glob('save*.bin')); (game / 'load.txt').write_text(slot.stem[4:])
    n = struct.unpack_from('<i', slot.read_bytes(), 128)[0]; assert n >= N - 1, f'{n} pictures in the save'
    im, log = play(exe, game, d / 'b', ['wait 100'] + [x for k in range(150) for x in (f'shot b{k:03d}', 'wait 3')])
    assert 'load.txt' in log, log[-2000:]
    px = [im[k].getpixel((470, 20)) for k in sorted(im)]
    k = next(i for i, p in enumerate(px) if near(p, f39)); assert any(near(p, col(38)) for p in px[k:]), 'after loading: hide f39 shows f38'
    print('test_many_shown: ok')
if __name__ == '__main__': main()
