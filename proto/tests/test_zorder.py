"""`show x zorder N` (a number, negative, or a define): the converter emits OP_ZORDER N just before the SHOW (the
player orders images in a layer by zorder, Ren'Py SceneLists.add); an expression it can't evaluate is reported.
Before, zorder was dropped: one game's `show console_bg zorder 100` / one game' `show ren happy zorder 1` drew in show
order. `python3 -I proto/tests/test_zorder.py`"""
import sys, pathlib
HERE = pathlib.Path(__file__).resolve().parent.parent

def setup():
    sys.path.insert(0, str(HERE))
    import convert as cv
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear()
    cv.G.defines['top_z'] = '50'
    cv.G.images[('ren', 'happy')] = '"ren_happy.png"'
    cv.G.images[('console_bg',)] = 'Solid("#000")'
    cv.disp_file = lambda d, depth=0: ('solid', 0)
    return cv

def test_parse():
    cv = setup()
    for src, z in (('ren happy zorder 1 at left', 1), ('ren happy at left zorder -2', -2), ('console_bg zorder top_z', 50),
                   ('ren happy', None), ('ren happy zorder 2 behind eve', 2), ('ren happy zorder 3 with dissolve', 3)):
        words, at, wexpr, special, lz = cv.parse_show(cv.lex(src))
        assert cv.G.show_zorder == z, (src, cv.G.show_zorder)
        assert words[0] in ('ren', 'console_bg') and not special, (src, words)
    words, at, wexpr, *_ = cv.parse_show(cv.lex('ren happy zorder 3 with dissolve'))
    assert wexpr == 'dissolve' and at is None
    cv.parse_show(cv.lex('ren happy zorder z_of(ren)'))
    assert cv.G.show_zorder is None and cv.LOG['show zorder expression'] == 1

def test_emit():
    cv = setup()
    lines = cv.blocks('show console_bg zorder 100\nshow ren happy\n', 'x.rpy')
    cv.compile_block(lines, {'global': ''})
    code = cv.G.code; S, Z = cv.OP['SHOW'], cv.OP['ZORDER']
    assert code[:2] == [Z, 100] and code[2] == S, code
    nxt = 2 + 5 + code[2 + 4]
    assert code[nxt] == S, code             # no zorder: no OP_ZORDER (older players unaffected)
    assert cv.G.uses_zorder                 # script.bin says format 7: older players refuse it cleanly

def test_renpy_show():
    cv = setup()
    import ast
    cv.renpy_call(ast.parse('renpy.show("ren happy", zorder=4, at_list=[left])', mode='eval').body, '')
    Z, S = cv.OP['ZORDER'], cv.OP['SHOW']
    assert cv.G.code[:3] == [Z, 4, S] and cv.G.uses_zorder, cv.G.code
    assert cv.LOG['renpy.show at_list (ignored)'] == 1

if __name__ == '__main__':
    test_parse(); test_emit(); test_renpy_show(); print('ok')
