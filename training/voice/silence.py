"""Silence in many rooms, and real sounds heard in the user's very quiet room. python3 silence.py exe..."""
import numpy as np,subprocess,collections,sys,os,glob
import scenes as S
from scipy.signal import resample_poly
rg=np.random.default_rng(77); FS=48000
raw=open('/mnt/user-data/uploads/8858dabf-BG001.WAV','rb').read(); a=np.frombuffer(raw[44:44+(len(raw)-44)//8*8],np.int16).reshape(-1,4).astype(np.float32)/32768; m=a.mean(1)
os.makedirs('sq',exist_ok=True)
def put(n,x): (np.clip(x,-.99,.99)*32767).astype(np.int16).tofile(f'sq/{n}.raw')
if not glob.glob('sq/*'):
    put('Q_user',m)
    for i in range(4): put(f'Q_usermic{i}',a[:,i])
    for g in (-12,-6,6,12): put(f'Q_user{g:+d}dB',m*10**(g/20))
    t=np.arange(20*FS)/FS
    for i in range(40):                                       # rooms made differently from the training's: old rooms, parametric EQ, hum with drifting level, 1/f noise
        b=S.bg(20*FS); F=np.fft.rfft(b); f=np.fft.rfftfreq(len(b),1/FS); g=-rg.uniform(3,18)*np.ones(len(f))
        for _ in range(3): g+=rg.uniform(-9,5)*np.exp(-.5*((np.log2(np.maximum(f,20))-rg.uniform(5,13))/rg.uniform(.5,1.5))**2)
        x=np.fft.irfft(F*10**(g/20),len(b)); f0=rg.choice([50,60])
        if i%2: x=x+sum(10**(rg.uniform(-75,-50)/20)/h*np.sin(2*np.pi*f0*h*t*(1+rg.uniform(-1e-4,1e-4))+rg.uniform(0,6))*(1+.3*np.sin(2*np.pi*rg.uniform(.05,2)*t)) for h in range(1,14))
        if i%3==0: w=np.fft.irfft(np.fft.rfft(rg.standard_normal(len(b)))/np.maximum(f,30)**rg.uniform(0,.8),len(b)); x=x+w/w.std()*10**(rg.uniform(-75,-60)/20)
        put(f'Q_room{i:02d}',x)
    qb=lambda n: np.tile(np.concatenate([m,m[::-1]]),n//(2*len(m))+1)[:n]
    def over(name,x,snr):
        n=6*FS; b=qb(len(x)+n); hb=np.sqrt(np.mean(np.diff(b)**2)); y=b.copy(); y[n:]+=x/S.act(x)*10**((-62+snr)/20); put(name,y)   # -62 dBFS = audible part of that room
    up=lambda x: resample_poly(x.astype(np.float32),3,1).astype(np.float32)
    import collections as C
    seen=C.Counter()
    for i in S.I:
        c=i['cls']
        if i['mic'] or c in(0,19,21,22,23) or i['src'] in('synthetic','fly','spresense-gap','kame-long') : continue
        if i['fold']!=0 and c not in(15,16,17): continue
        if seen[c]>=8: continue
        seen[c]+=1; x=up(i['x'] if len(i['x'])>=32000 else np.tile(i['x'],3)); code=['BG','KO','AO','HA','FL','KT','SE','AB','KU','TK','NI','HI','MI','KN','KG','TO','SH','SZ','KM','BI','FR'][c]; over(f'I_{code}_{seen[c]}',x,20)
    for j,p in enumerate(sorted(glob.glob('/home/claude/kame/up/*.wav'))[:12]): over(f'I_KM_u{j}',S.load(p),20)
    for k in ('331','332','333','468','470'):
        for snr in (12,25): over(f'V_{k}_{snr}',S.load(glob.glob(f'/home/claude/voice/btsj/z*/*/*/{k}*.mp3')[0],25,60),snr)
    U='/home/claude/voice/src/japanese-speech-recognition-dataset/'
    for snr in (12,25): over(f'V_A{snr}',S.load(U+'10.m4a',60,60),snr); over(f'V_B{snr}',S.load(U+'9.wav',60,60),snr)
for e in sys.argv[1:]:
    G=collections.defaultdict(collections.Counter); T=collections.defaultdict(collections.Counter)
    for f in sorted(glob.glob('sq/*.raw')):
        b=os.path.basename(f)[:-4]; k='your silence' if b.startswith('Q_user') else 'other quiet rooms' if b[0]=='Q' else 'talk in your room' if b[0]=='V' else 'insect '+b.split('_')[1]
        r=[l.split()[:2] for l in subprocess.run([e,f],capture_output=True,text=True).stdout.splitlines()]
        for t,l in r:
            if float(t)>(7.2 if b[0]!='Q' else 1.5): G[k][l]+=1
    print('==',e)
    for k,c in G.items(): s=sum(c.values()); print(f'  {k:18s}',{q:f'{100*v/s:.0f}%' for q,v in c.most_common(5)})
