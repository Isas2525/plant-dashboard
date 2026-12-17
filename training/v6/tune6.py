import numpy as np, itertools, sys
CLS = ['BG','KO','AO','HA','FL','KT','SE','BI','FR','HV','MA','RW']; NC = 12; INSECT = {1,2,3,4,5,6}
seqs, sweep = np.load(sys.argv[1], allow_pickle=True)
def show(p, T, M, mg, K=3, hm=.4, hc=4):
    out, sh, since = [], 0, 0
    for j in range(len(p)):
        w = p[max(0, j-K+1):j+1]; a = w.mean(0); o = np.argsort(a); k = int(o[-1]); second = a[o[-2]]
        cand = k if k and a[k] >= T[k] and a[k] - second >= mg[k] and (w.argmax(1) == k).sum() >= min(M[k], len(w)) else 0
        if cand: sh, since = cand, 0
        elif sh and a[sh] >= hm: since = 0
        elif sh and since < hc: since += 1
        else: sh = 0
        out.append(sh)
    return np.array(out)
def score(T, M, mg):
    ok = {k: [] for k in range(1, NC)}; wrong = []; silence = []
    for s in seqs:
        sh = show(s['p'], T, M, mg); a = s['active']
        if s['cls'] and a.any(): ok[s['cls']] += list(sh[a] == s['cls'])
        if s['cls'] not in INSECT: wrong += list(np.isin(sh, list(INSECT)))
        if s['mic'] and s['cls'] == 0: silence += list(np.isin(sh, list(INSECT)))
    return {k: np.mean(v) for k, v in ok.items() if v}, np.mean(wrong), np.mean(silence)
res = []
for ti, th, mgi, mo, to in itertools.product((.7, .8, .85, .9), (.85, .9), (0, .3, .5, .6), (0, .2), (.4, .5, .6)):
    T = [0, ti, ti, th, ti, ti, ti, to, to, to, to, to]; M = [0, 1, 1, 2, 2, 1, 1, 1, 1, 1, 1, 1]
    mg = [0] + [mgi]*6 + [mo]*5
    ok, wr, si = score(T, M, mg)
    ins = np.mean([ok[k] for k in INSECT]); oth = np.mean([ok[k] for k in (7, 8, 9, 10, 11)])
    res.append((wr, si, ins, oth, ti, th, mgi, mo, to, ok))
print('false insect | silence | insects shown | other sounds named | insect T, hornet T, insect margin, other margin, other T')
for wr, si, ins, oth, ti, th, mgi, mo, to, ok in sorted([r for r in res if r[0] <= 0.004 and r[1] == 0], key=lambda r: -(r[2] + 0.3*r[3]))[:8]:
    print(f'{100*wr:5.2f}% | {100*si:.1f}% | {100*ins:5.1f}% | {100*oth:5.1f}% | {ti} {th} {mgi} {mo} {to} | ' + ' '.join(f'{CLS[k]}{100*v:.0f}' for k, v in ok.items()))
