import numpy as np, sys
sys.path.insert(0, '/home/claude/edgeai/train')
from feat import NFRAMES, NMEL
K, T, M = 3, [0.7, 0.7, 0.9], [1, 1, 2]
raw = open(sys.argv[1], 'rb').read(); rec = 4 + NFRAMES*NMEL*4 + 16; n = len(raw) // rec
L = np.array([np.frombuffer(raw[i*rec+rec-16:(i+1)*rec], np.float32) for i in range(n)])
P = np.exp(L - L.max(1, keepdims=True)); P /= P.sum(1, keepdims=True)
shown_c = [int(l.split()[1]) for l in open(sys.argv[2])]
py = []; shown = 0; since = 0
for j in range(n):
    win = P[max(0, j-K+1):j+1]; a = win.mean(0); k = int(a.argmax())
    if k and (a[k] < T[k-1] or (win.argmax(1) == k).sum() < min(M[k-1], len(win))): k = 0
    if k: shown, since = k, 0
    elif shown and a[shown] >= 0.4: since = 0
    elif shown and since < 4: since += 1
    else: shown = 0
    py.append(shown)
same = sum(int(a == b) for a, b in zip(py, shown_c))
flips = sum(1 for x, y in zip(shown_c, shown_c[1:]) if x != y)
print(f'{sys.argv[1].split("/")[-1]}: shown label C++ vs Python rule+hold: {same}/{n} identical; shown {"".join(".KAH"[k] for k in shown_c)} (changes {flips})')
