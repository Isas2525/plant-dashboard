import numpy as np, sys, glob, subprocess
from feat import *
from export import forward_ref
clips = list(np.load('clips.npy', allow_pickle=True)); starts = np.load('starts.npy')
Q, Dq = np.load(sys.argv[1], allow_pickle=True)
rng = np.random.default_rng(5)
def load16(fn):
    raw = subprocess.run(['ffmpeg','-v','error','-i',fn,'-ac','1','-ar','48000','-f','f32le','-'], capture_output=True).stdout
    return decimate(np.frombuffer(raw, np.float32).copy())
src = {k: [load16(f) for f in sorted(glob.glob(f'/home/claude/edgeai/playback/{k}_0*.wav'))] for k in ('KO','AO','HA')}
noise = {'YouTube (OT)': [c['x'][0] for c in clips if c['pre']=='OT'], 'room (BG)': [c['x'][0] for c in clips if c['pre']=='BG']}
K, T, M = 3, [.7,.7,.9], [1,1,2]
def run(seq):
    out, sh, since = [], 0, 0
    for j in range(len(seq)):
        win = seq[max(0,j-K+1):j+1]; a = win.mean(0); k = int(a.argmax())
        cand = k if k and a[k] >= T[k-1] and (win.argmax(1)==k).sum() >= min(M[k-1], len(win)) else 0
        if cand: sh, since = cand, 0
        elif sh and a[sh] >= .4: since = 0
        elif sh and since < 4: since += 1
        else: sh = 0
        out.append(sh)
    return np.array(out)
print('SNR dB  | ' + ' | '.join(f'{n}: KO AO HA shown, wrong' for n in noise))
for snr in (12, 6, 3, 0, -3, -6, -10):
    row = []
    for nn, nl in noise.items():
        res = {}; wrong = 0; tot = 0
        for ci, (k, lst) in enumerate(src.items()):
            hits = []
            for x in lst:
                for rep in range(2):
                    nz = nl[rng.integers(len(nl))]; L = min(len(x), len(nz)); o = rng.integers(0, max(1, len(nz) - L + 1))
                    n = nz[o:o+L]; s = x[:L]
                    # SNR measured over the whole clip (insect active parts are louder than the average)
                    mix = n + s / np.sqrt(np.mean(s**2)) * np.sqrt(np.mean(n**2)) * 10**(snr/20)
                    P = []
                    for st in range(0, L - WIN_SAMPLES, 7680):
                        lg = forward_ref(logmel(mix[st:st+WIN_SAMPLES]), Q, Dq); p = np.exp(lg-lg.max()); P.append(p/p.sum())
                    sh = run(np.array(P)); hits.append((sh == ci+1).mean()); wrong += ((sh > 0) & (sh != ci+1)).sum(); tot += len(sh)
            res[k] = 100*np.mean(hits)
        row.append(f"{res['KO']:3.0f} {res['AO']:3.0f} {res['HA']:3.0f}, {100*wrong/tot:4.1f}%")
    print(f'{snr:6d}  | ' + ' | '.join(row), flush=True)
