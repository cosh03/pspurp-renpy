#!/usr/bin/env python3
"""CDS sandbox (cds.py) escape / DoS checks: each snippet runs in a child process (2 GB address-space cap,
10 s wall) through Sandbox.exec_src; it must finish fast and must not reach anything outside the sandbox.
`python3 -I proto/tests/test_cds_sandbox.py`"""
import json, os, pathlib, subprocess, sys, time
HERE = pathlib.Path(__file__).resolve().parent.parent

CHILD = r'''
import sys, json, time
try:
    import resource
    resource.setrlimit(resource.RLIMIT_AS, (2 << 30, 2 << 30))
except ImportError: pass                 # Windows
sys.path.insert(0, sys.argv[1])
import cds
files = {'lib.py': b'X = 1\n', 'slow.py': b'Y = 2\n'}
sb = cds.Sandbox(lambda p: files.get(p), lambda: list(files))
env = dict(sb.env); t = time.time()
sb.exec_src(sys.stdin.read(), env, 'test')
print(json.dumps({'pwned': 'pwned' in env, 'ok': env.get('ok'), 'secs': round(time.time() - t, 2),
                  'errors': dict(sb.errors)}))
'''

# snippets that must NOT set `pwned` (escape) and must end quickly (DoS)
ATTACKS = {
    'dunder attr': "pwned = ().__class__.__bases__[0].__subclasses__()",
    'getattr': "pwned = getattr((), '__class__')",
    'type': "pwned = type(())",
    'vars': "pwned = vars()",
    'globals': "pwned = globals()",
    'builtins name': "pwned = __builtins__",
    'import os real': "import subprocess\npwned = subprocess",
    'import importlib': "import importlib\npwned = importlib",
    'from os import system': "from os import system\npwned = system",
    'os.system attr': "import os\npwned = os.system",
    'open write': "pwned = open('x.txt', 'w')",
    'open outside': "pwned = open('/etc/passwd').read()",
    'open dotdot': "pwned = open('game/../../../etc/passwd').read()",
    'eval code': "pwned = eval('__import__(\"os\")')",
    'exec': "exec('pwned = 1')",
    'compile': "pwned = compile('1', 'x', 'eval')",
    'format attr': "pwned = '{0.__class__}'.format(1)",
    'str.format attr': "pwned = str.format('{0.__class__.__mro__}', 1)",
    'format_map attr': "pwned = '{a.__class__}'.format_map({'a': 1})",
    'format ref': "f = 'x'.format\npwned = f",
    'fstring dunder': "pwned = f'{().__class__}'",
    'gen frame': "g = (i for i in [1])\npwned = g.gi_frame",
    'func globals': "def f(): pass\npwned = f.__globals__",
    'exc traceback': "try:\n    1/0\nexcept Exception as e:\n    pwned = e.__traceback__",
    'class def': "class A: pass\npwned = A",
    'decorator': "@len\ndef f(): pass\npwned = f",
    'lambda dunder arg': "pwned = (lambda __x: __x)(1)",
    'mro attr': "pwned = int.mro",
    'renpy internals': "pwned = renpy._register.__self__",
    # DoS: CPU or memory in one C call (the 2 s alarm can't interrupt these)
    'big pow': "pwned = 10 ** 10 ** 9",
    'big pow aug': "x = 10\nx **= 10 ** 9\nif x != 10: pwned = x",
    'big shift': "pwned = 1 << (1 << 40)",
    'big str mul': "pwned = 'a' * (1 << 33)",
    'big list mul': "pwned = [0] * (1 << 32)",
    'big list mul rev': "pwned = (1 << 32) * [0]",
    'big aug mul': "s = 'a'\ns *= 1 << 33\nif s != 'a': pwned = s",
    'list range': "pwned = list(range(1 << 32))",
    'sorted range': "pwned = sorted(range(1 << 32))",
    'ljust': "pwned = ''.ljust(1 << 33)",
    'zfill': "pwned = '1'.zfill(1 << 33)",
    'pct width': "pwned = '%999999999999d' % 1",
    'pct star width': "pwned = '%*d' % (1 << 33, 1)",
    'format width': "pwned = '{:999999999999}'.format(1)",
    'format nested width': "pwned = '{:{w}}'.format(1, w=1 << 33)",
    'fstring width': "pwned = f'{1:999999999999}'",
    'fstring var width': "w = 1 << 33\npwned = f'{1:{w}}'",
    'busy loop': "while True:\n    pass",
    'bare except loop': "while True:\n    try:\n        while True: pass\n    except:\n        pass",
    'finally loop': "try:\n    while True: pass\nfinally:\n    while True: pass",
    'recursion': "def f(): return f()\npwned = f()",
    'loop after import': "def f():\n    import slow\n    while True: pass\nf()",
    'regex backtrack': "import re\npwned = re.match('(a+)+$', 'a' * 40 + 'b')",
}
# snippets ordinary games use: must still work (ok = expected)
GOOD = {
    'format plain': ("ok = '{0} {x:>5}'.format(1, x='a')", '1     a'),
    'fstring': ("v = 3\nok = f'{v:03d}'", '003'),
    'pct': ("ok = '%5.2f|%s' % (1.5, 'x')", ' 1.50|x'),
    'pow': ("ok = 2 ** 10 + 3 ** 2", 1033),
    'mul': ("ok = len('ab' * 3 + 'x' * 100) + len([0] * 50)", 156),
    'shift': ("ok = 1 << 20", 1 << 20),
    'range loop': ("t = 0\nfor i in range(100000): t += i\nok = t", 4999950000),
    'list range': ("ok = len(list(range(1000)))", 1000),
    'ljust': ("ok = 'ab'.ljust(4, '.')", 'ab..'),
    'import game module': ("import lib\nok = lib.X", 1),
    'except': ("try:\n    1/0\nexcept:\n    ok = 'caught'", 'caught'),
    'math': ("import math\nok = math.floor(2.5)", 2),
}

def run(src):
    t = time.time()
    p = subprocess.run([sys.executable, '-I', '-c', CHILD, str(HERE)], input=src, capture_output=True, text=True, timeout=15)
    try: return json.loads(p.stdout.strip().splitlines()[-1])
    except Exception: return {'crash': (p.stderr or p.stdout)[-300:], 'secs': round(time.time() - t, 2)}

def main():
    bad = 0
    for name, src in ATTACKS.items():
        try: r = run(src)
        except subprocess.TimeoutExpired: r = {'timeout': True}
        fail = r.get('pwned') or r.get('timeout') or 'crash' in r or r.get('secs', 0) > 6 or 'MemoryError' in r.get('errors', {})
        bad += bool(fail); print('FAIL' if fail else 'ok  ', 'attack', name, '' if not fail else r)
    for name, (src, want) in GOOD.items():
        try: r = run(src)
        except subprocess.TimeoutExpired: r = {'timeout': True}
        fail = r.get('ok') != want
        bad += fail; print('FAIL' if fail else 'ok  ', 'good  ', name, '' if not fail else r)
    print('FAILED %d' % bad if bad else 'all passed'); return 1 if bad else 0

if __name__ == '__main__': sys.exit(main())
