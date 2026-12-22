import os,sys; os.environ['CFG']='items13.json'; sys.argv=['x','eval_v14.npy']
import numpy as np; exec(open('eval8.py').read().split('if __name__')[0]); K=CLS.index('KM')
for t in (.9,.8,.75,.7,.65,.6,.55,.5):
    T=list(C['T']); T[K]=t; per,fa,wr=summary(T); out=run(T); fk={}
    for s,r in out:
        if s['cls']!=K:
            n=sum(sh==K for sh,_ in r)
            if n: fk[CLS[s['cls']]]=fk.get(CLS[s['cls']],0)+n
    print(t,'KM found %.0f%%'%(100*per[K][0]/per[K][3]),'non-insect false %.2f%%'%fa,'wrong %.1f%%'%wr,'KM shown on other sounds (checks):',fk,'of',sum(len(r) for s,r in out if s['cls']!=K))
