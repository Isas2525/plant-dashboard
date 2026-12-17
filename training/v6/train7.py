"""v6: 12-class model. python3 train6.py <arch> <epochs> <tag> [final]
arch: 'base' = 8,16,32,32 channels (same size/CPU as now), 'wide' = 12,24,40,40."""
import numpy as np, sys, os
os.environ['TF_CPP_MIN_LOG_LEVEL'] = '3'
sys.path.insert(0, '/home/claude/edgeai/train')
import tensorflow as tf
from scipy.signal import iirnotch, filtfilt, butter, sosfilt
from feat import *
CLS = ['BG', 'KO', 'AO', 'HA', 'FL', 'KT', 'SE', 'AB', 'KU', 'TK', 'NI', 'HI', 'MI', 'KN', 'KG', 'BI', 'FR', 'HV', 'MA', 'RW']; NC = len(CLS)
INSECT = set(range(1, 15))
SPECIES = set(range(7, 15))   # from 虫音声.zip (played back through a speaker -> often lose the lows)
# which classes may be mixed underneath a class as interference (label stays the foreground class)
UNDER = {k: [15, 16, 17, 18, 19, 0] for k in INSECT}
UNDER.update({15: [18, 19, 0], 16: [18, 19, 0], 17: [18, 19, 0], 18: [19, 0], 19: [0], 0: []})
NORM_MU, NORM_SD = -6.0, 2.0
ARCH = {'base': [8, 16, 32, 32], 'wide': [12, 24, 40, 40]}
rng = np.random.default_rng(0); tf.keras.utils.set_random_seed(0)
items = list(np.load('items7.npy', allow_pickle=True))
for it in items: it['act'] = np.asarray(it['act'], int)
items = [it for it in items if len(it['act'])]
# quiet pauses inside the 20 cm cricket / tree-cricket recordings (from v5): real Spresense 'nothing' windows
def _band(w, a, b):
    S = np.abs(np.fft.rfft(w))**2; f = np.fft.rfftfreq(len(w), 1/16000); return S[(f >= a) & (f < b)].sum()
_bg = [it for it in items if it['mic'] and it['cls'] == 0 and it['name'].startswith('BG')]
_ref = {}
for (a, b) in [(f, f+1000) for f in range(2000, 6000, 1000)] + [(f, f+1100) for f in range(3500, 7900, 1100)]:
    _ref[(a, b)] = np.percentile([_band(it['x'][0][o:o+16000].astype(np.float32), a, b) for it in _bg for o in range(0, it['x'].shape[1]-16000, 8000)], 90)
for it in [i for i in items if i['mic'] and i['cls'] in (1, 2) and int(i['name'][2:]) <= {1: 4, 2: 6}[i['cls']]]:
    offs = [o for o in range(0, it['x'].shape[1]-16000, 2000)
            if max(10*np.log10(_band(it['x'][0][o:o+16000].astype(np.float32), a, b) / r) for (a, b), r in _ref.items()) < 2]
    if offs: items.append(dict(x=it['x'], cls=0, fold=it['fold'], src='spresense-gap', name=it['name'] + '-gap', mic=True, act=np.array(offs)))
print('gap items', sum(1 for i in items if i['src'] == 'spresense-gap'), flush=True)
t16 = np.arange(WIN_SAMPLES) / FS
NOTCH = [iirnotch(f0, 30, FS) for f0 in (50, 100, 150, 200, 250)]
LP150 = butter(4, 150, 'low', fs=FS, output='sos')
def win(it, off=None, train=True):
    o = int(rng.choice(it['act'])) if off is None else off
    if train: o += int(rng.integers(-2000, 2001))
    x = it['x']
    if x.ndim == 2:                                           # Spresense recording: mean of mics or one mic
        ch = 0 if (not train or rng.random() < 0.4) else int(rng.integers(1, 5)); x = x[ch]
    o = int(np.clip(o, 0, len(x) - WIN_SAMPLES))
    return x[o:o+WIN_SAMPLES].astype(np.float32)
def rms(w): return float(np.sqrt(np.mean(w**2)) + 1e-9)
def pools(folds):
    P = {k: [it for it in items if it['cls'] == k and it['fold'] in folds] for k in range(NC)}
    P['mic_bg'] = [it for it in P[0] if it['mic'] and it['src'] == 'spresense']
    P['gap'] = [it for it in P[0] if it['src'] == 'spresense-gap']
    P['esc_bg'] = [it for it in P[0] if it['src'].startswith('esc50')]
    P['syn_bg'] = [it for it in P[0] if it['src'] == 'synthetic']
    return P
