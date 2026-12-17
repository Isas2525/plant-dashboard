import numpy as np, sys
CLS = ['BG','KO','AO','HA','FL','KT','SE','BI','FR','HV','MA','RW']; NC = 12; INSECT = {1,2,3,4,5,6}
seqs, sweep = np.load(sys.argv[1], allow_pickle=True); seqs = [s for s in seqs if s['src'] != 'spresense-gap']
T = [0, .7, .7, .9, .8, .75, .75, .7, .7, .7, .7, .7]; M = [0, 1, 1, 2, 2, 1, 1, 1, 1, 1, 1, 1]
if len(sys.argv) > 2: exec(sys.argv[2])
def show(p, K=3, hm=.4, hc=4):
    out, sh, since = [], 0, 0
    for j in range(len(p)):
        w = p[max(0, j-K+1):j+1]; a = w.mean(0); k = int(a.argmax())
        cand = k if k and a[k] >= T[k] and (w.argmax(1) == k).sum() >= min(M[k], len(w)) else 0
        if cand: sh, since = cand, 0
        elif sh and a[sh] >= hm: since = 0
        elif sh and since < hc: since += 1
        else: sh = 0
        out.append(sh)
    return np.array(out)
# window-level confusion on active windows
cm = np.zeros((NC, NC), int)
for s in seqs:
    for j in np.where(s['active'])[0]: cm[s['cls'], s['p'][j].argmax()] += 1
print('single-check accuracy per class (held-out):  ' + '  '.join(f'{CLS[k]} {100*cm[k,k]/max(1,cm[k].sum()):.0f}%' for k in range(NC)))
print('most common mistakes:', ', '.join(f'{CLS[i]}->{CLS[j]} {100*cm[i,j]/cm[i].sum():.0f}%' for i, j in sorted(((i, j) for i in range(NC) for j in range(NC) if i != j and cm[i].sum() and cm[i,j]/cm[i].sum() >= .08), key=lambda t: -cm[t]/cm[t[0]].sum())[:12]))
# screen (rule + hold) on active parts
sh_ok = {k: [] for k in range(NC)}; wrong_insect = []; mic_bg_any = []; mic = {1: [], 2: [], 3: []}
for s in seqs:
    sh = show(s['p']); a = s['active']
    if s['cls'] and a.any(): sh_ok[s['cls']] += list(sh[a] == s['cls'])
    if s['cls'] not in INSECT: wrong_insect += list(np.isin(sh, list(INSECT)))
    if s['mic'] and s['cls'] == 0: mic_bg_any += list(sh > 0)
    if s['mic'] and s['cls'] in mic and a.any(): mic[s['cls']] += list(sh[a] == s['cls'])
print('screen shows the right name (active parts):  ' + '  '.join(f'{CLS[k]} {100*np.mean(v):.0f}%' for k, v in sh_ok.items() if v))
print(f'insect shown while a NON-insect sound plays: {100*np.mean(wrong_insect):.2f}%   | anything shown on Spresense silence/YouTube: {100*np.mean(mic_bg_any):.2f}%')
print('your Spresense recordings (held-out): ' + '  '.join(f'{CLS[k]} {100*np.mean(v):.0f}%' for k, v in mic.items() if v))
# noise sweep
print('insect found under noise (single check, held-out):')
for nk in (11, 10, 9):
    print(f'  under {CLS[nk]}: ' + ' | '.join(f'{snr:+d}dB ' + ' '.join(f'{CLS[k]} {100*(sweep[(k, nk, snr)].argmax(1)==k).mean():3.0f}' for k in sorted(INSECT) if (k, nk, snr) in sweep) for snr in (12, 6, 0, -6)))
