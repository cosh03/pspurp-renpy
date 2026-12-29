"""A sound ffmpeg can't read (a video-only .webm played as a sound, garbage bytes) becomes 0.1 s of silence plus one
report line instead of aborting the whole conversion (sweep 2026-12-11: four games never
converted). Needs ffmpeg. `python3 -I proto/tests/test_audio_tolerant.py`"""
import sys, pathlib, subprocess, tempfile, os
HERE = pathlib.Path(__file__).resolve().parent.parent

def test_unreadable_sounds_become_silence():
    sys.path.insert(0, str(HERE))
    os.environ.pop('RENPY_ASSET_CACHE', None)
    import convert as cv, initimg as IMG
    IMG.cv = cv
    cv.ACACHE = None
    cv.G = cv.Game(); cv.LOG.clear(); cv.EXAMPLES.clear()
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        vid = td / 'v.webm'      # a video without any sound stream
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', 'testsrc=size=32x32:rate=5', '-t', '0.4', '-an',
                        '-c:v', 'libvpx', str(vid)], check=True, stdin=subprocess.DEVNULL)
        data = {'sfx/v.webm': vid.read_bytes(), 'sfx/junk.ogg': b'not a sound at all' * 50}
        class VFS:
            def read(self, n): return data[n]
        cv.VFSI = VFS()
        cv.G.files = [dict(kind='pcm', src='sfx/v.webm', id=0), dict(kind='mp3', src='sfx/junk.ogg', id=1)]
        out = td / 'out'
        cv.convert_assets(out)
        assert cv.LOG['audio file unreadable or without sound (silence)'] == 2, dict(cv.LOG)
        pcm = out / cv.G.files[0]['path']; mp3 = out / cv.G.files[1]['path']
        assert pcm.stat().st_size == 2 * 2205, pcm.stat().st_size          # 0.1 s of 22.05 kHz mono s16 zeros
        assert set(pcm.read_bytes()) == {0}
        assert mp3.stat().st_size > 0 and mp3.suffix == '.mp3'

if __name__ == '__main__':
    test_unreadable_sounds_become_silence(); print('ok')
