import numpy as np, os
os.environ['TF_CPP_MIN_LOG_LEVEL'] = '3'
import tensorflow as tf
from feat import *
from export import fold, quant, forward_ref, write_header, NORM_MU, NORM_SD
m = tf.keras.models.load_model('final_v5.keras')
L, D = fold(m); Q, Dq = quant(L, D)
clips = list(np.load('clips.npy', allow_pickle=True)); starts = np.load('starts.npy')
lab = np.array([clips[c]['label'] for c, _ in starts])
rng = np.random.default_rng(1); sel = rng.choice(len(starts), 600, replace=False)
F = logmel_batch(np.stack([clips[c]['x'][0, s:s+WIN_SAMPLES] for c, s in starts[sel]]))
kf = m.predict(((F - NORM_MU) / NORM_SD)[..., None], verbose=0)
rf = np.stack([forward_ref(f, Q, Dq) for f in F])
print('keras float vs int8-weight reference: same class on', (kf.argmax(1) == rf.argmax(1)).mean()*100, '% of 600 windows; max logit diff', np.abs(kf - rf).max())
print('training-set accuracy (sanity only): keras', (kf.argmax(1) == lab[sel]).mean(), ' int8 ref', (rf.argmax(1) == lab[sel]).mean())
write_header(Q, Dq, '/home/claude/tft/InsectModel.h', rule=(3, [0.7, 0.7, 0.9], [1, 1, 2]))
np.save('Q.npy', np.array([Q, Dq], dtype=object), allow_pickle=True)
nbytes = sum(l['q'].size for l in Q) + Dq['q'].size
print('int8 weights', nbytes, 'bytes; params incl. scales/bias', nbytes + 4*sum(2*len(l['sc']) for l in Q) + 8*4)
