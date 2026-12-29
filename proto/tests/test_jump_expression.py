"""`jump expression x` with a value from elsewhere: the candidate labels are those the game spells as a quoted
string. They are now found with one scan of the source (cached) instead of one regex scan per label per statement
(one game: conversion over 1 h). `python3 -I proto/tests/test_jump_expression.py`"""
import sys, pathlib, time
HERE = pathlib.Path(__file__).resolve().parent.parent

def setup(labels, src):
    sys.path.insert(0, str(HERE))
    import convert as cv
    cv.G = cv.Game(); cv.LOG.clear()
    cv.G.labels = {n: None for n in labels}; cv.G.all_src = src
    seen = []
    cv.target = lambda name: seen.append(name)
    cv.compile_expr = lambda e: 0
    return cv, seen

def test_candidates():
    cv, seen = setup(['day1', 'it.em', 'mix', 'unused', 'day'], '$ nxt = "day1"\n$ nxt = \'it.em\'\n$ y = "mix\'\njump day\n')
    assert cv.label_switch('jump', 'jump expression nxt')
    assert seen == ['day1', 'it.em', 'mix'], seen          # quoted (either quote) only; `jump day` is not a string
    cv.G.all_src = '$ nxt = "unused"'                       # a new source: the cache is rebuilt
    seen.clear(); assert cv.label_switch('jump', 'jump expression nxt') and seen == ['unused'], seen

def test_speed():
    n = 4000
    cv, seen = setup(['day%d' % i for i in range(n)], '\n'.join('$ nxt = "day%d"' % i for i in range(0, n, 2)))
    t = time.time()
    for _ in range(200): assert not cv.label_switch('jump', 'jump expression nxt')   # > 96 candidates: not compiled
    assert time.time() - t < 5, time.time() - t

if __name__ == '__main__':
    test_candidates(); test_speed(); print('ok')
