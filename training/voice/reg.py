"""Regression: every kind of insect and other sound through the board code. python3 reg.py exe [exe2...]"""
import sys, os, glob, subprocess, collections, json, numpy as np
from concurrent.futures import ThreadPoolExecutor
if not os.path.exists('rg'):
    from scenes import *; os.makedirs('rg'); C=json.load(open('/home/claude/edgeai/v6/items15.json'))['CLS']; n=collections.Counter()
    def put(cls,src,x,mic=False,snr=15):
        lead=6*48000
        if mic: y=np.concatenate([bg(lead),x])
        else: b=bg(len(x)+lead); y=b.copy(); y[lead:]+=x/act(x)*np.sqrt(np.mean(b**2))*10**(snr/20)
        k=f'{cls}-{src}'; n[k]+=1; (np.clip(y,-.99,.99)*32767).astype(np.int16).tofile(f'rg/{k}-{n[k]:03d}.raw')
    up=lambda x: resample_poly(x.astype(np.float32),3,1).astype(np.float32)
    for i in I:
        c=C[i['cls']]
        if i['mic']: put(c,'yourmic',up(i['x'][0]),True)
        elif i['src'] in('synthetic','spresense-gap','fly','kame-long'): continue
        elif i['fold']==0 and i['x'].shape[-1]>=32000: put(c,'esc' if i['src'].startswith('esc') else 'lib',up(i['x']))
        elif c in('TO','SH','SZ'): put(c,'lib',up(np.tile(i['x'],3) if len(i['x'])<32000 else i['x']))
    for p in sorted(glob.glob('/home/claude/kame/up/*.wav')): put('KM','user',load(p))
    for p in sorted(glob.glob('/home/claude/hae/up/*.wav')): put('FL','user',load(p))
    for p in sorted(glob.glob('/home/claude/edgeai/mosq/fs/house fly/*')): put('FL','freesound',load(p,None,20))
    # stink bug, cricket, hornet, bell cricket UNDER a real conversation
    U='/home/claude/voice/src/japanese-speech-recognition-dataset/10.m4a'
    for cls,ps in dict(KM=sorted(glob.glob('/home/claude/kame/up/*.wav'))[:20]).items():
        for j,p in enumerate(ps):
            x=load(p); t=load(U,30+j*20,len(x)/48000); m=min(len(x),len(t)); put(cls,'withtalk',x[:m]/act(x[:m])+.7*t[:m]/act(t[:m]))
    for i in [i for i in I if i['mic'] and i['cls'] in(1,2,3)]:
        x=up(i['x'][0]); t=load(U,60,len(x)/48000); m=min(len(x),len(t)); put(C[i['cls']],'withtalk',x[:m]+.7*t[:m]/act(t[:m])*act(x[:m]),True)
CIC={'SE','AB','KU','TK','NI','HI','MI'}; INS=CIC|{'KO','AO','HA','FL','KT','KN','KG','TO','SH','SZ','KM'}
def one(a):
    e,f=a; r=[l.split() for l in subprocess.run([e,f],capture_output=True,text=True).stdout.splitlines()]; r=[x[1] for x in r if float(x[0])>7.2]
    c,s=os.path.basename(f).split('-')[:2]; same=lambda x: x==c or (x in CIC and c in CIC)
    return (c,s),len(r),sum(same(x) for x in r),sum((x in INS or x[0]=='?' or x in('MQ','HF')) and not same(x) and not(x[0]=='?' and any(same(z) for z in x[1:].split('+'))) for x in r),any(same(x) for x in r),collections.Counter(x for x in r if not same(x) and x!='BG')
res={}
for e in sys.argv[1:]:
    d=collections.defaultdict(lambda:[0,0,0,0,0,collections.Counter()])
    with ThreadPoolExecutor(2) as ex:
        for k,n,g,w,a,c in ex.map(one,[(e,f) for f in sorted(glob.glob(os.environ.get('RG','rg/*.raw')))]): q=d[k]; q[0]+=n;q[1]+=g;q[2]+=w;q[3]+=a;q[4]+=1;q[5]+=c
    res[e]=d
for k in sorted(res[sys.argv[1]]): print(f'{k[0]+" "+k[1]:15s}',' | '.join(f'right {100*q[1]/max(1,q[0]):3.0f}% clips {q[3]:2d}/{q[4]:<2d} wrong-insect {100*q[2]/max(1,q[0]):4.1f}% {dict(q[5].most_common(2))}' for q in (res[e][k] for e in sys.argv[1:])))
for e in sys.argv[1:]:
    o=[q for k,q in res[e].items() if k[0] not in INS]; print(e,'non-insect sounds shown as insect: %.2f%%'%(100*sum(q[2] for q in o)/sum(q[0] for q in o)))
