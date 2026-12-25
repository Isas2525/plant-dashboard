"""Put a list-of-dicts dataset into one flat file that several programs can share without copies."""
import numpy as np, pickle, os, sys
def pack(src, dst):
    L = list(np.load(src, allow_pickle=True)); off = 0; idx = []
    with open(dst + '.dat', 'wb') as f:
        for d in L:
            x = np.ascontiguousarray(d['x']); pad = -off % 16; f.write(b'\0' * pad); off += pad
            idx.append(dict(d, x=(off, x.shape, str(x.dtype)))); f.write(x.tobytes()); off += x.nbytes
    pickle.dump(idx, open(dst + '.idx', 'wb'))
def unpack(dst):
    m = np.memmap(dst + '.dat', np.uint8, 'r'); out = []
    for d in pickle.load(open(dst + '.idx', 'rb')):
        o, sh, dt = d['x']; n = int(np.prod(sh)) * np.dtype(dt).itemsize; out.append(dict(d, x=np.ndarray(sh, dt, m, o)))
    return out
if __name__ == '__main__': pack(sys.argv[1], sys.argv[2])
