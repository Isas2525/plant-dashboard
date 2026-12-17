// Host test: run InsectAI.h on a 4-channel WAV, dump per-classification input features + logits.
#define INSECT_TEST
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "InsectAI.h"
static FILE* dump;
static uint32_t frameIndex = 0;          // frames computed so far (tracked by wrapping imFrame count)
static void insectTestHook(const float* logits) {
  // imBufB is overwritten by the CNN, so rebuild the normalized input from the mel ring.
  uint32_t total = 0; // number of 16 kHz samples consumed when this window ends
  total = imWaveCount;
  fwrite(&total, 4, 1, dump);
  for (int t = 0; t < IM_NFRAMES; ++t) fwrite(imMel[(imMelHead + t) % IM_NFRAMES], 4, IM_NMEL, dump);
  fwrite(logits, 4, IM_NCLASS, dump);
}
static FILE* labels;

int main(int argc, char** argv) {
  FILE* f = fopen(argv[1], "rb"); dump = fopen(argv[2], "wb");
  std::vector<uint8_t> d; uint8_t b[65536]; size_t n;
  while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n);
  size_t p = 12; uint16_t ch = 0; const int16_t* pcm = nullptr; uint32_t bytes = 0;
  while (p + 8 <= d.size()) {                       // walk RIFF chunks
    uint32_t len = *(uint32_t*)&d[p + 4];
    if (!memcmp(&d[p], "fmt ", 4)) ch = *(uint16_t*)&d[p + 10];
    if (!memcmp(&d[p], "data", 4)) { pcm = (const int16_t*)&d[p + 8]; bytes = len; break; }
    p += 8 + len + (len & 1);
  }
  uint32_t frames = bytes / 2 / ch, done = 0;
  insectReset(); labels = argc > 3 ? fopen(argv[3], "w") : nullptr;
  while (done < frames) {                           // feed in uneven chunks like the audio library
    uint32_t c = 1024 + (done * 7919) % 900; if (c > frames - done) c = frames - done;
    uint32_t r0 = insectRuns; insectPush(pcm + done * ch, c, ch); done += c;
    if (insectRuns != r0 && labels) { fprintf(labels, "%u %d", insectRuns, insectLabel); for (int i = 0; i < insectMaybeN; ++i) fprintf(labels, " %d", insectMaybe[i]); fprintf(labels, "\n"); }
  }
  printf("runs=%u label=%d conf=%.3f\n", insectRuns, insectLabel, insectConf);
}
