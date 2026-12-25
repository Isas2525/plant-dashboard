import scenes as S, numpy as np, subprocess, collections
from scipy.signal import butter,sosfilt
rg=np.random.default_rng(3); N=60*48000; t=np.arange(N)/48000; r=lambda x:np.sqrt(np.mean(x**2))
b=S.bg(N); R=r(b); print('real room noise level %.1f dBFS'%(20*np.log10(R)))
w=rg.standard_normal(N); flt=lambda x,f,k,o=2:sosfilt(butter(o,f,k,fs=48000,output='sos'),x)
def buzz(f0,n=40): return sum(np.sin(2*np.pi*f0*h*t+h)/h**.7 for h in range(1,n) if f0*h<8000)
sw=lambda rate,duty=.3:((t*rate)%1<duty).astype(float)
def step(x,at=20): g=np.ones(N); g[at*48000:]=0; return b+x*(1-g)      # quiet at power-up, noise starts later
C={'quiet x1':b,'quiet x0.1':b*.1,'quiet x0.01':b*.01,'quiet x5':b*5,'quiet x20':b*20,'dead silence':b*0,'white':w*R,'white x10':w*R*10,'hiss>3k':flt(w,3000,'high')*R*4,
 'rumble':flt(w,150,'low')*R*20}
for f in (50,60,100,120): C[f'hum {f}']=b+buzz(f)*R*2; C[f'hum {f} x10']=b+buzz(f)*R*10; C[f'hum {f} later']=step(buzz(f)*R*4)
for p in (5,12.5,25,40): C[f'display bursts {p}/s']=b+buzz(1000,8)*sw(p)*R*3; C[f'clicks {p}/s']=b+flt((np.diff(sw(p),prepend=0)),[300,6000],'band')*R*200; C[f'bursts later {p}/s']=step(flt(w,[300,3000],'band')*sw(p)*R*8)
C['tone 440']=b+np.sin(2*np.pi*440*t)*R*4; C['tone 1k']=b+np.sin(2*np.pi*1000*t)*R*4; C['tone 600 later']=step(buzz(600,4)*R*4); C['noise louder later']=step(flt(w,[100,4000],'band')*R*3)
C['fan later']=step((flt(w,1200,'low')*3+buzz(120,8)*.5)*R*2); C['random bumps']=b+flt(np.where(rg.random(N)<3/48000,1.,0),[40,900],'band')*R*3000
for nm,x in C.items():
    (np.clip(x,-.99,.99)*32767).astype(np.int16).tofile('/tmp/q.raw')
    for e in ('run28','x18_final'):
        c=collections.Counter()
        for l in subprocess.run(['./'+e,'/tmp/q.raw'],capture_output=True,text=True).stdout.splitlines():
            a=l.split(); c[a[1]]+=float(a[0])>2
        s=sum(c.values()); o={k:f'{100*v/s:.0f}%' for k,v in c.most_common(4) if v}
        if e=='run28': old=o
    print(f'{nm:22s} v26 {old}  | v28 {o}',flush=True)
