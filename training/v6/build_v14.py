"""v14 data = v13 (24 classes) + house flies into FL: 2 clips from the user + 6 Freesound recordings.
Held out (fold 0), whole recordings: user clip ハエ0 and dobroide. Speed copies 0.88 / 1.14 = other wing-beat rates."""
import numpy as np, json, subprocess, sys, glob, os
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import *
C = json.load(open('items13.json')); CLS = C['CLS']; FL = CLS.index('FL')
items = list(np.load('items13.npy', allow_pickle=True))
def load(p, speed=1.0):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', p, '-ac', '1', '-ar', str(int(48000 / speed)), '-f', 'f32le', '-'], capture_output=True).stdout
    return decimate(np.frombuffer(raw, np.float32).copy())     # the board's own filter
F = {'/home/claude/hae/up/u001.wav': 0, '/home/claude/hae/up/u002.wav': 1}
for i, p in enumerate(sorted(glob.glob('/home/claude/edgeai/mosq/fs/house fly/*'))): F[p] = 0 if 'dobroide' in p else 1 + i % 3
n = {}
for p, fold in F.items():
    for sp in (0.88, 1.0, 1.14):
        x = load(p, sp); ref = np.percentile([np.mean(x[o:o+8000]**2) for o in range(0, len(x) - 8000, 1600)], 95)
        for a in range(0, max(1, len(x) - 16000), 96000):
            s = x[a:a + 96000 + 16000]
            if len(s) < 16000: continue
            offs = np.arange(0, len(s) - WIN_SAMPLES + 1, 1600); e = np.array([np.mean(s[o:o+WIN_SAMPLES]**2) for o in offs]); act = offs[e >= 0.1 * ref]
            if not len(act): continue
            s = s / (np.abs(s).max() + 1e-9) * 0.5; nm = os.path.basename(p)[:12]
            if fold == 0 and sp != 1: items.append(dict(x=s.astype(np.float16), cls=FL, fold=9, src='fly', name=f'{nm}@{a}x{sp}', mic=False, act=act))   # final model only
            else: items.append(dict(x=s.astype(np.float16), cls=FL, fold=fold, src='fly', name=f'{nm}@{a}x{sp}', mic=False, act=act))
            n[(nm, fold)] = n.get((nm, fold), 0) + 1
np.save('items14.npy', np.array(items, dtype=object), allow_pickle=True)
C['NEW'] = []; C['SPECIES'] = sorted(set(C['SPECIES'] + [FL])); json.dump(C, open('items14.json', 'w')); print(n, len(items))
