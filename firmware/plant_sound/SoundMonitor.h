#pragma once
#include <Audio.h>
#include "InsectAI.h"
// Set to 1 to test four microphones with classifier processing paused.
#define SOUND_DIAGNOSTIC_ONLY 0
static void drawBackPill(uint16_t fill);   // DesignA.h
extern uint32_t uiLogPulseAt;
#if defined(ARDUINO_ARCH_SPRESENSE)
#include <malloc.h>
#endif

// Four analog inputs in board channel order (MJA, MJB, MJC, MJD).
// Uses the same /mnt/spif SRC DSP and +21 dB gain as the working mic test.
static AudioClass* soundAudio = nullptr;
static bool soundRunning = false, soundRecording = false;
static volatile bool soundFault = false;
static volatile uint8_t soundFaultCode = 0;
static volatile uint32_t soundFaultSub = 0, soundOverflows = 0, soundWarnSub = 0;
static volatile uint16_t soundFaultLine = 0;
static uint32_t soundRecGaps = 0;                 // overflows while a WAV was being recorded
static bool soundStartPending = false;
// Always-on insect detection: the mic starts by itself after boot (see loop) and
// restarts after an audio error. soundArmed becomes true once Bluetooth is up.
static const bool soundAlways = true;
static bool soundArmed = false;
static uint32_t soundRetryAt = 0, soundStartedAt = 0;
static uint8_t soundFails = 0;
static const uint8_t SOUND_AUTO_RETRIES = 5;
static File soundFile;
static const uint32_t SOUND_RATE = 48000;
static const uint8_t SOUND_CHANNELS = AS_CHANNEL_4CH;
static const uint32_t SOUND_FRAME_BYTES = SOUND_CHANNELS * sizeof(int16_t);
static const uint32_t SOUND_BYTES_PER_SECOND = SOUND_RATE * SOUND_FRAME_BYTES;
static int16_t soundPcm[8192];
static uint32_t soundBytes = 0, soundLastData = 0, soundLastDraw = 0;
static uint32_t soundLastRead = 0, soundMaxGap = 0;      // longest time between mic reads (ms)
static uint32_t soundAiUs = 0, soundAudioFrames = 0;     // classifier time / audio processed
static uint32_t soundClipUntil[SOUND_CHANNELS];
static float soundDb[SOUND_CHANNELS];
static int soundLabel = 4;               // starts on カメムシ (the recordings needed next)
// Labels for collecting training data for the insect classifier. The file name
// prefix is the label (KO003.WAV = 3rd cricket recording). "Other" is for sounds
// the model must learn to ignore: talking, clapping, doors, wind...
static const char* soundLabels[] = {"Background", "Cricket", "Tree cricket", "Bee/Hornet", "Stink bug", "Fly", "Talking", "Other"};
static const char* soundLabelsJa[] = {"背景音", "コオロギ", "アオマツムシ", "ハチ", "カメムシ", "ハエ", "人の声", "その他"};
static const char* soundPrefixes[] = {"BG", "KO", "AO", "HA", "KAME", "HAE", "HV", "OT"};   // KAME001.WAV...: new カメムシ set, apart from any old KM001.WAV
// Recordings stop by themselves after this many seconds (カメムシ clips are ~5 s long, ハエ up to 9 s).
static const uint8_t soundSeconds[] = {20, 20, 20, 20, 7, 10, 20, 20};
static uint32_t soundLimit() { return SOUND_BYTES_PER_SECOND * soundSeconds[soundLabel]; }
static const int SOUND_LABEL_COUNT = sizeof(soundPrefixes) / sizeof(soundPrefixes[0]);
static char soundName[20] = "";
static String soundStatus = "Tap SOUND to enable mic";

// Attention from the audio library. A WARNING (code 1) is usually sub-code 6,
// SIMPLE_FIFO_OVERFLOW: the sketch read the mic too late and one chunk of audio was
// dropped. The recorder keeps running, so warnings are only counted. ERROR (2) and
// FATAL (3) stop the mic; serviceSound() then restarts it.
static void soundAttention(const ErrorAttentionParam* event) {
  if (event->error_code >= AS_ATTENTION_CODE_ERROR) {
    soundFaultCode = event->error_code;
    soundFaultSub = event->error_att_sub_code;
    soundFaultLine = event->line_number;
    soundFault = true;
  } else if (event->error_code == AS_ATTENTION_CODE_WARNING) {
    ++soundOverflows;
    soundWarnSub = event->error_att_sub_code;
  }
}
static bool soundCheck(err_t code, const char* action) {
  if (code == AUDIOLIB_ECODE_OK) return true;
  soundStatus = String(action) + " error " + String((int)code);
  if (code == AUDIOLIB_ECODE_SHARED_MEMORY_ERROR) {
    Serial.println("SOUND: audio memory initialization failed. Capture the mpshm messages above; code 1 alone does not identify the cause.");
    soundStatus = "Audio memory init failed";
  }
  Serial.println(soundStatus);
  // Code 6 from setRecorderMode = the audio library couldn't malloc its 160 KB FIFO.
  if (code == AUDIOLIB_ECODE_BUFFER_AREA_ERROR) {
    soundStatus = "Mic: not enough memory";
    Serial.println("SOUND: not enough free RAM for the audio FIFO (needs 160 KB in one block).");
  }
  return false;
}

