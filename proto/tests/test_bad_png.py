"""PNG pictures PIL refuses: one whose only fault is a bad CRC in an ancillary chunk (editor metadata; libpng/Ren'Py
only warn) loads without that chunk and is reported; a truncated or garbage one becomes transparent and is reported
('image file unreadable'); the conversion goes on (before: one such file stopped it, The Devil's in the Details).
`python3 -I proto/tests/test_bad_png.py`"""
import os, pathlib, subprocess, sys, tempfile, shutil, struct, zlib, io
from PIL import Image
HERE = pathlib.Path(__file__).resolve().parent.parent

def png(size=(8, 4)):
    b = io.BytesIO(); Image.new('RGBA', size, (255, 0, 0, 255)).save(b, 'PNG'); return b.getvalue()

def png_bad_crc():
    d = png(); chunk = b'iCCP' + b'icc\x00\x00' + zlib.compress(b'x' * 64)
    bad = struct.pack('>I', len(chunk) - 4) + chunk + struct.pack('>I', (zlib.crc32(chunk) + 1) & 0xffffffff)
    return d[:33] + bad + d[33:]          # after IHDR (8 + 25 bytes)

def test_bad_png():
    sys.path.insert(0, str(HERE)); import convert as cv
    fixed, drop = cv.png_drop_bad_chunks(png_bad_crc())
    assert drop == ['iCCP'] and fixed == png(), drop
    assert cv.png_drop_bad_chunks(png()) == (png(), [])
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        g = tmp / 'game'; g.mkdir()
        (g / 'crc.png').write_bytes(png_bad_crc()); (g / 'junk.png').write_bytes(b'\x89PNG\r\n\x1a\n' + b'\x00' * 40)
        (g / 'cut.png').write_bytes(png((64, 64))[:-30])
        (g / 'script.rpy').write_text('image a = "crc.png"\nimage b = "junk.png"\nimage c = "cut.png"\n'
                                      'label start:\n    show a\n    show b\n    show c\n    "hi"\n    return\n')
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')], capture_output=True, text=True,
                           env=dict(os.environ, RENPY_ASSET_CACHE=str(tmp / 'ac')))
        assert r.returncode == 0, r.stderr[-2000:]
        lines = r.stdout.splitlines()
        un = [l for l in lines if 'image file unreadable' in l]
        assert un, r.stdout[-2000:]
        assert any('PNG chunk with a bad checksum dropped' in l for l in lines), r.stdout[-2000:]
        assert '2  image file unreadable' in r.stdout, r.stdout[-2000:]       # junk.png + cut.png (truncated)
        assert (tmp / 'out' / 'data.pak').exists()
    finally: shutil.rmtree(tmp)

if __name__ == '__main__':
    test_bad_png(); print('ok')
