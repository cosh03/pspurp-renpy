#!/usr/bin/env python3
"""Sound: effect interpolation, volume ramps, dropout counting, MP3 loop trim (psp/vn_mix.h, compiled on the PC) and the
converter's --music-kbps / --effects. The player's arithmetic before these changes is copied below (old_*) and must do
worse. Needs gcc + ffmpeg. `python3 -I proto/tests/test_sound.py [-v]` (-v: the numbers)"""
import ctypes, functools, os, pathlib, struct, subprocess, sys, tempfile
import numpy as np
HERE = pathlib.Path(__file__).resolve().parent.parent
C = r'''
#include "vn_mix.h"
int clip(int *mix, int n, const short *p, int frames, int pos, int shift, int ch, int loop, int g0, int g1) { return vmx_clip(mix, n, p, frames, pos, shift, ch, loop ? 0 : -1, g0, g1); }
int stream(int *mix, int n, const short *ring, int size, int r, int avail, unsigned *frac, unsigned step, int g0, int g1) { return vmx_stream(mix, n, ring, size, r, avail, frac, step, g0, g1); }
int gate(int *primed, int playing, int flushed, int avail, int need, int prebuf) { return vmx_gate(primed, playing, flushed, avail, need, prebuf); }
int tag(const unsigned char *fr, int n, int spf, unsigned *lead, unsigned *valid) { return vmx_mp3_tag(fr, n, spf, lead, valid); }
int trim(int pos, int frames, int lo, int hi, int *skip) { return vmx_trim(pos, frames, lo, hi, skip); }
/* before: each sample repeated */
void old_clip(int *mix, int n, const short *p, int fr, int pos, int sh, int cv) {
	for (int i = 0; i < n; i++, pos++) { if ((pos >> sh) >= fr) break; int v = p[pos >> sh] * cv / 100; mix[i * 2] += v; mix[i * 2 + 1] += v; }
}
'''
WAIT, PLAY, DROPOUT = 0, 1, 2
ONE, BLOCK = 32768, 1024
VERBOSE = '-v' in sys.argv
def say(*a):
    if VERBOSE: print('  ', *a)

@functools.lru_cache(None)
def lib():
    d = pathlib.Path(tempfile.mkdtemp()); (d / 't.c').write_text(C)
    subprocess.run(['gcc', '-std=gnu99', '-O2', '-Wall', '-Wno-unused-function', '-ftrapv', '-fsanitize=undefined', '-fno-sanitize-recover', '-shared', '-fPIC',
                    '-I', str(HERE / 'psp'), str(d / 't.c'), '-o', str(d / 't.so')], check=True)
    return ctypes.CDLL(str(d / 't.so'))
def P(a): return a.ctypes.data_as(ctypes.c_void_p)

def clip(p, shift, ch=1, loop=0, n=None, g=ONE, old=False):
    """a whole clip through the mixer, block by block -> float stereo"""
    p = np.ascontiguousarray(p, '<i2'); fr = len(p) // ch; n = n or fr << shift; out = np.zeros((n + BLOCK, 2), np.int32); pos = i = 0
    while i < n and pos >= 0:
        m = np.zeros((BLOCK, 2), np.int32)
        if old: lib().old_clip(P(m), BLOCK, P(p), fr, i, shift, 100); pos = i + BLOCK if i + BLOCK < fr << shift else -1
        else: pos = lib().clip(P(m), BLOCK, P(p), fr, pos, shift, ch, loop, g, g)
        out[i:i + BLOCK] = m[:len(out) - i]; i += BLOCK
    return out[:n].astype(float)

def snr(y, freq, amp):
    """signal / everything else (mirror images, noise), in dB, for a sine"""
    y = y[2000:-2000]; t = np.arange(len(y)) / 44100
    A = np.stack([np.sin(2 * np.pi * freq * t), np.cos(2 * np.pi * freq * t)], 1); c, *_ = np.linalg.lstsq(A, y, rcond=None)
    return 10 * np.log10(((A @ c) ** 2).sum() / ((y - A @ c) ** 2).sum()), 20 * np.log10(np.hypot(*c) / amp)

