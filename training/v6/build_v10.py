"""v10 data = v7 data (20 classes, same as the model in firmware v13) + トノサマバッタ (TO) + ショウリョウバッタ (SH).
Segments come from /home/claude/edgeai/batta/segments.json (real-time insect sound only).
Held-out split (group 0) is by SOURCE, never by random cuts of the same take:
  SH: male free flight (video S2) + female free flight (S4) held out, tethered S1/S3 for training
  TO: Wikimedia reference recording held out, NHM London recording for training
python3 build_v10.py  -> items10.npy, items10.json"""
import numpy as np, json, subprocess, sys
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import *
OLD = ['BG', 'KO', 'AO', 'HA', 'FL', 'KT', 'SE', 'AB', 'KU', 'TK', 'NI', 'HI', 'MI', 'KN', 'KG', 'BI', 'FR', 'HV', 'MA', 'RW']
CLS = OLD[:15] + ['TO', 'SH'] + OLD[15:]
items = list(np.load('items7.npy', allow_pickle=True))
for it in items: it['cls'] = CLS.index(OLD[it['cls']])
B = '/home/claude/edgeai/batta/'
SEG = json.load(open(B + 'segments.json'))
LAB = {'acrida_flight': 'SH', 'locusta_song': 'TO', 'background': 'BG'}
HOLD = {'restored/acrida_videos2_slowpart_realtime_48k.wav': 0, 'restored/acrida_videos4_slowpart_realtime_48k.wav': 0, 'locusta_reference.wav': 0}
def load(p, a, b, speed=1.0):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-ss', str(a), '-t', str(b - a), '-i', B + p, '-ac', '1', '-ar', str(int(round(16000 / speed))),
                          '-f', 'f32le', '-'], capture_output=True).stdout
    return np.frombuffer(raw, np.float32).copy()
count = {}
for s in SEG:
    lab = LAB.get(s['label'])
    if not lab or abs(float(s.get('speed_factor', 1.0)) - 1.0) > 1e-6: continue     # only real-time audio
    x = load(s['file'], float(s['start_s']), float(s['end_s']))
    if len(x) < 8000: continue
    if len(x) < WIN_SAMPLES: x = np.pad(x, (0, WIN_SAMPLES - len(x)))
    x = x / (np.abs(x).max() + 1e-9) * 0.5
    offs = np.arange(0, len(x) - WIN_SAMPLES + 1, 1600)
    e = np.array([np.mean(x[o:o+WIN_SAMPLES]**2) for o in offs])
    act = offs if lab == 'BG' else offs[e >= 0.1 * np.percentile(e, 95)]
    fold = HOLD.get(s['file'], 1 + int(float(s['start_s'])) % 3)
    items.append(dict(x=x.astype(np.float16), cls=CLS.index(lab), fold=fold, src='batta-' + s['file'][:8], name=f"{s['file']}@{s['start_s']}",
                      mic=False, act=act))
    count[(lab, fold == 0)] = count.get((lab, fold == 0), 0) + len(x) / 16000
print({f'{k[0]} {"held-out" if k[1] else "train"}': f'{v:.1f} s' for k, v in sorted(count.items())})
np.save('items10.npy', np.array(items, dtype=object), allow_pickle=True)
FO = CLS.index('BI')
json.dump(dict(CLS=CLS, FIRST_OTHER=FO, SPECIES=list(range(7, 15)) + [CLS.index('TO'), CLS.index('SH')],
               T=[0, .98, .98, .95, .95, .95, .95, .9] + [.8] * 7 + [.9, .9] + [.5] * 5, NEW=['TO', 'SH']), open('items10.json', 'w'))
print(CLS, 'first other', FO, len(items), 'items')
