"""layeredimage layer conditions: if_all / if_any / if_not (a string, a list or a define holding a list) on
`always` / `attribute` lines, their blocks and group headers / group blocks, plus per-layer / per-group `zoom`.
Before, the conditions were ignored (every variant drawn on top of each other: one game' trousers + their
'terrified' version, one game's grim a + b hair) and `if_not "b"` was even taken as the layer's picture.
`python3 -I proto/tests/test_layered_cond.py`"""
import sys, pathlib, struct
HERE = pathlib.Path(__file__).resolve().parent.parent

def setup(src, **defines):
    sys.path.insert(0, str(HERE))
    import convert as cv, initimg as IMG
    IMG.cv = cv
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear()
    cv.disp_file = lambda d, depth=0: None if d in ('null', "'null'") else ('file', __import__('ast').literal_eval(d))
    cv.G.defines['side_exprs'] = '["sad", "puzzled"]'
    cv.G.defines.update(defines)
    for ln in cv.blocks(src, 'x.rpy'): cv.parse_layered(ln.text.split()[1].rstrip(':'), ln.kids)
    return cv, IMG

SRC = '''layeredimage rune:
    group face:
        attribute calm default "face_calm.png"
        attribute sad "face_sad.png"
        attribute terrified "face_terr.png"
    always "head_front.png" if_not side_exprs
    always "head_side.png" if_any side_exprs
    group lower:
        attribute trousers default null
        attribute towel null
    always "trousers.png" if_all ["trousers"] if_not ["terrified"]
    always "trousers_t.png" if_all ["terrified", "trousers"]
    always "cape.png" if_any "caped"
layeredimage grim:
    group bases:
        zoom 0.7
        attribute a default:
            "a_base.png"
        attribute b:
            "b_base.png"
    group blush if_not "c":
        zoom 0.5
        attribute blush if_not "b":
            "a_blush.png"
        attribute blush if_not "a":
            "b_blush.png"
    always if_not "b":
        zoom 0.7
        "a_hair.png"
    group extra if_any "b":
        attribute scar "scar.png"
'''

def ents(cv, tag):
    t = cv.G.tags[cv.tag_id(tag)]
    return [(cv.G.strings[a] if a >= 0 else None, cv.G.files[f]['src']) for a, _g, f, _d in t['ent']], t['cond']

def test_parse_and_tags():
    cv, IMG = setup(SRC)
    lay = cv.G.layered['grim']
    # if_not "b" is a condition, not the layer's picture; group zoom / block zoom / group header condition
    assert [(a, d, p) for a, _g, d, _df, p in lay] == [
        ('a', '"a_base.png"', {'zoom': 0.7}), ('b', '"b_base.png"', {'zoom': 0.7}),
        ('blush', '"a_blush.png"', {'zoom': 0.5, 'if_not': ['b']}), ('blush', '"b_blush.png"', {'zoom': 0.5, 'if_not': ['a']}),
        (None, '"a_hair.png"', {'zoom': 0.7, 'if_not': ['b']}), ('scar', '"scar.png"', {'if_any': ['b']})], lay   # an attribute's own if_not wins over its group's
    e, cond = ents(cv, 'grim')
    assert e[0] == ('a', ('img', 'a_base.png', -1, 0.7)) and e[2] == ('blush', ('img', 'a_blush.png', -1, 0.5)), e
    s = cv.G.s
    assert cond == [(2, [], [], [s('b')]), (3, [], [], [s('a')]), (4, [], [], [s('b')]), (5, [], [s('b')], [])], cond
    e, cond = ents(cv, 'rune')
    names = [a for a, _f in e]
    assert names[:5] == ['calm', 'sad', 'terrified', None, None] and 'trousers' in names and 'towel' in names, names  # null attributes kept
    assert (3, [], [], [s('sad'), s('puzzled')]) in cond and (4, [], [s('sad'), s('puzzled')], []) in cond, cond   # define list
    assert ('caped', 0) in e and ('trousers', 0) in e and ('towel', 0) in e, e      # condition-only attribute: an entry drawing nothing (solid 0)