def test_effects_are_interpolated():
    for shift, rate, freq, better in ((1, 22050, 1000, 30), (1, 22050, 3000, 15), (2, 11025, 1000, 20), (2, 11025, 3000, 5)):
        p = np.round(12000 * np.sin(2 * np.pi * freq * np.arange(rate) / rate))
        a, la = snr(clip(p, shift, old=True)[:, 0], freq, 12000); b, lb = snr(clip(p, shift)[:, 0], freq, 12000)
        say(f'{rate} Hz effect, {freq} Hz tone: repeated {a:.1f} dB, interpolated {b:.1f} dB (level {la:+.1f} -> {lb:+.1f} dB)')
        assert b > a + better, (rate, freq, a, b)
        assert abs(lb) < 1.6

def test_effect_formats():
    r = np.random.default_rng(1); p = r.integers(-32768, 32768, 4000).astype('<i2')
    y = clip(p, 0, 2); assert (y == p.reshape(-1, 2)).all()                      # 44.1 kHz stereo: as it is
    y = clip(p, 0, 1); assert (y[:, 0] == p).all() and (y[:, 1] == p).all()
    for shift in (1, 2):                                                          # stereo = each side like a mono clip; originals stay
        y = clip(p, shift, 2)
        for c in (0, 1):
            assert (y[:, c] == clip(p[c::2], shift)[:, 0]).all(); assert (y[::1 << shift, c] == p[c::2]).all()
    assert len(clip(p, 1, 2)) == 4000

def test_effect_full_scale_and_ends():
    p = np.tile(np.array([32767, 32767, -32768, -32768], '<i2'), 500)             # (overflow: the build traps)
    y = clip(p, 2); assert abs(y).max() < 42000
    assert abs(clip([32767], 2)).max() <= 32767 and clip([5, 6], 1).shape == (4, 2)

def test_effect_loop_has_no_seam():
    p = np.round(12000 * np.sin(2 * np.pi * 441 * np.arange(500) / 11025))         # 20 whole periods
    y = clip(p, 2, loop=1, n=2000 * 5)[:, 0]
    assert (y[:2000] == y[2000:4000]).all() and (y[:2000] == y[6000:8000]).all()
    assert abs(np.diff(y)).max() < 12000 * 2 * np.pi * 441 / 44100 * 1.05

def test_volume_runs_in_a_line():
    """a fade over 0.5 s: before, the gain jumped once per 1024 samples (23 ms); now no step between samples"""
    flat = np.full((60000, 2), 20000, '<i2'); blocks = 21; dg = ONE // blocks + 1
    new, old, r, g, frac = [], [], 0, 0, ctypes.c_uint(0)
    while g < ONE:
        g1 = min(ONE, g + dg); m = np.zeros((BLOCK, 2), np.int32)
        took = lib().stream(P(m), BLOCK, P(flat), 60000, r, 50000 - r, ctypes.byref(frac), 65536, g, g1); r += took; assert took == BLOCK
        new.append(m[:, 0]); old.append(np.full(BLOCK, 20000 * g1 >> 15)); g = g1
    a, b = (int(abs(np.diff(np.concatenate(x))).max()) for x in (old, new))
    say(f'0.5 s fade, largest step between two samples: before {a}, now {b} (of 20000)')
    assert a > 900 and b <= 2, (a, b)
    m = np.zeros((BLOCK, 2), np.int32); lib().clip(P(m), BLOCK, P(flat), 60000, 0, 0, 2, 0, ONE, 0)      # effects too (volume setting)
    assert abs(np.diff(m[:, 0])).max() <= 21 and m[0, 0] == 20000 and m[-1, 0] < 40

