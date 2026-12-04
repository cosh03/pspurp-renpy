#!/usr/bin/env python3
"""Round 2 of path A (docs/PYTHON.md): run-time strings (str/int, +, %, .format, f-strings, string methods),
comprehensions and list builtins, a speaker class whose __call__ says (OP_SCALL), call label(args), renpy.run,
screen `input value FieldInputValue(...)`. Converts a synthetic game (DUMP_CODE=1) and runs it in tools/vmsim.py.
`python3 -I proto/tests/test_round2.py`"""
import json, os, pathlib, shutil, subprocess, sys, tempfile
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE / 'tools'))
os.environ['SIM_THROUGH'] = '1'
import vmsim

SCRIPT = r"""
define e = Character("Eve")
init python:
    class Speaker(object):
        def __init__(self, name):
            self.name = name
            self.lines = 0
        def __call__(self, text, loud=False):
            self.lines += 1
            if loud:
                text = text.upper()
            renpy.say(e, self.name + ": " + text)

    class Account(object):
        def __init__(self):
            self.username = "guest"

    def greet(who):
        return "Hello, {}! You have {:03d} points ({:.1f}%).".format(who, 7, 12.345)

    def check(name):
        if name.lower() in ("admin", "root"):
            return False
        return True

default acc = Account()
default s = Speaker("Ana")
default names = ["bo", "al", "cy"]
default scores = {"bo": 3, "al": 5, "cy": 1}

screen account():
    default name_input = FieldInputValue(acc, "username", default=False)
    default editing = None
    vbox:
        button:
            if editing == "u":
                input value name_input length 12 allow "abcdefghijklmnopqrstuvwxyz_"
            else:
                text str(acc.username)
            action [name_input.Toggle(), ToggleScreenVariable("editing", "u", None)]
        textbutton "OK" action Return(acc.username)
        textbutton "Go":
            if acc.username:
                action Return(1)
            else:
                action NullAction()

label start:
    $ a = "x" + str(5) + "y"
    $ b = "%s has %d" % ("bo", 3)
    $ c = greet("Rin")
    $ who = "Ann"
    $ d = f"{who} is {len(who)} letters, {3.5:.2f}"
    $ u = "  MiXed Case ".strip().lower()
    $ parts = "a,b,c".split(",")
    $ joined = "-".join(parts)
    $ n = int("42") + 1
    $ cap = "word".capitalize() + "/" + "ab cd".title()
    $ rep = "aaa".replace("a", "b", 2)
    $ first = "hello"[0] + "hello"[1:3]
    $ ok1 = check("Admin")
    $ ok2 = check("eve")
    $ sq = [x * x for x in range(5) if x % 2 == 0]
    $ up = [nm.upper() for nm in names]
    $ best = sorted(names)
    $ hi = [k for k, v in scores.items() if v >= 3]
    $ inv = {v: k for k, v in scores.items()}
    $ found = next((nm for nm in names if nm.startswith("c")), None)
    $ anyhi = any(v > 4 for v in scores.values())
    $ total = sum([v for v in scores.values()])
    $ s("hi there")
    $ s("quiet", loud=True)
    call add_up(2, q=5)
    $ acc.username = "Zed"
    $ renpy.run(SetVariable("flag", 1))
    $ shown = str(acc.username) + "!"
    call screen account
    return

label add_up(p, q=1):
    $ added = p + q
    return
"""

