#!/usr/bin/env python3
"""Build the sounds that don't come from Mechvibes.
usage: extra-packs.py KBSIM_CHECKOUT DAKTILO_CHECKOUT OUT_DIR     (needs ffmpeg and numpy)"""
import os, subprocess, sys
import numpy as np

kbsim, daktilo, out = sys.argv[1:4]
SR, MS, N = 48000, 48, 5760  # 120 ms per click
rng = np.random.default_rng(1)

def load(path):
    """One recording, starting 2 ms before its main hit, peak 1. Also returns the original peak."""
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', 'file:' + path,
                                   '-ac', '2', '-ar', str(SR), '-f', 'f32le', '-'])
    x = np.frombuffer(raw, 'f4').reshape(-1, 2)
    m = abs(x).max(1)
    return x[max(0, int(np.argmax(m > .35 * m.max())) - 2 * MS):] / m.max(), m.max()

def fit(x):
    x = x[:N].copy()
    x[:MS // 2] *= np.linspace(0, 1, MS // 2)[:, None]
    f = len(x) * 2 // 5
    x[-f:] *= (np.cos(np.linspace(0, np.pi, f)) / 2 + .5)[:, None]
    return np.pad(x, ((0, N - len(x)), (0, 0)))

def vary(x, count):
    """Takes that differ slightly in pitch and level."""
    for rate in np.linspace(.95, 1.05, count):
        t = np.arange(0, len(x) - 1, rate)
        y = np.stack([np.interp(t, np.arange(len(x)), c) for c in x.T], 1)
        yield fit(y) * rng.uniform(.85, 1)

def save(name, level=1, **pools):
    os.makedirs(f'{out}/{name}', exist_ok=True)
    for pool, takes in pools.items():
        a = np.clip(np.array(takes) * level, -1, 1)
        (a * 32767).astype('<i2').tofile(f'{out}/{name}/{pool}.s16')
    print(f'{name:12}', {p: (len(t), round(float(abs(np.array(t)).max() * level), 2)) for p, t in pools.items()})

def recorded(name, limits=((.5, .5), (.08, .3), (.4, .62), (.1, .35)), **files):
    """Levels follow the recordings, within limits, relative to the normal key press."""
    ref, pools = None, {}
    for (pool, paths), (lo, hi) in zip(files.items(), limits):
        takes = [load(p) for p in paths]
        level = np.median([p for _, p in takes])
        ref = ref or level
        gain = np.clip(.5 * level / ref, lo, hi)
        pools[pool] = [v * gain for x, _ in takes for v in vary(x, max(5, 12 // len(takes)))]
    save(name, **pools)

for name, d in {'alpaca': 'alpaca', 'black-ink': 'blackink', 'alps': 'bluealps', 'box-navy': 'boxnavy',
                'buckling': 'buckling', 'cream': 'cream', 'holy-panda': 'holypanda',
                'red-ink': 'redink', 'turquoise': 'turquoise'}.items():
    d = f'{kbsim}/src/assets/audio/{d}/'
    big = 'SPACE', 'ENTER', 'BACKSPACE'
    recorded(name, key_down=[f'{d}press/GENERIC_R{i}.mp3' for i in range(5)],
             key_up=[d + 'release/GENERIC.mp3'],
             big_down=[f'{d}press/{b}.mp3' for b in big], big_up=[f'{d}release/{b}.mp3' for b in big])

d = daktilo + '/sounds/'
recorded('typewriter', key_down=[d + 'keydown.mp3'], key_up=[d + 'keyup.mp3'],
         big_down=[d + 'keystroke.mp3'], big_up=[d + 'keyup.mp3'])

# --- synthesized; these ring longer than a switch, so they play at a lower level ---
t = np.arange(N) / SR

def tone(freq, decay_ms, level):
    """Sine with a (possibly moving) frequency, slightly off-center in stereo."""
    y = np.sin(2 * np.pi * np.cumsum(np.broadcast_to(freq, N)) / SR) * np.exp(-t * 1000 / decay_ms)
    pan = rng.uniform(-.15, .15)
    return y[:, None] * np.array([1 - pan, 1 + pan]) * level

def thump(level, hz, ms):  # short filtered noise
    k = np.exp(-np.arange(400) * 2 * np.pi * hz / SR)
    y = np.convolve(rng.normal(size=N), k / k.sum())[:N] * np.exp(-t * 1000 / ms)
    return (y / abs(y).max() * level)[:, None] * np.ones(2)

def bubble(f, level):
    return tone(f * (1 + 1.6 * (1 - np.exp(-t / .03))), 22, level)

def wood(f, level):
    return tone(f, 14, .7 * level) + tone(f * 2.71, 5, .3 * level) + thump(.2 * level, 3000, 2)

def retro(f, level):
    f = f * np.where(t < .025, 1, 1.5)  # two-note blip
    return np.tanh(4 * tone(f, 1e9, 1)) * (np.exp(-t * 1000 / 28) * level)[:, None]

def kalimba(f, level):
    return tone(f, 60, .75 * level) + tone(f * 5.4, 10, .15 * level) + thump(.12 * level, 2500, 3)

jitter = lambda f: f * 2 ** rng.uniform(-.12, .12)
penta = lambda base, n: [base * 2 ** ((12 * (i // 5) + (0, 2, 4, 7, 9)[i % 5]) / 12) for i in range(n)]
save('bubble', 0.45, key_down=[fit(bubble(jitter(480), .45)) for _ in range(24)],
     key_up=[fit(bubble(jitter(900), .08)) for _ in range(12)],
     big_down=[fit(bubble(jitter(270), .5)) for _ in range(12)],
     big_up=[fit(bubble(jitter(520), .1)) for _ in range(12)])
save('wood', 0.7, key_down=[fit(wood(jitter(880), .45)) for _ in range(24)],
     key_up=[fit(wood(jitter(1250), .07)) for _ in range(12)],
     big_down=[fit(wood(jitter(520), .5)) for _ in range(12)],
     big_up=[fit(wood(jitter(800), .09)) for _ in range(12)])
save('retro', 0.65, key_down=[fit(retro(f, .2)) for f in penta(440, 8)],
     key_up=[fit(thump(.03, 2000, 3)) for _ in range(6)],
     big_down=[fit(retro(f, .24)) for f in penta(220, 4)],
     big_up=[fit(thump(.04, 1200, 3)) for _ in range(6)])
save('kalimba', 0.42, key_down=[fit(kalimba(f, .42)) for f in penta(523.25, 10)],
     key_up=[fit(thump(.03, 1500, 3)) for _ in range(6)],
     big_down=[fit(kalimba(f, .5)) for f in penta(261.63, 5)],
     big_up=[fit(thump(.04, 1000, 3)) for _ in range(6)])
