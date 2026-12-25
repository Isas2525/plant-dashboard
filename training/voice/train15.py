"""v8: talking mixed over insects; classes from <DATA>.json. python3 train6.py <arch> <epochs> <tag> [final]
arch: 'base' = 8,16,32,32 channels (same size/CPU as now), 'wide' = 12,24,40,40."""
import numpy as np, sys, os
os.environ['TF_CPP_MIN_LOG_LEVEL'] = '3'
sys.path.insert(0, '/home/claude/edgeai/train')
import tensorflow as tf
from scipy.signal import iirnotch, filtfilt, butter, sosfilt, fftconvolve
from feat import *
import json
DATA = os.environ.get('DATA', 'items7')
CFG = json.load(open(DATA + '.json')) if os.path.exists(DATA + '.json') else dict(
    CLS=['BG', 'KO', 'AO', 'HA', 'FL', 'KT', 'SE', 'AB', 'KU', 'TK', 'NI', 'HI', 'MI', 'KN', 'KG', 'BI', 'FR', 'HV', 'MA', 'RW'],
    FIRST_OTHER=15, SPECIES=list(range(7, 15)))
CLS = CFG['CLS']; NC = len(CLS); FO = CFG['FIRST_OTHER']
INSECT = set(range(1, FO))
SPECIES = set(CFG['SPECIES'])          # played back through a small speaker in tests -> often lose the lows
BI, FR, HV, MA, RW = (CLS.index(c) for c in ('BI', 'FR', 'HV', 'MA', 'RW'))
# which classes may be mixed underneath a class as interference (label stays the foreground class)
UNDER = {k: [BI, FR, HV, MA, RW, 0] for k in INSECT}
UNDER.update({BI: [MA, RW, 0], FR: [MA, RW, 0], HV: [MA, RW, 0], MA: [RW, 0], RW: [0], 0: []})
# Real talking (Japanese TTS voices + English speakers), split by speaker/sentence: train vs test
from memmap import unpack
SPEECH = unpack('mm_speech2')
EXTRA = os.environ.get('EXTRA_SPEECH')                      # more conversations (BTSJ, own recordings)
if EXTRA: SPEECH += unpack(EXTRA)
if sys.argv[4:] == ['final']:                              # the board's model also learns the held-out speakers
    for s in SPEECH: s['split'] = 'train'
SP_TRAIN = {}; SP_TEST = {}
for s in SPEECH: (SP_TRAIN if s['split'] == 'train' else SP_TEST).setdefault(s['kind'], []).append(s)
KW = {'real': .5, 'babble': .12, 'ja-dialogue': .2, 'old-tts': .12, 'digits': .06, 'conversation': 1.5}
def room(x, rg, t60=None, wet=None):
    """Echo of a room: speech and small speakers heard from a distance."""
    n = int((t60 or rg.uniform(.15, .9)) * FS); h = rg.standard_normal(n) * np.exp(-6.9 * np.arange(n) / n)
    h = sosfilt(butter(1, rg.uniform(2000, 7000), 'low', fs=FS, output='sos'), h); h *= (wet or rg.uniform(.2, 2.)) / np.sqrt((h**2).sum()); h[0] += 1
    return fftconvolve(x, h)[:len(x)]
def talk(pool, rg, voices=None, hard=True):
    """1 s of people talking: 1-3 voices, different sizes of person, pauses, echo, muffled / thin / clipped."""
    v = voices or (1 if rg.random() < 0.6 else int(rg.integers(2, 4))); N = WIN_SAMPLES + 8000
    ks = list(pool); pr = np.array([KW[k] for k in ks]); pr /= pr.sum(); out = np.zeros(N, np.float32)
    for _ in range(v):
        q = pool[ks[rg.choice(len(ks), p=pr)]]; s = q[rg.integers(len(q))]; x = s['x']; sp = rg.uniform(.85, 1.2) if rg.random() < .5 else 1.
        o = int(rg.choice(s['act'])) - 8000; L = int(N * sp) + 1; seg = np.zeros(L, np.float32); a = max(0, o); b = min(len(x), o + L)
        if b > a: seg[a-o:b-o] = x[a:b]
        if sp != 1.: seg = np.interp(np.arange(N) * sp, np.arange(L), seg).astype(np.float32)
        seg = seg[:N]; out += seg / (np.sqrt(np.mean(seg[8000:]**2)) + 1e-4) * rg.uniform(0.4, 1.0)
    if rg.random() < .2:                                     # somebody stops or starts talking in this second
        c = 8000 + int(rg.integers(4000, 12000)); g = np.ones(N, np.float32)
        if rg.random() < .5: g[c:] = 0
        else: g[:c] = 0
        out *= np.convolve(g, np.ones(400) / 400, 'same')
    if hard:
        if rg.random() < .6: out = room(out, rg)
        u = rg.random()
        if u < .22: out = sosfilt(butter(int(rg.integers(1, 5)), rg.uniform(600, 4000), 'low', fs=FS, output='sos'), out)
        elif u < .42: out = sosfilt(butter(int(rg.integers(1, 4)), rg.uniform(200, 1300), 'high', fs=FS, output='sos'), out)
        if rg.random() < .12: r = np.sqrt(np.mean(out**2)); k = rg.uniform(.8, 3) * r; out = np.clip(out, -k, k)
    out = out[8000:]; return (out / (np.sqrt(np.mean(out**2)) + 1e-9) * .8).astype(np.float32)