def test_stream_copy_and_resample():
    r = np.random.default_rng(2); ring = r.integers(-32768, 32768, (3000, 2)).astype('<i2'); frac = ctypes.c_uint(0)
    m = np.zeros((BLOCK, 2), np.int32); took = lib().stream(P(m), BLOCK, P(ring), 3000, 2500, 2900, ctypes.byref(frac), 65536, ONE, ONE)
    assert took == BLOCK and (m == np.roll(ring, -2500, 0)[:BLOCK]).all()            # across the ring's end, bit-exact
    m[:] = 0; assert lib().stream(P(m), BLOCK, P(ring), 3000, 2990, 40, ctypes.byref(frac), 65536, ONE, ONE) == 40 and not m[40:].any()
    s = np.round(12000 * np.sin(2 * np.pi * 1000 * np.arange(22050) / 22050)).astype('<i2'); ring = np.stack([s, s], 1).copy(); out = []; at = 0
    for _ in range(40): m[:] = 0; at += lib().stream(P(m), BLOCK, P(ring), 22050, at, 22050 - at, ctypes.byref(frac), 32768, ONE, ONE); out.append(m[:, 0].copy())
    assert at == 20 * BLOCK and snr(np.concatenate(out).astype(float), 1000, 12000)[0] > 40

def test_dropouts_without_track_changes():
    pr = ctypes.c_int(0); g = lambda playing, flushed, avail: lib().gate(ctypes.byref(pr), playing, flushed, avail, 1025, 11025)
    assert g(1, 0, 5000) == WAIT and g(1, 0, 11025) == PLAY and g(1, 0, 1025) == PLAY
    assert g(1, 1, 0) == WAIT                       # the ring was emptied for another track: counted as a dropout before
    assert g(1, 0, 20000) == PLAY and g(1, 0, 300) == DROPOUT and g(1, 0, 300) == WAIT       # one gap = one dropout
    assert g(1, 0, 12000) == PLAY and g(0, 0, 300) == PLAY and g(0, 0, 0) == PLAY            # the end of a track
    src = (HERE / 'psp/vn_audio.c').read_text()
    assert 'flushed, avail, need' in src and '!(s->at_end' not in src          # (the last 8 s of a track and every loop were left out)

def sh(*a, **k): return subprocess.run(['ffmpeg', '-v', 'error', '-y'] + list(a), check=True, stdin=k.pop('stdin', subprocess.DEVNULL), **k)

def decode(mp3):
    """every sample the decoder makes, the tag frame left out, as the player gets them"""
    raw = sh('-flags2', '+skip_manual', '-i', str(mp3), '-f', 's16le', '-ac', '2', '-ar', '44100', '-', stdout=subprocess.PIPE).stdout
    return np.frombuffer(raw, '<i2').reshape(-1, 2)

