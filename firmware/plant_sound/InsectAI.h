// InsectAI.h - on-device sound classifier: 14 insects (cricket, tree cricket, bee/hornet, fly, grasshopper, cicada,
// 6 Japanese cicada species, kanabun, koganemushi) + 5 other sounds (bird, frog, talking, machine, rain/wind) + background.
// Pipeline (must match edgeai/train/feat.py exactly):
//   48 kHz 4-ch int16 -> mono (mean of 4 mics) -> 63-tap FIR, keep every 3rd sample (16 kHz)
//   -> every 320 samples (20 ms): 512-pt Hann FFT -> 40 mel bands (250-8000 Hz) -> ln
//   -> every 24 frames (0.48 s): CNN on the last 49 frames (1 s) -> softmax
//   -> average of the last 3 results (~2 s); an insect is reported only at >= 70 %.
// The CNN runs at most once per insectAllowCnn() call, so it can never starve the mic buffer.
// No external library: depthwise-separable CNN (conv + 4 blocks) + global average + dense, int8 weights, float maths.
#pragma once
#include <math.h>
#include <string.h>
#include <stdint.h>
#include "InsectModel.h"

// The Spresense core builds with -Os, which keeps loop pointers in memory and makes
// these number-crunching loops ~3x slower. Compile just this file's functions with -O3.
#pragma GCC push_options
#pragma GCC optimize ("O3")

#define IM_INFER_EVERY 24          // frames between classifications (0.48 s)
// On-screen rule (tuned on held-out recordings so other sounds don't show an insect):
// average the last IM_SMOOTH results; an insect is shown only if its average is at least
// IM_REPORT_MIN[k] AND it was the top class in at least IM_AGREE[k] of those results.
#ifndef IM_SMOOTH
#define IM_SMOOTH 3                // results averaged (~2 s of audio)
#endif
#ifndef IM_RULE_DEFINED
#error "InsectModel.h must define the on-screen rule (IM_REPORT_MIN / IM_AGREE)"
#endif
// Hold: once an insect is shown, it stays while its average is >= IM_HOLD_MIN, and for
// IM_HOLD_CHECKS more results (~2 s) after that, so a short dip doesn't make it blink.
// Switching ON still needs the strict rule above, so this adds no false alarms.
#define IM_HOLD_MIN 0.40f
#define IM_HOLD_CHECKS 4
#define IM_CIC_FIRST 6                          // "cicada" (general) ...
#define IM_CIC_LAST 12                          // ... through the 6 cicada species
#define IM_CIC_MIN 0.90f
// "Maybe" list: when no single insect is sure but the sound is clearly insect-like (insects together >= 96 %,
// an insect on top in 2 of the last 3 results), show up to 3 likely insects, e.g. "コオロギ・アオマツムシ かも".
#define IM_MAYBE_MIN 0.96f
#define IM_MAYBE_PMIN 0.10f                     // each listed insect needs >= 10 %
#define IM_MAYBE_CUM 0.85f                      // stop listing once the names cover 85 % of the insect share
#define IM_MAYBE_MAX 3
// People pause while they talk: a voice stays shown longer than other sounds, and for
// IM_VOICE_MEMORY results (~5 s) after the last voice the mosquito test stays silent.
#define IM_VOICE 21
#define IM_VOICE_HOLD 6
#define IM_VOICE_OVER_INSECT 0.80f
#define IM_HORNET 3
#define IM_VOICE_MEMORY 10

// Classes 1-18 are insects (7-12 = Japanese cicada species, 13-14 = beetles, 15 = トノサマバッタ,
// 16 = ショウリョウバッタ, 17 = スズムシ, 18 = カメムシ); 19-23 are other sounds the model knows so it doesn't mistake them for insects.
static const char* insectNames[IM_NCLASS] = {"Background", "Cricket", "Tree cricket", "Bee/Hornet", "Fly", "Grasshopper",
                                             "Cicada", "Abura-zemi", "Kuma-zemi", "Tsukutsuku", "Niinii-zemi", "Higurashi",
                                             "Minmin-zemi", "Kanabun", "Koganemushi", "Locust", "Shoryo-batta", "Suzumushi", "Stink bug",
                                             "Bird", "Frog", "Talking", "Machine", "Rain/Wind"};
