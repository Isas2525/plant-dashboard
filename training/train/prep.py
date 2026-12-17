import numpy as np, glob, os, re
from scipy.io import wavfile
from feat import *
SRC = '/home/claude/edgeai/rec/ot_upload'
CLASSES = ['BG', 'KO', 'AO', 'HA']            # BG = background + other
HA_USE = {2: 1, 6: 1, **{n: (n-9) % 4 for n in range(9, 17)}}   # file no -> piece
def piece_fold(pre, n):
    if pre == 'BG': return f'BG{(n-1)//4}', (n-1)//4
    if pre == 'OT': return f'OT{(n-1)//6}', (n-1)//6
    if pre == 'KO': p = (n-1) % 4; return f'KO{p}', p
    if pre == 'AO': p = (n-1) % 6; return f'AO{p}', p % 4
    if pre == 'HA': p = HA_USE[n]; return f'HA{p}', p
clips = []
for f in sorted(glob.glob(f'{SRC}/*.WAV')):
    pre, n = re.match(r'([A-Z]{2})(\d+)', os.path.basename(f)).groups(); n = int(n)
    if pre == 'HA' and n not in HA_USE: continue
    sr, x = wavfile.read(f); x = x.astype(np.float32) / 32768
    x = x[int(0.5*sr):len(x) - int(0.2*sr)]          # drop start-up pop and end
    chans = np.stack([decimate(x.mean(1))] + [decimate(x[:, c]) for c in range(4)])   # [mean, ch0..3] at 16 kHz
    piece, fold = piece_fold(pre, n)
    clips.append(dict(name=os.path.basename(f)[:-4], pre=pre, label=0 if pre in ('BG','OT') else CLASSES.index(pre), piece=piece, fold=fold, x=chans))
# band energy gate: keep insect windows where the insect is clearly audible
SUB = lambda a, b, w: [(f, f + w) for f in range(a, b, w)]
BANDS = {'KO': SUB(2000, 6000, 1000), 'AO': SUB(3500, 7900, 1100), 'HA': SUB(250, 2050, 450)}   # gate on the loudest sub-band
fr = np.fft.rfftfreq(WIN_SAMPLES, 1/FS)
def band_e(w, b): S = np.abs(np.fft.rfft(w))**2; return S[(fr >= b[0]) & (fr < b[1])].sum()
STEP = 4000
bgref = {k: [] for k in BANDS}
for c in clips:
    if c['pre'] == 'BG':
        for s in range(0, c['x'].shape[1] - WIN_SAMPLES, STEP):
            for k, bl in BANDS.items(): bgref[k].append([band_e(c['x'][0, s:s+WIN_SAMPLES], b) for b in bl])
bgref = {k: np.percentile(np.array(v), 90, axis=0) for k, v in bgref.items()}   # loud end of background, per sub-band
starts, meta = [], []
for ci, c in enumerate(clips):
    kept = tot = 0
    for s in range(0, c['x'].shape[1] - WIN_SAMPLES, STEP):
        tot += 1
        if c['pre'] in BANDS:
            e = np.array([band_e(c['x'][0, s:s+WIN_SAMPLES], b) for b in BANDS[c['pre']]])
            if 10*np.log10((e / bgref[c['pre']]).max()) < 5: continue
        kept += 1; starts.append((ci, s))
    c['kept'] = (kept, tot)
summary = {}
for c in clips:
    k = c['pre']; a, b = summary.get(k, (0, 0)); summary[k] = (a + c['kept'][0], b + c['kept'][1])
for c in clips:
    if c['pre'] in BANDS: print(f"{c['name']} kept {c['kept'][0]:2d}/{c['kept'][1]} windows")
print({k: f'{a}/{b}' for k, (a, b) in summary.items()})
np.save('clips.npy', np.array(clips, dtype=object), allow_pickle=True); np.save('starts.npy', np.array(starts))
