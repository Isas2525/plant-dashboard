import numpy as np, sys
import eval_rules as E
P = np.load(sys.argv[1]); allx = list(np.load(sys.argv[2], allow_pickle=True))
extra = [e for e in allx if not str(e[0]).startswith('GAPSEQ_')]; gaps = [e for e in allx if str(e[0]).startswith('GAPSEQ_')]
def mk(K, T, M, hm, hc):
    def d(seq, *_):
        out, sh, since = [], 0, 0
        for j in range(len(seq)):
            win = seq[max(0, j-K+1):j+1]; a = win.mean(0); k = int(a.argmax())
            cand = k if k and a[k] >= T[k-1] and (win.argmax(1) == k).sum() >= min(M[k-1], len(win)) else 0
            if cand: sh, since = cand, 0
            elif sh and a[sh] >= hm: since = 0
            elif sh and since < hc: since += 1
            else: sh = 0
            out.append(sh)
        return np.array(out)
    return d
def flick(s): return sum(1 for a, b in zip(s, s[1:]) if (a > 0) != (b > 0))
gp = np.concatenate([p[g] for _, _, _, p, g in gaps]) if gaps else np.zeros((0, 4))
print(f'gap windows: {len(gp)} | single-check HA >= 0.5: {100*(gp[:,3]>=.5).mean():.1f}%  >= 0.8: {100*(gp[:,3]>=.8).mean():.1f}% | KO/AO wrong-way >=0.5: {100*((gp[:,1]>=.5)|(gp[:,2]>=.5)).mean():.1f}%')
print('rule                         | shown KO AO HA | HA on/off per min | FA BG OT | look-alikes everyday | real KO AO HA | gaps: WRONG insect')
for T, M in [([.7,.7,.8],[1,1,2]), ([.7,.7,.85],[1,1,2]), ([.75,.75,.85],[1,1,2])]:
    d = mk(3, T, M, .4, 4); E.decide = d
    r, fa, ex = E.score(P, extra, 0, 0, 0)
    ha = [d(p) for l, q, p in E.sequences(P) if l == 3]; fpm = sum(flick(s) for s in ha) / (sum(len(s) for s in ha) * .5 / 60)
    wrong = []; 
    for name, _, l, p, g in gaps:
        s = d(p); wrong += list(((s > 0) & (s != l))[g])
    src = lambda c: 100*(ex[f'{c}@6dB'] + ex[f'{c}@12dB'])/2
    print(f'T={T} M={M} | {100*r[1]:5.1f} {100*r[2]:5.1f} {100*r[3]:5.1f} | {fpm:4.1f} | {100*fa["BG"]:.1f}% {100*fa["OT"]:.1f}% | {100*ex["CF"]:.1f}% {100*ex["NEG"]:.1f}% | {src("KO"):5.1f} {src("AO"):5.1f} {src("HA"):5.1f} | {100*np.mean(wrong) if wrong else 0:.1f}%')
