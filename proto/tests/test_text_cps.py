#!/usr/bin/env python3
"""Text speed (owner decision #29): the converter starts preferences.text_cps at the game's own default (default /
init-time preferences.text_cps, else config.default_text_cps, else 0 = instant); game assignments
(preferences.text_cps / _preferences.text_cps) are compiled. `python3 -I proto/tests/test_text_cps.py`"""
import json, os, pathlib, subprocess, sys, tempfile, shutil
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE / 'tools'))
os.environ['SIM_THROUGH'] = '1'
import vmsim

BODY = '''
label start:
    $ x = preferences.text_cps
    $ preferences.text_cps = 20
    $ y = _preferences.text_cps
    $ _preferences.text_cps = 7
    $ z = 1
    return
'''

def conv(head):
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        g = tmp / 'game'; g.mkdir(); (g / 'script.rpy').write_text(head + BODY)
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')],
                           env=dict(os.environ, DUMP_CODE='1'), capture_output=True, text=True)
        assert r.returncode == 0, r.stderr[-2000:]
        d = json.load(open(tmp / 'out' / 'code.json'))
        vn = {v: i for i, v in enumerate(d['vars'])}
        V = {i: x[1] for i, x in enumerate(d['init'])}
        start = V[vn['preferences.text_cps']]
        start_pc = next(int(p[0]) for p in (ln.split(None, 2) for ln in (tmp / 'out' / 'code.txt').read_text().splitlines())
                        if len(p) == 3 and p[2].startswith('label start'))
        vmsim.run(d, start_pc, 500, V)
        return start, {k: V.get(vn[k]) for k in ('x', 'y', 'z', 'preferences.text_cps')}
    finally: shutil.rmtree(tmp)

def main():
    s, v = conv('')
    assert s == 0 and v == {'x': 0, 'y': 20, 'z': 1, 'preferences.text_cps': 7}, (s, v)
    s, v = conv('define config.default_text_cps = 40\n')
    assert s == 40 and v['x'] == 40, (s, v)
    s, v = conv('init python:\n    config.default_text_cps = 25\n')
    assert s == 25, s
    s, v = conv('define config.default_text_cps = 25\ndefault preferences.text_cps = 50\n')
    assert s == 50 and v['x'] == 50 and v['preferences.text_cps'] == 7, (s, v)
    print('ok: text speed defaults + game assignments')

if __name__ == '__main__':
    main()
