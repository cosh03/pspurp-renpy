"""Confirm(prompt, yes, no) in a screen action = Ren'Py's layout.yesno_screen: the game's `confirm` screen shown with
message / yes_action / no_action (each list starts with Hide("confirm")); before it was a no-op (one game With You:
the age gate's "I AM OVER 18" did nothing). Without a confirm / yesno_prompt screen it stays reported."""
import os, pathlib, subprocess, sys, tempfile, shutil
HERE = pathlib.Path(__file__).resolve().parent.parent
GATE = '''default ok = False
screen gate():
    vbox:
        textbutton "Over 18" action Confirm("Sure?", yes=[SetVariable("ok", True), Return(1)], no=None)
        textbutton "Quit" action Quit(confirm=False)
label start:
    call screen gate
    "done [ok]"
    return
'''
CONFIRM = '''screen confirm(message, yes_action, no_action):
    modal True
    zorder 200
    frame:
        vbox:
            label _(message)
            hbox:
                textbutton _("Yes") action yes_action
                textbutton _("No") action no_action
    key "game_menu" action no_action
'''

def conv(src):
    tmp = pathlib.Path(tempfile.mkdtemp())
    try:
        g = tmp / 'game'; g.mkdir(); (g / 'script.rpy').write_text(src)
        env = dict(os.environ, DUMP_CODE='1'); env.pop('CONVERT_STRICT', None)
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), str(tmp), str(tmp / 'out')],
                           env=env, capture_output=True, text=True)
        return r
    finally: shutil.rmtree(tmp)

def test_confirm_screen_used():
    r = conv(GATE + CONFIRM)
    assert r.returncode == 0, r.stderr[-2000:]
    assert 'action Confirm' not in r.stdout, r.stdout[-3000:]
    assert 'screen argument unknown' not in r.stdout and 'screen not defined' not in r.stdout, r.stdout[-3000:]
    assert 'converter error' not in r.stdout, r.stdout[-3000:]

def test_no_confirm_screen_reported():
    r = conv(GATE)
    assert r.returncode == 0, r.stderr[-2000:]
    assert 'action Confirm' in r.stdout, r.stdout[-3000:]

if __name__ == '__main__':
    test_confirm_screen_used(); test_no_confirm_screen_reported(); print('ok')