static const char* insectNamesJa[IM_NCLASS] = {"背景音", "コオロギ", "アオマツムシ", "ハチ", "ハエ・羽虫", "キリギリス・バッタ",
                                               "セミ", "アブラゼミ", "クマゼミ", "ツクツクボウシ", "ニイニイゼミ", "ヒグラシ",   // JP48
                                               "ミンミンゼミ", "カナブン", "コガネムシ", "トノサマバッタ", "ショウリョウバッタ", "スズムシ", "カメムシ",   // JP48
                                               "鳥", "カエル", "人の声", "機械音", "雨・風"};   // JP48
static const char* insectCodes[IM_NCLASS] = {"BG", "KO", "AO", "HA", "FL", "KT", "SE", "AB", "KU", "TK", "NI", "HI", "MI",
                                             "KN", "KG", "TO", "SH", "SZ", "KM", "BI", "FR", "HV", "MA", "RW"};
#define IM_FIRST_OTHER 19                       // labels >= this are not insects
static inline bool insectIsInsect(int k) { return k > 0 && k < IM_FIRST_OTHER; }
static uint8_t insectMaybe[IM_MAYBE_MAX];      // "maybe" list (insect labels, likeliest first)
static uint8_t insectMaybeN = 0;              // 0 = no list (insectLabel is then the answer)
// One number for "what is shown now" (label, or the maybe list), to notice changes.
static inline int insectStateKey(int label) {
  if (!insectMaybeN) return label;
  int k = 1000;
  for (int i = 0; i < insectMaybeN; ++i) k = k * 32 + insectMaybe[i];
  return k;
}

// ---- state ----
#define IM_CHUNK 512                           // 48 kHz samples handled per block
static float imX[IM_FIR_LEN - 1 + IM_CHUNK];   // 62 samples of history + one block of mono input
static uint8_t imPhase = 0;                    // 0 -> this input sample produces a 16 kHz output
static float imWave[IM_NFFT];                  // last 512 samples at 16 kHz (ring)
static uint16_t imWavePos = 0;
static uint32_t imWaveCount = 0;               // 16 kHz samples produced since reset
static uint16_t imSinceFrame = 0;
static float imMel[IM_NFRAMES][IM_NMEL];       // log-mel frames (ring)
static uint8_t imMelHead = 0, imMelCount = 0;
static uint8_t imSinceInfer = 0;
#define IM_H0 ((IM_NFRAMES + IM_C0_STRIDE - 1) / IM_C0_STRIDE)        // 25 rows after the first conv
#define IM_W0 ((IM_NMEL + IM_C0_STRIDE - 1) / IM_C0_STRIDE)           // 20 columns
#define IM_H1 ((IM_H0 + 1) / 2)
#define IM_W1 ((IM_W0 + 1) / 2)
#define IM_BUFA (IM_H1 * IM_W1 * 64 > 3 * IM_W0 * IM_C0_OUT + IM_NFRAMES * IM_NMEL ? IM_H1 * IM_W1 * 64 : 3 * IM_W0 * IM_C0_OUT + IM_NFRAMES * IM_NMEL)
static float imBufA[IM_BUFA];                  // 8320 floats: block outputs (and, at the start, the ring + the input)
static float imBufB[IM_H1 * IM_W1 * 32];       // 4160 floats: per-channel conv outputs
static float* const imRe = imBufA;             // FFT scratch shares the CNN buffer (never used at the same time)
static float* const imIm = imBufA + IM_NFFT;

static float imHann[IM_NFFT], imCos[IM_NFFT / 2], imSin[IM_NFFT / 2];
static bool imTablesReady = false;
static float imProb[IM_SMOOTH][IM_NCLASS];
static uint8_t imProbHead = 0, imProbCount = 0;
// ---- results ----
static float insectAvg[IM_NCLASS];             // smoothed probabilities
static uint8_t imMaybeHold = 0;
static int insectLabel = -1;                   // -1 = not enough audio yet, else 0..IM_NCLASS-1
static float insectConf = 0;                   // smoothed probability of insectLabel
static uint32_t insectRuns = 0, insectLastUs = 0;   // inference count / duration of last one
static uint32_t insectMaxUs = 0, insectSumUs = 0;   // CNN time stats (reset by the health report)
static uint32_t insectDeferred = 0;                 // classifications postponed to keep up with audio
static uint8_t imCnnBudget = 255;                   // CNN runs allowed until the next insectAllowCnn()
static bool imInferDue = false;
static uint8_t imVoiceLeft = 0;                  // results left in which a voice counts as "just heard"
static uint8_t imHold = 0;                       // results since the shown insect was last clearly heard
static void insectAllowCnn(uint8_t n) { imCnnBudget = n; }

