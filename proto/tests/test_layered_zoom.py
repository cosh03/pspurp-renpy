"""layeredimage's own `zoom` (a number or a define) / `at t` (a transform with a fixed zoom) zooms every layer, as Ren'Py
zooms the composite (layers at 0,0). Before, the properties were ignored: one game' sprites (zoom devon_zoom = 0.47)
were drawn at full size, only a torso on screen. `python3 -I proto/tests/test_layered_zoom.py`"""
import sys, pathlib
HERE = pathlib.Path(__file__).resolve().parent.parent

def setup(src):
    sys.path.insert(0, str(HERE))
    import convert as cv, initimg as IMG
    IMG.cv = cv
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear()
    cv.disp_file = lambda d, depth=0: ('file', __import__('ast').literal_eval(d))   # picture files as named
    cv.G.defines['devon_zoom'] = '0.47'
    cv.G.transforms['half'] = {'zoom': 0.5}
    cv.G.transforms['lowmid'] = {'xalign': 0.5, 'zoom': 0.5}
    lines = cv.blocks(src, 'x.rpy')
    for ln in lines: cv.parse_layered(ln.text.split()[1].rstrip(':'), ln.kids)
    return cv

SRC = '''layeredimage devon:
    yoffset devon_offset
    zoom devon_zoom
    group body:
        attribute arms "devon_arms.png" default
    always "devon_face.png"
layeredimage eve:
    at half
    always "eve.png"
layeredimage bob:
    always "bob.png"
layeredimage moe:
    at lowmid
    always "moe.png"
'''

def files_of(cv, tag):
    t = cv.G.tags[cv.tag_id(tag)]
    return [cv.G.files[fid]['src'] for _a, _g, fid, _d in t['ent']]

def test_layered_zoom():
    cv = setup(SRC)
    assert files_of(cv, 'devon') == [('img', 'devon_arms.png', -1, 0.47), ('img', 'devon_face.png', -1, 0.47)], files_of(cv, 'devon')
    assert files_of(cv, 'eve') == [('img', 'eve.png', -1, 0.5)], files_of(cv, 'eve')
    assert files_of(cv, 'bob') == ['bob.png'], files_of(cv, 'bob')               # no properties: unchanged
    assert files_of(cv, 'moe') == ['moe.png'] and cv.LOG['layeredimage: at'] == 1  # transform with more than zoom: reported
    assert cv.LOG['layeredimage: yoffset'] == 1

if __name__ == '__main__':
    test_layered_zoom(); print('ok')