// Recorder FIFO size. The library default is 160 KB, which needs one free block
// that big. When Bluetooth and the display are running there may not be one,
// so the FIFO is sized from the largest free block (keeping some spare).
// 48 KB still holds ~125 ms of 4-mic audio; serviceSound() empties it far more often.
static const uint32_t SOUND_FIFO_MAX = 160 * 1024;
static const uint32_t SOUND_FIFO_MIN = 48 * 1024;
static const uint32_t SOUND_FIFO_SPARE = 24 * 1024;
static uint32_t soundFifoFor(uint32_t largestFreeBlock) {
  uint32_t room = largestFreeBlock > SOUND_FIFO_SPARE ? largestFreeBlock - SOUND_FIFO_SPARE : 0;
  if (room >= SOUND_FIFO_MAX) return SOUND_FIFO_MAX;
  return room & ~(uint32_t)0xFFF;                       // whole 4 KB steps
}
static uint32_t soundFifoSize() {
#if defined(ARDUINO_ARCH_SPRESENSE)
  struct mallinfo mi = mallinfo();
  return soundFifoFor((uint32_t)mi.mxordblk);
#else
  return SOUND_FIFO_MAX;
#endif
}

// Free RAM report (Serial only).
static void soundPrintMemory(const char* when) {
#if defined(ARDUINO_ARCH_SPRESENSE)
  struct mallinfo mi = mallinfo();
  Serial.print("SOUND: free RAM "); Serial.print(when);
  Serial.print(": total "); Serial.print(mi.fordblks / 1024);
  Serial.print(" KB, largest block "); Serial.print(mi.mxordblk / 1024);
  Serial.println(" KB");
#else
  (void)when;
#endif
}
static void soundLE(uint8_t* out, uint32_t value, uint8_t bytes) {
  for (uint8_t i = 0; i < bytes; ++i) out[i] = (value >> (8 * i)) & 255;
}
// Own WAV header: AudioClass's recording counter also includes preview samples.
static bool soundHeader(uint32_t bytes) {
  uint8_t h[44] = {0};
  memcpy(h, "RIFF", 4); soundLE(h + 4, bytes + 36, 4);
  memcpy(h + 8, "WAVEfmt ", 8); soundLE(h + 16, 16, 4);
  soundLE(h + 20, 1, 2); soundLE(h + 22, SOUND_CHANNELS, 2);
  soundLE(h + 24, SOUND_RATE, 4); soundLE(h + 28, SOUND_BYTES_PER_SECOND, 4);
  soundLE(h + 32, SOUND_FRAME_BYTES, 2); soundLE(h + 34, 16, 2);
  memcpy(h + 36, "data", 4); soundLE(h + 40, bytes, 4);
  return soundFile.seek(0) && soundFile.write(h, sizeof(h)) == sizeof(h);
}
static void soundFinish(bool partial) {
  if (!soundRecording) return;
  soundRecording = false;
  bool ok = soundHeader(soundBytes - soundBytes % SOUND_FRAME_BYTES);
  soundFile.flush();
  soundFile.close();
  const uint32_t gaps = soundOverflows - soundRecGaps;
  soundStatus = !ok ? "WAV finalize failed" :
      String(partial ? "PARTIAL: " : gaps ? "Saved with gaps: " : "Saved: ") + soundName;
  if (gaps) { Serial.print("SOUND: "); Serial.print(gaps); Serial.println(" chunk(s) of audio dropped in this file"); }
  Serial.println(soundStatus);
}
static void soundShutdown() {
  soundStartPending = false;
  if (soundRunning) {
    soundAudio->stopRecorder();
    soundAudio->setReadyMode();
    soundAudio->end();
  }
  soundRunning = false;
}
static void soundScheduleRetry() {
  if (!soundAlways || !soundArmed) return;
  if (++soundFails > SOUND_AUTO_RETRIES) {
    Serial.println("SOUND: mic failed 5 times in a row; tap SOUND > RETRY MIC to try again");
    soundRetryAt = 0; return;
  }
  soundRetryAt = millis() + 5000;
  if (!soundRetryAt) soundRetryAt = 1;
  Serial.println("SOUND: mic will restart in 5 s");
}
static void soundStopOnError() {
  String cause = soundStatus;
  soundShutdown();
  soundFinish(true);
  soundStatus = cause;
  soundScheduleRetry();
}
static void soundBegin() {
  if (soundRunning) return;
  soundStartPending = false;
  soundFault = false;
  for (uint8_t ch = 0; ch < SOUND_CHANNELS; ++ch) {
    soundDb[ch] = -90.0f;
    soundClipUntil[ch] = 0;
  }
  Serial.println("SOUND: starting audio library");
  soundPrintMemory("before mic start");
  soundAudio = AudioClass::getInstance();
  if (!soundCheck(soundAudio->begin(soundAttention), "Audio begin")) return;
  Serial.println("SOUND: setting analog mic mode, gain +21 dB");
  uint32_t fifo = soundFifoSize();
  if (fifo < SOUND_FIFO_MIN) {
    soundStatus = "Mic: not enough memory";
    Serial.print("SOUND: only room for a ");
    Serial.print(fifo / 1024);
    Serial.println(" KB audio buffer (need 48 KB). Use your known-working memory setting; test diagnostic mode.");
    soundAudio->end(); return;
  }
  Serial.print("SOUND: audio buffer ");
  Serial.print(fifo / 1024);
  Serial.println(fifo == SOUND_FIFO_MAX ? " KB (library default)" : " KB (sized to fit free RAM)");
  if (!soundCheck(soundAudio->setRecorderMode(
          AS_SETRECDR_STS_INPUTDEVICE_MIC, 210, fifo), "Mic mode")) {
    soundAudio->end(); return;
  }
  Serial.println("SOUND: loading SRC DSP from /mnt/spif");
  if (!soundCheck(soundAudio->initRecorder(
          AS_CODECTYPE_WAV, "/mnt/spif", SOUND_RATE, 16, SOUND_CHANNELS), "SRC DSP")) {
    soundAudio->setReadyMode(); soundAudio->end(); return;
  }
  Serial.println("SOUND: starting capture");
  if (!soundCheck(soundAudio->startRecorder(), "Mic start")) {
    soundAudio->setReadyMode(); soundAudio->end(); return;
  }
  soundRunning = true;
  soundLastRead = soundMaxGap = 0;                 // gap stats only count while the mic runs
  soundLastData = soundStartedAt = millis();
  insectReset(soundFails == 0 || buzzCalibrationFrames < BUZZ_CALIBRATION_FRAMES);
  soundStatus = "Listening to four analog mics";
  Serial.println("SOUND: 4-channel capture started");
}
static void serviceSound() {
  if (soundStartPending) {
    soundBegin();
    if (!soundRunning) soundScheduleRetry();
    return;
  }
  if (!soundRunning) {
    if (soundRetryAt && (int32_t)(millis() - soundRetryAt) >= 0) { soundRetryAt = 0; soundStartPending = true; }
    return;
  }
  if (soundFails && millis() - soundStartedAt > 60000) soundFails = 0;   // ran fine for a minute
  if (soundFault) {
    soundStatus = String("Audio attention code ") + String(soundFaultCode);
    Serial.print(soundStatus); Serial.print(" sub 0x"); Serial.print(soundFaultSub, HEX);
    Serial.print(" line "); Serial.println(soundFaultLine);
    soundStopOnError(); return;
  }
  // Bounded draining keeps touch responsive; use the tested library default FIFO.
  // At most one classification per call: if the board falls behind, the CNN waits
  // and the mic buffer is emptied first.
  insectAllowCnn(tft.drawingPage() ? 0 : 1);
  const uint32_t now0 = millis();
  if (soundLastRead && now0 - soundLastRead > soundMaxGap) soundMaxGap = now0 - soundLastRead;
  soundLastRead = now0;
  for (int block = 0; block < 8; ++block) {
    uint32_t bytes = 0;
    err_t e = soundAudio->readFrames((char*)soundPcm, sizeof(soundPcm), &bytes);
    if (e != AUDIOLIB_ECODE_OK && e != AUDIOLIB_ECODE_INSUFFICIENT_BUFFER_AREA) {
      soundCheck(e, "Audio read"); soundStopOnError(); return;
    }
    if (!bytes) break;
    soundLastData = millis();
    if (bytes % SOUND_FRAME_BYTES) {
      soundStatus = "Invalid PCM frame";
      soundStopOnError();
      return;
    }
    int64_t sum[SOUND_CHANNELS] = {};
    int64_t squares[SOUND_CHANNELS] = {};
    const uint32_t frames = bytes / SOUND_FRAME_BYTES;
    const uint32_t clipDeadline = millis() + 1000;
    for (uint32_t frame = 0; frame < frames; ++frame) {
      for (uint8_t ch = 0; ch < SOUND_CHANNELS; ++ch) {
        const int sample = soundPcm[frame * SOUND_CHANNELS + ch];
        sum[ch] += sample;
        squares[ch] += sample * sample;
        if (sample >= 32700 || sample <= -32700) soundClipUntil[ch] = clipDeadline;
      }
    }
    float blockDb[4];
    for (uint8_t ch = 0; ch < SOUND_CHANNELS; ++ch) {
      const float mean = (float)sum[ch] / frames;
      const float variance = (float)squares[ch] / frames - mean * mean;
      const float rms = sqrtf(variance > 0 ? variance : 0);
      const float db = rms > 1 ? 20.0f * log10f(rms / 32768.0f) : -90;
      blockDb[ch] = db;
      soundDb[ch] = 0.4f * soundDb[ch] + 0.6f * db;   // screen and phone only
    }
    buzzObserveLevels(blockDb, frames);
    const uint32_t t0 = micros();
#if !SOUND_DIAGNOSTIC_ONLY
    insectPush(soundPcm, frames, SOUND_CHANNELS);    // classifier (InsectAI.h)
#endif
    soundAiUs += micros() - t0;
    soundAudioFrames += frames;
    if (soundRecording) {
      uint32_t wanted = bytes;
      if (wanted > soundLimit() - soundBytes) wanted = soundLimit() - soundBytes;
      size_t wrote = soundFile.write((uint8_t*)soundPcm, wanted);
      soundBytes += wrote;
      if (wrote != wanted) {
        soundFinish(true); soundStatus = "SD write failed / partial WAV";
      } else if (soundBytes >= soundLimit()) soundFinish(false);
    }
  }
  if (millis() - soundLastData > 3000) {
    soundStatus = "No audio frames: tap RETRY"; soundStopOnError();
  }
}
static void soundStartFile() {
  if (!soundRunning) { soundStartPending = true; soundStatus = "Starting microphone..."; return; }
  if (!sdReady) { soundStatus = "No SD: insert card and reset"; return; }
  // Drain preview audio before opening the labelled recording.
  serviceSound();
  if (!soundRunning) return;
  bool available = false;
  for (int i = 1; i <= 999; ++i) {
    snprintf(soundName, sizeof(soundName), "%s%03d.WAV", soundPrefixes[soundLabel], i);
    if (!SD.exists(soundName)) { available = true; break; }
  }
  if (!available) { soundStatus = "Label file slots full"; return; }
  soundFile = SD.open(soundName, FILE_WRITE);
  if (!soundFile) { soundStatus = "Cannot create WAV"; return; }
  soundBytes = 0;
  if (!soundHeader(0)) {
    soundFile.close(); soundStatus = "Cannot write WAV header"; return;
  }
  soundRecording = true;
  soundRecGaps = soundOverflows;
  soundStatus = String("Recording: ") + soundName;
}
// ---------------------------------------------------------------------------
// Sound classifier result: text for the screens, and the SD log (sounds.csv).
// ---------------------------------------------------------------------------
static const uint16_t insectColors[IM_NCLASS] = {COL_LABEL, COL_LIME, COL_CYAN, COL_BAD, COL_AMBER, COL_OK, COL_MAGENTA,
                                                COL_MAGENTA, COL_MAGENTA, COL_MAGENTA, COL_MAGENTA, COL_MAGENTA, COL_MAGENTA,
                                                COL_AMBER, COL_AMBER, COL_LIME, COL_OK, COL_CYAN, COL_OK,
                                                COL_TEXT, COL_TEXT, COL_TEXT, COL_TEXT, COL_TEXT};   // other sounds: white
