"""v11 data = v10 (22 classes) + スズムシ SZ (one 50 s recording; last song block 36-47 s held out)."""
import numpy as np, json, subprocess, sys
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import *
C = json.load(open('items10.json')); OLD = C['CLS']
CLS = OLD[:OLD.index('BI')] + ['SZ'] + OLD[OLD.index('BI'):]
items = list(np.load('items10.npy', allow_pickle=True))
for it in items: it['cls'] = CLS.index(OLD[it['cls']])
raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', '/mnt/user-data/uploads/98e29e94-____________.mp3', '-ac', '1', '-ar', '16000', '-f', 'f32le', '-'], capture_output=True).stdout
x = np.frombuffer(raw, np.float32).copy()
def load(p):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', p, '-ac', '1', '-ar', '16000', '-f', 'f32le', '-'], capture_output=True).stdout
    return np.frombuffer(raw, np.float32).copy()
U = '/mnt/user-data/uploads/'
xa, xb = load(U + '0f5eda88-________.mp3'), load(U + 'eddd66db-____.mp3')
# Held-out test = a whole different recording (鈴虫音色.mp3, xb). Train = the other two recordings.
SEGS = [(x, a, b, 1 + i % 3, 'SZ', 'suzu1') for i, (a, b) in enumerate(((0.8, 9.0), (10.0, 19.0), (21.0, 27.0), (29.0, 35.0), (36.0, 47.0)))]
SEGS += [(xa, a, a + 7, 1 + i % 3, 'SZ', 'suzu2') for i, a in enumerate(range(0, 77, 7))]
SEGS += [(xb, 12.5, 17.5, 0, 'SZ', 'suzu3'), (xb, 32.5, 38.5, 0, 'SZ', 'suzu3'), (xb, 18.5, 31.5, 0, 'BG', 'suzu3-bg')]
for src, a, b, fold, lab, nm in SEGS:
    seg = src[int(a * 16000):int(b * 16000)]; seg = seg / (np.abs(seg).max() + 1e-9) * 0.5
    offs = np.arange(0, len(seg) - WIN_SAMPLES + 1, 1600); e = np.array([np.mean(seg[o:o+WIN_SAMPLES]**2) for o in offs])
    items.append(dict(x=seg.astype(np.float16), cls=CLS.index(lab), fold=fold, src=nm, name=f'{nm}@{a}', mic=False,
                      act=offs if lab == 'BG' else offs[e >= 0.1 * np.percentile(e, 95)]))
np.save('items11.npy', np.array(items, dtype=object), allow_pickle=True)
FO = CLS.index('BI'); T = C['T'][:FO] + [.9] + C['T'][FO:]
json.dump(dict(CLS=CLS, FIRST_OTHER=FO, SPECIES=C['SPECIES'] + [CLS.index('SZ')], T=T, NEW=['SZ']), open('items11.json', 'w'))
print(CLS, FO, len(items))
