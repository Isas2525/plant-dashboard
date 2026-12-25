"""How close does silence come to showing something? Highest 3-result average per label."""
import re,sys,subprocess,glob,os,collections
s=open('run27.cpp').read(); s=s.replace('printf("%.2f %s %s %s\\n",p/48000.,lcd,ph,insectCodes[raw]);','printf("%.2f",p/48000.); for(int k=0;k<IM_NCLASS;k++) printf(" %.3f",insectAvg[k]); puts("");'); open('avg.cpp','w').write(s); assert 'puts' in s
C="BG KO AO HA FL KT SE AB KU TK NI HI MI KN KG TO SH SZ KM BI FR HV MA RW".split()
for d in sys.argv[1:]:
    subprocess.run(['g++','-O2','-w','-DNEWRULE','-I'+d,'-o','/tmp/avg','avg.cpp'],check=True)
    for nm,g in (('your silence','sq/Q_user*'),('other rooms','sq/Q_room*')):
        m=collections.Counter()
        for f in glob.glob(g+'.raw'):
            for l in subprocess.run(['/tmp/avg',f],capture_output=True,text=True).stdout.splitlines():
                for k,v in zip(C[1:],l.split()[2:]): m[k]=max(m[k],float(v))
        print(d,nm,'closest calls:',{k:round(v,2) for k,v in m.most_common(6)})
