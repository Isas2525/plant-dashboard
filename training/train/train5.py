"""v2: 80 Hz lower limit + clean source recordings injected into real Spresense background
+ hum/rumble augmentation + extra everyday-sound negatives. Evaluated on real Spresense recordings."""
import numpy as np, sys, os, glob, subprocess
os.environ['TF_CPP_MIN_LOG_LEVEL'] = '3'
import tensorflow as tf
from scipy.signal import iirnotch, filtfilt, butter, sosfilt
from feat import *
rng = np.random.default_rng(0); tf.keras.utils.set_random_seed(0)
clips = list(np.load('clips.npy', allow_pickle=True)); starts = np.load('starts.npy')
lab = np.array([clips[c]['label'] for c, _ in starts]); fold = np.array([clips[c]['fold'] for c, _ in starts])
pre = np.array([clips[c]['pre'] for c, _ in starts])
NORM_MU, NORM_SD = -6.0, 2.0
def load16(fn):
    raw = subprocess.run(['ffmpeg','-v','error','-i',fn,'-ac','1','-ar','48000','-f','f32le','-'], capture_output=True).stdout
    return decimate(np.frombuffer(raw, np.float32).copy())
# --- clean source recordings (the files that were played to the Spresense), by class and fold
SRC = []   # dict(x, label, fold, offsets)
for cls, k, n, foldof in [('KO', 1, 4, lambda p: p), ('AO', 2, 6, lambda p: p % 4), ('HA', 3, 4, lambda p: p)]:
    for p in range(n):
        x = load16(f'/home/claude/edgeai/playback/{cls}_0{p+1}.wav'); x = x / (np.sqrt(np.mean(x**2)) + 1e-9)
        offs = np.arange(0, len(x) - WIN_SAMPLES, 2000)
        e = np.array([np.mean(x[o:o+WIN_SAMPLES]**2) for o in offs])
        offs = offs[e >= 0.3 * np.percentile(e, 90)]                       # windows where the insect is sounding
        SRC.append(dict(x=x, label=k, fold=foldof(p), offs=offs, name=f'{cls}_0{p+1}'))
# --- everyday-sound negatives (the 12 synthetic 'other' files)
NEG = []
for i, fn in enumerate(sorted(glob.glob('/home/claude/edgeai/other/OT_*.mp3'))):
    x = load16(fn); NEG.append(dict(x=x / (np.sqrt(np.mean(x**2)) + 1e-9), fold=i % 4, name=os.path.basename(fn)))
for i, fn in enumerate(sorted(glob.glob('/home/claude/edgeai/confusers/CF_*.wav'))):   # music + machine look-alikes
    x = load16(fn); NEG.append(dict(x=x / (np.sqrt(np.mean(x**2)) + 1e-9), fold=i % 4, name=os.path.basename(fn)))
# --- quiet gaps inside KO/AO recordings: speaker playing the field recording's background, no audible insect
SUB = lambda a, b, w: [(f, f + w) for f in range(a, b, w)]
BANDS = {'KO': SUB(2000, 6000, 1000), 'AO': SUB(3500, 7900, 1100), 'HA': SUB(250, 2050, 450)}
frq = np.fft.rfftfreq(WIN_SAMPLES, 1 / FS)
def band_e(w, b): S = np.abs(np.fft.rfft(w))**2; return S[(frq >= b[0]) & (frq < b[1])].sum()
bgref = {k: [] for k in BANDS}
for c in clips:
    if c['pre'] == 'BG':
        for s0 in range(0, c['x'].shape[1] - WIN_SAMPLES, 4000):
            for k, bl in BANDS.items(): bgref[k].append([band_e(c['x'][0, s0:s0+WIN_SAMPLES], b) for b in bl])
bgref = {k: np.percentile(np.array(v), 90, axis=0) for k, v in bgref.items()}
GAP = []    # (clip index, start, fold)
for ci, c in enumerate(clips):
    if c['pre'] not in ('KO', 'AO'): continue
    if int(c['name'][2:]) > {'KO': 4, 'AO': 6}[c['pre']]: continue      # close (20 cm) takes only: real pauses, not a faint far insect
    for s0 in range(0, c['x'].shape[1] - WIN_SAMPLES, 2000):
        w = c['x'][0, s0:s0+WIN_SAMPLES]
        snr = max(10*np.log10((np.array([band_e(w, b) for b in BANDS[k]]) / bgref[k]).max()) for k in ('KO', 'AO'))
        if snr < 2: GAP.append((ci, s0, c['fold']))
