"""False and true frogs per setting. python3 frog.py exe..."""
import sys,glob,os,json,subprocess,collections
from concurrent.futures import ThreadPoolExecutor
N=json.load(open('names.json')); fs=sorted(glob.glob('rg/*.raw')+glob.glob('scb/*.raw')+glob.glob('sc/*.raw')+glob.glob('sch/*.raw'))
def one(a):
    e,f=a; r=[l.split() for l in subprocess.run([e,f],capture_output=True,text=True).stdout.splitlines()]; r=[x[1] for x in r if float(x[0])>7.2]; return f,len(r),r.count('FR')
for e in sys.argv[1:]:
    g=collections.defaultdict(lambda:[0,0,0,0]); bad=collections.Counter()
    with ThreadPoolExecutor(2) as ex:
        for f,n,h in ex.map(one,[(e,f) for f in fs]):
            d,b=f.split('/'); c=b.split('-')[0] if d=='rg' else 'talk'; k='FROG' if c=='FR' else c if c in('talk','BG','BI','RW','MA','HV') else 'insects'
            q=g[k]; q[0]+=n; q[1]+=h; q[2]+=1; q[3]+=h>0
            if h and k!='FROG': bad[N.get(b[:-4],b)]+=h
    print(e,{k:f'{100*q[1]/max(1,q[0]):.2f}% of time, {q[3]}/{q[2]} clips' for k,q in g.items()}); print('   wrong frogs:',bad.most_common(8),flush=True)
