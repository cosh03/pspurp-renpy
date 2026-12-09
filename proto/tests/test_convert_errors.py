"""A statement the converter trips on (an exception inside its compiler) is reported as unsupported and skipped; the
rest of the game still converts (before: one bad line stopped the whole conversion). CONVERT_STRICT=1 re-raises."""
import json, os, pathlib, subprocess, sys, tempfile, shutil
HERE = pathlib.Path(__file__).resolve().parent.parent
GAME = '''label start:
    "one"
    show eileen:
        xzoom .
    if True:
        show eileen:
            xzoom .
        "two"
    "three"
    return
'''

def conv(strict=False):
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        g = tmp / 'game'; g.mkdir(); (g / 'script.rpy').write_text(GAME)
        env = dict(os.environ, DUMP_CODE='1'); env.pop('CONVERT_STRICT', None)
        if strict: env['CONVERT_STRICT'] = '1'
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')],
                           env=env, capture_output=True, text=True)
        txt = (tmp / 'out' / 'code.json').read_text() if r.returncode == 0 else ''
        return r, txt
    finally: shutil.rmtree(tmp)

def test_bad_statement_skipped():
    r, code = conv()
    assert r.returncode == 0, r.stderr[-2000:]
    assert '2  converter error: ValueError' in r.stdout, r.stdout[-2000:]
    assert all(s in code for s in ('one', 'two', 'three'))

def test_strict_raises():
    r, _ = conv(strict=True)
    assert r.returncode != 0 and 'ValueError' in r.stderr

if __name__ == '__main__':
    test_bad_statement_skipped(); test_strict_raises(); print('ok')