#include "BuzzAI.h"
// recalibrate=false keeps the quiet-room level from boot (an automatic mic restart may happen while an insect plays)
static void insectReset(bool recalibrate = true) {
  if (recalibrate) buzzResetGate(); else { buzzLabel = buzzPrevious = 0; buzzAgree = 0; }
  memset(imX, 0, sizeof(imX)); imPhase = 0;
  memset(imWave, 0, sizeof(imWave)); imWavePos = 0; imWaveCount = 0; imSinceFrame = 0;
  imMelHead = 0; imMelCount = 0; imSinceInfer = 0; imProbHead = 0; imProbCount = 0; imInferDue = false; imHold = 0;
  insectLabel = -1; insectConf = 0; imVoiceLeft = 0;
  for (int k = 0; k < IM_NCLASS; ++k) insectAvg[k] = 0;
}

static void imInitTables() {
  if (imTablesReady) return;
  for (int n = 0; n < IM_NFFT; ++n) imHann[n] = (float)(0.5 - 0.5 * cos(2.0 * M_PI * n / IM_NFFT));
  for (int k = 0; k < IM_NFFT / 2; ++k) {
    imCos[k] = (float)cos(2.0 * M_PI * k / IM_NFFT);
    imSin[k] = (float)-sin(2.0 * M_PI * k / IM_NFFT);
  }
  imTablesReady = true;
}

// In-place iterative radix-2 complex FFT (forward) of n points; n divides IM_NFFT.
// Twiddles come from the IM_NFFT-point table, stepping by IM_NFFT / len.
static void imFft(float* re, float* im, int n) {
  for (int i = 1, j = 0; i < n; ++i) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (int len = 2; len <= n; len <<= 1) {
    const int half = len >> 1, step = IM_NFFT / len;
    for (int i = 0; i < n; i += len) {
      for (int k = 0; k < half; ++k) {
        const float wr = imCos[k * step], wi = imSin[k * step];
        const int a = i + k, b = a + half;
        const float br = re[b] * wr - im[b] * wi;
        const float bi = re[b] * wi + im[b] * wr;
        re[b] = re[a] - br; im[b] = im[a] - bi;
        re[a] += br; im[a] += bi;
      }
    }
  }
}

// One log-mel frame from the last 512 samples.
static float imPow[IM_NFFT / 2 + 1];            // power spectrum of the current frame
static void imFrame() {
  // Real-input FFT the cheap way: pack even/odd samples as one 256-point complex FFT,
  // then unpack. Same |X[k]|^2 as a 512-point FFT, about half the work.
  const int N = IM_NFFT, H = N / 2;
  for (int n = 0; n < H; ++n) {
    const int p = imWavePos + 2 * n;                         // oldest sample first
    imRe[n] = imWave[p & (N - 1)] * imHann[2 * n];
    imIm[n] = imWave[(p + 1) & (N - 1)] * imHann[2 * n + 1];
  }
  imFft(imRe, imIm, H);
  for (int k = 0; k <= H; ++k) {
    const int a = k & (H - 1), b = (H - k) & (H - 1);
    const float zr = imRe[a], zi = imIm[a], cr = imRe[b], ci = -imIm[b];   // Z[k], conj(Z[H-k])
    const float er = 0.5f * (zr + cr), ei = 0.5f * (zi + ci);           // even part
    const float orr = 0.5f * (zi - ci), oi = -0.5f * (zr - cr);         // odd part: (Z - Zc) / 2i
    const float wr = k < H ? imCos[k] : -1.0f, wi = k < H ? imSin[k] : 0.0f;   // e^{-2 pi i k / N}
    const float xr = er + wr * orr - wi * oi, xi = ei + wr * oi + wi * orr;
    imPow[k] = xr * xr + xi * xi;
  }
  float* out = imMel[imMelHead];
  int w = 0;
  for (int m = 0; m < IM_NMEL; ++m) {
    float acc = 0;
    const int b0 = IM_MEL_FIRST[m];
    for (int i = 0; i < IM_MEL_COUNT[m]; ++i) {
      const int b = b0 + i;
      acc += imPow[b] * IM_MEL_W[w++];
    }
    out[m] = logf(acc + IM_LOG_EPS);
  }
  imMelHead = (imMelHead + 1) % IM_NFRAMES;
  if (imMelCount < IM_NFRAMES) ++imMelCount;
}

