import subprocess,sys,glob,collections,numpy as np
exe=sys.argv[1]; pat=sys.argv[2] if len(sys.argv)>2 else 'sc/*.raw'; T=collections.Counter(); P=collections.Counter()
G=collections.defaultdict(collections.Counter)
for f in sorted(glob.glob(pat)):
    r=[l.split() for l in subprocess.run([exe,f],capture_output=True,text=True).stdout.splitlines()]; r=[x for x in r if float(x[0])>8]
    a=collections.Counter(x[1] for x in r); b=collections.Counter(x[2] for x in r); T+=a; P+=b; k=f.split('/')[-1][:-4]; G[k.split('_')[0]]+=a
    if '-v' in sys.argv: print(f'{k:14s}',' '.join(f'{x}:{100*n/len(r):.0f}%' for x,n in a.most_common(7)),'| phone',' '.join(f'{x}:{100*n/len(r):.0f}%' for x,n in b.most_common(4)))
for k,a in G.items(): print(k,{x:f'{100*n/sum(a.values()):.1f}%' for x,n in a.most_common(9)})
for n,c in(('LCD',T),('PHONE',P)): s=sum(c.values()); print(n,{x:f'{100*v/s:.1f}%' for x,v in c.most_common(14)},s)