NORM_MU, NORM_SD = -6.0, 2.0
ARCH = {'base': [8, 16, 32, 32], 'wide': [12, 24, 40, 40]}
rng = np.random.default_rng(0); tf.keras.utils.set_random_seed(0)
items = unpack('mm_' + DATA)
QUIET = unpack('mm_quiet') if sys.argv[4:] == ['final'] else []      # the user's silent room: only the board's model may learn it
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
def vary(b, p=.6):
    """Another room / case / power supply: quieter or louder, other colour, mains hum with odd harmonics, amplifier hiss."""
    if rng.random() > p: return b
    F = np.fft.rfft(b); f = np.fft.rfftfreq(len(b), 1 / FS); kn = np.log2([30, 60, 125, 250, 500, 1000, 2000, 4000, 8000])
    g = rng.uniform(-14, 3) + np.clip(np.cumsum(rng.normal(0, 3.5, 9)), -12, 8)      # smooth random curve, mostly quieter
    w = np.fft.irfft(F * 10**(np.interp(np.log2(np.maximum(f, 20)), kn, g) / 20), len(b)).astype(np.float32); t = np.arange(len(b)) / FS
    if rng.random() < .6:
        f0 = rng.choice([50, 50, 60]); amp = 10**(rng.uniform(-62, -38) / 20); fall = rng.uniform(.8, 2.2); even = rng.uniform(0, .5); first = 10**(rng.uniform(0, 22) / 20)
        for h in range(1, 24): w = w + amp / h**fall * (first if h == 1 else 1) * (even if h % 2 == 0 else 1) * np.sin(2 * np.pi * f0 * h * t + rng.uniform(0, 6.3)) * rng.uniform(.4, 1.4)
    if rng.random() < .5:
        n = rng.standard_normal(len(b)) * 10**(rng.uniform(-82, -54) / 20)
        if rng.random() < .5: n = sosfilt(butter(1, rng.uniform(500, 5000), rng.choice(['low', 'high']), fs=FS, output='sos'), n)
        w = w + n
    return w.astype(np.float32)
def audible(b):
    """Level of the background without the inaudible rumble / mains hum below 200 Hz."""
    F = np.fft.rfft(b); f = np.fft.rfftfreq(len(b), 1 / FS); F[f < 200] = 0; return rms(np.fft.irfft(F, len(b)))
def level(b, lo, hi, over):
    """A level the board's mics really see (dBFS), at least `over` dB above what is audible in the room."""
    return max(10**(rng.uniform(lo, hi) / 20), audible(b) * 10**(rng.uniform(over, over + 8) / 20))
def rms(w): return float(np.sqrt(np.mean(w**2)) + 1e-9)
def pools(folds):
    P = {k: [it for it in items if it['cls'] == k and it['fold'] in folds] for k in range(NC)}
    P['mic_bg'] = [it for it in P[0] if it['mic'] and it['src'] == 'spresense']
    if 9 in folds: P['mic_bg'] = P['mic_bg'] + QUIET * 14
    P['gap'] = [it for it in P[0] if it['src'] == 'spresense-gap']
    P['esc_bg'] = [it for it in P[0] if it['src'].startswith('esc50')]
    P['syn_bg'] = [it for it in P[0] if it['src'] == 'synthetic']
    P['isn'] = [it for it in P[0] if it['src'] == 'is1000-noise']
    P['hbg'] = [it for it in P[0] if it['src'] == 'humbug-bg']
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
        if P['isn'] and rng.random() < 0.15: it = P['isn'][rng.integers(len(P['isn']))]   # lab-mic hiss alone = not an insect
        if P['hbg'] and rng.random() < 0.15: it = P['hbg'][rng.integers(len(P['hbg']))]   # mosquito-trap background (not a mosquito)
    else:
        w = np.array([i.get('w', 1.) for i in P[k]]); it = P[k][rng.choice(len(w), p=w / w.sum())]
    if k != 0 and not it['mic'] and any(i['mic'] for i in P[k]) and rng.random() < 0.4:
        mics = [i for i in P[k] if i['mic']]; it = mics[rng.integers(len(mics))]
    w = win(it)
    if k == 0 and (it['mic'] or it['src'] == 'synthetic'): w = vary(w, .65)
    bg = vary(win(P['mic_bg'][rng.integers(len(P['mic_bg']))]), .5)
    if it['mic']: w = w + bg * (rng.uniform(0, 0.8) if rng.random() < 0.4 else 0)
    else:
        if rng.random() < 0.25:                                  # some sources stop at 4 kHz (phone recordings):
            w = sosfilt(butter(6, 3800, 'low', fs=FS, output='sos'), w)   # don't let 'no highs' mean 'mosquito'
        if k in SPECIES and rng.random() < 0.5:                 # small speaker: weak below 120-350 Hz
            w = sosfilt(butter(2, rng.uniform(120, 350), 'high', fs=FS, output='sos'), w)
        w = bg + w / rms(w) * (level(bg, -54, -22, 8) if rng.random() < .3 else rms(bg) * 10**(rng.uniform(0, 25)/20))
    if k and k != HV and not it['mic'] and rng.random() < .2: w = room(w, rng, wet=rng.uniform(.1, .8))
    if k == HV and rng.random() < 0.88:                       # talking = real speech heard through the mics
        w = bg + talk(SP_TRAIN, rng) / .8 * level(bg, -56, -12, 5)     # faint across the room ... right at the mics
    if k in INSECT and rng.random() < 0.4:                    # people talking OVER the insect, often louder than it
        t = talk(SP_TRAIN, rng); w = w + t * rms(w) * 10**(-rng.uniform(-12, 6)/20)
        return augment(w)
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
def warm(arch, start):
    """Start from the current model; the new class gets a fresh output, the others keep theirs."""
    m = model(arch); o = tf.keras.models.load_model(start)
    if not CFG['NEW']: m.set_weights(o.get_weights()); return m      # same classes, more data
    new = CLS.index(CFG['NEW'][0])
    for a, b in zip(m.layers[:-1], o.layers[:-1]): a.set_weights(b.get_weights())
    (w, b), (W, B) = o.layers[-1].get_weights(), m.layers[-1].get_weights(); keep = [k for k in range(NC) if k != new]
    W[:, keep] = w; B[keep] = b; W[:, new] = w.mean(1); B[new] = b.mean() - 1; m.layers[-1].set_weights([W, B]); return m