// ---- CNN (depthwise-separable): 3x3 conv /2 -> 4 x [3x3 per-channel conv + 1x1 mixing conv] -> average -> dense.
// Padding is TensorFlow 'same'. Maths match edgeai/v6/export6.py forward_ds() (same sums, same order).
// Memory: the first conv is made one row at a time into a 3-row ring, and the first per-channel conv
// eats those rows as they appear, so the big 25x20x32 layer is never stored whole (saves ~64 KB).
static void imSame(int n, int s, int& out, int& pad) { out = (n + s - 1) / s; int t = (out - 1) * s + 3 - n; pad = t > 0 ? t / 2 : 0; }

// 3x3 per-channel conv for one output row. rows[ky] = input row (y0+ky) or nullptr if outside. Layout [x][c].
static void imDwRow(const float* const rows[3], int w, int s, int padW, int ow, int C,
                    const float* __restrict wf, const float* scale, const float* bias, float* __restrict out) {
  for (int ox = 0; ox < ow; ++ox) {
    float* __restrict o = out + ox * C;
    for (int c = 0; c < C; ++c) o[c] = 0;
    const int x0 = ox * s - padW;
    for (int ky = 0; ky < 3; ++ky) {
      if (!rows[ky]) continue;
      for (int kx = 0; kx < 3; ++kx) {
        const int x = x0 + kx; if (x < 0 || x >= w) continue;
        const float* __restrict px = rows[ky] + x * C;
        const float* __restrict wk = wf + (ky * 3 + kx) * C;
        for (int c = 0; c < C; ++c) o[c] += px[c] * wk[c];
      }
    }
    for (int c = 0; c < C; ++c) { const float v = o[c] * scale[c] + bias[c]; o[c] = v > 0 ? v : 0; }
  }
}
static float imWf[9 * 64];                     // weights as float (one layer's 3x3 taps, or one 1x1 output channel)
static void imDwWeights(const int8_t* q, int C) {   // [c][ky][kx] int8 -> [ky*3+kx][c] float
  for (int c = 0; c < C; ++c) for (int t = 0; t < 9; ++t) imWf[t * C + c] = (float)q[c * 9 + t];
}
// 1x1 conv over n pixels: in [n][cin] -> out [n][cout], scale + bias + ReLU.
static void imPw(const float* __restrict in, int n, const ImBlock& b, float* __restrict out) {
  for (int co = 0; co < b.cout; ++co) {
    const int8_t* q = b.pw + co * b.cin;
    for (int ci = 0; ci < b.cin; ++ci) imWf[ci] = (float)q[ci];
    const float sc = b.pws[co], bi = b.pwb[co];
    for (int p = 0; p < n; ++p) {
      const float* __restrict x = in + p * b.cin;
      float acc = 0;
      for (int ci = 0; ci < b.cin; ++ci) acc += x[ci] * imWf[ci];
      const float v = acc * sc + bi;
      out[p * b.cout + co] = v > 0 ? v : 0;
    }
  }
}

