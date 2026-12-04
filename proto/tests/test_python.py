#!/usr/bin/env python3
"""Python-subset test (pycompile.py): a synthetic game with python blocks (while/for/if/break, item and tuple
assignment, random on lists, floats), a game function, an Action class used by a screen button, defines used as
variables. Converts it with DUMP_CODE=1 and runs the compiled code in tools/vmsim.py.
`python3 -I proto/tests/test_python.py`"""
import json, os, pathlib, subprocess, sys, tempfile
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE / 'tools'))
os.environ['SIM_THROUGH'] = '1'
import vmsim

SCRIPT = r'''
define e = Character("Eve")
define answers = [0, 0, 0, 0]
define words = [_("CAT"), _("DOG"), _("OWL")]
define speed = 0.5
default score = 0

init python:
    def bump(n):
        global score
        if n > 2:
            score += n
        else:
            score += 1

    class Pick(Action):
        def __init__(self, i, right):
            self.i = i
            self.right = right
        def __call__(self):
            global picked
            picked = self.i
            if self.i == self.right:
                renpy.jump("right")
            renpy.jump("wrong")

screen cards():
    key "K_SPACE" action NullAction()
    imagebutton:
        idle "card.png"
        action Pick(1, right_one)
    imagebutton:
        idle "card.png"
        action Pick(2, right_one)

label start:
    python:
        for x in range(0, 4):
            answers[x] = x * 2
        n = 0
        while True:
            n += 1
            if n == 5:
                break
        a, b = 3, 4
        tot = 0
        for w in words:
            tot += 1
        answers[1] += 10
        right_one = 2
        half = speed / 2
        bigger = max(a, b)
    $ bump(5)
    $ bump(1)
    e "[answers[1]] [n] [half]"
    call screen cards
    return

label right:
    $ result = "right"
    return

label wrong:
    $ result = "wrong"
    return
'''

def main():
    from PIL import Image
    tmp = pathlib.Path(tempfile.mkdtemp())
    g = tmp / 'game'; g.mkdir()
    (g / 'script.rpy').write_text(SCRIPT)
    Image.new('RGBA', (100, 150), (255, 255, 255, 255)).save(g / 'card.png')
    env = dict(os.environ, DUMP_CODE='1')
    r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')], env=env, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-2000:]
    d = json.load(open(tmp / 'out' / 'code.json'))
    vn = {v: i for i, v in enumerate(d['vars'])}
    V = {i: (list(x[1]) if x[0] in 'LD' else vmsim.unbits(x[1]) if x[0] == 'f' else x[1]) for i, x in enumerate(d['init'])}
    rep = (tmp / 'out' / 'report.txt').read_text()
    assert 'python block line' not in rep and 'python while' not in rep, rep[:2000]
    # run from the start label to the call screen
    pc, n, why = vmsim.run(d, d.get('start', 0) or labels(tmp)['start'], 5000, V)
    val = lambda k: V.get(vn[k])
    assert val('answers') == [0, 12, 4, 6], val('answers')
    assert val('n') == 5 and val('a') == 3 and val('b') == 4 and val('tot') == 3, (val('n'), val('a'), val('b'), val('tot'))
    assert val('score') == 6, val('score')
    assert abs(val('half') - 0.25) < 1e-6 and val('bigger') == 4, (val('half'), val('bigger'))
    assert why.startswith('interaction op 64'), why          # call screen cards
    # the Action subroutines: button 2 is the right one
    code = d['code']
    subs = [i + 2 for i in range(len(code) - 1) if code[i] == 10 and code[i + 1] > i + 2 and code[code[i + 1] - 1] == 23]
    assert len(subs) == 2, subs
    got = []
    for s in subs:
        V2 = dict(V); vmsim.run(d, s, 500, V2); got.append(V2.get(vn['result']))
    assert sorted(got) == ['right', 'wrong'], got
    import shutil; shutil.rmtree(tmp)
    print('ok: python blocks, game function, Action subroutines, floats, defines')

def labels(tmp):
    out = {}
    for ln in (tmp / 'out' / 'code.txt').read_text().splitlines():
        p = ln.split(None, 2)
        if len(p) == 3 and p[2].startswith('label '): out[p[2][6:].rstrip(':').strip()] = int(p[0])
    return out

if __name__ == '__main__':
    main()
