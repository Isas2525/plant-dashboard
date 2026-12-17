import numpy as np, sys, os, json
os.environ['TF_CPP_MIN_LOG_LEVEL'] = '3'
import tensorflow as tf
from feat import *
rng = np.random.default_rng(0); tf.keras.utils.set_random_seed(0)
clips = list(np.load('clips.npy', allow_pickle=True)); starts = np.load('starts.npy')
NAMES = ['BG/OT', 'KO', 'AO', 'HA']
lab = np.array([clips[c]['label'] for c, _ in starts]); fold = np.array([clips[c]['fold'] for c, _ in starts])
pre = np.array([clips[c]['pre'] for c, _ in starts])
def windows(idx, train):
    """Waveforms for the given window indices, with augmentation when train=True."""
    X = np.empty((len(idx), WIN_SAMPLES), np.float32)
    for j, i in enumerate(idx):
        c, s = starts[i]; x = clips[c]['x']
        if train:
            s = int(np.clip(s + rng.integers(-2000, 2001), 0, x.shape[1] - WIN_SAMPLES))
            ch = 0 if rng.random() < 0.4 else rng.integers(1, 5)          # mean of 4 mics, or one mic
            w = x[ch, s:s+WIN_SAMPLES] * 10**(rng.uniform(-8, 8)/20)       # +/-8 dB gain
        else:
            w = x[0, s:s+WIN_SAMPLES]
        X[j] = w
    return X
def add_noise(X, y, pool):
    """Insect windows: mix in a random background/other window (0.3-1.0x) half the time."""
    for j in range(len(X)):
        if y[j] != 0 and rng.random() < 0.5:
            c, s = starts[rng.choice(pool)]; X[j] += clips[c]['x'][rng.integers(0, 5), s:s+WIN_SAMPLES] * rng.uniform(0.3, 1.0)
    return X
def spec_aug(F):
    for j in range(len(F)):
        if rng.random() < 0.5:
            f0 = rng.integers(0, NMEL - 4); F[j, :, f0:f0 + rng.integers(1, 5)] = F[j].mean()
        if rng.random() < 0.5:
            t0 = rng.integers(0, NFRAMES - 6); F[j, t0:t0 + rng.integers(1, 7), :] = F[j].mean()
    return F
NORM_MU, NORM_SD = -6.0, 2.0          # fixed input scaling (C code uses the same constants)
def model():
    i = tf.keras.Input((NFRAMES, NMEL, 1))
    x = i
    for ch, st in [(8, 2), (16, 2), (32, 2), (32, 1)]:
        x = tf.keras.layers.Conv2D(ch, 3, strides=st, padding='same', use_bias=False)(x)
        x = tf.keras.layers.BatchNormalization()(x); x = tf.keras.layers.ReLU()(x)
    x = tf.keras.layers.GlobalAveragePooling2D()(x); x = tf.keras.layers.Dropout(0.2)(x)
    m = tf.keras.Model(i, tf.keras.layers.Dense(4)(x))
    m.compile(tf.keras.optimizers.Adam(2e-3), tf.keras.losses.SparseCategoricalCrossentropy(from_logits=True), metrics=['accuracy'])
    return m
def batches(tr_idx, n_per_class=96):
    pool = tr_idx[lab[tr_idx] == 0]
    by = [tr_idx[lab[tr_idx] == k] for k in range(4)]
    idx = np.concatenate([rng.choice(b, n_per_class * (2 if k == 0 else 1)) for k, b in enumerate(by)])   # balanced
    y = lab[idx]; X = add_noise(windows(idx, True), y, pool)
    F = spec_aug(logmel_batch(X)); return ((F - NORM_MU) / NORM_SD)[..., None], y
def feats(idx):
    return ((logmel_batch(windows(idx, False)) - NORM_MU) / NORM_SD)[..., None]
def fit(tr_idx, epochs):
    m = model(); sched = lambda e: 2e-3 * (0.5 * (1 + np.cos(np.pi * e / epochs)))
    for e in range(epochs):
        m.optimizer.learning_rate.assign(sched(e))
        for _ in range(6):
            X, y = batches(tr_idx); m.train_on_batch(X, y)
    return m
if __name__ == '__main__':
    EPOCHS = int(sys.argv[1]) if len(sys.argv) > 1 else 60
    TAG = os.environ.get('TAG', str(EPOCHS))
    if sys.argv[2:] == ['final']:
        m = fit(np.arange(len(starts)), EPOCHS); m.save('final.keras'); print('saved final.keras'); sys.exit()
    F_all = feats(np.arange(len(starts))); print('feature mean/std', F_all.mean()*NORM_SD+NORM_MU, F_all.std()*NORM_SD)
    cm = np.zeros((4, 4), int); per_pre = {}; probs = np.zeros((len(starts), 4), np.float32)
    for k in range(4):
        tr = np.where(fold != k)[0]; te = np.where(fold == k)[0]
        m = fit(tr, EPOCHS); lg = m.predict(F_all[te], verbose=0); probs[te] = tf.nn.softmax(lg).numpy(); p = lg.argmax(1)
        for t, q, pp in zip(lab[te], p, pre[te]):
            cm[t, q] += 1; a = per_pre.setdefault(pp, [0, 0]); a[0] += (t == q); a[1] += 1
        print(f'fold {k}: acc {(p == lab[te]).mean():.3f}  ({len(te)} windows)', flush=True)
    print('\nconfusion (rows = true, cols = predicted):\n        ' + ' '.join(f'{n:>6s}' for n in NAMES))
    for i, n in enumerate(NAMES): print(f'{n:>6s}  ' + ' '.join(f'{v:6d}' for v in cm[i]) + f'   recall {cm[i,i]/cm[i].sum():.3f}')
    print('per source:', {k: f'{a/b:.3f}' for k, (a, b) in per_pre.items()})
    np.save(f'cv_probs_{TAG}.npy', probs)
