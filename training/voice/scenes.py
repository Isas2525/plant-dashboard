"""Test scenes (48 kHz): real people talking in a room, real Spresense microphone background underneath."""
import numpy as np, subprocess, glob, os
from scipy.signal import resample_poly, fftconvolve, butter, sosfilt
rg=np.random.default_rng(7)
def load(p,a=None,d=None):
    c=['ffmpeg','-v','error']+(['-ss',str(a)] if a else [])+['-i',p]+(['-t',str(d)] if d else [])+['-ac','1','-ar','48000','-f','f32le','-']
    return np.frombuffer(subprocess.run(c,capture_output=True).stdout,np.float32).copy()
I=list(np.load('/home/claude/edgeai/v6/items15.npy',allow_pickle=True))
BG=[i for i in I if i['mic'] and i['cls']==0 and i['fold']==0]
def bg(n):
    out=[]
    while sum(map(len,out))<n:
        x=BG[rg.integers(len(BG))]['x'][int(rg.integers(0,5))].astype(np.float32); out.append(resample_poly(x,3,1))
    return np.concatenate(out)[:n]
def room(x,t60,wet):
    if not t60: return x
    n=int(t60*48000); h=rg.standard_normal(n)*np.exp(-6.9*np.arange(n)/n); h=sosfilt(butter(1,5000,'low',fs=48000,output='sos'),h); h/=np.sqrt((h**2).sum()); h*=wet; h[0]+=1
    return fftconvolve(x,h)[:len(x)]
def act(x): 
    e=np.array([np.mean(x[i:i+4800]**2) for i in range(0,len(x)-4800,4800)]); return np.sqrt(np.mean(e[e>np.percentile(e,60)]))+1e-9
def scene(name,x,snr,t60=0,wet=0):
    x=room(x,t60,wet); lead=6*48000; b=bg(len(x)+lead); y=b.copy(); y[lead:]+=x/act(x)*np.sqrt(np.mean(b**2))*10**(snr/20)
    y=np.clip(y,-.99,.99); (y*32767).astype(np.int16).tofile(f'sc/{name}.raw')
if __name__=='__main__':
    os.makedirs('sc',exist_ok=True); S='/home/claude/voice/src/'
    U=S+'japanese-speech-recognition-dataset/'
    for snr in (10,20,30):
        for r,(t,w) in dict(dry=(0,0),room=(.4,.7)).items():
            scene(f'jaA_{snr}_{r}',load(U+'10.m4a',30,240),snr,t,w); scene(f'jaB_{snr}_{r}',load(U+'9.wav',30,240),snr,t,w)
            cl=[load(p) for p in sorted(glob.glob(S+'500*Phone/*.wav'))+sorted(glob.glob(S+'demo_CALLS_corpus/wav/natural/*.wav'))+sorted(glob.glob(S+'demo_CALLS_corpus/wav/sd/*-GT.wav'))]
            scene(f'jaC_{snr}_{r}',np.concatenate([c/np.abs(c).max() for c in cl]),snr,t,w)
            en=sorted(glob.glob(S+'MS-SNSD/clean_test/*.wav')); en=[en[i] for i in np.random.default_rng(1).permutation(len(en))[:60]]
            scene(f'en_{snr}_{r}',np.concatenate([ (lambda c:c/np.abs(c).max())(load(p)) for p in en]),snr,t,w)