// Classify the last 49 frames. logits: IM_NCLASS values.
static void imRunCnn(float* logits) {
  float* in = imBufA + 3 * IM_W0 * IM_C0_OUT;                 // [frame][mel], normalized
  for (int t = 0; t < IM_NFRAMES; ++t) {
    const float* f = imMel[(imMelHead + t) % IM_NFRAMES];      // oldest frame first
    for (int m = 0; m < IM_NMEL; ++m) in[t * IM_NMEL + m] = (f[m] - IM_NORM_MU) / IM_NORM_SD;
  }
  float* ring = imBufA;                                         // 3 rows of the first conv, [x][c]
  int oh0, ph0, ow0, pw0; imSame(IM_NFRAMES, IM_C0_STRIDE, oh0, ph0); imSame(IM_NMEL, IM_C0_STRIDE, ow0, pw0);
  const ImBlock& b0 = IM_BLOCKS[0];
  int oh1, ph1, ow1, pw1; imSame(oh0, b0.stride, oh1, ph1); imSame(ow0, b0.stride, ow1, pw1);
  float w0[IM_C0_OUT * 9];                                      // first conv weights [co][ky][kx] as float
  for (int i = 0; i < IM_C0_OUT * 9; ++i) w0[i] = (float)IM_C0_W[i];
  imDwWeights(b0.dw, b0.cin);
  int nextOy = 0;
  for (int r = 0; r < oh0; ++r) {                               // first conv, row r
    float* row = ring + (r % 3) * ow0 * IM_C0_OUT;
    const int y0 = r * IM_C0_STRIDE - ph0;
    for (int ox = 0; ox < ow0; ++ox) {
      const int x0 = ox * IM_C0_STRIDE - pw0;
      for (int co = 0; co < IM_C0_OUT; ++co) {
        const float* wk = w0 + co * 9; float acc = 0;
        for (int ky = 0; ky < 3; ++ky) {
          const int y = y0 + ky; if (y < 0 || y >= IM_NFRAMES) continue;
          for (int kx = 0; kx < 3; ++kx) {
            const int x = x0 + kx; if (x < 0 || x >= IM_NMEL) continue;
            acc += in[y * IM_NMEL + x] * wk[ky * 3 + kx];
          }
        }
        const float v = acc * IM_C0_S[co] + IM_C0_B[co];
        row[ox * IM_C0_OUT + co] = v > 0 ? v : 0;
      }
    }
    // every block-0 output row whose input rows are all ready now
    while (nextOy < oh1) {
      const int ya = nextOy * b0.stride - ph1;
      const int last = ya + 2 < oh0 - 1 ? ya + 2 : oh0 - 1;
      if (last > r) break;
      const float* rows[3];
      for (int ky = 0; ky < 3; ++ky) { const int y = ya + ky; rows[ky] = (y < 0 || y >= oh0) ? nullptr : ring + (y % 3) * ow0 * IM_C0_OUT; }
      imDwRow(rows, ow0, b0.stride, pw1, ow1, b0.cin, imWf, b0.dws, b0.dwb, imBufB + nextOy * ow1 * b0.cin);
      ++nextOy;
    }
  }
  imPw(imBufB, oh1 * ow1, b0, imBufA);                          // block 0 mixing -> A (ring no longer needed)
  int h = oh1, w = ow1;
  for (int l = 1; l < IM_NBLOCK; ++l) {
    const ImBlock& b = IM_BLOCKS[l];
    int oh, ph, ow, pw; imSame(h, b.stride, oh, ph); imSame(w, b.stride, ow, pw);
    imDwWeights(b.dw, b.cin);
    for (int oy = 0; oy < oh; ++oy) {
      const float* rows[3]; const int ya = oy * b.stride - ph;
      for (int ky = 0; ky < 3; ++ky) { const int y = ya + ky; rows[ky] = (y < 0 || y >= h) ? nullptr : imBufA + y * w * b.cin; }
      imDwRow(rows, w, b.stride, pw, ow, b.cin, imWf, b.dws, b.dwb, imBufB + oy * ow * b.cin);
    }
    imPw(imBufB, oh * ow, b, imBufA);
    h = oh; w = ow;
  }
  float g[IM_FEAT];
  for (int c = 0; c < IM_FEAT; ++c) g[c] = 0;
  for (int i = 0; i < h * w; ++i)
    for (int c = 0; c < IM_FEAT; ++c) g[c] += imBufA[i * IM_FEAT + c];
  for (int c = 0; c < IM_FEAT; ++c) g[c] /= (float)(h * w);
  for (int k = 0; k < IM_NCLASS; ++k) {
    float acc = 0;
    for (int c = 0; c < IM_FEAT; ++c) acc += g[c] * (float)IM_D_W[k * IM_FEAT + c];
    logits[k] = acc * IM_D_S[k] + IM_D_B[k];
  }
}

