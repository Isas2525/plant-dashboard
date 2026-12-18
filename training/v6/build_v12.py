"""v12 data = v11 (23 classes) + 3rd トノサマバッタ recording (held out) + 2 'バッタ' recordings into KT (grasshopper/katydid)."""
import numpy as np, json, subprocess, sys
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import *
C = json.load(open('items11.json')); CLS = C['CLS']
items = list(np.load('items11.npy', allow_pickle=True))
U = '/mnt/user-data/uploads/'
def load(p):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', U + p, '-ac', '1', '-ar', '16000', '-f', 'f32le', '-'], capture_output=True).stdout
    return np.frombuffer(raw, np.float32).copy()
def add(seg, lab, fold, nm, rel=0.1):
    seg = seg / (np.abs(seg).max() + 1e-9) * 0.5
    if len(seg) < WIN_SAMPLES: seg = np.pad(seg, (0, WIN_SAMPLES - len(seg)))
    offs = np.arange(0, len(seg) - WIN_SAMPLES + 1, 1600); e = np.array([np.mean(seg[o:o+WIN_SAMPLES]**2) for o in offs])
    items.append(dict(x=seg.astype(np.float16), cls=CLS.index(lab), fold=fold, src=nm, name=nm, mic=False, act=offs if lab == 'BG' else offs[e >= rel * np.percentile(e, 95)]))
# トノサマバッタ #3: bursts found from the loudness envelope (gaps between them -> background)
x = load('78d26723-_______________.mp3'); fr = 800; env = np.sqrt(np.convolve(x**2, np.ones(fr) / fr, 'same'))
on = env > 0.35 * np.percentile(env, 99); n = 0
i = 0
while i < len(x):
    if on[i]:
        j = i
        while j < len(x) and on[j]: j += 1
        if j - i > 0.15 * 16000: add(x[max(0, i - 1600):j + 1600], 'TO', 0, f'tono3@{i/16000:.1f}'); n += 1
        i = j
    else: i += 1
print('tonosama #3 bursts:', n)
b1 = load('1e79ddec-________1.mp3'); add(b1[int(0.7 * 16000):int(9.3 * 16000)], 'KT', 0, 'batta1')       # held out
b0 = load('58ba52b5-_______.mp3')
for k, a in enumerate(range(0, 24, 6)): add(b0[a * 16000:(a + 6) * 16000], 'KT', 1 + k % 3, f'batta@{a}', rel=0.05)
np.save('items12.npy', np.array(items, dtype=object), allow_pickle=True)
json.dump(C, open('items12.json', 'w')); print(len(items), 'items')