GAP = np.array(GAP)
print('quiet-gap windows:', len(GAP), {f: int((GAP[:, 2] == f).sum()) for f in range(4)}, flush=True)
t16 = np.arange(WIN_SAMPLES) / FS
def rec_window(i, train=True):
    c, s = starts[i]; x = clips[c]['x']
    if train:
        s = int(np.clip(s + rng.integers(-2000, 2001), 0, x.shape[1] - WIN_SAMPLES))
        ch = 0 if rng.random() < 0.4 else rng.integers(1, 5)
        return x[ch, s:s+WIN_SAMPLES].copy()
    return x[0, s:s+WIN_SAMPLES].copy()
def noise_window(pool):
    c, s = starts[rng.choice(pool)]; return clips[c]['x'][rng.integers(0, 5), s:s+WIN_SAMPLES].copy()
def inject(src, noise, snr_db):
    o = rng.choice(src['offs']); w = src['x'][o:o+WIN_SAMPLES]
    return noise + w * np.sqrt(np.mean(noise**2)) * 10**(snr_db / 20)
NOTCH = [iirnotch(f0, 30, FS) for f0 in (50, 100, 150, 200, 250)]
LP150 = butter(4, 150, 'low', fs=FS, output='sos')
def augment(w):
    r = np.sqrt(np.mean(w**2)) + 1e-9
    if rng.random() < 0.25:                                      # remove mains hum
        for b, a in NOTCH: w = filtfilt(b, a, w)
    if rng.random() < 0.4:                                       # add 50 or 60 Hz hum, random strength
        f0 = 50 if rng.random() < 0.6 else 60
        for h in range(1, 6):
            w = w + r * 10**(rng.uniform(-40, -8) / 20) * np.sin(2*np.pi*h*f0*t16 + rng.uniform(0, 6.3))
    if rng.random() < 0.25:                                      # low rumble (wind, traffic, handling)
        w = w + sosfilt(LP150, rng.standard_normal(WIN_SAMPLES)) * r * 10**(rng.uniform(-15, 5) / 20)
    return (w * 10**(rng.uniform(-8, 8) / 20)).astype(np.float32)
def spec_aug(F):
    for j in range(len(F)):
        if rng.random() < 0.5: f0 = rng.integers(0, NMEL - 4); F[j, :, f0:f0 + rng.integers(1, 5)] = F[j].mean()
        if rng.random() < 0.5: t0 = rng.integers(0, NFRAMES - 6); F[j, t0:t0 + rng.integers(1, 7), :] = F[j].mean()
    return F
def model():
    i = tf.keras.Input((NFRAMES, NMEL, 1)); x = i
    for ch, st in [(8, 2), (16, 2), (32, 2), (32, 1)]:
        x = tf.keras.layers.Conv2D(ch, 3, strides=st, padding='same', use_bias=False)(x)
        x = tf.keras.layers.BatchNormalization()(x); x = tf.keras.layers.ReLU()(x)
    x = tf.keras.layers.GlobalAveragePooling2D()(x); x = tf.keras.layers.Dropout(0.2)(x)
    m = tf.keras.Model(i, tf.keras.layers.Dense(4)(x))
    m.compile(tf.keras.optimizers.Adam(2e-3), tf.keras.losses.SparseCategoricalCrossentropy(from_logits=True))
    return m
