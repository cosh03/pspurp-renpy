#!/usr/bin/env python3
"""Classes and objects (path A, docs/PYTHON.md "Classes and objects"): a synthetic game with game classes (inheritance,
super(), a Character subclass, class attributes, a property), objects in default/define variables, lists and dicts
of objects, list/dict methods, slices, isinstance/hasattr/getattr, methods called from the script and from
conditions, game functions with return values. Converts it (DUMP_CODE=1) and runs the compiled code in
tools/vmsim.py (the player's object model in Python). `python3 -I proto/tests/test_classes.py`"""
import json, os, pathlib, shutil, subprocess, sys, tempfile
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE / 'tools'))
os.environ['SIM_THROUGH'] = '1'
import vmsim

SCRIPT = r'''
init python:
    class Person(object):
        count = 0
        def __init__(self, name, favor=0, tags=None):
            self.name = name
            self.favor = favor
            self.tags = tags or []
            self.log = {}
            Person.count += 1
            store.everyone.append(self)
        def change_favor(self, n):
            self.favor += n
            if self.favor > 10:
                self.favor = 10
            return self.favor
        def best_tag(self):
            if len(self.tags) == 0:
                return "none"
            return self.tags[0]
        @property
        def liked(self):
            return self.favor >= 3

    class Rival(Person):
        def __init__(self, name, grudge):
            super(Rival, self).__init__(name, favor=-1)
            self.grudge = grudge
        def change_favor(self, n):
            Person.change_favor(self, n * 2)
            return self.favor

    class Talker(ADVCharacter):
        def __init__(self, name, **kwargs):
            ADVCharacter.__init__(self, name, **kwargs)
            self.mood = 1

    def total_favor(people):
        t = 0
        for p in people:
            t += p.favor
        return t

    def find(name):
        for p in everyone:
            if p.name == name:
                return p
        return None

define t = Talker("Tia", color="#ff0000")
default everyone = []
default r = Person("Rin", tags=["shy", "kind"])
default v = Rival("Vex", 3)
default party = [r]
default inv = {"keys": [1, 2], "gold": 5}

label start:
    $ r.change_favor(2)
    $ got = v.change_favor(3)
    $ party.append(v)
    $ n_party = len(party)
    $ both = total_favor(party)
    $ isr = isinstance(v, Person)
    $ isp = isinstance(r, Rival)
    $ has = hasattr(r, "favor")
    $ g = getattr(r, "missing", 7)
    $ tag = r.best_tag()
    $ first = party[0].name
    $ found = find("Vex").grudge
    $ inv["keys"].append(3)
    $ nkeys = len(inv["keys"])
    $ gold = inv.get("gold", 0) + inv.get("silver", 1)
    $ ks = sorted_keys = list(inv.keys())
    python:
        total = 0
        for k, x in inv.items():
            if k == "gold":
                total += x
        names = []
        for i, p in enumerate(party):
            names.append(p.name)
        last = names.pop()
        sl = names[0:1]
        r.log["met"] = True
        met = r.log.get("met", False)
        r.tags.remove("shy")
        kind_first = r.tags[0]
        idx = party.index(v)
        cnt = Person.count
        liked = r.liked
        choice = "a" if r.favor > 1 else "b"
        t.mood += 2
    if r.favor > 1 and v in party:
        $ cond = 1
    else:
        $ cond = 0
    $ print(r.favor)
    t "I am [t.mood] / [r.name] has [r.favor]."
    return
'''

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
        val = lambda k: V.get(vn[k])
        rr, vv = val('r'), val('v')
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
