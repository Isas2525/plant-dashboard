"""v9 data = v7 data (20 classes) + mosquito (HumBug dev + Freesound) + house fly (Freesound, merged into FL 'fly').
Writes items9.npy / items9.json. Mosquito gets a new class MO right after the insects."""
import numpy as np, csv, glob, os, subprocess, zlib, json, sys
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import *
OLD = ['BG', 'KO', 'AO', 'HA', 'FL', 'KT', 'SE', 'AB', 'KU', 'TK', 'NI', 'HI', 'MI', 'KN', 'KG', 'BI', 'FR', 'HV', 'MA', 'RW']
CLS = OLD[:15] + ['MO'] + OLD[15:]
items = list(np.load('items7.npy', allow_pickle=True))
for it in items: it['cls'] = CLS.index(OLD[it['cls']])
def load(p):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', p, '-ac', '1', '-ar', '16000', '-f', 'f32le', '-'], capture_output=True).stdout
    return np.frombuffer(raw, np.float32).copy()
def active(x, rel=0.08, hop=2000):
    if len(x) < WIN_SAMPLES: x = np.pad(x, (0, WIN_SAMPLES - len(x)))
    offs = np.arange(0, len(x) - WIN_SAMPLES + 1, hop); e = np.array([np.mean(x[o:o+WIN_SAMPLES]**2) for o in offs])
    return x, offs[e >= rel * np.percentile(e, 95)]
def add(x, cls, fold, src, name, rel=0.08):
    x = x / (np.abs(x).max() + 1e-9) * 0.5; x, act = active(x, rel)
    items.append(dict(x=x.astype(np.float16), cls=cls, fold=fold, src=src, name=name, mic=False, act=act))
rows = {r['id']: r for r in csv.DictReader(open('/mnt/user-data/uploads/46dd82c4-humbugdb_zenodo_0_0_2.csv'))}
R = '/home/claude/edgeai/mosq/'
n = {'MO': 0, 'BG': 0}
for f in sorted(glob.glob(R + 'dev/*/*.wav')):
    i = os.path.basename(f)[:-4]; r = rows[i]; sub = f.split('/')[-2]
    fold = zlib.crc32(i.encode()) % 4
    if sub == 'a' and r['sound_type'] == 'mosquito':                     # An. arabiensis, Tanzania, phone mic (clear tone)
        x = load(f)
        if len(x) >= 8000: add(x, CLS.index('MO'), fold, 'humbug', 'humbug_' + i); n['MO'] += 1
    elif r['sound_type'] in ('false_positive', 'background') and zlib.crc32(i.encode()) % 5 == 0:   # 20 % sample: not a mosquito
        x = load(f)
        for o in range(0, max(1, len(x) - 160000 + 1), 160000):         # long backgrounds -> 10 s pieces
            seg = x[o:o+160000]
            if len(seg) >= 8000: add(seg, 0, fold, 'humbug-bg', f'humbugbg_{i}_{o}', rel=0); n['BG'] += 1
FSD = R + 'fs/'
for f, c, fold in (('mosquito/462440__hectorsoto19__mosquito_01.wav', 'MO', 0), ('mosquito/662970__ianfsa__mosquito-1-edit.wav', 'MO', 1),
                   ('house fly/105235__dobroide__20100923buzz00.wav', 'FL', 0), ('house fly/20797__acclivity__flyloop.flac', 'FL', 1),
                   ('house fly/352057__kinoton__single-house-fly.wav', 'FL', 2), ('house fly/514468__psubhashish__housefly-buzzing-near-a-glass-door.wav', 'FL', 3),
                   ('house fly/711430__csigusz_foxoup__housefly-flying-away-02.flac', 'FL', 1), ('house fly/811281__audiomirage__flies-in-the-ointment.wav', 'FL', 2)):
    add(load(FSD + f), CLS.index(c), fold, 'freesound', os.path.basename(f), rel=0.15)
print(n, len(items), 'items')
np.save('items9.npy', np.array(items, dtype=object), allow_pickle=True)
FO = CLS.index('BI')
json.dump(dict(CLS=CLS, FIRST_OTHER=FO, SPECIES=list(range(7, 15)) + [CLS.index('MO')],
               T=[0, .98, .98, .95, .95, .95, .95, .9] + [.8] * 7 + [.9] + [.5] * 5, NEW=['MO']), open('items9.json', 'w'))
print(CLS, FO)
