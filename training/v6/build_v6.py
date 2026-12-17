"""Collect every source into 16 kHz mono arrays with class, held-out group (fold) and active windows."""
import numpy as np, glob, os, re, csv, subprocess, zlib, sys
sys.path.insert(0, '/home/claude/edgeai/train')
from scipy.io import wavfile
from scipy.signal import resample_poly
from feat import decimate, WIN_SAMPLES
CLS = ['BG', 'KO', 'AO', 'HA', 'FL', 'KT', 'SE', 'BI', 'FR', 'HV', 'MA', 'RW']
items = []   # dict(x=float16 16k mono, cls, fold, src, name, act=start offsets of active 1 s windows, mic=True if recorded on Spresense)
def to16k(x, sr):
    x = x.astype(np.float32)
    if x.ndim > 1: x = x.mean(1)
    if sr != 48000:
        from math import gcd
        g = gcd(48000, sr); x = resample_poly(x, 48000 // g, sr // g).astype(np.float32)
    return decimate(x)
def readwav(f):
    try:
        sr, x = wavfile.read(f)
        if x.dtype == np.int16: x = x / 32768.0
        elif x.dtype == np.int32: x = x / 2147483648.0
        elif x.dtype == np.uint8: x = (x - 128) / 128.0
        return to16k(x, sr)
    except Exception:
        raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', f, '-ac', '1', '-ar', '48000', '-f', 'f32le', '-'], capture_output=True).stdout
        return decimate(np.frombuffer(raw, np.float32).copy())
def active(x, hop=4000):
    if len(x) < WIN_SAMPLES: x = np.pad(x, (0, WIN_SAMPLES - len(x)))
    offs = np.arange(0, len(x) - WIN_SAMPLES + 1, hop)
    e = np.array([np.mean(x[o:o+WIN_SAMPLES]**2) for o in offs])
    return offs[e >= 0.15 * np.percentile(e, 95)] if len(e) else offs
def add(x, cls, fold, src, name, mic=False, act=None):
    x = x / (np.max(np.abs(x)) + 1e-9) * 0.5 if not mic else x
    if len(x) < WIN_SAMPLES: x = np.pad(x, (0, WIN_SAMPLES - len(x)))
    items.append(dict(x=x.astype(np.float16), cls=CLS.index(cls), fold=int(fold), src=src, name=name, mic=mic,
                      act=active(x) if act is None else act))
# 1. Spresense recordings (already 16 kHz; channel 0 = mean of 4 mics) with the gated windows from prep.py
clips = list(np.load('/home/claude/edgeai/train/clips.npy', allow_pickle=True)); starts = np.load('/home/claude/edgeai/train/starts.npy')
for ci, c in enumerate(clips):
    cls = 'BG' if c['pre'] in ('BG', 'OT') else c['pre']
    act = np.array([s for cc, s in starts if cc == ci])
    items.append(dict(x=c['x'].astype(np.float16), cls=CLS.index(cls), fold=c['fold'], src='spresense', name=c['name'], mic=True, act=act))
# 2. clean source clips that were played to the Spresense
for k, n in (('KO', 4), ('AO', 6), ('HA', 4)):
    for p in range(n):
        fold = p % 4
        x = readwav(f'/home/claude/edgeai/playback/{k}_0{p+1}.wav'); add(x, k, fold, 'source', f'{k}_0{p+1}')
# 3. ESC-50
EMAP = {'insects': 'FL', 'crickets': 'KO', 'chirping_birds': 'BI', 'crow': 'BI', 'rooster': 'BI', 'hen': 'BI', 'frog': 'FR',
        'laughing': 'HV', 'coughing': 'HV', 'crying_baby': 'HV', 'sneezing': 'HV',
        'engine': 'MA', 'chainsaw': 'MA', 'vacuum_cleaner': 'MA', 'washing_machine': 'MA', 'helicopter': 'MA', 'airplane': 'MA', 'train': 'MA', 'hand_saw': 'MA',
        'rain': 'RW', 'wind': 'RW', 'thunderstorm': 'RW', 'water_drops': 'RW', 'pouring_water': 'RW', 'sea_waves': 'RW'}
for r in csv.DictReader(open('/tmp/esc50/meta/esc50.csv')):
    x = readwav('/tmp/esc50/audio/' + r['filename'])
    add(x, EMAP.get(r['category'], 'BG'), (int(r['fold']) - 1) % 4, 'esc50:' + r['category'], r['filename'])
# 4. InsectSet32 (group by recording session so one session never sits in both training and test)
OMAP = {'Grylluscampestris': 'KO', 'Nemobiussylvestris': 'KO', 'Oecanthuspellucens': 'AO', 'Tettigoniaviridissima': 'KT',
        'Pholidopteragriseoaptera': 'KT', 'Roeselianaroeselii': 'KT', 'Chorthippusbiguttulus': 'KT', 'Chorthippusbrunneus': 'KT',
        'Pseudochorthippusparallelus': 'KT'}
for f in sorted(glob.glob('/home/claude/edgeai/insectset/*/*/*/*.wav')):
    sp = f.split('/')[-2]; base = os.path.basename(f)
    cls = OMAP.get(sp, 'SE' if '/cica/' in f else None)
    if cls is None: print('unmapped', sp); continue
    sess = re.split(r'[-_ %]', base[len(sp) + 1:])[0] + re.sub(r'.*?(MHV%20\d+).*', r'\1', base)
    add(readwav(f), cls, zlib.crc32((sp + sess).encode()) % 4, 'insectset:' + sp, base)
# 5. synthetic sounds from earlier (everyday kit + look-alikes)
SYN = {'talking_en': 'HV', 'talking_ja': 'HV', 'people_crowd': 'HV', 'rain_water': 'RW', 'traffic': 'MA', 'fan_aircon': 'MA'}
for i, f in enumerate(sorted(glob.glob('/home/claude/edgeai/other/OT_*.mp3'))):
    key = re.sub(r'OT_\d+_', '', os.path.basename(f)[:-4])
    add(readwav(f), SYN.get(key, 'BG'), i % 4, 'synthetic', os.path.basename(f))
for i, f in enumerate(sorted(glob.glob('/home/claude/edgeai/confusers/CF_*.wav'))):
    typ = re.sub(r'CF_\d+_', '', os.path.basename(f)[:-4]).rsplit('_', 1)[0]
    add(readwav(f), 'MA' if typ in ('engine', 'motorbike', 'drone', 'fridge', 'pump', 'fan') else 'BG', i % 4, 'synthetic', os.path.basename(f))
np.save('items.npy', np.array(items, dtype=object), allow_pickle=True)
print('items', len(items))
for k, c in enumerate(CLS):
    it = [i for i in items if i['cls'] == k]
    secs = sum(len(i['act']) for i in it) * 0.25
    print(f"{c}: {len(it):4d} files, ~{secs/60:5.1f} min active, folds {[sum(1 for i in it if i['fold']==f) for f in range(4)]}, sources {sorted({i['src'].split(':')[0] for i in it})}")
