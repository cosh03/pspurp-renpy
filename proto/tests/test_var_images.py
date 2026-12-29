"""Image names with [var] parts: a variable that starts empty also names the picture without that part
("devon_face_neutral[persistent.legacy_version]" = "devon_face_neutral" while it is "": one game' faces were
missing); past 64 candidates the picture the start values name is shown (a character creator's default look,
before: nothing). `python3 -I proto/tests/test_var_images.py`"""
import sys, pathlib
HERE = pathlib.Path(__file__).resolve().parent.parent

def setup():
    sys.path.insert(0, str(HERE))
    import convert as cv, initimg as IMG
    IMG.cv = cv; cv.PY.cv = cv
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear()
    cv.disp_file = lambda d, depth=0: ('file', __import__('ast').literal_eval(d))
    cv.G.vars['persistent.legacy_version'] = '""'
    cv.G.vars['hair'] = '"h3"'; cv.G.vars['col'] = '"c0"'; cv.G.vars['mood'] = 'None'
    for n in ('devon_face_neutral', 'devon_face_neutral-legacy', 'devon_face_smile'): cv.G.images[tuple(n.split())] = '"%s.png"' % n
    for h in range(10):
        for c in range(8): cv.G.images[('hair_h%d_c%d' % (h, c),)] = '"hair_h%d_c%d.png"' % (h, c)
    return cv, IMG

def rows(cv, f):
    assert f and f[0] == 'cswitch', f
    return [cv.G.files[fid]['src'] for _e, fid in cv.G.cswitches[f[1]]]

def test_var_images():
    cv, IMG = setup()
    r = rows(cv, IMG.pattern_images('devon_face_neutral[persistent.legacy_version]', 0))
    assert sorted(r) == ["devon_face_neutral", "devon_face_neutral-legacy"], r
    r = rows(cv, IMG.pattern_images('hair_[hair]_[col]', 0))          # 80 candidates: the start values' picture
    assert r == ["hair_h3_c0"], r
    assert cv.LOG['image name with [var] (80 candidates, start values only)'] == 1
    assert IMG.pattern_images('hair_[mood]_[col]', 0) is None          # no usable start value: still nothing

def test_int_var():
    """`default bun = 3` + images bun_1..bun_5: the switch compares numbers (Ren'Py substitutes str(3) = "3"); before,
    bun == '3' never held at run time (the player's == is false for an int and a string)"""
    cv, IMG = setup()
    cv.G.vars['bun'] = '3'; cv.G.vars['lit'] = 'True'
    for i in range(1, 6): cv.G.images[('bun_%d' % i,)] = '"bun_%d.png"' % i
    cv.G.images[('bun_x',)] = '"bun_x.png"'
    for b in ('True', 'False'): cv.G.images[('lamp_' + b,)] = '"lamp_%s.png"' % b
    f = IMG.pattern_images('bun_[bun]', 0)
    conds = []
    for e, fid in cv.G.cswitches[f[1]]:
        conds.append(cv.G.files[fid]['src'])
    assert sorted(conds) == ['bun_%d' % i for i in range(1, 6)], conds      # bun_x: not a number, never shown
    f = IMG.pattern_images('lamp_[lit]', 0)
    assert sorted(rows(cv, f)) == ['lamp_False', 'lamp_True']

if __name__ == '__main__':
    test_var_images(); test_int_var(); print('ok')
