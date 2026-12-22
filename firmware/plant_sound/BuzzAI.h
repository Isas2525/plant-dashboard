#pragma once
#include "BuzzModel.h"
// Experimental second opinion only. Never alter the original CNN's output.
static int buzzLabel=0, buzzPrevious=0;
// A conservative live-input gate. Keep the room quiet for the first five
// seconds of capture after boot/retry. It uses all four independent levels.
static float buzzNoiseDb[4];
static uint32_t buzzCalibrationFrames=0;
static bool buzzGateOpen=false;
static uint8_t buzzAgree=0;
static const uint32_t BUZZ_CALIBRATION_FRAMES=5*48000;
static const float BUZZ_ABOVE_NOISE_DB=6.0f;
static const float BUZZ_MIN_DBFS=-60.0f;
static const float BUZZ_MIN_SCORE=0.80f;
static void buzzResetGate() {
  buzzLabel=buzzPrevious=0; buzzAgree=0;
  buzzCalibrationFrames=0; buzzGateOpen=false;
  for(int i=0;i<4;i++) buzzNoiseDb[i]=0;
}
static void buzzObserveLevels(const float* levels,uint32_t frames) {
  if(buzzCalibrationFrames<BUZZ_CALIBRATION_FRAMES) {
    uint32_t n=BUZZ_CALIBRATION_FRAMES-buzzCalibrationFrames;
    if(n>frames)n=frames;
    float weight=(float)n/(buzzCalibrationFrames+n);
    for(int i=0;i<4;i++)buzzNoiseDb[i]+=weight*(levels[i]-buzzNoiseDb[i]);
    buzzCalibrationFrames+=n;
    buzzGateOpen=false;
  } else {
    buzzGateOpen=false;
    for(int i=0;i<4;i++)
      if(levels[i]>BUZZ_MIN_DBFS && levels[i]>=buzzNoiseDb[i]+BUZZ_ABOVE_NOISE_DB)
        buzzGateOpen=true;
  }
  if(!buzzGateOpen){buzzLabel=buzzPrevious=0;buzzAgree=0;}
}
static void buzzAcceptScores(const float* score) {
  int candidate=0;
  for(int i=1;i<3;i++) if(score[i]>score[candidate]) candidate=i;
  float totalScore=0;
  for(int i=0;i<3;i++) totalScore+=expf(score[i]-score[candidate]);
  // This score is a model output, not a calibrated probability of an insect.
  if(1.0f/totalScore<BUZZ_MIN_SCORE)candidate=0;
  if(candidate && candidate==buzzPrevious){if(buzzAgree<3)++buzzAgree;}
  else buzzAgree=candidate?1:0;
  buzzLabel=buzzAgree>=3?candidate:0;
  buzzPrevious=candidate;
}
static void buzzUpdate() {
  if(!buzzGateOpen){buzzLabel=buzzPrevious=0;buzzAgree=0;return;}
  float x[80]={}, total=0, squares=0;
  for(int t=0;t<49;t++) for(int j=0;j<40;j++){
    float v=imMel[t][j]; x[j]+=v; x[j+40]+=v*v;
    total+=v; squares+=v*v;
  }
  float mean=total/1960.f;
  float sd=sqrtf(fmaxf(0,squares/1960.f-mean*mean))+.1f;
  for(int j=0;j<40;j++){
    float a=x[j]/49.f;
    x[j]=(a-mean)/sd;
    x[j+40]=sqrtf(fmaxf(0,x[j+40]/49.f-a*a))/sd;
  }
  for(int j=0;j<80;j++) x[j]=(x[j]-buzzMean[j])/buzzStd[j];
  float score[3]={buzzIntercept[0],buzzIntercept[1],buzzIntercept[2]};
  for(int i=0;i<BUZZ_CENTERS;i++){
    float distance=0;
    for(int j=0;j<80;j++){
      float d=x[j]-buzzSV[i*80+j]*buzzScale[j];distance+=d*d;
    }
    float kernel=expf(-.01f*distance);
    for(int k=0;k<3;k++) score[k]+=buzzCoef[k*BUZZ_CENTERS+i]*kernel;
  }
  buzzAcceptScores(score);
}
