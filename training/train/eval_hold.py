import numpy as np
import eval_rules as E
P = np.load('cv_probs_v3.npy'); extra = list(np.load('cv_extra_v3.npy', allow_pickle=True))
K, T, M = 3, [.7, .7, .8], [1, 1, 2]
def decide_hold(seq, hold_min, hold_checks):
    out, shown, since = [], 0, 0
    for j in range(len(seq)):
        win = seq[max(0, j-K+1):j+1]; a = win.mean(0); k = int(a.argmax())
        cand = k if k and a[k] >= T[k-1] and (win.argmax(1) == k).sum() >= min(M[k-1], len(win)) else 0
        if cand: shown, since = cand, 0                    # strict rule to switch ON (or change insect)
        elif shown and a[shown] >= hold_min: since = 0      # still fairly sure -> keep
        elif shown and since < hold_checks: since += 1      # short dip -> keep for a moment
        else: shown = 0
        out.append(shown)
    return np.array(out)
def flicker(s): return sum(1 for a, b in zip(s, s[1:]) if (a > 0) != (b > 0))
print('setting                    | shown KO AO HA | ON/OFF changes per minute of HA | false alarms BG OT | look-alikes everyday | real-wingbeat HA')
for name, hm, hc in [('now (no hold)', 2.0, 0), ('hold 40% + 2 s', 0.4, 4), ('hold 50% + 2 s', 0.5, 4), ('hold 40% + 3 s', 0.4, 6)]:
    E.decide = lambda s, *_ , hm=hm, hc=hc: decide_hold(s, hm, hc)
    r, fa, ex = E.score(P, extra, 0, 0, 0)
    seqs = E.sequences(P); ha = [E.decide(p) for l, q, p in seqs if l == 3]
    fpm = sum(flicker(s) for s in ha) / (sum(len(s) for s in ha) * 0.5 / 60)
    print(f'{name:26s} | {100*r[1]:5.1f} {100*r[2]:5.1f} {100*r[3]:5.1f} | {fpm:5.1f} | {100*fa["BG"]:.1f}% {100*fa["OT"]:.1f}% | {100*ex["CF"]:.1f}% {100*ex["NEG"]:.1f}% | {100*(ex["HA@6dB"]+ex["HA@12dB"])/2:.1f}%')
