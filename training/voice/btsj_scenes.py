import scenes as S, glob, os, numpy as np
for p in sorted(glob.glob('/home/claude/voice/btsj/z*/*/*/[0-9]*.mp3')):
    k=os.path.basename(p)[:3]
    if k not in ('331','332','333','468','470'): continue
    x=S.load(p,20,150)
    for snr in (12,22):
        for r,(t,w) in dict(dry=(0,0),room=(.4,.7)).items():
            rx=S.room(x,t,w); n=6*48000; b=S.bg(len(x)+n); y=b.copy(); y[n:]+=rx/S.act(rx)*np.sqrt(np.mean(b**2))*10**(snr/20); (np.clip(y,-.99,.99)*32767).astype(np.int16).tofile(f'scb/b{k}_{snr}_{r}.raw')