#ifdef INSECT_TEST
static void insectTestHook(const float* logits);   // host test: sees logits + imMel/imBufB
#endif
static void imClassify() {
#ifdef ARDUINO
  const uint32_t t0 = micros();
#endif
  float lg[IM_NCLASS], mx = -1e30f, sum = 0;
  imRunCnn(lg);
#ifdef INSECT_TEST
  insectTestHook(lg);
#endif
  for (int k = 0; k < IM_NCLASS; ++k) if (lg[k] > mx) mx = lg[k];
  float* p = imProb[imProbHead];
  for (int k = 0; k < IM_NCLASS; ++k) { p[k] = expf(lg[k] - mx); sum += p[k]; }
  for (int k = 0; k < IM_NCLASS; ++k) p[k] /= sum;
  imProbHead = (imProbHead + 1) % IM_SMOOTH;
  if (imProbCount < IM_SMOOTH) ++imProbCount;
  if (p[IM_VOICE] >= 0.3f) imVoiceLeft = IM_VOICE_MEMORY; else if (imVoiceLeft) --imVoiceLeft;
  int best = 0;
  for (int k = 0; k < IM_NCLASS; ++k) {
    float a = 0;
    for (int j = 0; j < imProbCount; ++j) a += imProb[j][k];
    insectAvg[k] = a / imProbCount;
    if (insectAvg[k] > insectAvg[best]) best = k;
  }
  if (best != 0) {
    uint8_t agree = 0;                                          // results where `best` was on top
    for (int j = 0; j < imProbCount; ++j) {
      int top = 0;
      for (int k = 1; k < IM_NCLASS; ++k) if (imProb[j][k] > imProb[j][top]) top = k;
      agree += top == best;
    }
    const uint8_t need = IM_AGREE[best] < imProbCount ? IM_AGREE[best] : imProbCount;
    if (insectAvg[best] < IM_REPORT_MIN[best] || agree < need) best = 0;   // not sure enough -> background
  }
  // Somebody talking near an insect: the insect matters more. While an insect is shown and still partly heard,
  // or a hornet may be there, only a clear voice may take its place.
  if (best == IM_VOICE && insectAvg[IM_VOICE] < IM_VOICE_OVER_INSECT &&
      (insectAvg[IM_HORNET] >= 0.2f || (insectIsInsect(insectLabel) && insectAvg[insectLabel] >= 0.1f))) best = 0;
  // Cicada group: the general "cicada" class and the 6 species share probability. If together they are sure
  // (>= IM_CIC_MIN, cicada-type on top in 2 of the last 3 results), show the likeliest species, or just "cicada".
  float cic = 0;
  for (int k = IM_CIC_FIRST; k <= IM_CIC_LAST; ++k) cic += insectAvg[k];
  if (!best && cic >= IM_CIC_MIN) {
    uint8_t agree = 0;
    for (int j = 0; j < imProbCount; ++j) {
      int top = 0;
      for (int k = 1; k < IM_NCLASS; ++k) if (imProb[j][k] > imProb[j][top]) top = k;
      agree += top >= IM_CIC_FIRST && top <= IM_CIC_LAST;
    }
    if (agree >= (imProbCount < 2 ? imProbCount : 2)) {
      int sp = IM_CIC_FIRST + 1;
      for (int k = IM_CIC_FIRST + 1; k <= IM_CIC_LAST; ++k) if (insectAvg[k] > insectAvg[sp]) sp = k;
      best = insectAvg[sp] >= 0.25f ? sp : IM_CIC_FIRST;
    }
  }
  int shown = insectLabel > 0 ? insectLabel : 0;
  const bool shownCic = shown >= IM_CIC_FIRST && shown <= IM_CIC_LAST;
  if (best) { shown = best; imHold = 0; }                                   // strict rule: switch on / change insect
  else if (shown && (insectAvg[shown] >= IM_HOLD_MIN || (shownCic && cic >= IM_HOLD_MIN))) imHold = 0;   // still fairly sure: keep it
  else if (shown && imHold < (shown == IM_VOICE ? IM_VOICE_HOLD : IM_HOLD_CHECKS)) ++imHold;                      // short dip: keep it a moment
  else shown = 0;
  insectLabel = shown;
  insectConf = insectAvg[shown];
  // "Maybe" list, only while no single insect is shown.
  float ins = 0;
  for (int k = 1; k < IM_FIRST_OTHER; ++k) ins += insectAvg[k];
  uint8_t n = 0;
  if (!shown && ins >= IM_MAYBE_MIN) {
    uint8_t agree = 0;
    for (int j = 0; j < imProbCount; ++j) {
      int top = 0;
      for (int k = 1; k < IM_NCLASS; ++k) if (imProb[j][k] > imProb[j][top]) top = k;
      agree += insectIsInsect(top);
    }
    if (agree >= (imProbCount < 2 ? imProbCount : 2)) {
      bool used[IM_NCLASS] = {};
      float cum = 0;
      while (n < IM_MAYBE_MAX) {
        int b = -1;
        for (int k = 1; k < IM_FIRST_OTHER; ++k) if (!used[k] && (b < 0 || insectAvg[k] > insectAvg[b])) b = k;
        if (b < 0 || insectAvg[b] < IM_MAYBE_PMIN) break;
        used[b] = true; insectMaybe[n++] = (uint8_t)b; cum += insectAvg[b];
        if (cum >= IM_MAYBE_CUM * ins) break;
      }
    }
  }
  if (n) { insectMaybeN = n; imMaybeHold = 0; insectConf = ins; }
  else if (!shown && insectMaybeN && ins >= IM_HOLD_MIN && imMaybeHold < IM_HOLD_CHECKS) { ++imMaybeHold; insectConf = ins; }
  else insectMaybeN = 0;
  buzzUpdate();
  ++insectRuns;
#ifdef SIM_CNN_COST_MS
  g_millis += SIM_CNN_COST_MS;   // simulator only: what one CNN pass costs on the real board
#endif
#ifdef ARDUINO
  insectLastUs = micros() - t0;
  insectSumUs += insectLastUs;
  if (insectLastUs > insectMaxUs) insectMaxUs = insectLastUs;
#endif
}

