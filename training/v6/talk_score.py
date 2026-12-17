import numpy as np, sys, json, os
DATA = os.environ.get('DATA', 'items7')
CFG = json.load(open(DATA + '.json')) if os.path.exists(DATA + '.json') else dict(CLS='BG KO AO HA FL KT SE AB KU TK NI HI MI KN KG BI FR HV MA RW'.split(), FIRST_OTHER=15)
CLS = CFG['CLS']; FO = CFG['FIRST_OTHER']; INS = list(range(1, FO))
T = np.array(CFG.get('T', [0, .98, .98, .95, .95, .95, .95, .9] + [.8] * 7 + [.5] * 5))
def decide(a):
    k = int(a.argmax())
    if k and a[k] >= T[k]: return k, []
    ins = a[1:FO].sum()
    if ins >= .85 and 1 <= k < FO:
        L = []; c = 0
        for j in sorted(INS, key=lambda j: -a[j]):
            if a[j] < .1 or len(L) == 3: break
            L.append(j); c += a[j]
            if c >= .85 * ins: break
        return 0, L
    return 0, []
def score(res, name):
    print(f'== {name}: insect under talking (held-out speakers). one-name-right / in-maybe-list / wrong-or-missing')
    for snr in (6, 0, -6, -12):
        r1 = r2 = n = 0
        for k in INS:
            if (k, snr) not in res: continue
            for p in res[(k, snr)]:
                s, L = decide(p); n += 1; r1 += s == k; r2 += (s == 0 and k in L)
        print(f'   insect {snr:+3d} dB vs talking: {100*r1/n:3.0f}% one name, {100*r2/n:3.0f}% in list, total found {100*(r1+r2)/n:3.0f}%')
    al = res['alone']; fa = sum(1 for p in al if (lambda s, L: s in INS or bool(L))(*decide(p)))
    hv = np.mean(al.argmax(1) == CLS.index('HV'))
    print(f'   talking alone: insect/list shown {100*fa/len(al):.1f}%, recognised as 人の声 {100*hv:.0f}%')
for f in sys.argv[1:]:
    d = np.load(f, allow_pickle=True)
    res = d.item() if d.dtype == object and d.shape == () else d[2]
    score(res, f)
