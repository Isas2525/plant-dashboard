import subprocess,glob,collections,sys
for e in sys.argv[1:]:
  for snr in(12,25):
    c=collections.Counter()
    for f in glob.glob(f'sq/V_*{snr}.raw'):
        for l in subprocess.run([e,f],capture_output=True,text=True).stdout.splitlines():
            a=l.split(); c[a[1]]+=float(a[0])>7.2
    s=sum(c.values()); print(e,'talk level',-62+snr,'dBFS',{k:f'{100*v/s:.0f}%' for k,v in c.most_common(5)})
