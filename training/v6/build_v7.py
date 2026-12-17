"""v7 = v6 data + Japanese cicada species and 2 beetles from 虫音声.zip. File 1 of each species -> groups 1-3, file 2 -> group 0 (held out)."""
import numpy as np, subprocess, sys, zlib
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import *
OLD = ['BG', 'KO', 'AO', 'HA', 'FL', 'KT', 'SE', 'BI', 'FR', 'HV', 'MA', 'RW']
CLS = ['BG', 'KO', 'AO', 'HA', 'FL', 'KT', 'SE', 'AB', 'KU', 'TK', 'NI', 'HI', 'MI', 'KN', 'KG', 'BI', 'FR', 'HV', 'MA', 'RW']
NEW = {'AB': 'セミ/アブラゼミ/アブラゼミ', 'KU': 'セミ/クマゼミ/クマゼミ', 'TK': 'セミ/ツクツクボウシ/ツクツクボウシ', 'NI': 'セミ/ニイニイゼミ/ニイニイゼミ',
       'HI': 'セミ/ヒグラシ/ヒグラシ', 'MI': 'セミ/ミンミンゼミ/ミンミンゼミ', 'KN': 'カナブン/カナブン', 'KG': 'コガネムシ/コガネムシ'}
items = list(np.load('items.npy', allow_pickle=True))
for it in items: it['cls'] = CLS.index(OLD[it['cls']])
def load(p):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', p, '-ac', '1', '-ar', '16000', '-f', 'f32le', '-'], capture_output=True).stdout
    return np.frombuffer(raw, np.float32).copy()
def active(x, hop=4000):
    offs = np.arange(0, len(x) - WIN_SAMPLES + 1, hop); e = np.array([np.mean(x[o:o+WIN_SAMPLES]**2) for o in offs])
    return offs[e >= 0.03 * np.percentile(e, 95)]
R = '/home/claude/edgeai/mushi_raw/虫音声/'
for c, stem in NEW.items():
    for i, d in ((1, '１'), (2, '２')):
        name = stem.split('/')[-1] + d
        x = load(R + stem + d + '.mp3'); x = x / (np.max(np.abs(x)) + 1e-9) * 0.5
        fold = 0 if i == 2 else 1 + zlib.crc32(name.encode()) % 3
        items.append(dict(x=x.astype(np.float16), cls=CLS.index(c), fold=fold, src='mushi', name=name, mic=False, act=active(x)))
        print(c, name, f'{len(x)/16000:.1f} s, {len(items[-1]["act"])} active windows, group {fold}')
np.save('items7.npy', np.array(items, dtype=object), allow_pickle=True); print(len(items), 'items')
