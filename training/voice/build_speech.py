"""Voice pool 2: real people. Loaded at 48 kHz and reduced with the board's own filter."""
import numpy as np, subprocess, glob, os, sys, re, random
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0,'/home/claude/edgeai/train'); from feat import *
S='/home/claude/voice/src/'; random.seed(2)
def load(p):
    r=subprocess.run(['ffmpeg','-v','error','-i',p,'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True).stdout
    x=decimate(np.frombuffer(r,np.float32).copy()); return x/(np.abs(x).max()+1e-9)*.5
job=[]
fs=sorted(glob.glob(S+'MS-SNSD/clean_train/p*.wav')); spk=sorted({os.path.basename(f)[:4] for f in fs}); hold=set(random.sample(spk,10)); print('held-out speakers',sorted(hold))
for f in fs: s=os.path.basename(f)[:4]; job.append((f,s,'test' if s in hold else 'train','real'))
for f in sorted(glob.glob(S+'MS-SNSD/noise_train/*.wav')):
    b=os.path.basename(f)
    if b.startswith(('Babble','Neighbor')): job.append((f,b,'test' if re.search(r'_(3|7|11)\.',b) else 'train','babble'))
for f in sorted(glob.glob(S+'kaburi-tts/docs/audio/**/*.mp3',recursive=True)): job.append((f,'kaburi','test' if 'sample06' in f else 'train','ja-dialogue'))
with ThreadPoolExecutor(2) as ex: X=list(ex.map(lambda j:load(j[0]),job))
pool=[]
def add(x,s,sp,kind):
    if len(x)<16000: x=np.pad(x,(0,16000-len(x)))
    o=np.arange(0,len(x)-16000+1,1600); e=np.array([np.mean(x[a:a+16000]**2) for a in o]); ok=o[e>=.15*np.percentile(e,90)]
    pool.append(dict(x=x.astype(np.float16),spk=s,split=sp,kind=kind,act=ok))
for x,(f,s,sp,k) in zip(X,job): add(x,s,sp,k)
for t in np.load('/home/claude/edgeai/speech/speech.npy',allow_pickle=True): add(t['x'].astype(np.float32),t['spk'],t['split'],'old-tts' if t['spk'].startswith('tts') else 'digits')
np.save('speech2.npy',np.array(pool,dtype=object),allow_pickle=True)
import collections; c=collections.Counter()
for p in pool: c[(p['split'],p['kind'])]+=len(p['x'])/16000/60
print({k:round(v,1) for k,v in c.items()},'minutes')
