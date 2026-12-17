import numpy as np, sys
from feat import *
from export import forward_ref
clips = list(np.load('clips.npy', allow_pickle=True))
SUB = lambda a, b, w: [(f, f + w) for f in range(a, b, w)]
BANDS = {'KO': SUB(2000, 6000, 1000), 'AO': SUB(3500, 7900, 1100)}
frq = np.fft.rfftfreq(WIN_SAMPLES, 1 / FS)
def band_e(w, b): S = np.abs(np.fft.rfft(w))**2; return S[(frq >= b[0]) & (frq < b[1])].sum()
bgref = {k: [] for k in BANDS}
for c in clips:
    if c['pre'] == 'BG':
        for s0 in range(0, c['x'].shape[1] - WIN_SAMPLES, 4000):
            for k, bl in BANDS.items(): bgref[k].append([band_e(c['x'][0, s0:s0+WIN_SAMPLES], b) for b in bl])
bgref = {k: np.percentile(np.array(v), 90, axis=0) for k, v in bgref.items()}
Q, Dq = np.load(sys.argv[1], allow_pickle=True); P = []
for c in clips:
    if c['pre'] not in ('KO', 'AO'): continue
    for s0 in range(0, c['x'].shape[1] - WIN_SAMPLES, 2000):
        w = c['x'][0, s0:s0+WIN_SAMPLES]
        snr = max(10*np.log10((np.array([band_e(w, b) for b in BANDS[k]]) / bgref[k]).max()) for k in BANDS)
        if snr < 2:
            lg = forward_ref(logmel(w), Q, Dq); p = np.exp(lg - lg.max()); P.append(p / p.sum())
P = np.array(P)
print(f'{sys.argv[1]}: {len(P)} gap windows | single-check HA >= 0.5: {100*(P[:,3]>=.5).mean():.1f}%  >= 0.8: {100*(P[:,3]>=.8).mean():.1f}%')
