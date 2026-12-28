#!/usr/bin/env python3
"""Turn a Mechvibes v2 pack (config.json + sound.ogg) into a clickysound sound.
usage: add-pack.py PACK_DIR OUT_DIR [DAMP_HZ DAMP_MS]     (needs ffmpeg and numpy)
DAMP_HZ DAMP_MS: muffle it, cutting treble above DAMP_HZ and fading the ring over DAMP_MS"""
import json, os, subprocess, sys
import numpy as np

src, out = sys.argv[1:3]
damp_hz, damp_ms = map(float, sys.argv[3:5] or (0, 0))
MS, N = 48, 5760  # samples per ms, samples per click (120 ms) at 48 kHz
raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', src + '/sound.ogg',
                               '-ac', '2', '-ar', '48000', '-f', 'f32le', '-'])
audio = np.frombuffer(raw, 'f4').reshape(-1, 2)
if damp_hz:  # 2nd-order Butterworth low-pass
    f = 1j * np.fft.rfftfreq(len(audio), 1 / 48000) / damp_hz
    audio = np.fft.irfft(np.fft.rfft(audio, axis=0) / (f * f + 2 ** .5 * f + 1)[:, None],
                         len(audio), axis=0).astype('f4')
defs = json.load(open(src + '/config.json'))['definitions']
BIG = {'Space', 'Enter', 'Backspace', 'Tab', 'ShiftLeft', 'ShiftRight', 'CapsLock'}
KEY = {k for k in defs if len(k) == 4 and k.startswith('Key') or k.startswith('Digit')} | {
    'Comma', 'Period', 'Slash', 'Semicolon', 'Quote', 'Minus', 'Equal', 'BracketLeft', 'BracketRight'}

def cut(span, up):
    """-> (clean, click, peak)"""
    x = audio[int(span[0] * MS):int(span[1] * MS)]
    m = abs(x).max(1)
    peak = m.max()
    hit = int(np.argmax(m > .35 * peak))
    clean = (len(x) - hit > 8 * MS                        # not cut off
             and m[hit + 55 * MS:].max(initial=0) < .4 * peak  # no second click
             and not (up and hit < 5 * MS))               # not the end of the press
    x = x[max(0, hit - 2 * MS):][:N].copy()               # skip pre-travel: no delay
    if damp_ms:
        x *= np.exp(-np.maximum(0, np.arange(len(x)) / MS - 6) / damp_ms)[:, None].astype('f4')
    x[:MS] *= np.linspace(0, 1, MS)[:, None]
    f = min(10 * MS, len(x) // 2)
    x[-f:] *= np.linspace(1, 0, f)[:, None]
    y = np.zeros((N, 2), 'f4')
    y[:len(x)] = x
    return clean, y, peak

os.makedirs(out, exist_ok=True)
gain = None
for name, keys in ('key', KEY), ('big', BIG):
    for up, ev in enumerate(('down', 'up')):
        takes = [cut(defs[k]['timing'][up], up) for k in sorted(keys) if k in defs]
        good = [t for t in takes if t[0]]
        good = good if len(good) >= 2 else takes
        med = np.median([p for _, _, p in good])
        gain = gain or .5 / med                           # same loudness for every pack
        clicks = np.array([y * (med / p) ** .7 * gain for _, y, p in good])
        (np.clip(clicks, -1, 1) * 32767).astype('<i2').tofile(f'{out}/{name}_{ev}.s16')
        print(f'{os.path.basename(out):10} {name}_{ev:4} {len(good):2}/{len(takes)} takes, level {med * gain:.2f}, max {abs(clicks).max():.2f}')