def main():
    from PIL import Image
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        g = tmp / 'game'; g.mkdir()
        (g / 'script.rpy').write_text(SCRIPT)
        Image.new('RGBA', (100, 150), (255, 255, 255, 255)).save(g / 'card.png')
        env = dict(os.environ, DUMP_CODE='1')
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')], env=env, capture_output=True, text=True)
        assert r.returncode == 0, r.stderr[-3000:]
        rep = (tmp / 'out' / 'report.txt').read_text()
        bad = [l for l in rep.splitlines() if 'python' in l or 'expression' in l or 'default value' in l or 'unknown character' in l]
        assert not bad, '\n'.join(bad)
        d = json.load(open(tmp / 'out' / 'code.json'))
        vn = {v: i for i, v in enumerate(d['vars'])}
        V = {}
        for i, x in enumerate(d['init']):
            V[i] = (list(x[1]) if x[0] == 'L' else dict(zip(x[1][::2], x[1][1::2])) if x[0] == 'D' else vmsim.unbits(x[1]) if x[0] == 'f' else x[1])
        vm = vmsim.VM(d, V); vm.init_vars()
        start = labels(tmp)['start']
        pc, n, why = vmsim.run(d, start, 20000, V, vm=vm)
        if os.environ.get("DBG"): print(pc, n, why); print({d["vars"][k]: v for k, v in V.items()})
        val = lambda k: V.get(vn[k])
        assert val('a') == 'x5y' and val('b') == 'bo has 3', (val('a'), val('b'))
        assert val('c') == 'Hello, Rin! You have 007 points (12.3%).', val('c')
        assert val('d') == 'Ann is 3 letters, 3.50', val('d')
        assert val('u') == 'mixed case' and val('parts') == ['a', 'b', 'c'] and val('joined') == 'a-b-c', (val('u'), val('joined'))
        assert val('n') == 43 and val('cap') == 'Word/Ab Cd' and val('rep') == 'bba' and val('first') == 'hel', (val('n'), val('cap'), val('rep'), val('first'))
        assert (val('ok1'), val('ok2')) == (0, 1), (val('ok1'), val('ok2'))
        assert val('sq') == [0, 4, 16] and val('up') == ['BO', 'AL', 'CY'] and val('best') == ['al', 'bo', 'cy'], (val('sq'), val('up'), val('best'))
        assert val('hi') == ['bo', 'al'] and val('inv') == {3: 'bo', 5: 'al', 1: 'cy'} and val('found') == 'cy', (val('hi'), val('inv'), val('found'))
        assert val('anyhi') == 1 and val('total') == 9, (val('anyhi'), val('total'))
        assert val('s').d['lines'] == 2, val('s')
        said = [t for _, t in getattr(vm, 'said', [])]
        assert said == ['Ana: hi there', 'Ana: QUIET'], said
        assert val('added') == 7 and getattr(vm, 'runact', None) and val('shown') == 'Zed!', (val('added'), val('shown'))
        code = d['code']
        assert 29 in code, 'no SCALL'
        rep_s = [l for l in rep.splitlines() if l.startswith((' ', 'screens:')) and ('screen' in l.lower() or 'input' in l.lower() or 'action' in l.lower())]
        assert any('screens: 1 compiled' in l for l in rep_s) and len(rep_s) == 1, rep_s
        assert 'If(' not in rep and rep.count('account') >= 1, rep
        print('ok: run-time strings, format/f-strings/%, string methods, comprehensions, interactive __call__, call label(args), input screen')
        return
        assert isinstance(rr, vmsim.Obj) and rr.d['name'] == 'Rin', rr
        assert rr.d['favor'] == 2 and vv.d['favor'] == 5 and val('got') == 5, (rr.d, vv.d)
        assert val('n_party') == 2 and val('both') == 7, (val('n_party'), val('both'))
        assert (val('isr'), val('isp'), val('has'), val('g')) == (1, 0, 1, 7)
        assert val('tag') == 'shy' and val('first') == 'Rin' and val('found') == 3, (val('tag'), val('first'), val('found'))
        assert val('nkeys') == 3 and val('gold') == 6 and val('total') == 5, (val('nkeys'), val('gold'), val('total'))
        assert val('last') == 'Vex' and val('sl') == ['Rin'] and val('met') == 1, (val('last'), val('sl'), val('met'))
        assert val('kind_first') == 'kind' and val('idx') == 1 and val('cnt') == 2, (val('kind_first'), val('idx'), val('cnt'))
        assert val('liked') == 0 and val('choice') == 'a' and val('cond') == 1, (val('liked'), val('choice'), val('cond'))
        assert len(val('everyone')) == 2 and val('everyone')[1] is vv, val('everyone')
        assert val('t').d['mood'] == 3, val('t')
        assert vm.log == [2], vm.log
        assert why == 'return', why
        print('ok: classes, inheritance, super, Character subclass, properties, lists/dicts of objects, methods, functions')
    finally:
        if not os.environ.get('KEEP'): shutil.rmtree(tmp)
        else: print(tmp)

def labels(tmp):
    out = {}
    for ln in (tmp / 'out' / 'code.txt').read_text().splitlines():
        p = ln.split(None, 2)
        if len(p) == 3 and p[2].startswith('label '): out[p[2][6:].rstrip(':').strip()] = int(p[0])
    return out

if __name__ == '__main__':
    main()
