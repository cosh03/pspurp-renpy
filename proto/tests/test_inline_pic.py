#!/usr/bin/env python3
"""{image=NAME} text tags of images that are not a plain picture (a Composite of a picture named from a variable: a run-time switch): the
converter drops them (reported) and the conversion still finishes. build_font runs after convert_assets, so the file
entries resolving such a name added had no picture/size and script.bin packing failed (KeyError 'ox').
`python3 -I proto/tests/test_inline_pic.py`"""
import pathlib, subprocess, sys, tempfile, shutil
HERE = pathlib.Path(__file__).resolve().parent.parent

GAME = '''
default skin = "tan"
image selfie = Composite((40, 30), (0, 0), "images/base_[skin].png")
image plain = "base_tan.png"
label start:
    "Me: {image=selfie} and {image=plain}"
    $ skin = "black"
    "Again {image=selfie}"
    return
'''

def test_inline_layered():
    from PIL import Image
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        g = tmp / 'game'; (g / 'images').mkdir(parents=True); (g / 'script.rpy').write_text(GAME)
        for n in ('base_tan', 'base_black'):
            Image.new('RGBA', (40, 30), (200, 100, 50, 255)).save(g / 'images' / (n + '.png'))
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr[-2000:]
        assert (tmp / 'out' / 'script.bin').exists() and (tmp / 'out' / 'font.bin').exists()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

if __name__ == '__main__':
    test_inline_layered(); print('ok')