def test_loop_trim():
    cv = conv()
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td); n = 44100 * 3 + 777; t = np.arange(n) / 44100
        x = np.round(9000 * np.sin(2 * np.pi * 440 * t) + 3000 * np.sin(2 * np.pi * 1234.5 * t)).astype('<i2'); np.stack([x, x], 1).tofile(td / 'a.raw')
        for kind, kbps in (('mp3', 64), ('mp3', 128), ('voice', 48)):
            cv.MUSIC_KBPS = kbps if kind == 'mp3' else 64
            sh('-f', 's16le', '-ar', '44100', '-ac', '2', '-i', str(td / 'a.raw'), *cv.audio_args(kind), str(td / 'a.mp3'))
            b = (td / 'a.mp3').read_bytes(); lead, valid = ctypes.c_uint(), ctypes.c_uint(); h = np.frombuffer(b[:512], np.uint8).copy()
            assert lib().tag(P(h), 512, 1152, ctypes.byref(lead), ctypes.byref(valid)) == 1
            assert (lead.value, valid.value) == (1105, n), (kind, kbps, lead.value, valid.value)
            y = decode(td / 'a.mp3'); keep = []; skip = ctypes.c_int()
            for p in range(0, len(y), 1152):
                k = lib().trim(p, len(y[p:p + 1152]), lead.value, lead.value + valid.value, ctypes.byref(skip)); keep.append(y[p + skip.value:p + skip.value + k])
            z = np.concatenate(keep)[:, 0].astype(float); m = len(z); assert m == n; quiet = np.flatnonzero(abs(y[:, 0]) > 1000)
            def off(d): a, b = z[3000 + d:n - 3000 + d], x[3000:n - 3000].astype(float); return np.sqrt(np.mean((a * (a @ b) / (a @ a) - b) ** 2))
            err = off(0); say('rms error by shift', {d: round(off(d)) for d in (-2, -1, 0, 1, 2)})
            say(f'{kind} {kbps} kbit/s: decoded {len(y)}, trimmed {m}, original {n} samples; pause at a loop {(len(y) - quiet[-1] + quiet[0]) / 44.1:.1f} -> {(n - m) / 44.1:.1f} ms; rms error {err:.0f}')
            assert 0 <= n - m < 200 and len(y) - m > 1000
            assert err < min(off(-1), off(1)), err       # the same samples at the same place
        assert lib().trim(0, 1152, 0, 2 ** 31 - 1, ctypes.byref(skip)) == 1152 and skip.value == 0         # no tag: all of it
        assert lib().trim(-3456, 1152, 100, 5000, ctypes.byref(skip)) == 0 and lib().trim(0, 1152, 100, 700, ctypes.byref(skip)) == 600 and skip.value == 100
        cut = h.copy(); assert lib().tag(P(cut), 60, 1152, ctypes.byref(lead), ctypes.byref(valid)) == 1 and valid.value == 0      # cut short: no length
        cut[21:25] = 0; assert lib().tag(P(cut), 512, 1152, ctypes.byref(lead), ctypes.byref(valid)) == 0

def conv():
    sys.path[:0] = [p for p in (str(HERE),) if p not in sys.path]
    os.environ.pop('RENPY_ASSET_CACHE', None)
    import convert as cv, initimg as IMG
    IMG.cv = cv; cv.ACACHE = None; cv.MUSIC_KBPS, cv.EFFECTS = 64, 'mono'
    return cv

def test_converter_effects():
    cv = conv(); r = np.random.default_rng(3)
    def noise(s, stereo, top=20000):
        n = int(44100 * s); f = np.fft.rfft(r.normal(size=(n, 2)), axis=0); f[int(top * s):] = 0; x = np.fft.irfft(f, n, axis=0)
        if not stereo: x[:, 1] = x[:, 0]
        return (x / abs(x).max() * 20000).astype('<i2')
    snd = dict(st=noise(1, 1), mono=noise(1, 0), dullst=noise(1, 1, 6000), dull=noise(1, 0, 6000), st5=noise(5, 1), st10=noise(10, 1), long=noise(20, 1))
    want = dict(mono=dict(st=0, mono=0, dullst=0, dull=0, st5=0, st10=0, long=1), stereo=dict(st=4, mono=0, dullst=4, dull=0, st5=4, st10=0, long=1),
                full=dict(st=6, mono=2, dullst=4, dull=0, st5=4, st10=0, long=1))
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td); data = {}
        for k, x in snd.items(): x.tofile(td / 'x.raw'); sh('-f', 's16le', '-ar', '44100', '-ac', '2', '-i', str(td / 'x.raw'), str(td / 'x.wav')); data[k] = (td / 'x.wav').read_bytes()
        cv.VFSI = type('V', (), {'read': lambda self, n: data[n]})()
        for mode in want:
            cv.EFFECTS = mode; cv.G = cv.Game(); cv.G.files = [dict(kind='pcm', src=k, id=i) for i, k in enumerate(snd)]
            cv.convert_assets(td / 'out'); got = {f['src']: f['fmt'] for f in cv.G.files}
            assert got == want[mode], (mode, got)
            for f in cv.G.files:
                size = (td / 'out' / f['path']).stat().st_size; rate = {0: 22050, 1: 11025, 2: 44100}[f['fmt'] & 3]; s = len(snd[f['src']]) / 44100
                assert abs(size - s * rate * (4 if f['fmt'] & 4 else 2)) < 16 and size <= cv.EFFECT_BYTES, (mode, f['src'], size)
    cv.EFFECTS = 'mono'