// room > 0: if the "maybe" list doesn't fit in `room` pixels at size 2, drop names from the end ("…他").
static float insectOtherShare() {   // talking, birds, machines, rain...
  float o = 0; for (int k = IM_FIRST_OTHER; k < IM_NCLASS; ++k) o += insectAvg[k]; return o;
}
// A bee/hornet buzz also trips the wing-beat detector: when the main model's best
// insect guess is ハチ (bee/hornet), don't show "Mosquito?".
static bool insectBeeLeads() {
  int top = 1;
  for (int k = 2; k < IM_FIRST_OTHER; ++k) if (insectAvg[k] > insectAvg[top]) top = k;
  return top == 3 && insectAvg[3] >= 0.25f;
}
// The mosquito / housefly test result that may be shown, 0 = none. The LCD, the phone and
// the log all use this one rule: only when the main model hears no other sound, and never
// while somebody is talking (muffled speech looks like wing beats to the test detector).
static int buzzShown() {
  if (!buzzLabel || imVoiceLeft) return 0;
  if (insectLabel == 4) return buzzLabel;
  return insectLabel == 0 && !insectMaybeN && insectAvg[0] < 0.5f && insectOtherShare() < 0.3f && !insectBeeLeads() ? buzzLabel : 0;
}
static void insectText(String& text, uint16_t& color, bool withPercent, int room = 0) {
  String head = TR("", "音: ");   // English is short so every state fits at size 3
  if (!soundRunning) {
    const bool starting = soundStartPending || soundRetryAt || !soundArmed;
    text = head + (starting ? TR("Mic starting", "マイク起動中") : TR("Mic off", "マイク停止"));
    color = starting ? COL_WARN : COL_BAD;
  } else if (insectLabel < 0) {
    text = head + TR("Listening...", "準備中"); color = COL_WARN;
  } else if (buzzShown()) {
    text = buzzShown()==1 ? "Mosquito? (test)" : "Housefly? (test)";
    color=COL_WARN;
  } else if (insectLabel == 0 && insectMaybeN) {        // not sure which: list the likely insects
    for (int n = insectMaybeN; n >= 1; --n) {
      text = head;
      for (int i = 0; i < n; ++i) {
        if (i) text += TR("/", "・");
        text += TR(insectNames[insectMaybe[i]], insectNamesJa[insectMaybe[i]]);
      }
      if (n < insectMaybeN) text += TR("+", "他");
      text += TR("?", " かも");
      if (room <= 0 || uiTextWidth(text.c_str(), 2) <= room) break;
    }
    color = COL_WARN;
  } else if (insectLabel == 0) {
    text = head + TR("No insects", "虫なし"); color = COL_LABEL;
  } else {
    text = head + TR(insectNames[insectLabel], insectNamesJa[insectLabel]);
    if (withPercent) text += String(" ") + String((int)(insectConf * 100 + 0.5f)) + "%";
    color = insectColors[insectLabel];
  }
}
static const char* INSECT_LOG = "sounds5.csv";  // 23 sound columns (adds to_pct, sh_pct, sz_pct); sound = code or maybe:KO+AO
static uint32_t insectRunsAtReport = 0;
static int insectLogged = -2;                 // label written last (-2 = nothing yet)
static uint32_t insectLogAt = 0;
static void insectLogLine() {
  if (!sdReady) return;
  const bool fresh = !SD.exists(INSECT_LOG);
  File f = SD.open(INSECT_LOG, FILE_WRITE);
  if (!f) { Serial.println("SD: could not open sounds5.csv"); return; }
  char stamp[20], line[224];                  // header is ~190 chars with 20 sound columns
  if (fresh) {                                 // is_insect: 1 = sure, 2 = maybe-list, 0 = not an insect
    int n = snprintf(line, sizeof(line), "millis,datetime,sound,is_insect,confidence_pct");
    for (int k = 0; k < IM_NCLASS && n < (int)sizeof(line) - 8; ++k)
      n += snprintf(line + n, sizeof(line) - n, ",%c%c_pct", insectCodes[k][0] + 32, insectCodes[k][1] + 32);
    f.println(line);
  }
  formatDateTime(stamp);
  char sound[24];
  if (insectLabel == 0 && insectMaybeN) {      // e.g. "maybe:KO+AO"
    int m = snprintf(sound, sizeof(sound), "maybe:");
    for (int i = 0; i < insectMaybeN && m < (int)sizeof(sound) - 4; ++i)
      m += snprintf(sound + m, sizeof(sound) - m, "%s%s", i ? "+" : "", insectCodes[insectMaybe[i]]);
  } else snprintf(sound, sizeof(sound), "%s", insectCodes[insectLabel]);
  int n = snprintf(line, sizeof(line), "%lu,%s,%s,%d,%d", (unsigned long)millis(), stamp, sound,
                   insectIsInsect(insectLabel) ? 1 : (insectMaybeN ? 2 : 0), (int)(insectConf * 100 + 0.5f));
  for (int k = 0; k < IM_NCLASS && n < (int)sizeof(line) - 5; ++k)
    n += snprintf(line + n, sizeof(line) - n, ",%d", (int)(insectAvg[k] * 100 + 0.5f));
  f.println(line);
  f.close();
  uiLogPulseAt = millis();   // the SD icon pulses
}
// Every 10 s on Serial: how hard the classifier works and whether the mic kept up.
static void soundHealthReport() {
  static uint32_t last = 0, lastOverflows = 0;
  const uint32_t now = millis();
  if (now - last < 10000) return;
  const uint32_t span = now - last;
  last = now;
  if (!soundRunning) return;
  const float audioMs = soundAudioFrames / 48.0f;
  Serial.print("AI: CPU "); Serial.print(soundAiUs / 10.0f / span, 0);
  const uint32_t runs = insectRuns - insectRunsAtReport;
  Serial.print("% | CNN avg "); Serial.print(runs ? insectSumUs / 1000.0f / runs : 0.0f, 1);
  Serial.print(" ms, max "); Serial.print(insectMaxUs / 1000.0f, 1);
  Serial.print(" ms | audio "); Serial.print(audioMs / span * 100, 0);
  Serial.print("% of real time | longest mic gap "); Serial.print(soundMaxGap);
  Serial.print(" ms | overflows +"); Serial.print(soundOverflows - lastOverflows);
  if (soundOverflows != lastOverflows) { Serial.print(" (sub 0x"); Serial.print(soundWarnSub, HEX); Serial.print(")"); }
  Serial.print(" | deferred "); Serial.println(insectDeferred);
  lastOverflows = soundOverflows; insectRunsAtReport = insectRuns;
  soundAiUs = 0; soundAudioFrames = 0; soundMaxGap = 0; insectSumUs = 0; insectMaxUs = 0; insectDeferred = 0;
}
// A line when the result changes (at most every 2 s), and every 10 s while an insect is heard.
static void serviceInsectLog() {
  if (!soundRunning || insectLabel < 0) return;
  const uint32_t now = millis();
  const int key = insectStateKey(insectLabel);
  const bool changed = key != insectLogged;
  const bool insecty = insectIsInsect(insectLabel) || insectMaybeN;
  if ((changed && now - insectLogAt >= 2000) || (insecty && now - insectLogAt >= 10000)) {
    if (changed) {
      if (insectLabel == 0 && insectMaybeN) {
        Serial.print("MAYBE: ");
        for (int i = 0; i < insectMaybeN; ++i) {
          if (i) Serial.print(" / ");
          Serial.print(insectNames[insectMaybe[i]]); Serial.print(" "); Serial.print((int)(insectAvg[insectMaybe[i]] * 100 + 0.5f)); Serial.print("%");
        }
      } else {
        Serial.print(insectIsInsect(insectLabel) ? "INSECT: " : "SOUND: "); Serial.print(insectNames[insectLabel]);
        Serial.print(" "); Serial.print((int)(insectConf * 100 + 0.5f)); Serial.print("%");
      }
      Serial.print("  (CNN "); Serial.print(insectLastUs / 1000.0f, 1); Serial.println(" ms)");
    }
    insectLogged = key; insectLogAt = now;
    insectLogLine();
  }
}

