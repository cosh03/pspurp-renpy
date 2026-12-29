"""test_layer_order.py: config.layers read out of init python code (layerorder.py)"""
import pathlib, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent)); import convert as cv, pycompile, layerorder
pycompile.cv = cv
PARALLAX = '''init 800 python:
    class MouseParallax(renpy.Displayable):
        def __init__(self,layer_info):
            super(renpy.Displayable,self).__init__()
            self.xoffset,self.yoffset=0.0,0.0
            self.sort_layer=sorted(layer_info,reverse=True)
            cflayer=[]
            masteryet=False
            for m,n in self.sort_layer:
                if(not masteryet)and(m<41):
                    cflayer.append("master")
                    masteryet=True
                cflayer.append(n)
            if not masteryet:
                cflayer.append("master")
            cflayer.extend(["transient","screens","overlay"])
            config.layers=cflayer
            config.overlay_functions.append(self.overlay)
            return
        def overlay(self):
            ui.add(self)
'''
MADE = '    MouseParallax([(40,"farback"),(20,"back"),(-20,"front"),(-40,"inyourface")])\n'
WANT = ['master', 'farback', 'back', 'front', 'inyourface', 'transient', 'screens', 'overlay']
CASES = [
    (PARALLAX + MADE, WANT), (PARALLAX.replace('m<41', 'm<0') + MADE, ['farback', 'back', 'master', 'front', 'inyourface', 'transient', 'screens', 'overlay']),
    (PARALLAX + '    LAYERS = [(5, "a")]\n    LAYERS.append((-5, "b"))\n    par = MouseParallax(LAYERS)\n', ['master', 'a', 'b', 'transient', 'screens', 'overlay']),
    (PARALLAX + 'init 900:\n    $ MouseParallax([(20,"back")])\n', ['master', 'back', 'transient', 'screens', 'overlay']),
    ('init python:\n    config.layers = ["master", "fx", "screens"]\n', ['master', 'fx', 'screens']),
    ('init python:\n    config.layers.insert(0, "under")\n    config.layers.insert(config.layers.index("master") + 1, "over")\n', ['under', 'master', 'over', 'transient', 'screens', 'overlay']),
    ('init python:\n    config.layers = ["under"] + config.layers\n', ['under', 'master', 'transient', 'screens', 'overlay']),
    ('init 1:\n    $ config.layers = ["a", "master"]\ninit -1:\n    $ config.layers = ["b", "master"]\n', ['a', 'master']),
    ('define config.layers = ["low", "master", "screens"]\n', ['low', 'master', 'screens']),
    ('init python:\n    def f(*names):\n        config.layers = list(names)\n    f("x", "master")\n', ['x', 'master']),
    # not known: nothing made, values from elsewhere, no master, code that never ends or reaches out
    (PARALLAX, None), ('init python:\n    config.layers = renpy.game.layers()\n', None), ('init python:\n    config.layers = ["a"]\n', None),
    ('init python:\n    while True:\n        config.layers.append("x")\n', None), ('init python:\n    config.layers = [open("/etc/passwd").read(), "master"]\n', None),
    ('init python:\n    config.layers = [str(().__class__), "master"]\n', None), ('init python:\n    x = 1\n', None)]
def main():
    for src, want in CASES:
        got = layerorder.order({'a.rpy': cv.blocks(src, 'a.rpy') if hasattr(cv, 'blocks') else cv.parse(src)}); assert got == want, (src[-200:], want, got)
    print('ok')
main()

# the player: the order is drawn, and a save made with other layer numbers (an earlier conversion guessed them) lands on the right layers
def layers_and_saves():
    import subprocess, tempfile, struct, test_many_shown as T
    from PIL import Image
    src = PARALLAX + MADE + '''init -2 python:
    gui.init(480, 270)
image black = Solid("#000")
image red = Solid("#f80000")
label start:
    scene black
    pause
    scene bg one onlayer farback
    show black
    pause
    $ renpy.save("1-1")
    pause
    scene onlayer farback
    show red
    pause
    return
'''
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td); (d / 'src/game/images').mkdir(parents=True); (d / 'src/game/script.rpy').write_text(src)
        Image.new('RGB', (480, 270), (0, 248, 0)).save(d / 'src/game/images/bg one.png')
        run = lambda out: subprocess.run([sys.executable, str(T.HERE / 'convert.py'), str(d / 'src'), str(out)], check=True, stdout=subprocess.PIPE)
        run(d / 'out'); (d / 'out/saves').mkdir(exist_ok=True); exe = T.host(d); mid = lambda im: im.getpixel((240, 60))
        im, _ = T.play(exe, d / 'out', d / 'a', ['wait 100', 'press CROSS', 'wait 20', 'press CROSS', 'wait 30', 'shot over', 'press CROSS', 'wait 40'])
        assert T.near(mid(im['over']), (0, 248, 0)), ('the picture on farback is above master', mid(im['over']))
        sv = next((d / 'out/saves').glob('save*.bin')); b = sv.read_bytes(); k = b.index(struct.pack('<H', 2) + b'bg') + 4
        assert struct.unpack_from('<i', b, k) == (1,), 'layer number in the save'
        sv.write_bytes(b[:k] + struct.pack('<i', 0xFFFF & -101) + b[k + 4:]); (d / 'out/load.txt').write_text(sv.stem[4:])
        im, _ = T.play(exe, d / 'out', d / 'b', ['wait 120', 'shot loaded', 'press CROSS', 'wait 30', 'shot next', 'press CROSS', 'wait 30', 'shot next2'])
        assert T.near(mid(im['loaded']), (0, 248, 0)), ('loaded: above master', mid(im['loaded']))
        assert T.near(mid(im['next2']), (248, 0, 0)) or T.near(mid(im['next']), (248, 0, 0)), ('scene clears it', mid(im['next']), mid(im['next2']))
    print('ok layers_and_saves')
layers_and_saves()
