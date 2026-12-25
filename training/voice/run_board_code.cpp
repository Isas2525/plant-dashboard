// Board code on a mono 48 kHz s16 file: what the LCD and the phone would show, per result (0.48 s).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <cmath>
#include "InsectAI.h"
static float other(){float s=0;for(int k=IM_FIRST_OTHER;k<IM_NCLASS;++k)s+=insectAvg[k];return s;}
static bool bee(){int t=1;for(int k=2;k<IM_FIRST_OTHER;++k)if(insectAvg[k]>insectAvg[t])t=k;return t==3&&insectAvg[3]>=.25f;}
static int soundShownBuzz(){ if(!buzzLabel||imVoiceLeft)return 0; if(insectLabel==4)return buzzLabel; return insectLabel==0&&!insectMaybeN&&insectAvg[0]<.5f&&other()<.3f&&!bee()?buzzLabel:0; }
int main(int c,char**v){ FILE*f=fopen(v[1],"rb"); std::vector<int16_t> d; int16_t b[8192]; size_t n; while((n=fread(b,2,8192,f))>0)d.insert(d.end(),b,b+n);
 insectReset(); uint32_t last=0; for(size_t p=0;p+1024<=d.size();p+=1024){ double s=0,q=0; for(int i=0;i<1024;i++){s+=d[p+i];q+=(double)d[p+i]*d[p+i];} double r=sqrt(fmax(0,q/1024-s*s/1048576.)); float db=r>1?20*log10(r/32768):-90; float L[4]={db,db,db,db}; buzzObserveLevels(L,1024); insectPush(&d[p],1024,1);
  if(insectRuns!=last){ last=insectRuns; const char* lcd; 
#ifdef NEWRULE
   int sb=soundShownBuzz(); 
#else
   int sb=(buzzLabel&&(insectLabel==4||(insectLabel==0&&!insectMaybeN&&insectAvg[0]<.5f&&other()<.3f&&!bee())))?buzzLabel:0;
#endif
   char m[32]="?"; for(int i=0;i<insectMaybeN;i++){strcat(m,i?"+":"");strcat(m,insectCodes[insectMaybe[i]]);}
   lcd=insectLabel<0?"wait":sb?(sb==1?"MQ":"HF"):insectLabel==0&&insectMaybeN?m:insectCodes[insectLabel];
#ifdef NEWRULE
   const char*ph=lcd;
#else
   const char*ph=insectLabel<0?"wait":buzzLabel?(buzzLabel==1?"MQ":"HF"):lcd;
#endif
   int raw=0; for(int k=1;k<IM_NCLASS;k++) if(imProb[(imProbHead+IM_SMOOTH-1)%IM_SMOOTH][k]>imProb[(imProbHead+IM_SMOOTH-1)%IM_SMOOTH][raw])raw=k;
   printf("%.2f %s %s %s\n",p/48000.,lcd,ph,insectCodes[raw]); } } }