// One 16 kHz sample: keep the last 512, make a log-mel frame every 320, classify every 24 frames.
static inline void imSample16k(float y) {
  imWave[imWavePos] = y;
  imWavePos = (imWavePos + 1) & (IM_NFFT - 1);
  ++imWaveCount;
  if (++imSinceFrame < IM_HOP) return;
  imSinceFrame = 0;
  if (imWaveCount < IM_NFFT) return;
  imFrame();
  if (++imSinceInfer >= IM_INFER_EVERY) {
    imSinceInfer = 0;
    if (imInferDue) ++insectDeferred;            // the previous one never got its turn
    imInferDue = imMelCount == IM_NFRAMES;
  }
  if (imInferDue && imCnnBudget) {               // classify the latest 1 s
    imInferDue = false;
    if (imCnnBudget != 255) --imCnnBudget;
    imClassify();
  }
}

// Feed interleaved 4-channel 48 kHz int16 audio. Runs a classification every 0.48 s of audio.
// Works in blocks of 512 samples: mono mix, then the 63-tap low-pass (symmetric, so each pair of
// taps shares one multiply) evaluated only for every 3rd sample.
static void insectPush(const int16_t* pcm, uint32_t frames, uint8_t channels) {
  imInitTables();
  const float k = 1.0f / (32768.0f * channels);
  const int H = IM_FIR_LEN - 1, M = H / 2;       // 62 samples of history, middle tap 31
  while (frames) {
    const uint32_t n = frames < IM_CHUNK ? frames : IM_CHUNK;
    float* x = imX + H;
    for (uint32_t f = 0; f < n; ++f) {
      int32_t sum = 0;
      for (uint8_t c = 0; c < channels; ++c) sum += pcm[f * channels + c];
      x[f] = (float)sum * k;
    }
    uint32_t f = imPhase ? IM_DEC - imPhase : 0;   // first sample in this block that gives an output
    for (; f < n; f += IM_DEC) {
      const float* xf = x + f;                     // xf[0] = newest, xf[-62] = oldest
      float y = IM_FIR[M] * xf[-M];
      for (int t = 0; t < M; ++t) y += IM_FIR[t] * (xf[-t] + xf[t - H]);
      imSample16k(y);
    }
    imPhase = (uint8_t)((imPhase + n) % IM_DEC);
    memmove(imX, imX + n, H * sizeof(float));     // keep the last 62 samples as history
    pcm += n * channels; frames -= n;
  }
}

#pragma GCC pop_options

