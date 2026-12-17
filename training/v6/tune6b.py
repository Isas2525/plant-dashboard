import numpy as np, itertools, sys
CLS = ['BG','KO','AO','HA','FL','KT','SE','BI','FR','HV','MA','RW']; NC = 12; INSECT = {1,2,3,4,5,6}
seqs, sweep = np.load(sys.argv[1], allow_pickle=True); seqs = [s for s in seqs if s['src'] != 'spresense-gap']
def show(p, T, M, hm, top, hc=4, K=3):
    out, sh, since = [], 0, 0
    for j in range(len(p)):
        w = p[max(0, j-K+1):j+1]; a = w.mean(0); k = int(a.argmax())
        cand = k if k and a[k] >= T[k] and (w.argmax(1) == k).sum() >= min(M[k], len(w)) else 0
        keep = sh and a[sh] >= hm and (not top or k == sh)
        if cand: sh, since = cand, 0
        elif keep: since = 0
        elif sh and since < hc: since += 1
        else: sh = 0
        out.append(sh)
    return np.array(out)
def score(T, M, hm, top, hc):
    ok = {k: [] for k in range(1, NC)}; wrong = []; si = []
    for s in seqs:
        sh = show(s['p'], T, M, hm, top, hc); a = s['active']
        if s['cls'] and a.any(): ok[s['cls']] += list(sh[a] == s['cls'])
        if s['cls'] not in INSECT: wrong += list(np.isin(sh, list(INSECT)))
        if s['mic'] and s['cls'] == 0: si += list(np.isin(sh, list(INSECT)))
    return {k: np.mean(v) for k, v in ok.items() if v}, np.mean(wrong), np.mean(si)
res = []
for ti, th, mh, hm, top, hc, to in itertools.product((.8, .9, .95), (.9, .95), (2, 3), (.4, .6, .8), (0, 1), (2, 4), (.5, .6)):
    T = [0, ti, ti, th, ti, ti, ti, to, to, to, to, to]; M = [0, 2, 2, mh, 2, 2, 2, 1, 1, 1, 1, 1]
    ok, wr, si = score(T, M, hm, top, hc)
    res.append((wr, si, np.mean([ok[k] for k in INSECT]), np.mean([ok[k] for k in (7,8,9,10,11)]), (ti, th, mh, hm, top, hc, to), ok))
print('lowest false-insect', round(100*min(r[0] for r in res), 2), '% | lowest on your silence/YouTube', round(100*min(r[1] for r in res), 2), '%')
for lim in (0.003, 0.005, 0.008, 0.01, 0.015):
    c = [r for r in res if r[0] <= lim and r[1] <= 0.002]
    if not c: print(f'false <= {100*lim:.1f}% & YouTube ~0: none'); continue
    wr, si, ins, oth, prm, ok = max(c, key=lambda r: r[2] + 0.3*r[3])
    print(f'false <= {100*lim:.1f}% (got {100*wr:.2f}%, YouTube {100*si:.2f}%): insects {100*ins:.0f}% others {100*oth:.0f}% | T,Thornet,Mhornet,hold,top,holdN,Tother={prm} | ' + ' '.join(f'{CLS[k]}{100*v:.0f}' for k, v in ok.items()))
