"""v8 data = v7 data + InsectSound1000 pick (Japanese species only). python3 build_v8.py <insectsound_pick.zip>
Classes: insects first, then the 5 'other sound' classes (BI FR HV MA RW). Writes items8.npy + items8.json."""
import numpy as np, sys, zipfile, io, csv, json, zlib, re
from scipy.io import wavfile
from scipy.signal import resample_poly
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import *
OLD = ['BG', 'KO', 'AO', 'HA', 'FL', 'KT', 'SE', 'AB', 'KU', 'TK', 'NI', 'HI', 'MI', 'KN', 'KG', 'BI', 'FR', 'HV', 'MA', 'RW']
# InsectSound1000 species -> class (European-only stink bugs Palomena / Rhaphigaster are NOT used)
IS_MAP = {'Halyomorpha_halys': 'KM', 'Nezara_viridula': 'KM',          # クサギカメムシ, ミナミアオカメムシ -> カメムシ
          'Coccinella_septempunctata': 'TN',                            # ナナホシテントウ
          'Bombus_terrestris': 'MB',                                    # セイヨウオオマルハナバチ
          'Episyrphus_balteatus': 'HR',                                 # ホソヒラタアブ
          }
# Not used: aphid, whitefly, fungus gnat, aphid midge, tomato leafminer - their clips are mostly contact / walking
# noise picked up by a mic right on the plant; the board at 20-40 cm cannot hear them fly.
NEW = ['KM', 'TN', 'MB', 'HR']
NOISE_RMS = 2.2e6               # MEMS self-noise level in levels.csv units (median of the quietest clips)
CLS = OLD[:15] + NEW + OLD[15:]
items = list(np.load('items7.npy', allow_pickle=True))
for it in items: it['cls'] = CLS.index(OLD[it['cls']])
z = zipfile.ZipFile(sys.argv[1]); lv = {r['file']: r for r in csv.DictReader(io.StringIO(z.read('levels.csv').decode()))}
count = {}; noise = []
for name, r in lv.items():
    sp = r['species']
    if sp not in IS_MAP: continue
    if float(r['rms']) < 2.6e6:                                          # only the lab mic's own hiss: teach 'this is NOT an insect'
        sr, x = wavfile.read(io.BytesIO(z.read(name))); x = x.astype(np.float32) / 32768
        noise.append(dict(x=x.astype(np.float16), cls=0, fold=zlib.crc32(name.encode()) % 4, src='is1000-noise', name=name, mic=False,
                          act=np.arange(0, len(x) - WIN_SAMPLES + 1, 4000)))
        continue
    if float(r['rms']) < 4e6: continue                                   # unclear: neither insect nor clean noise
    sr, x = wavfile.read(io.BytesIO(z.read(name))); x = x.astype(np.float32) / 32768
    if sr != 16000: x = resample_poly(x, 16000, sr).astype(np.float32)
    if len(x) < WIN_SAMPLES: x = np.pad(x, (0, WIN_SAMPLES - len(x)))
    floor = NOISE_RMS / float(r['peak']) * 30000 / 32768               # mic noise level in this normalised clip
    offs = np.arange(0, len(x) - WIN_SAMPLES + 1, 2000)
    act = np.array([o for o in offs if np.sqrt(np.mean(x[o:o+WIN_SAMPLES]**2)) >= 2 * floor])
    if not len(act): continue
    date = re.findall(r'20\d\d[-_]?\d\d[-_]?\d\d', r['original_name']) or [r['original_name']]
    items.append(dict(x=x.astype(np.float16), cls=CLS.index(IS_MAP[sp]), fold=(sp, date[0]), src='is1000', name=name, mic=False,
                      act=act, level=float(r['rms'])))
    count[sp] = count.get(sp, 0) + 1
# folds by recording night, round-robin per species so every species has a held-out night (group 0)
nights = {}
for it in items:
    if isinstance(it['fold'], tuple): nights.setdefault(it['fold'][0], set()).add(it['fold'][1])
order = {sp: {d: i % 4 for i, d in enumerate(sorted(ds, key=lambda d: zlib.crc32(d.encode())))} for sp, ds in nights.items()}
for it in items:
    if isinstance(it['fold'], tuple): it['fold'] = order[it['fold'][0]][it['fold'][1]]
print(count); print(len(noise), 'lab-mic noise clips as background'); items += noise
for k in NEW:
    f = sorted(set(i['fold'] for i in items if CLS[i['cls']] == k)); print(k, 'folds', f)
np.save('items8.npy', np.array(items, dtype=object), allow_pickle=True)
FO = CLS.index('BI')
json.dump(dict(CLS=CLS, FIRST_OTHER=FO, SPECIES=list(range(7, 15)),
               T=[0, .98, .98, .95, .95, .95, .95, .9] + [.8] * 7 + [.9] * len(NEW) + [.5] * 5, NEW=NEW), open('items8.json', 'w'))
print(len(items), 'items;', len(CLS), 'classes')
