#!/usr/bin/env python3
"""A movie's sound shares its file with every other use of it: the same movie looped and not looped, its sound played as an effect, as
music or only a part. One record per file, no file removed that is still used, nothing half-written in the asset cache. Needs ffmpeg.
`python3 -I proto/tests/test_movie_sound.py`"""
import json, os, pathlib, re, shutil, subprocess, sys, tempfile
HERE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
import audio_ids as AID
# convert.py; prints the records of every sound file
RUN = '''import sys, runpy, json, atexit; sys.path.insert(0, %r); import audio_ids
real = audio_ids.name; ids = {}
def name(f): n = real(f); ids.setdefault(n, set()).add(f['id']); return n
audio_ids.name = name; atexit.register(lambda: print('IDS', json.dumps({n: len(i) for n, i in ids.items()})))
sys.argv = sys.argv[1:]; runpy.run_path(sys.argv[0], run_name='__main__')''' % str(HERE)

def movie(path, sec):
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', 'testsrc=s=160x90:r=5:d=%d' % sec, '-f', 'lavfi', '-i', 'aevalsrc=sin(2*PI*(200+20*t)*t)*0.5:d=%d:s=44100' % sec,
                    '-c:v', 'libvpx', '-b:v', '100k', '-c:a', 'libvorbis', str(path)], check=True)
def convert(d, script, *args, out='out', cache='0', path=None, jobs=4):
    (d / 'src/game/script.rpy').write_text(script)
    env = dict(os.environ, RENPY_ASSET_CACHE=str(cache), RENPY_ASSET_CACHE_MIN_FREE_MB='1', AUDIO_JOBS=str(jobs)); env['PATH'] = (path + os.pathsep if path else '') + env['PATH']
    if cache == '0': env.pop('RENPY_ASSET_CACHE')
    return subprocess.run([sys.executable, '-I', '-c', RUN, str(HERE / 'convert.py'), str(d / 'src'), str(d / out), *map(str, args)], capture_output=True, text=True, env=env)
def sounds(d, r, out='out'):
    assert r.returncode == 0, r.stderr[-2000:]
    ids = json.loads(re.search(r'^IDS (.*)', r.stdout, re.M)[1]); assert set(ids.values()) == {1}, ids      # one record per file
    p = AID.Pak(d / out / 'data.pak'); s = {n: p.read(n) for n in p.ents if n.startswith('aud/') and n != AID.OLD}
    names = {x.decode() for x in re.findall(rb'aud/[0-9a-f]+\.(?:mp3|pcm)', p.read('script.bin'))}; p.close()
    assert names == set(s), (names, set(s)); return s            # every named sound is there, and no other
def game(td, sec): d = pathlib.Path(td); (d / 'src/game').mkdir(parents=True); movie(d / 'src/game/m.webm', sec); return d
SHOW = 'label start:\n    show a\n    "One."\n    show b\n    "Two."\n%s    return\n'
A, B = 'image a = Movie(play="m.webm", loop=True)\n', 'image b = Movie(play="m.webm", loop=False)\n'

def test_same_movie_twice():
    with tempfile.TemporaryDirectory() as td:
        d = game(td, 40); one = sounds(d, convert(d, A + 'image b = Solid("#123")\n' + SHOW % '')); assert len(one) == 1
        assert sounds(d, convert(d, A + B + SHOW % '')) == one
        assert sounds(d, convert(d, A + B + SHOW % '    play sound "m.webm"\n    "Three."\n')) == one             # the same sound as an effect too
        r = sounds(d, convert(d, A + B + SHOW % '    play music "m.webm"\n    "Three."\n')); assert len(r) == 2 and one.items() <= r.items()

def test_movie_and_a_part_of_its_sound():
    with tempfile.TemporaryDirectory() as td:
        d = game(td, 90); part = '    play sound "<from 40 to 45>m.webm"\n    "Three."\n'; still = 'image a = Solid("#123")\nimage b = Solid("#456")\n'
        whole = sounds(d, convert(d, A + B + SHOW % '')); only = sounds(d, convert(d, still + SHOW % part)); assert len(whole) == len(only) == 1       # (nothing plays the whole: only the part is kept)
        both = sounds(d, convert(d, A + B + SHOW % part, out='both'), 'both'); assert both == {**whole, **only}
        assert sounds(d, convert(d, A + B + SHOW % part, '--old-pak', d / 'both/data.pak')) == both
        for jobs in (1, 4): assert sounds(d, convert(d, A + SHOW.replace('show b', 'show a') % part, '--old-pak', d / 'both/data.pak', jobs=jobs)) == both

def test_nothing_half_written():
    """ffmpeg dies in the middle of a sound: no file under its name, no cache entry; a cut cache entry is made again"""
    with tempfile.TemporaryDirectory() as td:
        d = game(td, 40); s = 'image a = Solid("#123")\nimage b = Solid("#456")\n' + SHOW % '    play sound "m.webm"\n    "Three."\n'; good = sounds(d, convert(d, s)); c = d / 'cache'
        (d / 'bin').mkdir(); f = d / 'bin/ffmpeg'
        f.write_text('#!/bin/sh\nfor last; do :; done\ncase "$*" in *11025*) head -c 5000 /dev/zero > "$last"; exit 1;; esac\nexec %s "$@"\n' % shutil.which('ffmpeg')); f.chmod(0o755)
        r = convert(d, s, cache=c, path=str(d / 'bin')); assert r.returncode and '11025' in r.stderr, r.stderr[-800:]
        assert not list((d / 'out/aud').glob('*.pcm')) and not list(c.rglob('out'))
        assert sounds(d, convert(d, s, cache=c)) == good and not (d / 'out/aud/work').exists()
        entry, = c.rglob('out'); entry.write_bytes(entry.read_bytes()[:5000])
        for _ in range(2): assert sounds(d, convert(d, s, cache=c)) == good and entry.stat().st_size > 5000
        (entry.parent / 'meta.json').write_text(''); assert sounds(d, convert(d, s, cache=c)) == good and (entry.parent / 'meta.json').stat().st_size

if __name__ == '__main__':
    for k, f in list(globals().items()):
        if k.startswith('test_') and callable(f): f(); print('ok', k)
