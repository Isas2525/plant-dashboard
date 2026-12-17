"""'Maybe one of these' rule: sure -> one name; insect-like but unsure -> up to 3 likely insects."""
import numpy as np, sys
CLS='BG KO AO HA FL KT SE AB KU TK NI HI MI KN KG BI FR HV MA RW'.split(); INS=list(range(1,15)); CIC=list(range(6,13))
T=[0,.95,.95,.90,.95,.95,.95]+[.8]*8+[.5]*5; M=[0,2,2,2,2,2,2]+[2]*8+[1]*5
def decide(w, G, PMIN, CUM):
    """w: last <=3 probability vectors. Returns (single label or 0, candidate list)."""
    a=w.mean(0); k=int(a.argmax())
    if k and a[k]>=T[k] and (w.argmax(1)==k).sum()>=min(M[k],len(w)): return k, []
    cic=a[CIC].sum()
    if cic>=.9 and np.isin(w.argmax(1),CIC).sum()>=min(2,len(w)):
        sp=7+int(a[7:13].argmax()); return (sp if a[sp]>=.25 else 6), []
    ins=a[INS].sum()
    if G and ins>=G and np.isin(w.argmax(1),INS).sum()>=min(2,len(w)):
        order=[INS[i] for i in np.argsort(-a[INS])]; L=[]; c=0
        for j in order:
            if a[j]<PMIN or len(L)==3: break
            L.append(j); c+=a[j]
            if c>=CUM*ins: break
        if len(L)>=2: return 0, L
        if len(L)==1: return 0, L          # one insect but below its sure-cutoff: still 'maybe'
    return 0, []
def run(seqs, G, PMIN=.1, CUM=.85):
    sure_ok=sure_bad=maybe_ok=maybe_bad=none=0; fa=n_non=0; sizes=[]
    for s in seqs:
        p=s['p']; act=s['active']
        for j in range(len(p)):
            single,L=decide(p[max(0,j-2):j+1],G,PMIN,CUM)
            if s['cls'] in INS and act[j]:
                if single: sure_ok+=single==s['cls']; sure_bad+=single!=s['cls'] and single in INS
                elif L: maybe_ok+=s['cls'] in L; maybe_bad+=s['cls'] not in L; sizes.append(len(L))
                else: none+=1
            if s['cls'] not in INS:
                n_non+=1; fa+=(single in INS) or bool(L)
    n=sure_ok+sure_bad+maybe_ok+maybe_bad+none
    return dict(sure=100*sure_ok/n, sure_wrong=100*sure_bad/n, maybe_right=100*maybe_ok/n, maybe_wrong=100*maybe_bad/n, silent=100*none/n,
                false_on_non_insects=100*fa/n_non, avg_list=np.mean(sizes) if sizes else 0)
if __name__=='__main__':
    seqs,_=np.load(sys.argv[1],allow_pickle=True); seqs=[s for s in seqs if s['src']!='spresense-gap']
    for G in (0,.6,.7,.8,.9):
        r=run(seqs,G); print(f'G={G}: '+'  '.join(f'{k} {v:.1f}' for k,v in r.items()))
