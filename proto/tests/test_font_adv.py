#!/usr/bin/env python3
"""font.bin advances: each glyph's rounded advance (RFN1) + ADVF fraction (1/128 px) = the font's exact advance, so the
player's pen does not drift (rounded advances left "com e" gaps); ADVF comes after the atlas / EMJ1 / IMG1 blocks.
`python3 -I proto/tests/test_font_adv.py`"""
import pathlib, struct, subprocess, sys, tempfile, shutil, zlib
HERE = pathlib.Path(__file__).resolve().parent.parent

GAME = '''
label start:
    "Then come, come! Shake Alleyman's hand."
    return
'''

def test_font_adv():
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        g = tmp / 'game'; g.mkdir(); (g / 'script.rpy').write_text(GAME)
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr[-2000:]
        d = (tmp / 'out' / 'font.bin').read_bytes()
        assert d[:4] == b'RFN1'
        W, H, nf = struct.unpack_from('<HHH', d, 4); p = 10; advs = []
        for _ in range(nf):
            size, lineh, asc, n = struct.unpack_from('<HHHH', d, p); p += 8
            for _ in range(n):
                cp, x, y, w, h, xo, yo, adv = struct.unpack_from('<IHHBBbbB', d, p); p += 13; advs.append((size, chr(cp), adv))
        zl, = struct.unpack_from('<I', d, p); p += 4 + zl
        i = d.find(b'ADVF', p); assert i >= 0, 'no ADVF section'
        n, = struct.unpack_from('<I', d, i + 4); assert n == len(advs), (n, len(advs))
        fr = struct.unpack_from('<%db' % n, d, i + 8)
        from PIL import ImageFont
        fb = next(q for q in (HERE / 'DejaVuSans.ttf', pathlib.Path('/usr/share/fonts/TTF/DejaVuSans.ttf')) if q.exists())
        checked = 0
        for (size, ch, adv), f in zip(advs, fr):
            if ch != 'm': continue
            exact = ImageFont.truetype(str(fb), size).getlength(ch)
            assert abs(adv + f / 128 - exact) <= 1 / 128 + 1e-6, (size, adv, f, exact); checked += 1
        assert checked, 'no m glyph'
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

if __name__ == '__main__':
    test_font_adv(); print('ok')
