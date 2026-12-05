#!/usr/bin/env python3
"""Saves that survive a rebuild: the LFP1 label fingerprints in script.bin (see convert.py label_fingerprints and the
player's RVS4 saves). Build A and build B differ in one label ('start' gets a new line), add a variable and an early
string (every string id shifts) and rename 'finale'. Expect: 'middle' keeps its fingerprint, 'start' changes, a
reconversion of the same source is identical, LFP1 is the last section.
`python3 -I proto/tests/test_saves.py`"""
import os, pathlib, re, shutil, struct, subprocess, sys, tempfile
HERE = pathlib.Path(__file__).resolve().parent.parent

SCRIPT = '''define e = Character("Eve")
default route = "none"
default score = 0
default seen = []
image bg room = Solid("#204060")
image bg hall = Solid("#406020")

label start:
    scene bg room
    e "Start. Press on."
    $ route = "razor"
    call middle
    e "Back from middle. route=[route]"
    jump finale

label middle:
    scene bg hall
    e "Middle one."
    menu:
        "Left":
            $ score += 1
        "Right":
            $ score += 2
    e "Middle two."
    return

label finale:
    e "Finale."
    return
'''

def build(tmp, name, src):
    g = tmp / name / 'game'; g.mkdir(parents=True)
    (g / 'script.rpy').write_text(src)
    env = dict(os.environ, DUMP_CODE='1')
    r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp / name), str(tmp / name / 'out')], env=env, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-2000:]
    b = (tmp / name / 'out' / 'script.bin').read_bytes()
    i = b.rfind(b'LFP1'); n = struct.unpack_from('<I', b, i + 4)[0]
    j = i + 8 + 4 * n
    assert j == len(b) or b[j:j + 4] in (b'BOOT', b'CSCR', b'NVLS', b'OVLF'), 'LFP1 must be the last section older players read (only kc-engine sections after it)'
    fps = struct.unpack_from(f'<{n}I', b, i + 8)
    names = re.findall(r'^\s*\d+ \S+ label ([\w.]+):', (tmp / name / 'out' / 'code.txt').read_text(), re.M)
    assert len(names) == n, (names, n)
    assert all(fps), 'fingerprint 0 is reserved for "unknown"'
    return dict(zip(names, fps))

def main():
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        a = build(tmp, 'a', SCRIPT)
        a2 = build(tmp, 'a2', SCRIPT)
        assert a == a2, 'same source -> same fingerprints'
        src_b = SCRIPT.replace('default score = 0\n', 'default score = 0\ndefault newvar = 1\ndefine zz = "A brand new early string"\n')
        src_b = src_b.replace('    e "Start. Press on."\n', '    e "A new line in build B."\n    e "Start. Press on."\n')
        src_b = src_b.replace('jump finale', 'jump ending').replace('label finale:', 'label ending:')
        b = build(tmp, 'b', src_b)
        assert a['middle'] == b['middle'], 'an unchanged label keeps its fingerprint when other labels / strings change'
        assert a['start'] != b['start'], 'a changed label gets a new fingerprint'
        src_c = SCRIPT.replace('            $ score += 2\n', '            $ score += 3\n')     # a nested line changed
        c = build(tmp, 'c', src_c)
        assert c['middle'] != a['middle'], 'a change inside a nested block changes the label'
        assert c['start'] == a['start']
    finally:
        shutil.rmtree(tmp)
    print('ok: label fingerprints (LFP1) stable across unrelated changes, changed for edited labels')

if __name__ == '__main__':
    main()