def test_long_sound_is_not_mirrored():
    """a 9 kHz tone cannot exist at 11 kHz: the pair average before mirrored it to 2025 Hz"""
    cv = conv()
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td); sh('-f', 'lavfi', '-i', 'sine=frequency=9000:sample_rate=44100:duration=16', '-af', 'volume=6', str(td / 'x.wav')); d = (td / 'x.wav').read_bytes()
        cv.VFSI = type('V', (), {'read': lambda self, n: d})(); cv.G = cv.Game(); cv.G.files = [dict(kind='pcm', src='x', id=0)]; cv.convert_assets(td / 'out')
        y = np.fromfile(td / 'out' / cv.G.files[0]['path'], '<i2').astype(float); s = np.frombuffer(d[-2 * 44100:], '<i2').astype(float)
        say(f'9 kHz tone of {np.sqrt((s ** 2).mean()):.0f} rms in a long sound leaves {np.sqrt((y ** 2).mean()):.1f} rms')
        assert cv.G.files[0]['fmt'] == 1 and np.sqrt((y ** 2).mean()) < 0.02 * np.sqrt((s ** 2).mean())

def test_defaults():
    """what a conversion without settings does (owner 2026-12-28): music 64 kbit/s, effects stereo"""
    env = {k: v for k, v in os.environ.items() if k not in ('RENPY_MUSIC_KBPS', 'RENPY_EFFECTS')}
    env.update(MUSIC_KBPS='loud', EFFECTS='3')          # other programs' names (pspurp hands its whole environment over)
    r = subprocess.run([sys.executable, '-I', '-c', f'import sys; sys.path.insert(0, {str(HERE)!r}); import convert as c; print(c.MUSIC_KBPS, c.EFFECTS)'], env=env, capture_output=True, text=True)
    assert r.stdout.split() == ['64', 'stereo'], r.stdout + r.stderr

def test_settings():
    cv = conv(); assert cv.audio_args('mp3') == cv.AUDIO_ARGS['mp3'] and cv.audio_args('voice') == cv.AUDIO_ARGS['voice']
    cv.MUSIC_KBPS = 128; assert '128k' in cv.audio_args('mp3') and '48k' in cv.audio_args('voice') and '64k' not in cv.audio_args('mp3'); cv.MUSIC_KBPS = 64
    for a in (['--music-kbps', '500'], ['--music-kbps', 'x'], ['--effects', 'loud']):
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), *a, '/nonexistent', '/nonexistent2'], capture_output=True, text=True)
        assert r.returncode == 1 and a[0] in r.stderr and 'Traceback' not in r.stderr, r.stderr
    for k in ('RENPY_MUSIC_KBPS', 'RENPY_EFFECTS'):
        r = subprocess.run([sys.executable, '-I', str(HERE / 'convert.py'), '/nonexistent', '/nonexistent2'], env={**os.environ, k: 'loud'}, capture_output=True, text=True)
        assert r.returncode == 1 and k in r.stderr and 'Traceback' not in r.stderr, r.stderr
    assert '#define SCRIPT_FORMAT 9 ' in (HERE / 'psp/vn.c').read_text()

if __name__ == '__main__':
    bad = 0
    for k, f in list(globals().items()):
        if k.startswith('test_'):
            try: f(); print('ok', k)
            except AssertionError as e: bad += 1; print('FAIL', k, 'line', e.__traceback__.tb_next.tb_lineno if e.__traceback__.tb_next else '?', e)
    sys.exit(bad > 0)