// soundStatus is kept in English (it also goes to Serial); this translates it
// for the screen when Japanese is selected.
static String soundStatusShown() {
  if (uiLang != LANG_JA) return soundStatus;
  struct Pair { const char* en; const char* ja; };
  static const Pair exact[] = {
    {"Tap SOUND to enable mic", "音声ボタンでマイク起動"},
    {"WAV finalize failed", "WAVの保存に失敗"},
    {"Listening to four analog mics", "4つのマイクで集音中"},
    {"Invalid PCM frame", "PCMデータ異常"},
    {"SD write failed / partial WAV", "SD書込失敗・途中まで保存"},
    {"No audio frames: tap RETRY", "音声なし: 再試行を押して"},
    {"Starting microphone...", "マイク起動中…"},
    {"No SD: insert card and reset", "SDなし: カードを入れてリセット"},
    {"Label file slots full", "ファイル番号が上限です"},
    {"Cannot create WAV", "WAVを作成できません"},
    {"Cannot write WAV header", "WAVヘッダー書込失敗"},
    {"Mic: not enough memory", "マイク: メモリ不足"},
  };
  for (const Pair& e : exact) if (soundStatus == e.en) return e.ja;
  static const Pair prefix[] = {
    {"Recording: ", "録音中: "},
    {"Saved: ", "保存済み: "},
    {"Saved with gaps: ", "保存(音切れ有): "},
    {"PARTIAL: ", "一部保存: "},
    {"Audio attention code ", "音声エラー コード "},
  };
  for (const Pair& e : prefix)
    if (soundStatus.startsWith(e.en)) return String(e.ja) + soundStatus.substring(strlen(e.en));
  static const Pair action[] = {   // "<action> error <code>" from soundCheck()
    {"Audio begin", "音声開始"}, {"Mic mode", "マイク設定"}, {"SRC DSP", "DSP読込"},
    {"Mic start", "マイク開始"}, {"Audio read", "音声読取"},
  };
  for (const Pair& e : action) {
    String head = String(e.en) + " error ";
    if (soundStatus.startsWith(head)) return String(e.ja) + " エラー " + soundStatus.substring(head.length());
  }
  return soundStatus;
}

