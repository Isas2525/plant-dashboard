import numpy as np, sys
clips = list(np.load('clips.npy', allow_pickle=True)); starts = np.load('starts.npy')
P = np.load(sys.argv[1]); NAMES = ['BG/OT', 'KO', 'AO', 'HA']
lab = np.array([clips[c]['label'] for c, _ in starts])
for K in (1, 5, 9):        # average the last K windows (hop 0.25 s): 1 s, 2 s, 3 s of audio
    cm = np.zeros((4, 4), int)
    for c in np.unique(starts[:, 0]):
        idx = np.where(starts[:, 0] == c)[0]; idx = idx[np.argsort(starts[idx, 1])]
        for j in range(len(idx)):
            lo = j
            while lo > 0 and j - lo + 1 < K and starts[idx[lo], 1] - starts[idx[lo-1], 1] == 4000: lo -= 1   # only contiguous windows
            p = P[idx[lo:j+1]].mean(0).argmax(); cm[lab[idx[j]], p] += 1
    print(f'smoothing over {K} windows ({0.75+0.25*K:.2f} s): ' + '  '.join(f'{n} {cm[i,i]/cm[i].sum():.3f}' for i, n in enumerate(NAMES)) + f'   | false alarms on BG/OT: {cm[0,1:].sum()}/{cm[0].sum()}')
