"""Quiet gaps inside cricket/tree-cricket recordings (insect not audible): what does the board show?"""
import numpy as np, sys
from feat import *
from export import forward_ref
clips = list(np.load('clips.npy', allow_pickle=True)); starts = np.load('starts.npy')
Q, Dq = np.load(sys.argv[1] if len(sys.argv) > 1 else 'Q.npy', allow_pickle=True)
kept = {(int(c), int(s)) for c, s in starts}
K, T, M = 3, [.7, .7, .8], [1, 1, 2]
tot = {}; seqs_out = {}
PHASES = [int(a) for a in (sys.argv[2].split(',') if len(sys.argv) > 2 else ['0'])]
for ci, c in enumerate(clips):
  for ph in PHASES:
      if c['pre'] not in ('KO', 'AO'): continue
      x = c['x'][0]; P = []; gap = []
      for s in range(ph, len(x) - WIN_SAMPLES, 7680):                 # board pace: every 0.48 s
          lg = forward_ref(logmel(x[s:s+WIN_SAMPLES]), Q, Dq); p = np.exp(lg - lg.max()); P.append(p / p.sum())
          g0 = s // 4000 * 4000; gap.append(not any((ci, g0 + d) in kept for d in (-4000, 0, 4000, 8000)))
      P = np.array(P); shown = []; sh = 0; since = 0
      for j in range(len(P)):
          win = P[max(0, j-K+1):j+1]; a = win.mean(0); k = int(a.argmax())
          if k and (a[k] < T[k-1] or (win.argmax(1) == k).sum() < min(M[k-1], len(win))): k = 0
          if k: sh, since = k, 0
          elif sh and a[sh] >= .4: since = 0
          elif sh and since < 4: since += 1
          else: sh = 0
          shown.append(sh)
      for g, sh in zip(gap, shown):
          if g: tot.setdefault(c['pre'], []).append(sh)
      seqs_out[c['name'] + f'@{ph}'] = ''.join(('.KAH'[k] if not g else '.kah'[k] if k else '_') for k, g in zip(shown, gap))
for pre, v in tot.items():
    v = np.array(v); own = {'KO': 1, 'AO': 2}[pre]
    print(f'{pre} clips, quiet gaps: {len(v)} checks | shown nothing {100*(v==0).mean():.0f}% | same insect (held) {100*(v==own).mean():.0f}% | WRONG insect {100*((v>0)&(v!=own)).mean():.1f}%  ({", ".join(f"{"_KAH"[k]}={int((v==k).sum())}" for k in (1,2,3) if k!=own and (v==k).sum())})')
for n, s in seqs_out.items():
    if 'h' in s or 'k' in s.replace('K','') or 'a' in s.replace('A',''): print(f'  {n}: {s}')