// ---------------------------------------------------------------------------
// SOUND screen, laid out for the 480x320 display.
// Text rows are composed offscreen and sent as one block (no flicker).
// ---------------------------------------------------------------------------
static const int SOUND_BAR_TOP = 52;
static const int SOUND_BAR_H = 96;
static const int SOUND_BAR_W = 64;
static const int SOUND_NAME_Y = SOUND_BAR_TOP + SOUND_BAR_H + 8;
static const int SOUND_STATUS_Y = 186;
static const int SOUND_LABEL_Y = 214;
static const int SOUND_BTN_Y = 242;
static const int SOUND_BTN_H = 46;
static const int SOUND_BTN_W = (SCREEN_W - 3 * 8) / 2;
static const int SOUND_BTN_LEFT_X = 8;
static const int SOUND_BTN_RIGHT_X = 8 + SOUND_BTN_W + 8;
static const int SOUND_HINT_Y = 294;
static const int SOUND_ROW_H = 24;    // text rows fit size 3 (24 px)

// Text rows are composed in uiCanvas (shared with all other text) and sent as
// one block. Widths of the two kinds of row:
static const int SOUND_ROW_WIDE_W = SCREEN_W - 16;
static const int SOUND_ROW_BTN_W = SOUND_BTN_W - 16;
static String soundRows[7];
static int soundMeterHeight[SOUND_CHANNELS];
static uint16_t soundMeterColor[SOUND_CHANNELS];