def batch(tr_idx, folds, n=96):
    pool = tr_idx[lab[tr_idx] == 0]; X, y = [], []
    src = [s for s in SRC if s['fold'] in folds]; neg = [s for s in NEG if s['fold'] in folds]
    for _ in range(2 * n):                                       # background / other
        u = rng.random()
        gp = GAP[np.isin(GAP[:, 2], list(folds))]
        if u < 0.15: ci, s0, _ = gp[rng.integers(len(gp))]; ch = 0 if rng.random() < 0.4 else rng.integers(1, 5); \
                     w = clips[ci]['x'][ch, s0:s0+WIN_SAMPLES].copy()
        elif u < 0.6: w = rec_window(rng.choice(pool))
        else: s = neg[rng.integers(len(neg))]; o = rng.integers(0, len(s['x']) - WIN_SAMPLES); \
              w = noise_window(pool) + s['x'][o:o+WIN_SAMPLES] * np.sqrt(np.mean(noise_window(pool)**2)) * 10**(rng.uniform(-5, 15) / 20)
        X.append(augment(w)); y.append(0)
    for k in (1, 2, 3):
        rec = tr_idx[lab[tr_idx] == k]; sk = [s for s in src if s['label'] == k]
        for _ in range(n):
            if rng.random() < 0.65:
                w = rec_window(rng.choice(rec))
                if rng.random() < 0.5: w = w + noise_window(pool) * rng.uniform(0.3, 1.0)
            else: w = inject(sk[rng.integers(len(sk))], noise_window(pool), rng.uniform(3, 20))
            X.append(augment(w)); y.append(k)
    F = spec_aug(logmel_batch(np.stack(X)))
    return ((F - NORM_MU) / NORM_SD)[..., None], np.array(y)
def fit(tr_idx, folds, epochs):
    m = model()
    for e in range(epochs):
        m.optimizer.learning_rate.assign(2e-3 * 0.5 * (1 + np.cos(np.pi * e / epochs)))
        for _ in range(6): X, y = batch(tr_idx, folds); m.train_on_batch(X, y)
    return m
def feats(W): return ((logmel_batch(np.stack(W)) - NORM_MU) / NORM_SD)[..., None]
if __name__ == '__main__':
    EPOCHS = int(sys.argv[1]); TAG = sys.argv[2]
    if len(sys.argv) > 3 and sys.argv[3] == 'final':
        m = fit(np.arange(len(starts)), {0, 1, 2, 3}, EPOCHS); m.save(f'final_{TAG}.keras'); print('saved'); sys.exit()
    F_rec = feats([rec_window(i, False) for i in range(len(starts))])
    probs = np.zeros((len(starts), 4), np.float32); extra = []
    GSET = {(int(a), int(b)) for a, b, _ in GAP}
    for k in range(4):
        tr = np.where(fold != k)[0]; te = np.where(fold == k)[0]
        m = fit(tr, {f for f in range(4) if f != k}, EPOCHS)
        probs[te] = tf.nn.softmax(m.predict(F_rec[te], verbose=0)).numpy()
        # held-out clean source recordings (true wingbeat fundamentals) in real Spresense background
        er = np.random.default_rng(100 + k); pool = te[lab[te] == 0]
        for s in [s for s in SRC if s['fold'] == k]:
            for snr in (6, 12):
                W = []
                for o in s['offs'][::2]:
                    c, st = starts[er.choice(pool)]; nz = clips[c]['x'][0, st:st+WIN_SAMPLES]
                    W.append(nz + s['x'][o:o+WIN_SAMPLES] * np.sqrt(np.mean(nz**2)) * 10**(snr / 20))
                p = tf.nn.softmax(m.predict(feats(W), verbose=0)).numpy(); extra.append((s['name'], snr, s['label'], p))
        for s in [s for s in NEG if s['fold'] == k]:
            W = []
            for o in range(0, len(s['x']) - WIN_SAMPLES, 4000):
                c, st = starts[er.choice(pool)]; nz = clips[c]['x'][0, st:st+WIN_SAMPLES]
                W.append(nz + s['x'][o:o+WIN_SAMPLES] * np.sqrt(np.mean(nz**2)) * 10**(10 / 20))
            p = tf.nn.softmax(m.predict(feats(W), verbose=0)).numpy(); extra.append((s['name'], 10, 0, p))
        for ci in sorted({int(g[0]) for g in GAP if g[2] == k}):
            x = clips[ci]['x'][0]; W = [x[s0:s0+WIN_SAMPLES] for s0 in range(0, len(x) - WIN_SAMPLES, 7680)]
            g = [any((ci, s0 // 2000 * 2000 + d) in GSET for d in (0, 2000)) for s0 in range(0, len(x) - WIN_SAMPLES, 7680)]
            p = tf.nn.softmax(m.predict(feats(W), verbose=0)).numpy(); extra.append(('GAPSEQ_' + clips[ci]['name'], 0, clips[ci]['label'], p, np.array(g)))
        print(f'fold {k} done', flush=True)
    np.save(f'cv_probs_{TAG}.npy', probs); np.save(f'cv_extra_{TAG}.npy', np.array(extra, dtype=object), allow_pickle=True)