def test_static_picture():
    cv, IMG = setup(SRC)
    def pic(ref):
        f = IMG.layered_file(tuple(ref.split()), 0)
        return [cv.G.files[k]['src'] for _x, _y, k in cv.G.groups[f[1]][2]]
    assert pic('rune') == ['face_calm.png', 'head_front.png', 'trousers.png']
    assert pic('rune terrified') == ['face_terr.png', 'head_front.png', 'trousers_t.png']
    assert pic('rune sad towel') == ['face_sad.png', 'head_side.png']
    assert pic('grim b blush scar') == [('img', 'b_base.png', -1, 0.7), ('img', 'b_blush.png', -1, 0.5), 'scar.png']
    assert [p[1] for p in pic('grim blush scar')] == ['a_base.png', 'a_blush.png', 'a_hair.png']

def test_section():
    cv, IMG = setup(SRC)
    cv.tag_id('grim')
    t = cv.G.tags[0]
    assert all(len(c) == 4 for c in t['cond'])
    assert cv.layer_cond_ok({'if_all': ['x'], 'if_not': ['y']}, {'x'}) and not cv.layer_cond_ok({'if_any': ['x', 'z']}, {'y'})

OFF = '''layeredimage lars:
    zoom 0.5
    yoffset lars_offset
    always "body.png"
    attribute hat default:
        xoffset -4
        "hat.png"
    attribute bow "bow.png" offset (2, 3)
'''

def test_offsets():
    """the image's own yoffset (a define) shifts every layer (after its zoom); a layer's own offset is zoomed with
    the image; shifted layers are groups as big as their picture (placement keeps the picture's size)"""
    cv, IMG = setup(OFF.replace('lars_offset', 'lars_off'), lars_off='-20')
    t = cv.G.tags[cv.tag_id('lars')]
    kids = []
    for _a, _g, fid, _d in t['ent']:
        f = cv.G.files[fid]; assert f['kind'] == 'group', f
        w, h, ((x, y, k),) = cv.G.groups[f['src']]
        assert (w, h) == ('kid', 'kid'); kids.append((x, y, cv.G.files[k]['src'][1]))
    assert kids == [(0.0, -20.0, 'body.png'), (-2.0, -20.0, 'hat.png'), (1.0, -18.5, 'bow.png')], kids
    assert not any(k.startswith('layeredimage: ') for k in cv.LOG), dict(cv.LOG)
    body = t['ent'][0][2]; kid = cv.G.groups[cv.G.files[body]['src']][2][0][2]
    cv.G.files[kid]['ow'], cv.G.files[kid]['oh'] = 100, 200      # body.png (zoomed): the group's box = its picture
    IMG.group_sizes(1.0)
    assert (cv.G.files[body]['ow'], cv.G.files[body]['oh']) == (100, 200), cv.G.files[body]

def test_define_after_layeredimage():
    """collect only records the block: the define below it is known when it is parsed"""
    cv, IMG = setup('')
    cv.collect(cv.blocks(OFF + 'define lars_offset = 12\n', 'x.rpy'))
    assert cv.G.layered['lars'] == [] and 'lars' in cv.G.layered_src
    for tag, kids in cv.G.layered_src.items(): cv.parse_layered(tag, kids)
    assert cv.layered_offset('lars') == (0.0, 12.0), cv.G.layered_tf

HYPH = '''layeredimage devon:
    group body:
        attribute arms-crossed "body_crossed.png" default
        attribute arms-sides "body_sides.png"
    group lower:
        attribute trousers null default
    always "trousers.png" if_all ["arms-sides", "trousers"]
    always "trousers_crossed.png" if_all ["arms-crossed", "trousers"]
'''