def fit(arch, folds, epochs, n=40):
    P = pools(folds); st = os.environ.get('START'); LR = 1.5e-3 if st else 2e-3; m = warm(arch, st) if st else model(arch)
    for e in range(epochs):
        m.optimizer.learning_rate.assign(LR * 0.5 * (1 + np.cos(np.pi * e / epochs)))
        for _ in range(6):
            ks = [k for k in range(NC) for _ in range(int(n * (4 if k == 0 else 2.5 if CLS[k] == 'FL' else 1.5 if CLS[k] == 'KM' else 3.5 if CLS[k] == 'HV' else 1.5 if CLS[k] in ('FR', 'BI') else 1))) if P[k]]
            X = feats([example(k, P) for k in ks]); m.train_on_batch(spec_aug(X), np.array(ks))
        if e % 10 == 9: print(f'  epoch {e+1}', flush=True)
    return m
if __name__ == '__main__':
    arch, EPOCHS, TAG = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    if sys.argv[4:] == ['final']:
        m = fit(arch, {0, 1, 2, 3, 9}, EPOCHS); m.save(f'final_{TAG}.keras'); print('saved'); sys.exit()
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
        for nk in (RW, MA, HV):
            for snr in (12, 6, 0, -6):
                W = []
                for _ in range(30):
                    w = example(k, P0, snr_lo=snr) if False else None
                    it = P0[k][rng.integers(len(P0[k]))]; w = win(it, train=False, off=int(rng.choice(it['act'])))
                    bg = win(P0['mic_bg'][rng.integers(len(P0['mic_bg']))], train=False)
                    if not it['mic']: w = bg + w / rms(w) * rms(bg) * 10**(15/20)
                    n = win(P0[nk][rng.integers(len(P0[nk]))], train=False); W.append(w + n / rms(n) * rms(w) * 10**(-snr/20))
                p = tf.nn.softmax(m.predict(feats(W), verbose=0)).numpy(); sweep[(k, nk, snr)] = p
    talkev = {}
    for k in sorted(INSECT):
        if not P0[k]: continue
        for snr in (6, 0, -6, -12):                            # insect level relative to the talking
            W = []
            for _ in range(40):
                it = P0[k][rng.integers(len(P0[k]))]; w = win(it, train=False, off=int(rng.choice(it['act'])))
                bg = win(P0['mic_bg'][rng.integers(len(P0['mic_bg']))], train=False)
                if not it['mic']: w = bg + w / rms(w) * rms(bg) * 10**(15/20)
                W.append(w + talk(SP_TEST, rng) * rms(w) * 10**(-snr/20))
            talkev[(k, snr)] = tf.nn.softmax(m.predict(feats(W), verbose=0)).numpy()
    W = []
    for _ in range(300):                                       # talking alone (no insect), held-out speakers
        bg = win(P0['mic_bg'][rng.integers(len(P0['mic_bg']))], train=False)
        W.append(bg + talk(SP_TEST, rng) * rms(bg) * 10**(rng.uniform(5, 30)/20))
    talkev['alone'] = tf.nn.softmax(m.predict(feats(W), verbose=0)).numpy()
    np.save(f'eval_{TAG}.npy', np.array([seqs, sweep, talkev], dtype=object), allow_pickle=True); print('eval saved')
