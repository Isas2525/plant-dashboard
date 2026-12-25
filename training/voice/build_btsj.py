"""Real friend conversations (BTSJ corpus, NINJAL; research use only, audio never leaves this workspace).
BTSJ1000人日本語自然会話コーパス, 宇佐美まゆみ監修 (2023)."""
import numpy as np, subprocess, glob, os, sys
sys.path.insert(0,'/home/claude/edgeai/train'); from feat import *
from scipy.signal import butter, sosfiltfilt
TEST={'331','332','333','468','470'}          # speakers JF184-188, JF236-239 appear in no other file
SOS=butter(4,[250,3400],'band',fs=FS,output='sos'); pool=[]
for p in sorted(glob.glob('btsj/z*/*/*/[0-9]*.mp3')):
    r=subprocess.run(['ffmpeg','-v','error','-i',p,'-ac','1','-ar','48000','-f','f32le','-'],capture_output=True).stdout
    x=decimate(np.frombuffer(r,np.float32).copy()).astype(np.float32); x=x/np.percentile(np.abs(x),99.95)*.5; x=np.clip(x,-1,1)
    v=sosfiltfilt(SOS,x); n=len(x)//800; e=10*np.log10((v[:n*800].reshape(n,-1)**2).mean(1)+1e-10)      # 50 ms frames
    fl=np.array([np.percentile(e[max(0,i-200):i+200],8) for i in range(0,n,100)]).repeat(100)[:n]       # local noise floor (20 s)
    sp=e>np.maximum(fl+9,-62); o=np.arange(0,n-20,2); fr=np.array([sp[a:a+20].mean() for a in o]); ok=o[fr>=.3]*800
    k=os.path.basename(p)[:3]; lvl=np.percentile(e[sp],50)-np.median(fl)
    pool.append(dict(x=x.astype(np.float16),spk=k,split='test' if k in TEST else 'train',kind='conversation',act=ok))
    print(k,'%.1f min'%(len(x)/960000),'talk windows %.0f%%'%(100*len(ok)/len(o)),'speech above noise %.0f dB'%lvl,'loud p10 of picked %.0f dB re median'%0 if 0 else '',pool[-1]['split'])
np.save('btsj.npy',np.array(pool,dtype=object),allow_pickle=True)
