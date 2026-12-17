import numpy as np, json, sys
import os; C = json.load(open(os.environ.get('CFG', 'items8.json'))); CLS = C['CLS']; FO = C['FIRST_OTHER']; INS = list(range(1, FO)); CIC = list(range(6, 13))
seqs, sweep, talk = np.load(sys.argv[1] if len(sys.argv) > 1 and sys.argv[1].endswith('.npy') else 'eval_v8.npy', allow_pickle=True); seqs = [s for s in seqs if s['src'] != 'spresense-gap']
def run(T, G=.85, H=.4, HC=4):
    """Full display rule (same as the C++): strict -> cicada group -> hold -> maybe list."""
    out = []
    for s in seqs:
        p = s['p']; lab = hold = 0; ml = []; mh = 0; res = []
        for j in range(len(p)):
            w = p[max(0, j-2):j+1]; a = w.mean(0); best = int(a.argmax())
            M = 2 if best < FO else 1
            if best and (a[best] < T[best] or (w.argmax(1) == best).sum() < min(M, len(w))): best = 0
            cic = a[6:13].sum()
            if not best and cic >= .9 and sum(6 <= t <= 12 for t in w.argmax(1)) >= min(2, len(w)):
                sp = 7 + int(a[7:13].argmax()); best = sp if a[sp] >= .25 else 6
            sh = lab; sc = 6 <= sh <= 12
            if best: sh, hold = best, 0
            elif sh and (a[sh] >= H or (sc and cic >= H)): hold = 0
            elif sh and hold < HC: hold += 1
            else: sh = 0
            lab = sh; ins = a[1:FO].sum(); new = []
            if not sh and ins >= G and sum(1 <= t < FO for t in w.argmax(1)) >= min(2, len(w)):
                cum = 0
                for k in sorted(INS, key=lambda k: -a[k]):
                    if a[k] < .1 or len(new) == 3: break
                    new.append(k); cum += a[k]
                    if cum >= .85 * ins: break
            if new: ml, mh = new, 0
            elif not sh and ml and ins >= H and mh < HC: mh += 1
            else: ml = []
            res.append((sh, list(ml)))
        out.append((s, res))
    return out
def summary(T, verbose=False):
    out = run(T); per = {}; fa = n = 0; wrong1 = tot_ins = 0
    for s, res in out:
        k = s['cls']
        if k in INS:
            for j, (sh, ml) in enumerate(res):
                if not s['active'][j]: continue
                d = per.setdefault(k, [0, 0, 0, 0]); d[3] += 1; tot_ins += 1
                same = lambda x: x == k or (x in CIC and k in CIC)
                if sh and same(sh): d[0] += 1
                elif not sh and any(same(x) for x in ml): d[1] += 1
                elif (sh in INS) or ml: d[2] += 1; wrong1 += 1
        else:
            for sh, ml in res: n += 1; fa += (sh in INS) or bool(ml)
    return per, 100 * fa / n, 100 * wrong1 / tot_ins
if __name__ == "__main__":
    T0 = C["T"]
    per, fa, wr = summary(T0)
    print(f'non-insect sounds showing an insect/list: {fa:.2f}% | insect playing but wrong name/list: {wr:.1f}%')
    for k, (a, b, c, n) in sorted(per.items()):
        print(f'  {CLS[k]}: one name {100*a/n:3.0f}%  in maybe-list {100*b/n:3.0f}%  wrong {100*c/n:3.0f}%  (n={n})')