def test_hyphen_names():
    """attribute names with '-' (lex splits 'arms-crossed' into 'arms', '-crossed'): layeredimage, show and say"""
    cv, IMG = setup(HYPH)
    assert [x[0] for x in cv.G.layered['devon']] == ['arms-crossed', 'arms-sides', 'trousers', None, None]
    f = IMG.layered_file(('devon',), 0)
    assert [cv.G.files[k]['src'] for _x, _y, k in cv.G.groups[f[1]][2]] == ['body_crossed.png', 'trousers_crossed.png']
    f = IMG.layered_file(('devon', 'arms-sides'), 0)
    assert [cv.G.files[k]['src'] for _x, _y, k in cv.G.groups[f[1]][2]] == ['body_sides.png', 'trousers.png']
    t = 'show devon arms-sides coat -blush at left'
    assert cv.parse_show(cv.lex(t)[1:], t.split(None, 1)[1])[0] == ['devon', 'arms-sides', 'coat', '-blush']
    assert cv.parse_show(cv.lex('show devon happy -blush')[1:], 'devon happy -blush')[0] == ['devon', 'happy', '-blush']
    cv.G.code.clear(); t = 'Devon arms-crossed thinking "Single room."'
    cv.compile_say(cv.lex(t), t)
    n = cv.G.code[3]; assert [cv.G.strings[x] for x in cv.G.code[4:4 + n]] == ['arms-crossed', 'thinking'], cv.G.code
    assert cv.rejoin_words('devon arms -crossed', ['devon', 'arms', '-crossed']) == ['devon', 'arms', '-crossed']   # spaced: unchanged

def test_zoom_over_atl_layer():
    """a group's zoom also scales a layer that is an image ATL block (a copy with a leading zoom line; its own static
    zoom multiplied), instead of leaving it at full size over zoomed siblings"""
    cv, IMG = setup('')
    cv.G.atlimg.append([cv.Line(0, '"eyes_open.png"', 0, 'x'), cv.Line(0, 'pause 3', 0, 'x'), cv.Line(0, '"eyes_closed.png"', 0, 'x')])
    cv.G.atlimg.append([cv.Line(0, 'zoom 0.5', 0, 'x'), cv.Line(0, '"eyes.png"', 0, 'x')])
    f = IMG.zoom_layer(('atlimg', 0), 0.7)
    assert f[0] == 'atlimg' and f[1] == 2 and cv.G.atlimg[2][0].text == 'zoom 0.7' and len(cv.G.atlimg[2]) == 4, cv.G.atlimg[2]
    f = IMG.zoom_layer(('atlimg', 1), 0.7)
    assert cv.G.atlimg[f[1]][0].text == 'zoom 0.35', cv.G.atlimg[f[1]][0].text
    assert len(cv.G.atlimg[0]) == 3          # the original block is untouched

def test_block_default_with_props():
    """an attribute whose block holds its picture + `default` + a layer zoom, next to a '-' name (merge c653d99)"""
    cv, IMG = setup('''layeredimage kit:
    group eyes:
        attribute open:
            "eyes_open.png" default
            zoom 0.5
        attribute shut-tight:
            "eyes_shut.png"
            if_not "angry"
''')
    lay = cv.G.layered['kit']
    assert [(a, d, df, p) for a, _g, d, df, p in lay] == [
        ('open', '"eyes_open.png"', True, {'zoom': 0.5}), ('shut-tight', '"eyes_shut.png"', False, {'if_not': ['angry']})], lay
    f = IMG.layered_file(('kit',), 0)
    assert [cv.G.files[k]['src'] for _x, _y, k in cv.G.groups[f[1]][2]] == [('img', 'eyes_open.png', -1, 0.5)]

if __name__ == '__main__':
    test_parse_and_tags(); test_static_picture(); test_section(); test_offsets(); test_define_after_layeredimage(); test_hyphen_names(); test_zoom_over_atl_layer(); test_block_default_with_props(); print('ok')
