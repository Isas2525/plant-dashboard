import numpy as np, sys
sys.path.insert(0, '/home/claude/edgeai/train')
from scipy.io import wavfile
from feat import *
sys.path.insert(0, '/home/claude/edgeai/v6')
from export6 import forward_ds as forward_ref
Q, Dq = np.load(sys.argv[3] if len(sys.argv) > 3 else '/home/claude/edgeai/v6/InsectModel_hold0.h.Q.npy', allow_pickle=True)
wav, dump = sys.argv[1], sys.argv[2]
sr, x = wavfile.read(wav); x16 = decimate(x.astype(np.float32).mean(1) / 32768)
NC = 20; rec = 4 + NFRAMES*NMEL*4 + 4*NC; raw = open(dump, 'rb').read(); n = len(raw) // rec
fmax = lmax = 0; agree = 0
for i in range(n):
    r = raw[i*rec:(i+1)*rec]
    total = np.frombuffer(r[:4], np.uint32)[0]
    melc = np.frombuffer(r[4:4+NFRAMES*NMEL*4], np.float32).reshape(NFRAMES, NMEL)
    lc = np.frombuffer(r[-4*NC:], np.float32)
    s = int(total) - (NFRAMES-1)*HOP - NFFT
    melp = logmel(x16[s:s+WIN_SAMPLES]); lp = forward_ref(melp, Q, Dq)
    fmax = max(fmax, np.abs(melc - melp).max()); lmax = max(lmax, np.abs(lc - lp).max()); agree += lc.argmax() == lp.argmax()
print(f'{wav.split("/")[-1]}: {n} classifications | max feature diff {fmax:.2e} | max logit diff {lmax:.2e} | same class {agree}/{n}')