static void soundTextRow(int slot, int w, const String& text, int x, int y,
                         uint8_t size, uint16_t color, bool force, uint16_t bg = COL_BG) {
  if (!force && soundRows[slot] == text) return;
  soundRows[slot] = text;
  const int h = SOUND_ROW_H + 4;                    // room for the tails of g, p, y
  size = uiFitSize(text.c_str(), size, w);          // long lines step down a size
  const JPFont& f = uiFontFor(size);
  canvasClear(w, h, bg);
  uiDrawGlyphs(uiCanvas, (w - uiFontTextWidth(text.c_str(), f)) / 2, (SOUND_ROW_H - f.px) / 2, text.c_str(), f, color);
  canvasPush(x, y, w, h);
}

static int soundBarCenter(uint8_t ch) { return SCREEN_W * (2 * ch + 1) / 8; }

// Rows from..to of one recorder meter, in strips that fit the canvas.
static void soundMeterPush(int x, int h, uint16_t color, int from, int to) {
  if (from < 0) from = 0;
  if (to > SOUND_BAR_H) to = SOUND_BAR_H;
  for (int y = from; y < to; y += 48) {
    const int n = min(48, to - y);
    canvasClear(SOUND_BAR_W, n, COL_CARD);
    uiCanvas.roundRect(0, -y, SOUND_BAR_W, SOUND_BAR_H, 9, COL_GRID);
    if (h > 0) uiCanvas.roundRect(0, SOUND_BAR_H - h - y, SOUND_BAR_W, h, 9, color);
    canvasPush(x, SOUND_BAR_TOP + y, SOUND_BAR_W, n);
  }
}
static void drawSoundLive(bool force) {
  if (currentScreen != SCREEN_SOUND) return;
  if (!force && millis() - soundLastDraw < 60) return;
  soundLastDraw = millis();
  const char* micNames[] = {"MJA", "MJB", "MJC", "MJD"};
  const uint16_t micColors[] = {COL_CYAN, COL_LIME, COL_AMBER, COL_MAGENTA};
  const uint32_t now = millis();
  for (uint8_t ch = 0; ch < SOUND_CHANNELS; ++ch) {
    const int center = soundBarCenter(ch);
    const int x = center - SOUND_BAR_W / 2;
    const int height = soundRunning
        ? constrain((int)((soundDb[ch] + 90) * SOUND_BAR_H / 90), 0, SOUND_BAR_H)
        : 0;
    const bool clipped = soundRunning && soundClipUntil[ch] &&
        (int32_t)(soundClipUntil[ch] - now) > 0;
    const uint16_t color = clipped ? COL_BAD : micColors[ch];
    const int previous = force ? 0 : soundMeterHeight[ch];
    if (force) {
      uiCard(x - 6, SOUND_BAR_TOP - 6, SOUND_BAR_W + 12, SOUND_BAR_H + 12, 14);
      drawCentered(micNames[ch], center, SOUND_NAME_Y, 3, micColors[ch]);
      soundMeterColor[ch] = color;
    }
    const int hi = max(height, previous), lo = min(height, previous);
    if (force || color != soundMeterColor[ch] || (lo < 18 && hi != lo)) soundMeterPush(x, height, color, 0, SOUND_BAR_H);
    else if (hi != lo) soundMeterPush(x, height, color, SOUND_BAR_H - hi, SOUND_BAR_H - lo + 9);
    soundMeterHeight[ch] = height;
    soundMeterColor[ch] = color;
  }
  soundTextRow(2, SOUND_ROW_WIDE_W, soundStatusShown(), 8, SOUND_STATUS_Y, 3, COL_TEXT, force);
  String label = String(TR("Tag: ", "ラベル: ")) + TR(soundLabels[soundLabel], soundLabelsJa[soundLabel]);
  if (soundRecording)
    label += String("  ") + String(soundBytes / SOUND_BYTES_PER_SECOND) + "/" + String(soundSeconds[soundLabel]) + TR("s", "秒");
  soundTextRow(3, SOUND_ROW_WIDE_W, label, 8, SOUND_LABEL_Y, 3, COL_CYAN, force);
  if (force) {
    uiCard(SOUND_BTN_LEFT_X, SOUND_BTN_Y, SOUND_BTN_W, SOUND_BTN_H, SOUND_BTN_H / 2);
    uiCard(SOUND_BTN_RIGHT_X, SOUND_BTN_Y, SOUND_BTN_W, SOUND_BTN_H, SOUND_BTN_H / 2, COL_CYAN);
  }
  const String left = soundRecording ? TR("LABEL LOCKED", "ラベル固定") : TR("NEXT LABEL", "次のラベル");
  const String right = soundRecording ? TR("STOP / SAVE", "停止 / 保存")
                     : !soundRunning ? String(TR("RETRY MIC", "マイク再試行"))
                                     : uiLang == LANG_JA ? String(soundSeconds[soundLabel]) + "秒録音" : String("RECORD ") + String(soundSeconds[soundLabel]) + "s";
  const int textY = SOUND_BTN_Y + (SOUND_BTN_H - SOUND_ROW_H) / 2;
  soundTextRow(4, SOUND_ROW_BTN_W, left, SOUND_BTN_LEFT_X + 8, textY, 3,
               soundRecording ? COL_LABEL : COL_TEXT, force, COL_CARD);
  soundTextRow(5, SOUND_ROW_BTN_W, right, SOUND_BTN_RIGHT_X + 8, textY, 3,
               soundRecording ? COL_REC : COL_DARK, force, COL_CYAN);
  String insect; uint16_t insectColor;
  insectText(insect, insectColor, true, SOUND_ROW_WIDE_W);
  soundTextRow(6, SOUND_ROW_WIDE_W, insect, 8, SOUND_HINT_Y, 3, insectColor, force);
}
// Whole SOUND screen. Also used by the globe button (no change to audio state).
static void drawSoundScreen() {
  tft.beginPage(); do {
  tft.fillScreen(COL_BG);
  drawBackPill(COL_CARD);
  uiTextFit(TR("Mics / recorder", "マイク・録音"), (BACK_X + BACK_W + 6 + 310) / 2, 8, 3, COL_TEXT,
            ALIGN_CENTER, 310 - (BACK_X + BACK_W + 6));
  drawClock(true);
  drawHudRules();
  drawSoundLive(true);
  } while (tft.nextPage());
}
static void showSound() {
  currentScreen = SCREEN_SOUND;
  if (!soundRunning) { soundStartPending = true; soundFails = 0; soundStatus = "Starting microphone..."; }
  drawSoundScreen();
}
static void leaveSound() {
  // Finish audio before drawing the sensor screens, which can stall FIFO reads.
  if (soundRecording) serviceSound();
  if (!(soundAlways && soundArmed)) soundShutdown();   // always-on: keep listening for insects
  soundFinish(soundFault);
}
static void soundTap(int x, int y) {
  if (y < SOUND_BTN_Y - 4 || y >= SOUND_BTN_Y + SOUND_BTN_H + 4) return;
  if (x >= SOUND_BTN_LEFT_X && x < SOUND_BTN_LEFT_X + SOUND_BTN_W && !soundRecording)
    soundLabel = (soundLabel + 1) % SOUND_LABEL_COUNT;
  if (x >= SOUND_BTN_RIGHT_X && x < SOUND_BTN_RIGHT_X + SOUND_BTN_W) {
    if (soundRecording) soundFinish(false);
    else soundStartFile();
  }
  soundLastDraw = millis() - 200;
  drawSoundLive(false);
}