def augment(w):
    r = rms(w)
    if rng.random() < 0.25:
        for b, a in NOTCH: w = filtfilt(b, a, w)
    if rng.random() < 0.4:
        f0 = 50 if rng.random() < 0.6 else 60
        for h in range(1, 6): w = w + r * 10**(rng.uniform(-40, -8)/20) * np.sin(2*np.pi*h*f0*t16 + rng.uniform(0, 6.3))
    if rng.random() < 0.2: w = w + sosfilt(LP150, rng.standard_normal(WIN_SAMPLES)) * r * 10**(rng.uniform(-15, 0)/20)
    if rng.random() < 0.3:                                    # different microphone / speaker colour
        if rng.random() < 0.5: w = sosfilt(butter(2, rng.uniform(4000, 7500), 'low', fs=FS, output='sos'), w)
        else: w = sosfilt(butter(2, rng.uniform(80, 400), 'high', fs=FS, output='sos'), w)
    return (w * 10**(rng.uniform(-8, 8)/20)).astype(np.float32)
def example(k, P, snr_lo=-3):
    """One training window of class k: the sound itself, real Spresense background underneath,
    and (often) a louder-or-quieter interfering sound of a lower-priority class."""
    if k == 0:                                                # 'nothing/other': half of it heard through the real Spresense mics
        u = rng.random(); grp = (P['mic_bg'] if u < 0.4 else P['gap'] if u < 0.55 else P['esc_bg'] if u < 0.8 else P['syn_bg'])
        it = (grp or P[0])[rng.integers(len(grp or P[0]))]
    else: it = P[k][rng.integers(len(P[k]))]
    if k != 0 and not it['mic'] and any(i['mic'] for i in P[k]) and rng.random() < 0.4:
        mics = [i for i in P[k] if i['mic']]; it = mics[rng.integers(len(mics))]
    w = win(it)
    bg = win(P['mic_bg'][rng.integers(len(P['mic_bg']))])
    if it['mic']: w = w + bg * (rng.uniform(0, 0.8) if rng.random() < 0.4 else 0)
    else:
        if k in SPECIES and rng.random() < 0.5:                 # small speaker: weak below 120-350 Hz
            w = sosfilt(butter(2, rng.uniform(120, 350), 'high', fs=FS, output='sos'), w)
        w = bg + w / rms(w) * rms(bg) * 10**(rng.uniform(0, 25)/20)
    if UNDER[k] and rng.random() < (0.45 if k in INSECT else 0.25):
        u = UNDER[k][rng.integers(len(UNDER[k]))]
        if P[u]:
            n = win(P[u][rng.integers(len(P[u]))])
            w = w + n / rms(n) * rms(w) * 10**(-rng.uniform(snr_lo, 15)/20)    # foreground at snr_lo..15 dB over it
    return augment(w)
def spec_aug(F):
    for j in range(len(F)):
        if rng.random() < 0.5: f0 = rng.integers(0, NMEL - 4); F[j, :, f0:f0 + rng.integers(1, 5)] = F[j].mean()
        if rng.random() < 0.5: t0 = rng.integers(0, NFRAMES - 6); F[j, t0:t0 + rng.integers(1, 7), :] = F[j].mean()
    return F
