"""Score talking-over-insects for a saved model with the same test as train8 (held-out group 0, held-out speakers)."""
import sys, os, numpy as np
os.environ['TF_CPP_MIN_LOG_LEVEL'] = '3'
sys.argv = [sys.argv[0]] + sys.argv[1:]
mp = sys.argv[1]
import train8 as T
import tensorflow as tf
m = tf.keras.models.load_model(mp)
rng = np.random.default_rng(123); P0 = T.pools({0}); res = {}
for k in sorted(T.INSECT):
    if not P0[k]: continue
    for snr in (6, 0, -6, -12):
        W = []
        for _ in range(40):
            it = P0[k][rng.integers(len(P0[k]))]; w = T.win(it, train=False, off=int(rng.choice(it['act'])))
            bg = T.win(P0['mic_bg'][rng.integers(len(P0['mic_bg']))], train=False)
            if not it['mic']: w = bg + w / T.rms(w) * T.rms(bg) * 10**(15/20)
            W.append(w + T.talk(T.SP_TEST, rng) * T.rms(w) * 10**(-snr/20))
        res[(k, snr)] = tf.nn.softmax(m.predict(T.feats(W), verbose=0)).numpy()
W = []
for _ in range(300):
    bg = T.win(P0['mic_bg'][rng.integers(len(P0['mic_bg']))], train=False)
    W.append(bg + T.talk(T.SP_TEST, rng) * T.rms(bg) * 10**(rng.uniform(5, 30)/20))
res['alone'] = tf.nn.softmax(m.predict(T.feats(W), verbose=0)).numpy()
np.save(sys.argv[2], np.array(res, dtype=object), allow_pickle=True); print('saved')
