"""v13 data = v12 (23 classes) + カメムシ KM: 35 clips cut from ONE 3-minute recording .
Held out (fold 0): the last 7 consecutive clips.
The 4 older clips (wing flapping, look like bees / grasshoppers) are left out on purpose."""
import numpy as np, json, subprocess, sys, glob
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import *
C = json.load(open('items12.json')); OLD = C['CLS']; i = OLD.index('BI')
CLS = OLD[:i] + ['KM'] + OLD[i:]
items = list(np.load('items12.npy', allow_pickle=True))
for it in items: it['cls'] = CLS.index(OLD[it['cls']])
def load(p):   # 48 kHz -> the board's own filter (decimate): it folds sound just above 8 kHz back down, ffmpeg does not
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', p, '-ac', '1', '-ar', '48000', '-f', 'f32le', '-'], capture_output=True).stdout
    return decimate(np.frombuffer(raw, np.float32).copy())
def add(x, fold, src, nm):
    x = x[800:-800]                                      # mp3 fade at the cut
    x = x / (np.abs(x).max() + 1e-9) * 0.5
    offs = np.arange(0, len(x) - WIN_SAMPLES + 1, 1600); e = np.array([np.mean(x[o:o+WIN_SAMPLES]**2) for o in offs])
    items.append(dict(x=x.astype(np.float16), cls=CLS.index('KM'), fold=fold, src=src, name=nm, mic=False, act=offs[e >= 0.1 * np.percentile(e, 95)]))
F = sorted(glob.glob('/home/claude/kame/up/*.wav')); assert len(F) == 35
for k, f in enumerate(F): add(load(f), 0 if k >= 28 else 1 + k % 3, 'kame-long', f'kamemushi_{k:03d}')
np.save('items13.npy', np.array(items, dtype=object), allow_pickle=True)
FO = CLS.index('BI')
json.dump(dict(CLS=CLS, FIRST_OTHER=FO, SPECIES=C['SPECIES'] + [CLS.index('KM')], T=C['T'][:FO - 1] + [.7] + C['T'][FO - 1:], NEW=['KM']), open('items13.json', 'w'))
print(CLS, FO, len(items), 'KM windows', sum(len(i['act']) for i in items if i['cls'] == CLS.index('KM')))