def feats(W): return ((logmel_batch(np.stack(W)) - NORM_MU) / NORM_SD)[..., None]
def model(arch):
    i = tf.keras.Input((NFRAMES, NMEL, 1)); x = i
    if arch.startswith('ds'):     # depthwise-separable CNN: 3x3 conv, then (3x3 per-channel + 1x1 mixing) blocks
        w0, w = (32, 64) if arch == 'ds' else (24, 48)
        x = tf.keras.layers.Conv2D(w0, 3, strides=2, padding='same', use_bias=False)(x)
        x = tf.keras.layers.BatchNormalization()(x); x = tf.keras.layers.ReLU()(x)
        for st in (2, 2, 1, 1):
            x = tf.keras.layers.DepthwiseConv2D(3, strides=st, padding='same', use_bias=False)(x)
            x = tf.keras.layers.BatchNormalization()(x); x = tf.keras.layers.ReLU()(x)
            x = tf.keras.layers.Conv2D(w, 1, use_bias=False)(x)
            x = tf.keras.layers.BatchNormalization()(x); x = tf.keras.layers.ReLU()(x)
        x = tf.keras.layers.GlobalAveragePooling2D()(x); x = tf.keras.layers.Dropout(0.2)(x)
        m = tf.keras.Model(i, tf.keras.layers.Dense(NC)(x))
        m.compile(tf.keras.optimizers.Adam(2e-3), tf.keras.losses.SparseCategoricalCrossentropy(from_logits=True))
        return m
    for ch, st in zip(ARCH[arch], [2, 2, 2, 1]):
        x = tf.keras.layers.Conv2D(ch, 3, strides=st, padding='same', use_bias=False)(x)
        x = tf.keras.layers.BatchNormalization()(x); x = tf.keras.layers.ReLU()(x)
    x = tf.keras.layers.GlobalAveragePooling2D()(x); x = tf.keras.layers.Dropout(0.2)(x)
    m = tf.keras.Model(i, tf.keras.layers.Dense(NC)(x))
    m.compile(tf.keras.optimizers.Adam(2e-3), tf.keras.losses.SparseCategoricalCrossentropy(from_logits=True))
    return m
def fit(arch, folds, epochs, n=40):
    P = pools(folds); m = model(arch)
    for e in range(epochs):
        m.optimizer.learning_rate.assign(2e-3 * 0.5 * (1 + np.cos(np.pi * e / epochs)))
        for _ in range(6):
            ks = [k for k in range(NC) for _ in range(n * (2 if k == 0 else 1)) if P[k]]
            X = feats([example(k, P) for k in ks]); m.train_on_batch(spec_aug(X), np.array(ks))
        if e % 10 == 9: print(f'  epoch {e+1}', flush=True)
    return m
if __name__ == '__main__':
    arch, EPOCHS, TAG = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    if sys.argv[4:] == ['final']:
        m = fit(arch, {0, 1, 2, 3}, EPOCHS); m.save(f'final_{TAG}.keras'); print('saved'); sys.exit()
    m = fit(arch, {1, 2, 3}, EPOCHS); m.save(f'hold0_{TAG}.keras')
    # ---- evaluation on held-out group 0 (never seen in training) ----
    rng = np.random.default_rng(123); P0 = pools({0}); out = {}
    # a) every held-out recording, at the board's pace, with real Spresense background underneath (15 dB)
    seqs = []
    for it in [i for i in items if i['fold'] == 0]:
        x = it['x'][0] if it['x'].ndim == 2 else it['x']; L = len(x)
        offs = list(range(0, L - WIN_SAMPLES + 1, 7680)) or [0]
        W = []
        for o in offs:
            w = x[o:o+WIN_SAMPLES].astype(np.float32)
            if not it['mic']: bg = win(P0['mic_bg'][rng.integers(len(P0['mic_bg']))], train=False); w = bg + w / rms(w) * rms(bg) * 10**(15/20)
            W.append(w)
        act = set(int(a) // 7680 for a in it['act'])
        p = tf.nn.softmax(m.predict(feats(W), verbose=0)).numpy()
        seqs.append(dict(name=it['name'], src=it['src'], cls=it['cls'], mic=it['mic'], p=p, active=np.array([j in act or (j*7680)//4000*4000 in set(it['act'].tolist()) for j in range(len(offs))])))
    # b) noise sweep: held-out insect windows under held-out rain/wind, machines, voices at given SNR
    sweep = {}
    for k in sorted(INSECT):
        if not P0[k]: continue
        for nk in (19, 18, 17):
            for snr in (12, 6, 0, -6):
                W = []
                for _ in range(30):
                    w = example(k, P0, snr_lo=snr) if False else None
                    it = P0[k][rng.integers(len(P0[k]))]; w = win(it, train=False, off=int(rng.choice(it['act'])))
                    bg = win(P0['mic_bg'][rng.integers(len(P0['mic_bg']))], train=False)
                    if not it['mic']: w = bg + w / rms(w) * rms(bg) * 10**(15/20)
                    n = win(P0[nk][rng.integers(len(P0[nk]))], train=False); W.append(w + n / rms(n) * rms(w) * 10**(-snr/20))
                p = tf.nn.softmax(m.predict(feats(W), verbose=0)).numpy(); sweep[(k, nk, snr)] = p
    np.save(f'eval_{TAG}.npy', np.array([seqs, sweep], dtype=object), allow_pickle=True); print('eval saved')
