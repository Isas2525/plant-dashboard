#include "Arduino.h"
#include "SPI.h"
#include "Wire.h"
#include "XPT2046_Touchscreen.h"
#include "RTC.h"
uint32_t g_millis = 0; int g_pin[64]; int g_analog = 410; bool g_touch = false; TS_Point g_touchPoint;
bool g_sdPresent = true; int g_audioReads = 0; bool notifyOn = false;
int g_missing = 0;
#define UI_MISSING_GLYPH() (g_missing++)
int g_overflow = 0;
#define UI_TEXT_OVERFLOW(s) (g_overflow++, printf("   TEXT TOO WIDE: %s\n", (s)))
HardwareSerial Serial; SimILI9488 g_lcd; SPIClass SPI; TwoWire Wire; RTCClass RTC;
int g_i2cFailNext = 0; uint16_t g_scdCo2 = 0x0320, g_scdT = 0x6666, g_scdRh = 0x5000; bool g_scdDataReady = false; int g_busClears = 0; bool g_scdMeasuring = false; uint32_t g_scdStartedAt = 0;
int g_audioModeErr = 0; uint32_t g_audioFifo = 0;
std::vector<int16_t> g_audioData; size_t g_audioPos = 0; uint32_t g_audioT0 = 0; int g_audioStarts = 0;
int g_bleFailNext = 0, g_bleBeginCalls = 0, g_bleBeganWhileScdMeasuring = 0;
#ifndef SKETCH
#define SKETCH "../tft/work.ino"
#endif
#include SKETCH

static void dump(const char* name) {
  int W = g_lcd.W(), H = g_lcd.H();
  FILE* f = fopen(name, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    uint32_t c = g_lcd.fb[y * 480 + x];
    unsigned char px[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c};
    fwrite(px, 1, 3, f);
  }
  fclose(f);
}
static int g_totalErrors = 0;
static void report(const char* what) {
  printf("%-38s bytes=%-8llu pixels=%-7llu errors=%zu missing=%d\n", what, (unsigned long long)g_lcd.bytes,
         (unsigned long long)g_lcd.pixels, g_lcd.errors.size(), g_missing);
  for (auto& e : g_lcd.errors) printf("   ERROR: %s\n", e.c_str());
  g_totalErrors += (int)g_lcd.errors.size() + g_missing;
  g_lcd.errors.clear(); g_lcd.bytes = 0; g_lcd.pixels = 0; g_missing = 0;
}
static void healthy() {
  readings = {405, 38.6f, true, 26.8f, 32.3f, 772};
  scdState = SCD_RUNNING; scdLastData = millis(); sdReady = true; recordStarted = true; strcpy(logName, "log1.csv");
  rtcClockOk = true; rtcUsingBoard = false; notifyOn = true;
}
static std::string fn(const char* base, const char* sfx) { return std::string("out_") + base + "_" + sfx + ".ppm"; }
int main() {
  for (int i = 0; i < 64; i++) g_pin[i] = 1;
  g_millis = 1000; setup(); healthy(); uiLang = LANG_JA; telemetryReady = true;
  for (int i = 0; i < 48000 * 60; ++i) for (int c = 0; c < 4; ++c) g_audioData.push_back((int16_t)(3000 * sin(i * 0.05)));
  soundArmed = true; soundShutdown(); soundRetryAt = 0; soundFails = 0; insectReset();
  showSound(); for (int i = 0; i < 100; ++i) { g_millis += 20; loop(); }
  printf("running %d tag %s\n", soundRunning, soundPrefixes[soundLabel]);
  for (int round = 0; round < 2; ++round) {
    soundTap(SOUND_BTN_RIGHT_X + 50, SOUND_BTN_Y + 20); const uint32_t t0 = g_millis; const String nm = soundName;
    while (soundRecording && g_millis - t0 < 30000) { g_millis += 20; loop(); }
    printf("%s: stopped by itself after %.2f s, %.3f s of sound, status %s\n", nm.c_str(), (g_millis - t0) / 1000.0, soundBytes / (double)SOUND_BYTES_PER_SECOND, soundStatus.c_str());
  }
  soundTap(SOUND_BTN_LEFT_X + 50, SOUND_BTN_Y + 20); printf("next tag %s\n", soundPrefixes[soundLabel]);
  soundTap(SOUND_BTN_RIGHT_X + 50, SOUND_BTN_Y + 20); const uint32_t t0 = g_millis; while (soundRecording && g_millis - t0 < 40000) { g_millis += 20; loop(); }
  printf("%s: %.3f s\n", soundName, soundBytes / (double)SOUND_BYTES_PER_SECOND);
}
