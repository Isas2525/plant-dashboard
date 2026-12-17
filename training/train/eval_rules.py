import numpy as np, sys
clips = list(np.load('clips.npy', allow_pickle=True)); starts = np.load('starts.npy')
lab = np.array([clips[c]['label'] for c, _ in starts]); pre = np.array([clips[c]['pre'] for c, _ in starts])
def sequences(P):
    """Per recording: probabilities at the board's pace (every 2nd 0.25 s window = 0.5 s), in time order, split at gaps."""
    out = []
    for c in np.unique(starts[:, 0]):
        idx = np.where(starts[:, 0] == c)[0]; idx = idx[np.argsort(starts[idx, 1])][::2]
        cut = [0] + [j for j in range(1, len(idx)) if starts[idx[j], 1] - starts[idx[j-1], 1] != 8000] + [len(idx)]
        for a, b in zip(cut[:-1], cut[1:]): out.append((lab[idx[a]], pre[idx[a]], P[idx[a:b]]))
    return out
def decide(seq, K, T, M):
    """Shown label per step: average of the last K results; an insect needs avg >= T and to be the top class
    in at least M of the last K single results; otherwise background."""
    shown = []
    for j in range(len(seq)):
        win = seq[max(0, j - K + 1):j + 1]; a = win.mean(0); k = int(a.argmax())
        if k and (a[k] < T or (win.argmax(1) == k).sum() < min(M, len(win))): k = 0
        shown.append(k)
    return np.array(shown)
def score(P, extra, K, T, M):
    seqs = sequences(P); r = {}
    for k in (1, 2, 3):
        s = [decide(p, K, T, M) for l, _, p in seqs if l == k]; s = np.concatenate(s); r[k] = (s == k).mean()
    fa = {}
    for g in ('BG', 'OT'):
        s = np.concatenate([decide(p, K, T, M) for l, q, p in seqs if q == g]); fa[g] = (s > 0).mean()
    ex = {}
    for name, snr, l, p in extra:
        s = decide(p[::2], K, T, M); key = (('CF' if name.startswith('CF_') else 'NEG') if l == 0 else ['', 'KO', 'AO', 'HA'][l]) + ('' if l == 0 else f'@{snr}dB')
        ex.setdefault(key, []).append((s == l).mean() if l else (s > 0).mean())
    return r, fa, {k: float(np.mean(v)) for k, v in ex.items()}
if __name__ == '__main__':
    P = np.load(sys.argv[1]); extra = list(np.load(sys.argv[2], allow_pickle=True)) if len(sys.argv) > 2 else []
    print('rule (K results averaged, T cutoff, M agree) | recall KO AO HA | false alarms BG OT | clean-source recall / everyday-sound false alarms')
    for K, T, M in [(3, .70, 1), (3, .80, 2), (4, .80, 3), (4, .85, 3), (5, .85, 4), (5, .90, 4), (6, .90, 5)]:
        r, fa, ex = score(P, extra, K, T, M)
        exs = ' '.join(f'{k} {100*v:.1f}%' for k, v in sorted(ex.items()))
        print(f'K={K} T={T:.2f} M={M} | {100*r[1]:5.1f} {100*r[2]:5.1f} {100*r[3]:5.1f} | {100*fa["BG"]:4.1f}% {100*fa["OT"]:4.1f}% | {exs}')
