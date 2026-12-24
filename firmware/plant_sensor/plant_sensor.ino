/*
  Spresense Plant Monitor (two boards)
  ------------------------------------
  The same code runs on both boards; BoardRole.h says which one this is.
    Sound board  (PLANT-SOUND):  4 mics + insect AI, RX8130 clock, screen, sounds5.csv
    Sensor board (PLANT-SENSOR): SCD40 + soil probe, RX8130 clock, screen, log.csv
  The notes below describe the parts each board uses.
  Board : Sony Spresense + Extension Board
  Display: ILI9488 4.0" TFT (480x320, landscape) with XPT2046 touch.
           Driver: TFT_ILI9488.h (tab in this sketch). Leave the display's
           SDO/MISO pin unconnected; the touch T_OUT pin goes to D12.
  Sensors: Capacitive soil moisture sensor on A0 (read every 25 ms; the
           middle of the last 2 s is shown, which drops the short jumps the
           SCD40's measurement pulses put on A0)
           Sensirion SCD40 (Akizuki AE-SCD40-BO) on I2C, address 0x62

  Home screen shows 4 neon panels (Soil, Temperature, Humidity, CO2).
  Tap one to open a detail screen with the live value, a status line, and a
  history graph; tap BACK to return. The clock sits at the top right in a
  rounded font.

  The clock chip is an Akizuki AE-RX8130CE-BO (Epson RX8130CE). The
  32.768 kHz crystal is inside the IC, so no separate crystal is fitted.
  It shares I2C with the SCD40: address 0x32, SDA D14, SCL D15. +V is 3.3V.
  FOUT, RESET, and IRQ stay open. VBAT (header
  pin 8) goes to the + of a CR2032 and nothing else, never to 3.3V; the
  charge circuit stays off. Until 0x32 answers, the corner shows the Spresense
  clock, and that time resets when USB is unplugged. The phone app sets both
  clocks when they are off by more than 3 s.

  Every 5 s the same sample is appended to log.csv on the extension board's
  microSD card. Each row carries the date and time from the corner clock
  ("clock" column: rx8130, or board when the Spresense clock is standing in,
  whose time is not kept across a power loss). A log.csv from before the
  datetime column is left alone and the rows go to log1.csv. The first 60 s after power-up are not recorded and are not
  drawn on the graphs, so the warmup readings stay out of the log. The menu
  keeps running if that card is missing.

  The sketch keeps working when the SCD40 is missing: the display and touch
  still run, sensor values show "--", and detection never blocks setup, loop,
  or touch. A miss is tried again right away, then every 10 s. Every probe
  clears the I2C bus and sends wake_up first, so a sensor left frozen by a
  reset or upload recovers without unplugging the USB cable.

  Sound / insect detection (InsectAI.h + InsectModel.h tabs): once Bluetooth
  has started, the four mics stay on and an on-board neural network listens
  all the time. It knows 14 insects - crickets (コオロギ), tree crickets
  (アオマツムシ), bees/hornets (ハチ), flies (ハエ・羽虫), grasshoppers/katydids
  (キリギリス), cicadas (セミ) incl. アブラゼミ, クマゼミ, ツクツクボウシ,
  ニイニイゼミ, ヒグラシ, ミンミンゼミ, and the beetles カナブン, コガネムシ - and 5 other sounds - birds, frogs, talking,
  machines, rain/wind - so those are named instead of being mistaken for an
  insect. The result is shown on the home screen's bottom bar and the SOUND
  screen, sent to the phone (insect= / insect_pct= lines) and written to
  sounds.csv on the SD card when it changes and every 10 s while an insect
  is heard. No extra library is needed. If the screen shows
  "マイク: メモリ不足" (not enough memory), set Tools > Memory to 1024 KB.

  Serial debug output: 115200 baud.
*/

#include "BoardRole.h"
#include <SPI.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include "TFT_ILI9488.h"
#include <XPT2046_Touchscreen.h>
#include <SDHCI.h>
#include <File.h>
#include <RTC.h>
#include <math.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Pins (Spresense extension board digital pin numbers)
// ---------------------------------------------------------------------------
#define TFT_CS     10  // D10
#define TFT_DC      8  // D8
#define TFT_RST     9  // D9
#define TOUCH_CS    7  // D7
#define TOUCH_IRQ   4  // D4
#define SOIL_PIN   A0
// SPI: MOSI D11, MISO D12, SCK D13 (hardware SPI)
// I2C: SDA D14, SCL D15 (Wire). SCD40 is 0x62. RX8130CE is 0x32.
#define RX8130_ADDR 0x32

// ---------------------------------------------------------------------------
// Calibration / constants
// ---------------------------------------------------------------------------
#define SCREEN_W 480
#define SCREEN_H 320

#define TOUCH_X_MIN 350
#define TOUCH_X_MAX 3850
#define TOUCH_Y_MIN 350
#define TOUCH_Y_MAX 3850
#define TOUCH_DEBOUNCE_MS 300
// Touch direction for this panel. Every tap prints "Tap at x=.. y=.. (raw ..)"
// on the Serial Monitor. If taps land in the wrong place, tap the top-left and
// bottom-right corners and change these 0/1 values:
//   x and y swapped (moving right changes y)   -> TOUCH_SWAP_XY
//   left/right reversed                        -> TOUCH_FLIP_X
//   up/down reversed                           -> TOUCH_FLIP_Y
#define TOUCH_SWAP_XY 0
#define TOUCH_FLIP_X  (!SCREEN_UPSIDE_DOWN)   // both follow the mounting, see BoardRole.h
#define TOUCH_FLIP_Y  (!SCREEN_UPSIDE_DOWN)

// Display SPI clock. The extension board's level shifters can't keep up with
// 24 MHz; lower this (e.g. 4000000) if the picture is garbled. The ILI9488
// takes 3 bytes per pixel, so a full-screen redraw takes about 0.5 s at 8 MHz.
#define TFT_SPI_HZ 8000000

#define SOIL_RAW_DRY   471
#define SOIL_RAW_WATER 300
// Replace dry/wet endpoints with measured values for this probe and soil.
// Nominal extension-board A0 range. Calibrate gain/offset against a multimeter.
#define SOIL_ADC_FULL_SCALE_V 5.0f
#define SOIL_VOLTAGE_GAIN 1.0f
#define SOIL_VOLTAGE_OFFSET 0.0f
static_assert(SOIL_RAW_DRY > SOIL_RAW_WATER, "Dry ADC must exceed wet ADC");

#define SCD40_ADDR 0x62
#define SCD40_CMD_STOP_PERIODIC  0x3F86
#define SCD40_CMD_START_PERIODIC 0x21B1
#define SCD40_CMD_DATA_READY     0xE4B8
#define SCD40_CMD_READ_MEAS      0xEC05
#define SCD40_CMD_WAKE_UP        0x36F6

#define UI_REFRESH_MS        5000UL   // graph and log.csv step
#define UI_LIVE_MS             50UL   // values on screen follow the sensors this often
#define SOIL_SAMPLE_MS         25UL   // A0 read interval
#define SOIL_MAX_SAMPLES        80    // 2 s of reads: must stay well over twice the SCD40's 0.8 s disturbance
#define RECORD_AFTER_MS     60000UL   // skip graph and log.csv during warmup
#define SCD40_POWERUP_MS     1000UL   // SCD40 may ignore I2C for 1 s after power-on
#define SCD40_WAKE_WAIT_MS     50UL   // wake_up takes up to 30 ms
#define SCD40_RETRY_MS      10000UL   // re-probe interval when sensor is missing
#define SCD40_POLL_MS        1000UL   // data-ready poll interval while running
#define SCD40_QUIET_MS       4000UL   // it measures every 5 s: do not ask at all for this long after a value
#define SCD40_DUE_POLL_MS     100UL   // then ask often, so a new value is read within 0.1 s
#define SCD40_STOP_WAIT_MS    500UL   // wait after stop_periodic_measurement
#define SCD40_IDLE_RESTART_MS 12000UL // no new measurement this long (2+ periods) -> stop + start
#define SCD40_MAX_RESTARTS      3     // quick restarts without data -> full re-detect (bus clear)
#define SCD40_STALE_MS      60000UL   // safety net: no data at all for this long -> full re-detect
#define SCD40_RETRY_FAST_MS   200UL   // after a failed read, try again this soon
// (the I2C driver is only restarted during detection, as in the original code)

#define RTC_POLL_MS      1000UL   // read the clock once a second
#define RTC_RETRY_MS    10000UL   // re-probe interval when the chip is missing

// "Soft cards" colours (RGB565): dark slate background, cards a little lighter,
// one soft accent per sensor, green / amber / red for status.
#define COL_BG         0x0944
#define COL_TEXT       0xFFFF
#define COL_CYAN       0x66DF   // also the humidity accent and the record button
#define COL_CYAN_SOFT  0xFFFF
#define COL_MAGENTA    0xCD9F   // also the CO2 accent
#define COL_LIME       0xB7AD   // also the soil accent
#define COL_AMBER      0xFE48
#define COL_SOIL       COL_LIME
#define COL_TEMP       0xFDAD
#define COL_HUM        COL_CYAN
#define COL_CO2        COL_MAGENTA
#define COL_OK         0x6751
#define COL_WARN       COL_AMBER
#define COL_BAD        0xFCB0

// SPI mode 3, 18-bit colour and chunked transfers live in TFT_ILI9488.h.
TFT_ILI9488 tft(TFT_CS, TFT_DC, TFT_RST);
XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);

// ---------------------------------------------------------------------------
// Data model
// ---------------------------------------------------------------------------
enum SensorId { SENSOR_SOIL = 0, SENSOR_TEMP, SENSOR_HUM, SENSOR_CO2, SENSOR_COUNT };

enum Screen { SCREEN_HOME, SCREEN_DETAIL, SCREEN_SOUND };

enum Scd40State { SCD_ABSENT, SCD_STOPPING, SCD_RUNNING };

struct Readings {
  int soilRaw;
  float soilPct;
  bool scdHasData;
  float tempC;
  float humidity;
  uint16_t co2;
};

Readings readings = {0, 0, false, 0.0f, 0.0f, 0};

// The last 2 s of A0 reads (see soilMean()).
int soilSamples[SOIL_MAX_SAMPLES];
int soilSampleCount = 0;
unsigned long soilLastSample = 0;

Scd40State scdState = SCD_ABSENT;
unsigned long scdStateSince = 0;
unsigned long scdLastProbe = 0;
unsigned long scdLastPoll = 0;
unsigned long scdLastData = 0;     // last real measurement (freshness uses this)
unsigned long scdRunSince = 0;     // when periodic measurement was last started
int scdQuickRestarts = 0;          // restarts in a row that brought no data
bool scdAnswering = false;         // last data-ready read succeeded (sensor alive, bus OK)
bool scdQuickRestart = false;      // the current STOPPING is a quick restart, not detection
uint32_t scdRestartsTotal = 0;
int scdErrorCount = 0;
uint32_t scdGlitches = 0;        // failed reads since boot (Serial diagnostics)
uint8_t i2cLastResult = 0;       // last Wire.endTransmission() result (0 ok, 2 no ACK, 4 bus/driver error)
bool i2cScanDone = false;
bool scdDetectPending = false;   // wake_up sent, probe due SCD40_WAKE_WAIT_MS later
unsigned long scdWakeSentAt = 0;
// The next failed probe starts another detection on the following loop().
// After that extra try, misses wait SCD40_RETRY_MS.
bool scdRetryImmediately = true;

// I2C line levels (true = HIGH) measured by the last bus check, before and
// after the bus clear.
bool i2cSdaBefore = true, i2cSclBefore = true;
bool i2cSdaAfter = true, i2cSclAfter = true;

Screen currentScreen = SCREEN_HOME;
SensorId detailSensor = SENSOR_SOIL;

unsigned long lastUiRefresh = 0;
uint32_t uiLogPulseAt = 0;   // last SD write (the SD icon pulses)
unsigned long lastTapMs = 0;
bool touchWasDown = false;

// Last text drawn in each dynamic area; redraw only when it changes.
String detailValueDrawn;
String detailStatusDrawn;

const char* SENSOR_NAMES[SENSOR_COUNT] = {"Soil Moisture", "Temperature", "Humidity", "CO2"};
const char* SENSOR_TAGS[SENSOR_COUNT] = {"SOIL", "TEMP", "HUMID", "CO2"};
const char* SENSOR_UNITS[SENSOR_COUNT] = {"%", "℃", "%RH", "ppm"};
const char* SENSOR_NAMES_JA[SENSOR_COUNT] = {"土の水分", "空気の温度", "空気の湿度", "二酸化炭素"};
const char* SENSOR_TAGS_JA[SENSOR_COUNT] = {"土壌水分", "気温", "湿度", "CO2濃度"};
const char* SENSOR_UNITS_JA[SENSOR_COUNT] = {"%", "℃", "%", "ppm"};
#define SENSOR_NAME(i) TR(SENSOR_NAMES[i], SENSOR_NAMES_JA[i])
#define SENSOR_TAG(i)  TR(SENSOR_TAGS[i], SENSOR_TAGS_JA[i])
#define SENSOR_UNIT(i) TR(SENSOR_UNITS[i], SENSOR_UNITS_JA[i])
const uint16_t SENSOR_COLORS[SENSOR_COUNT] = {COL_SOIL, COL_TEMP, COL_HUM, COL_CO2};
const uint16_t GRAPH_COLORS[SENSOR_COUNT] = {COL_SOIL, COL_TEMP, COL_HUM, COL_CO2};

// RX8130CE on I2C 0x32. Until it answers and the seconds move, the digits
// come from the Spresense's own clock (rtcUsingBoard).
bool rtcPresent = false;
bool rtcClockOk = false;
bool rtcUsingBoard = true;
bool rtcTriedSet = false;
bool rtcAnnounced = false;
uint8_t rtcH = 0, rtcM = 0, rtcS = 0;
uint16_t rtcYear = 0;
uint8_t rtcMon = 0, rtcDay = 0;
uint8_t rtcPrevH = 0xFF, rtcPrevM = 0xFF, rtcPrevS = 0xFF;
uint8_t rtcStuck = 0;
uint8_t rtcVlfWaits = 0;
bool rtcStallAnnounced = false;
bool rtcStopCleared = false;
enum RtcBattery : uint8_t { BAT_UNKNOWN, BAT_OK, BAT_LOW };
RtcBattery rtcBattery = BAT_UNKNOWN;   // the CR2032 as the RX8130 sees it
bool rtcGuess = false;       // time came from the upload, no phone has confirmed it yet
bool rtcAgeChecked = false;
unsigned long rtcLastPoll = 0;
unsigned long rtcLastProbe = 0;
char clockDrawn[12] = "";

const float GRAPH_MIN_SPAN[SENSOR_COUNT] = {10.0f, 2.0f, 5.0f, 100.0f};
const float GRAPH_STEP[SENSOR_COUNT]     = {5.0f, 0.5f, 1.0f, 50.0f};
const float GRAPH_LIMIT_LO[SENSOR_COUNT] = {0.0f, -45.0f, 0.0f, 0.0f};
const float GRAPH_LIMIT_HI[SENSOR_COUNT] = {100.0f, 130.0f, 100.0f, 40000.0f};

// Every UI_REFRESH_MS one sample per sensor is recorded, starting
// RECORD_AFTER_MS after boot. Each stored point is the average of
// `samplesPerPoint` samples. When the buffer fills, neighbouring points are
// merged and samplesPerPoint doubles, so the graph covers the run.
#define HISTORY_CAP 240  // must be even
#define SCD40_FRESH_MS 12000UL  // two SCD40 periods + margin; older values are a gap
#define LOG_NAME "log.csv"
#define LOG_HEADER "ms,datetime,clock,soil_raw,soil_pct,temp_c,rh_pct,co2_ppm\r\n"

struct History {
  float avg[HISTORY_CAP];
  uint16_t count[HISTORY_CAP];  // 0 = gap
  float accSum;
  uint32_t accCount;
  bool hasMinMax;
  float minV;
  float maxV;
};

History history[SENSOR_COUNT];
uint16_t historyLen = 0;
bool recordStarted = false;
uint32_t samplesPerPoint = 1;
uint32_t accSamples = 0;
uint32_t historyVersion = 0;
bool graphHasRange = false;
float graphLo = 0.0f;
float graphHi = 0.0f;
uint32_t graphVersionDrawn = 0;

SDClass SD;
bool sdReady = false;
char logName[12] = LOG_NAME;  // log.csv, or log1.csv..log9.csv (see sdPrepare)

// Home screen layout (480x320): 2x2 sensor panels, a row of status chips,
// then the SOUND button. The header is tall enough for the 12 pt clock.
#define HOME_TOP    40
#define BTN_MARGIN   8
#define BTN_W ((SCREEN_W - 3 * BTN_MARGIN) / 2)
#define BTN_H 86
#define BTN_VGAP     6
#define STATUS_Y    (HOME_TOP + BTN_VGAP + 2 * (BTN_H + BTN_VGAP))
#define STATUS_H    48   // two lines: tag, then value (both size 2)
#define STATUS_COUNT 4
#define STATUS_GAP   8
#define STATUS_W    ((SCREEN_W - 2 * BTN_MARGIN - (STATUS_COUNT - 1) * STATUS_GAP) / STATUS_COUNT)
#define HOME_SOUND_Y (STATUS_Y + STATUS_H + 6)
#define HOME_SOUND_H (SCREEN_H - HOME_SOUND_Y - 4)

// Clock. FreeSansBold12pt7b digits are 17 px tall and sit 16 px above the
// cursor, so the baseline is CLOCK_BASE and the clear box stays inside the
// header rules (y = 0, 2 and HOME_TOP - 1).
#define CLOCK_BASE     31
#define CLOCK_CLEAR_X  (SCREEN_W - 122)
#define CLOCK_CLEAR_Y    6
#define CLOCK_CLEAR_W  116
#define CLOCK_CLEAR_H   28

// Detail screen layout
#define BACK_X 8
#define BACK_Y 4
#define BACK_W 88
#define BACK_H 32
#define DETAIL_VALUE_Y   44
#define DETAIL_VALUE_SIZE 6   // text size 6 is 48 px tall
#define DETAIL_VALUE_H   50
#define DETAIL_STATUS_Y  98
#define DETAIL_STATUS_H  26

// Graph frame. Y-axis labels sit left of PLOT_X, time labels below the frame.
#define PLOT_X       66   // room for size-2 axis numbers
#define PLOT_Y      130
#define PLOT_W      (SCREEN_W - PLOT_X - 8)
#define PLOT_H      162
#define PLOT_LEFT   (PLOT_X + 2)
#define PLOT_RIGHT  (PLOT_X + PLOT_W - 3)
#define PLOT_TOP    (PLOT_Y + 2)
#define PLOT_BOTTOM (PLOT_Y + PLOT_H - 3)
#define FOOTER_Y    (PLOT_Y + PLOT_H + 5)
#define PLOT_C0     (PLOT_X + 1)
#define PLOT_C1     (PLOT_X + PLOT_W - 2)
#define PLOT_R0     (PLOT_Y + 1)
#define PLOT_R1     (PLOT_Y + PLOT_H - 2)
#define PLOT_COLS   (PLOT_C1 - PLOT_C0 + 1)

// English / Japanese text and the smooth font.
#include "UiText.h"


#define COL_GRID   0x2AEA
#define COL_LABEL  0xC73A
#include "DesignBase.h"

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
String formatTenths(float v) {
  long t = lround(v * 10.0f);
  bool neg = t < 0;
  if (neg) t = -t;
  String s = neg ? "-" : "";
  s += String(t / 10);
  s += ".";
  s += String(t % 10);
  return s;
}

// Values stay on screen during a quick stop/start (SCD_STOPPING lasts 0.5 s).
bool scdAvailable() {
  return readings.scdHasData && (scdState == SCD_RUNNING || scdState == SCD_STOPPING);
}

void buttonRect(int i, int& x, int& y) {
  x = BTN_MARGIN + (i % 2) * (BTN_W + BTN_MARGIN);
  y = HOME_TOP + BTN_VGAP + (i / 2) * (BTN_H + BTN_VGAP);
}

// Draw text horizontally centered on cx. ASCII uses the built-in 6x8 font,
// Japanese uses JPFont.h (size 2/3/4 = 20/24/32 px tall).
void drawCentered(const String& s, int cx, int y, uint8_t size, uint16_t color) {
  uiText(s, cx, y, size, color, ALIGN_CENTER);
}

void drawHudRules() {}   // design A has no neon rules

// ---------------------------------------------------------------------------
// Value / status text for each sensor
// ---------------------------------------------------------------------------
String valueText(SensorId id) {
  switch (id) {
    case SENSOR_SOIL: return String(readings.soilPct, 1);
    case SENSOR_TEMP: return scdAvailable() ? formatTenths(readings.tempC) : "--";
    case SENSOR_HUM:  return scdAvailable() ? formatTenths(readings.humidity) : "--";
    case SENSOR_CO2:  return scdAvailable() ? String(readings.co2) : "--";
    default:          return "--";
  }
}

String statusText(SensorId id, uint16_t& color) {
  if (id != SENSOR_SOIL && !scdAvailable()) {
    color = COL_BAD;
    if (scdState == SCD_ABSENT) return TR("Sensor not found", "センサー未検出");
    color = COL_WARN;
    return TR("Waiting for data...", "データ待ち…");
  }
  switch (id) {
    case SENSOR_SOIL: {
      color = COL_CYAN;
      float volts = readings.soilRaw * SOIL_ADC_FULL_SCALE_V / 1023.0f;
      volts = volts * SOIL_VOLTAGE_GAIN + SOIL_VOLTAGE_OFFSET;
      if (uiLang == LANG_JA)
        return "推定 " + String(volts, 2) + " V  ADC " + String(readings.soilRaw) + "  相対値 %";
      return String(volts, 2) + " V est  ADC " + String(readings.soilRaw) + "  Relative %";
    }
    case SENSOR_TEMP: {
      float t = readings.tempC;
      if (t < 18.0f) { color = COL_WARN; return TR("Cold", "寒い"); }
      if (t > 28.0f) { color = COL_BAD;  return TR("Hot", "暑い"); }
      color = COL_OK; return TR("Comfortable", "快適");
    }
    case SENSOR_HUM: {
      float h = readings.humidity;
      if (h < 30.0f) { color = COL_WARN; return TR("Dry", "乾燥"); }
      if (h > 65.0f) { color = COL_WARN; return TR("Humid", "多湿"); }
      color = COL_OK; return TR("Comfortable", "快適");
    }
    case SENSOR_CO2: {
      uint16_t c = readings.co2;
      if (c < 800)  { color = COL_OK;   return TR("Good", "良好"); }
      if (c < 1200) { color = COL_WARN; return TR("Fair - ventilate soon", "やや高め・そろそろ換気"); }
      if (c < 2000) { color = COL_BAD;  return TR("Poor - ventilate", "高い・換気してください"); }
      color = COL_BAD; return TR("Bad - ventilate now", "非常に高い・すぐに換気");
    }
    default:
      color = COL_TEXT; return "";
  }
}

String formatValue(SensorId id, float v) {
  if (id == SENSOR_TEMP || id == SENSOR_HUM) return formatTenths(v);
  return String(lroundf(v));
}

bool scdFresh() {
  return scdAvailable() && (millis() - scdLastData <= SCD40_FRESH_MS);
}

bool currentSample(SensorId id, float& v) {
  switch (id) {
    case SENSOR_SOIL: v = readings.soilPct; return true;
    case SENSOR_TEMP: v = readings.tempC; return scdFresh();
    case SENSOR_HUM:  v = readings.humidity; return scdFresh();
    case SENSOR_CO2:  v = readings.co2; return scdFresh();
    default:          return false;
  }
}

void compactHistory() {
  for (int s = 0; s < SENSOR_COUNT; s++) {
    History& h = history[s];
    for (int k = 0; k < HISTORY_CAP / 2; k++) {
      int a = 2 * k;
      int b = 2 * k + 1;
      uint32_t c = (uint32_t)h.count[a] + h.count[b];
      h.avg[k] = c ? (h.avg[a] * h.count[a] + h.avg[b] * h.count[b]) / c : 0.0f;
      h.count[k] = c > 65535u ? 65535u : (uint16_t)c;
    }
  }
  historyLen = HISTORY_CAP / 2;
  samplesPerPoint *= 2;
  historyVersion++;
}

void recordSample() {
  for (int s = 0; s < SENSOR_COUNT; s++) {
    float v;
    if (!currentSample((SensorId)s, v)) continue;
    History& h = history[s];
    h.accSum += v;
    h.accCount++;
    if (!h.hasMinMax) {
      h.minV = v;
      h.maxV = v;
      h.hasMinMax = true;
    } else {
      if (v < h.minV) h.minV = v;
      if (v > h.maxV) h.maxV = v;
    }
  }
  accSamples++;
  if (accSamples < samplesPerPoint) return;

  if (historyLen == HISTORY_CAP) {
    compactHistory();
    if (accSamples < samplesPerPoint) return;
  }

  for (int s = 0; s < SENSOR_COUNT; s++) {
    History& h = history[s];
    h.avg[historyLen] = h.accCount ? h.accSum / h.accCount : 0.0f;
    h.count[historyLen] = h.accCount > 65535u ? 65535u : (uint16_t)h.accCount;
    h.accSum = 0.0f;
    h.accCount = 0;
  }
  historyLen++;
  accSamples = 0;
  historyVersion++;
}

bool graphRange(SensorId id, float& lo, float& hi) {
  const History& h = history[id];
  bool any = false;
  for (int i = 0; i < historyLen; i++) {
    if (h.count[i] == 0) continue;
    if (!any) {
      lo = hi = h.avg[i];
      any = true;
    } else {
      if (h.avg[i] < lo) lo = h.avg[i];
      if (h.avg[i] > hi) hi = h.avg[i];
    }
  }
  if (!any) return false;

  float minSpan = GRAPH_MIN_SPAN[id];
  float step = GRAPH_STEP[id];
  float limLo = GRAPH_LIMIT_LO[id];
  float limHi = GRAPH_LIMIT_HI[id];

  if (hi - lo < minSpan) {
    float mid = (lo + hi) / 2.0f;
    lo = mid - minSpan / 2.0f;
    hi = mid + minSpan / 2.0f;
  }
  float pad = (hi - lo) * 0.1f;
  lo -= pad;
  hi += pad;

  lo = floorf(lo / step) * step;
  float span = ceilf((hi - lo) / (2.0f * step)) * 2.0f * step;
  hi = lo + span;

  if (hi > limHi) {
    lo -= hi - limHi;
    hi = limHi;
  }
  if (lo < limLo) {
    hi += limLo - lo;
    lo = limLo;
    if (hi > limHi) hi = limHi;
  }
  if (!(hi > lo)) return false;
  return true;
}

int16_t graphRowFor(float v, float lo, float hi) {
  if (!(hi > lo)) return (PLOT_TOP + PLOT_BOTTOM) / 2;
  float t = (v - lo) / (hi - lo);
  int16_t y = PLOT_BOTTOM - (int16_t)lroundf(t * (PLOT_BOTTOM - PLOT_TOP));
  return constrain(y, PLOT_TOP, PLOT_BOTTOM);
}

int16_t gridRow(int k) {
  return PLOT_BOTTOM - (PLOT_BOTTOM - PLOT_TOP) * k / 4;
}

void drawYLabels(SensorId id, float lo, float hi) {
  tft.fillRect(0, PLOT_Y - 8, PLOT_X - 1, PLOT_H + 16, COL_BG);
  for (int k = 0; k <= 4; k += 2)
    uiText(formatValue(id, lo + (hi - lo) * k / 4.0f), PLOT_X - 6, gridRow(k) - 10, 2, COL_LABEL, ALIGN_RIGHT);
}

String formatDuration(uint32_t sec) {
  const char* uh = TR("h", "時間");
  const char* um = TR("m", "分");
  const char* us = TR("s", "秒");
  if (sec < 60) return String(sec) + us;
  if (sec < 3600) {
    String s = String(sec / 60) + um;
    if (sec % 60) s += String(sec % 60) + us;
    return s;
  }
  String s = String(sec / 3600) + uh;
  if ((sec % 3600) / 60) s += String((sec % 3600) / 60) + um;
  return s;
}

void drawGraphFooter(SensorId id) {
  tft.fillRect(0, FOOTER_Y - 1, SCREEN_W, SCREEN_H - FOOTER_Y + 1, COL_BG);
  if (historyLen > 0) {
    uint32_t sec = (uint32_t)historyLen * samplesPerPoint * (UI_REFRESH_MS / 1000);
    uiText("-" + formatDuration(sec), PLOT_X, FOOTER_Y, 2, COL_LABEL);
  }
  uiText(TR("now", "現在"), PLOT_X + PLOT_W, FOOTER_Y, 2, COL_LABEL, ALIGN_RIGHT);

  const History& h = history[id];
  if (h.hasMinMax) {
    String mm = String(TR("min ", "最小 ")) + formatValue(id, h.minV) +
                TR("  max ", "  最大 ") + formatValue(id, h.maxV);
    drawCentered(mm, PLOT_X + PLOT_W / 2, FOOTER_Y, 2, COL_LABEL);
  }
}

// The plot is drawn off-screen in strips of 48 rows, so it never flickers: a glass
// panel, a soft line with a light area under it, and a dot on the newest value.
static float graphY[PLOT_W + 1];                  // line height per column, < 0 = no data
void drawGraph(bool force) {
  if (!force && historyVersion == graphVersionDrawn) return;
  graphVersionDrawn = historyVersion;

  const SensorId id = detailSensor;
  const uint16_t color = GRAPH_COLORS[id];
  float lo = 0.0f, hi = 0.0f;
  const bool has = graphRange(id, lo, hi);
  if (force || has != graphHasRange || (has && (lo != graphLo || hi != graphHi))) {
    tft.fillRect(0, PLOT_Y - 10, PLOT_X - 1, PLOT_H + 18, COL_BG);
    if (has) drawYLabels(id, lo, hi);
  }
  graphHasRange = has;
  graphLo = lo;
  graphHi = hi;

  for (int c = 0; c <= PLOT_W; c++) graphY[c] = -1;
  float dotX = -1, dotY = 0;
  if (has) {
    const History& h = history[id];
    const int n = historyLen;
    const float left = 6, right = PLOT_W - 9;
    float px = 0, py = 0;
    bool prevOk = false;
    for (int i = 0; i < n; i++) {
      if (h.count[i] == 0) { prevOk = false; continue; }
      const float x = n == 1 ? right : left + i * (right - left) / (n - 1);
      const float t = constrain((h.avg[i] - lo) / (hi - lo), 0.0f, 1.0f);
      const float y = PLOT_BOTTOM - PLOT_Y - t * (PLOT_BOTTOM - PLOT_TOP);
      if (prevOk) {
        for (int c = (int)ceilf(px - 0.5f); c + 0.5f <= x; c++) graphY[c] = py + (y - py) * (c + 0.5f - px) / (x - px);
      } else graphY[(int)x] = y;
      px = x; py = y; prevOk = true;
      if (i == n - 1) { dotX = x; dotY = y; }
    }
  }

  const char* msg = nullptr;
  if (!has) {
    msg = TR("No data recorded yet", "記録データなし");
    if (historyLen == 0) msg = millis() < RECORD_AFTER_MS ? TR("Warming up...", "ウォームアップ中…") : TR("Collecting data...", "データ収集中…");
  }
  for (int y0 = 0; y0 < PLOT_H; y0 += 48) {
    const int rows = PLOT_H - y0 < 48 ? PLOT_H - y0 : 48;
    canvasClear(PLOT_W, rows, COL_BG);
    SmoothCanvas& g = uiCanvas;
    g.oy = y0;
    g.fillRect(0, y0, PLOT_W, rows, COL_BG);
    g.roundRect(0, 0, PLOT_W, PLOT_H, 12, COL_CARD);
    for (int k = 1; k <= 3; k++) g.fillRect(6, gridRow(k) - PLOT_Y, PLOT_W - 12, 1, COL_GRID);
    const uint8_t ci = g.index(color);
    for (int c = 1; c < PLOT_W - 1; c++) {
      const float y = graphY[c];
      if (y < 0) continue;
      const float a = graphY[c - 1] >= 0 ? graphY[c - 1] : y, b = graphY[c + 1] >= 0 ? graphY[c + 1] : y;
      const float slope = (b - a) / 2, squeeze = 1 / sqrtf(1 + slope * slope);      // same thickness on steep parts
      const float reach = 2.0f / squeeze;
      for (int r = (int)(y - reach); r <= PLOT_H - 6; r++) {
        if (r < y0) { r = y0 - 1; continue; }
        if (r >= y0 + rows) break;
        const float d = r + 0.5f - y;
        const uint8_t line = SmoothCanvas::level(1.8f - fabsf(d) * squeeze);
        g.dot(c, r, ci, line ? line : d > 0 ? 1 : 0);
      }
    }
    if (dotX >= 0) { g.disc(dotX, dotY, 5, color); g.disc(dotX, dotY, 2.6f, COL_TEXT); }
    g.outline(0, 0, PLOT_W, PLOT_H, 12, COL_EDGE, COL_SHINE);
    if (msg) uiDrawGlyphs(g, (PLOT_W - uiTextWidth(msg, 2)) / 2, PLOT_H / 2 - 10, msg, JP20, COL_LABEL);
    g.oy = 0;
    canvasPush(PLOT_X, PLOT_Y + y0, PLOT_W, rows);
  }
  drawGraphFooter(id);
}

// True if `name` is missing, empty, or starts with LOG_HEADER, so new rows
// match the columns already in it.
bool logFileUsable(const char* name) {
  if (!SD.exists(name)) return true;
  File f = SD.open(name);
  if (!f) return false;
  bool ok = f.size() == 0;
  if (!ok) {
    const int n = sizeof(LOG_HEADER) - 1;
    char buf[sizeof(LOG_HEADER)];
    ok = f.read(buf, n) == n && memcmp(buf, LOG_HEADER, n) == 0;
  }
  f.close();
  return ok;
}

// SD.begin() gives up after about 2 s when no card is mounted. SD.open() does
// not: it waits forever. Only open after begin() has succeeded.
// A log.csv from an older sketch (no datetime column) is left untouched, and
// logging moves to the first of log1.csv..log9.csv that is free or matches.
// Why the last sdPrepare() failed ("" when it worked). Shown on Serial and on
// the boot screen, so "no card" is only reported when the card really did
// not mount.
#define SD_MOUNT_TRIES 3
const char* sdError = "";

bool sdPrepare() {
  // The card can still be mounting right after power-up or a reset, so try
  // a few times. Each failed begin() takes about 2 s, so this only slows the
  // boot when the card is actually missing.
  bool mounted = false;
  for (int attempt = 1; attempt <= SD_MOUNT_TRIES && !mounted; attempt++) {
    mounted = SD.begin();
    if (!mounted) {
      Serial.print("SD: mount attempt ");
      Serial.print(attempt);
      Serial.print(" of ");
      Serial.print(SD_MOUNT_TRIES);
      Serial.println(" failed");
    }
  }
  if (!mounted) {
    sdError = "card not mounted";
    return false;
  }
#if HAS_SOUND
  strcpy(logName, "sounds5.csv");
  sdError = "";
  return true;
#endif
  bool found = false;
  for (int i = 0; i < 10 && !found; i++) {
    if (i == 0) {
      strcpy(logName, LOG_NAME);
    } else {
      snprintf(logName, sizeof(logName), "log%d.csv", i);
    }
    found = logFileUsable(logName);
  }
  if (!found) {
    sdError = "log.csv-log9.csv all old format";
    return false;
  }
  File f = SD.open(logName, FILE_WRITE);
  if (!f) {
    sdError = "cannot open log file";
    return false;
  }
  bool ok = true;
  if (f.size() == 0) {
    const char hdr[] = LOG_HEADER;
    ok = f.write((const uint8_t*)hdr, sizeof(hdr) - 1) == sizeof(hdr) - 1;
  }
  f.close();
  sdError = ok ? "" : "cannot write log header";
  return ok;
}

// "YYYY-MM-DD HH:MM:SS" from the clock shown in the corner, or "" if no clock.
void formatDateTime(char* out) {
  if (!rtcClockOk) {
    out[0] = '\0';
    return;
  }
  snprintf(out, 20, "%04u-%02u-%02u %02u:%02u:%02u", rtcYear, rtcMon, rtcDay,
           rtcH, rtcM, rtcS);
}

void logSample() {
  if (!sdReady) return;
  if (!SD.begin()) {
    sdReady = false;
    Serial.println("SD: card not mounted, logging stopped (menu keeps running)");
    return;
  }
  File f = SD.open(logName, FILE_WRITE);
  if (!f) {
    sdReady = false;
    Serial.print("SD: could not open ");
    Serial.print(logName);
    Serial.println(", logging stopped");
    return;
  }
  char stamp[20];
  formatDateTime(stamp);
  String line = String((unsigned long)millis());
  line += ",";
  line += stamp;
  line += ",";
  if (rtcClockOk) line += rtcUsingBoard ? "board" : "rx8130";
  line += ",";
  line += String(readings.soilRaw);
  line += ",";
  line += String(readings.soilPct);
  line += ",";
  if (scdFresh()) {
    line += formatTenths(readings.tempC);
    line += ",";
    line += formatTenths(readings.humidity);
    line += ",";
    line += String(readings.co2);
  } else {
    line += ",";
    line += ",";
  }
  line += "\r\n";
  bool ok = f.print(line) == line.length();
  f.close();
  if (ok) uiLogPulseAt = millis();   // the SD icon pulses
  if (!ok) {
    sdReady = false;
    Serial.println("SD: write failed, logging stopped (menu keeps running)");
  }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
void formatClock(char* out) {
  if (!rtcClockOk) {
    memcpy(out, "--:--:--", 9);
    return;
  }
  out[0] = (char)('0' + rtcH / 10);
  out[1] = (char)('0' + rtcH % 10);
  out[2] = ':';
  out[3] = (char)('0' + rtcM / 10);
  out[4] = (char)('0' + rtcM % 10);
  out[5] = ':';
  out[6] = (char)('0' + rtcS / 10);
  out[7] = (char)('0' + rtcS % 10);
  out[8] = '\0';
}

// Top-right time and date (DesignA.h draws it, HH:MM).
void drawClock(bool force) { drawTopTime(force); }

void drawBootScreen() {
  tft.beginPage(); do {
    tft.fillScreen(COL_BG);
    if (tft.composing()) {
      tft.page.roundRect(10, 30, SCREEN_W - 20, 150, 20, COL_CARD);
      tft.page.outline(10, 30, SCREEN_W - 20, 150, 20, COL_EDGE, COL_SHINE);
      const char* name = HAS_SOUND ? TR("Insect monitor", "虫の音モニター") : TR("Plant monitor", "植物モニター");   // JP48
      uiDrawGlyphs(tft.page, (SCREEN_W - uiFontTextWidth(name, JP48)) / 2, 42, name, JP48, HAS_SOUND ? COL_CYAN : COL_LIME);     // JP48
    }
    drawCentered(TR("Starting...", "起動中…"), SCREEN_W / 2, 104, 3, COL_TEXT);
    drawCentered(TR("Display OK if you can read this", "この文字が見えれば表示は正常です"), SCREEN_W / 2, 142, 2, COL_LABEL);
  } while (tft.nextPage());
}

void drawBootStatus(const String& line, int row) {
  uiTextFit(line, 18, 194 + row * 30, 2, COL_TEXT, ALIGN_LEFT, SCREEN_W - 36);
}

// sdError in the current language (Serial keeps the English text).
const char* sdErrorShown() {
  if (uiLang != LANG_JA) return sdError;
  if (strcmp(sdError, "card not mounted") == 0) return "カードが認識されません";
  if (strcmp(sdError, "log.csv-log9.csv all old format") == 0) return "log.csv〜log9.csv がすべて旧形式";
  if (strcmp(sdError, "cannot open log file") == 0) return "ログファイルを開けません";
  if (strcmp(sdError, "cannot write log header") == 0) return "ヘッダーを書き込めません";
  return sdError;
}

void drawSoundHome();
void drawSensorHome();
void sensorHomeNewValues();

// Home screen (design A, see DesignA.h).
void drawHome() {
#if HAS_SOUND
  drawSoundHome();
#else
  drawSensorHome();
#endif
}

uint8_t phoneLinkState();   // 0 = Bluetooth failed, 1 = waiting, 2 = phone linked

// Detail screen: big value + unit on the left, the status word on the right
// (one off-screen row, so it never flickers), then a line of detail below.
void drawDetailValue(bool force) {
  String v = valueText(detailSensor);
  uint16_t color;
  String s = statusText(detailSensor, color);
  String key = v + "/" + s + "/" + String(color);
  if (force || key != detailValueDrawn) {
    detailValueDrawn = key;
    canvasClear(SCREEN_W - 16, 48, COL_BG);
    int w = canvasNumber(v.c_str(), 6, 40, COL_TEXT);
    if (v != "--") canvasText(SENSOR_UNIT(detailSensor), 6 + w + 8, 16, 24, SENSOR_COLORS[detailSensor]);
    if (detailSensor != SENSOR_SOIL) {
      int px = 24; if (canvasTextWidth(s.c_str(), px) > 250) px = 20;
      canvasText(s.c_str(), SCREEN_W - 20 - canvasTextWidth(s.c_str(), px), (48 - px) / 2, px, color);
    }
    canvasPush(8, DETAIL_VALUE_Y, SCREEN_W - 16, 48);
  }
  if (detailSensor == SENSOR_SOIL && (force || s != detailStatusDrawn)) {   // soil: volts / ADC line
    detailStatusDrawn = s;
    tft.fillRect(0, DETAIL_STATUS_Y, SCREEN_W, DETAIL_STATUS_H, COL_BG);
    uiTextFit(s, 14, DETAIL_STATUS_Y + 3, 2, COL_LABEL, ALIGN_LEFT, SCREEN_W - 28);
  }
}

void drawDetail() {
  tft.beginPage(); do {
  tft.fillScreen(COL_BG);
  uint16_t accent = SENSOR_COLORS[detailSensor];
  drawBackPill(COL_CARD);
  int titleLeft = BACK_X + BACK_W + 6;
  int titleRight = TB_ICON_X + 3 * 22 - 6;
  uiTextFit(SENSOR_TAG(detailSensor), (titleLeft + titleRight) / 2, 8, 3, accent, ALIGN_CENTER, titleRight - titleLeft);
  drawDetailValue(true);
  drawGraph(true);
  drawClock(true);
  } while (tft.nextPage());
}

void showHome() {
  currentScreen = SCREEN_HOME;
  drawHome();
}

void showDetail(SensorId id) {
  currentScreen = SCREEN_DETAIL;
  detailSensor = id;
  drawDetail();
}

void refreshScreenValues() {
  if (currentScreen == SCREEN_HOME) {
#if HAS_SENSORS
    sensorHomeNewValues();   // values glide to the new reading (DesignA.h)
#endif
  } else if (currentScreen == SCREEN_DETAIL) {
    drawDetailValue(false);
    drawGraph(false);
  }
}

#if HAS_SOUND
#include "SoundMonitor.h"
#else
static void serviceSound() {}           // sensor board: no microphones
static const bool soundRunning = false;
#endif
#include "BluetoothMonitor.h"

#include "DesignA.h"

uint8_t phoneLinkState() {
  if (!telemetryReady || telemetryBle == nullptr) return 0;
  return telemetryLinked() ? 2 : 1;
}

// ---------------------------------------------------------------------------
// Touch
// ---------------------------------------------------------------------------
int touchRawX = 0, touchRawY = 0;

bool readTouch(int& x, int& y) {
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  touchRawX = p.x;
  touchRawY = p.y;
  // A real touch is 0..4095 (12-bit). Values like 8191 mean the touch chip didn't
  // answer (noise on the long ribbon / at power-up): ignore, it's not a tap.
  if (p.x <= 0 || p.y <= 0 || p.x >= 4095 || p.y >= 4095) return false;
  int rx = TOUCH_SWAP_XY ? p.y : p.x;
  int ry = TOUCH_SWAP_XY ? p.x : p.y;
  x = TOUCH_FLIP_X ? map(rx, TOUCH_X_MIN, TOUCH_X_MAX, SCREEN_W - 1, 0)
                   : map(rx, TOUCH_X_MIN, TOUCH_X_MAX, 0, SCREEN_W - 1);
  y = TOUCH_FLIP_Y ? map(ry, TOUCH_Y_MIN, TOUCH_Y_MAX, SCREEN_H - 1, 0)
                   : map(ry, TOUCH_Y_MIN, TOUCH_Y_MAX, 0, SCREEN_H - 1);
  x = constrain(x, 0, SCREEN_W - 1);
  y = constrain(y, 0, SCREEN_H - 1);
  return true;
}

void handleTap(int x, int y) {
  Serial.print("Tap at x=");
  Serial.print(x);
  Serial.print(" y=");
  Serial.print(y);
  Serial.print("  (raw ");
  Serial.print(touchRawX);
  Serial.print(", ");
  Serial.print(touchRawY);
  Serial.println(")");

  // Language pill (home screen top bar).
  if (currentScreen == SCREEN_HOME && langHit(x, y)) {
    uiLang = uiLang == LANG_JA ? LANG_EN : LANG_JA;
    Serial.println(uiLang == LANG_JA ? "Language: Japanese" : "Language: English");
    showHome();
    return;
  }
  // Bluetooth icon: let go of the phone (or tablet) that holds this board.
  if (currentScreen == SCREEN_HOME && y < HOME_TOP && x >= TB_ICON_X + 40 && x < TB_ICON_X + 68) {
    bluetoothRelease();
    updateTopBar();
    return;
  }
  // BACK on the detail / SOUND screens: the pill lights up first.
  const bool backHit = x < BACK_X + BACK_W + 20 && y < BACK_Y + BACK_H + 16;
#if HAS_SOUND
  if (currentScreen == SCREEN_HOME) {
    if (recordButtonHit(x, y)) { recordButtonPressed(); showSound(); }
    return;
  }
  if (currentScreen == SCREEN_SOUND) {
    if (backHit) {
      drawBackPill(COL_PRESS);
      leaveSound();
      showHome();
      return;
    }
    soundTap(x, y);
    return;
  }
#else
  if (currentScreen == SCREEN_HOME) {
    int i;
    if (sensorCardHit(x, y, i)) {
      Serial.print("Open: ");
      Serial.println(SENSOR_NAMES[i]);
      sensorCardPressed(i);   // instant outline, then the detail page
      showDetail((SensorId)i);
    }
    return;
  }
  if (backHit) {
    Serial.println("Back to home");
    drawBackPill(COL_PRESS);
    showHome();
  }
#endif
}

// A finger held 1.5 s on the home title opens the screen-speed self-test.
uint32_t touchDownAt = 0;
int touchDownX = 0, touchDownY = 0;
bool touchHoldDone = false;
void updateTouch() {
  int x, y;
  bool down = readTouch(x, y);
  // Act only on a new press (edge), and not more often than the debounce time.
  if (down && !touchWasDown && millis() - lastTapMs > TOUCH_DEBOUNCE_MS) {
    lastTapMs = millis();
    touchDownAt = millis(); touchDownX = x; touchDownY = y; touchHoldDone = false;
    handleTap(x, y);
  }
  if (down && touchWasDown && !touchHoldDone && currentScreen == SCREEN_HOME &&
      touchDownX < TB_LANG_X - 8 && touchDownY < HOME_TOP && millis() - touchDownAt >= 1500) {
    touchHoldDone = true;
    runSpeedTest();
    down = false;
  }
  touchWasDown = down;
}

void updateScd40();
// Keeps the board's work going while a blocking screen (speed test) waits.
void serviceBackground() {
  serviceSound();
  serviceBluetooth();
#if HAS_SENSORS
  updateScd40();
#endif
}

// ---------------------------------------------------------------------------
// Soil moisture
// ---------------------------------------------------------------------------
// A0 is read every 25 ms into a ring of the last 2 s. Each SCD40 measurement
// disturbs A0 for about 0.8 s, so up to 32 of the 80 reads can be wrong, all to one
// side. The value is the mean of the 12 reads in the middle of the sorted ring, which
// are always good ones. A real change therefore shows after about 1 s, not 5.
static uint8_t soilNext = 0;
static float soilMean() {
  static int16_t v[SOIL_MAX_SAMPLES];
  const int n = soilSampleCount;
  for (int i = 0; i < n; i++) {
    int j = i - 1;
    while (j >= 0 && v[j] > soilSamples[i]) { v[j + 1] = v[j]; j--; }
    v[j + 1] = (int16_t)soilSamples[i];
  }
  const int half = n >= SOIL_MAX_SAMPLES ? 6 : 0;
  int lo = n / 2 - half, hi = n / 2 + (half ? half : 1);
  long sum = 0;
  for (int i = lo; i < hi; i++) sum += v[i];
  return (float)sum / (hi - lo);
}
static void soilAdd(int raw) {
  soilSamples[soilNext] = raw;
  soilNext = (soilNext + 1) % SOIL_MAX_SAMPLES;
  if (soilSampleCount < SOIL_MAX_SAMPLES) soilSampleCount++;
}
// Sets the shown value. One ADC step is 0.58 %, so smaller changes are noise and wait
// for the 5 s tick (exact).
static void soilUpdate(bool exact) {
  const float raw = soilMean();
  const float pct = constrain(100.0f * (SOIL_RAW_DRY - raw) / (SOIL_RAW_DRY - SOIL_RAW_WATER), 0.0f, 100.0f);
  if (!exact && fabsf(pct - readings.soilPct) < 0.7f) return;
  readings.soilRaw = (int)lroundf(raw);
  readings.soilPct = pct;
}
void sampleSoil() {
  const unsigned long now = millis();
  if (soilSampleCount > 0 && now - soilLastSample < SOIL_SAMPLE_MS) return;
  // keep the 25 ms pace even when drawing made this call late
  soilLastSample = soilSampleCount && now - soilLastSample < 500 ? soilLastSample + SOIL_SAMPLE_MS : now;
  soilAdd(analogRead(SOIL_PIN));
  soilUpdate(false);
}

// Exact value for the graph and the log. Returns how many reads were used.
int readSoil() {
  if (soilSampleCount == 0) soilAdd(analogRead(SOIL_PIN));
  soilUpdate(true);
  return soilSampleCount;
}

// ---------------------------------------------------------------------------
// I2C bus clear
// ---------------------------------------------------------------------------
// Uploading or pressing reset restarts the Spresense but not the SCD40. If the
// restart lands in the middle of a transfer, the sensor can keep holding SDA
// low, waiting for clock pulses that never come, and every transfer fails ("no
// ACK") until the sensor loses power. A bus clear frees it without unplugging:
// drive the pins as GPIOs and send up to 9 clock pulses. SDA follows SCL half
// a cycle later, so each pulse ends in a STOP as soon as the sensor lets go of
// SDA (same recovery as the Linux kernel's i2c_generic_scl_recovery).
// Lines are only ever pulled low or released (open drain), never driven high.
// This only frees a bus frozen by an upload or reset. The RX8130CE shares
// these wires with the SCD40. Each pulse ends in a STOP, so the clock is
// left idle along with the sensor.

void i2cRelease(uint8_t pin) { pinMode(pin, INPUT_PULLUP); }
void i2cPullLow(uint8_t pin) { digitalWrite(pin, LOW); }

// Releases SCL and waits up to ~1 ms in case a device stretches the clock.
bool i2cSclHigh() {
  i2cRelease(PIN_WIRE_SCL);
  for (int i = 0; i < 100; i++) {
    if (digitalRead(PIN_WIRE_SCL) == HIGH) return true;
    delayMicroseconds(10);
  }
  return false;
}

void i2cBusClear() {
  // Wire must let go of D14/D15 first; Wire.begin() below switches them back
  // to the I2C controller with its standard pin settings.
  Wire.end();
  i2cRelease(PIN_WIRE_SCL);
  i2cRelease(PIN_WIRE_SDA);
  delayMicroseconds(10);
  i2cSdaBefore = digitalRead(PIN_WIRE_SDA) == HIGH;
  i2cSclBefore = digitalRead(PIN_WIRE_SCL) == HIGH;

  if (i2cSclBefore) {
    for (int i = 0; i < 9; i++) {
      i2cPullLow(PIN_WIRE_SCL);
      delayMicroseconds(5);
      i2cPullLow(PIN_WIRE_SDA);
      delayMicroseconds(5);
      bool sclUp = i2cSclHigh();
      delayMicroseconds(5);
      i2cRelease(PIN_WIRE_SDA);  // SDA rising while SCL is high = STOP
      delayMicroseconds(5);
      if (!sclUp || digitalRead(PIN_WIRE_SDA) == HIGH) break;
    }
  }
  i2cSdaAfter = digitalRead(PIN_WIRE_SDA) == HIGH;
  i2cSclAfter = digitalRead(PIN_WIRE_SCL) == HIGH;

  pinMode(PIN_WIRE_SDA, INPUT);
  pinMode(PIN_WIRE_SCL, INPUT);
  Wire.begin();
  Wire.setClock(100000);
}

// ---------------------------------------------------------------------------
// SCD40 (raw I2C commands, non-blocking state machine)
// ---------------------------------------------------------------------------
uint8_t sensirionCrc8(const uint8_t* data, int len) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) {
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
  }
  return crc;
}

bool scdSendCommand(uint16_t cmd) {
  Wire.beginTransmission(SCD40_ADDR);
  Wire.write((uint8_t)(cmd >> 8));
  Wire.write((uint8_t)(cmd & 0xFF));
  i2cLastResult = Wire.endTransmission();
  return i2cLastResult == 0;
}

// Diagnostics: list every address that answers (same 1-byte probe as below).
// 0x32 = RX8130 clock, 0x62 = SCD40.
void i2cScan() {
  Serial.print("I2C scan:");
  int found = 0;
  for (uint8_t a = 0x08; a < 0x78; a++) {
    Wire.beginTransmission(a);
    Wire.write((uint8_t)0x00);
    uint8_t r = Wire.endTransmission();
    if (r == 0) {
      found++;
      Serial.print(" 0x");
      if (a < 16) Serial.print('0');
      Serial.print(a, HEX);
      if (a == SCD40_ADDR) Serial.print("(SCD40)");
      else if (a == RX8130_ADDR) Serial.print("(RX8130 clock)");
    } else if (r != 2 && found == 0 && a == 0x08) {
      Serial.print(" [bus/driver error ");
      Serial.print(r);
      Serial.print(" - the I2C controller itself is not working]");
    }
  }
  if (!found) Serial.print(" nothing answered");
  Serial.println();
}

// Send a command, then read `words` 16-bit words (each followed by a CRC byte).
bool scdReadWords(uint16_t cmd, uint16_t* out, int words) {
  if (!scdSendCommand(cmd)) return false;
  delay(1);  // SCD40 needs 1 ms execution time for these commands
  int len = words * 3;
  uint8_t buf[9];
  if (Wire.requestFrom((uint8_t)SCD40_ADDR, (uint8_t)len) != len) {
    while (Wire.available()) Wire.read();
    return false;
  }
  for (int i = 0; i < len; i++) buf[i] = Wire.read();
  for (int w = 0; w < words; w++) {
    uint8_t* p = &buf[w * 3];
    if (sensirionCrc8(p, 2) != p[2]) {
      Serial.println("SCD40: CRC error");
      return false;
    }
    out[w] = ((uint16_t)p[0] << 8) | p[1];
  }
  return true;
}

void scdSetState(Scd40State s) {
  scdState = s;
  scdStateSince = millis();
}

// Starts another detection on the next loop(), then every SCD40_RETRY_MS if
// that attempt still finds nothing.
void scdMarkLost(const char* reason) {
  Serial.print("SCD40: lost (");
  Serial.print(reason);
  Serial.println("), retrying now, then every 10 s");
  readings.scdHasData = false;
  scdErrorCount = 0;
  scdLastProbe = 0;
  scdRetryImmediately = true;
  scdSetState(SCD_ABSENT);
}

// The Spresense I2C driver can't send an address-only frame: a zero-length
// write still clocks out whatever byte is left at the start of Wire's buffer.
// So probe with an explicit 0x00 byte, then with get_data_ready_status, which
// the SCD40 accepts both idle and while measuring. wake_up (sent just before
// this) covers a sensor that was asleep.
bool scdProbe() {
  Wire.beginTransmission(SCD40_ADDR);
  Wire.write((uint8_t)0x00);
  i2cLastResult = Wire.endTransmission();
  if (i2cLastResult == 0) return true;
  uint16_t ready;
  return scdReadWords(SCD40_CMD_DATA_READY, &ready, 1);
}

const char* i2cLevel(bool high) { return high ? "HIGH" : "LOW"; }

// Step 1 of detection: clear the bus and wake the sensor in case it was put
// to sleep. A sleeping SCD40 wakes up but never ACKs wake_up, and an awake one
// ignores it, so the result is not checked.
void scdStartDetect() {
  i2cBusClear();
  Serial.print("SCD40: I2C lines SDA(D14)=");
  Serial.print(i2cLevel(i2cSdaBefore));
  Serial.print(" SCL(D15)=");
  Serial.print(i2cLevel(i2cSclBefore));
  if (!i2cSdaBefore && i2cSdaAfter && i2cSclAfter) {
    Serial.print(" -> SDA was stuck LOW, bus cleared");
  }
  Serial.println();
  scdSendCommand(SCD40_CMD_WAKE_UP);
  scdWakeSentAt = millis();
  scdDetectPending = true;
}

// Step 2, at least SCD40_WAKE_WAIT_MS after step 1. Returns true if found.
bool scdFinishDetect() {
  scdDetectPending = false;
  Serial.print("SCD40: probing 0x62... ");
  if (!scdProbe()) {
    if (scdRetryImmediately) {
      scdRetryImmediately = false;
      scdLastProbe = 0;  // next loop() probes again immediately
    } else {
      scdLastProbe = millis();
    }
    Serial.print("(I2C result ");
    Serial.print(i2cLastResult);
    Serial.print(i2cLastResult == 2 ? " = no device answered) " : " = bus/driver error, not a wiring NACK) ");
    if (!i2cScanDone || i2cLastResult != 2) { Serial.println(); i2cScan(); i2cScanDone = true; Serial.print("SCD40: "); }
    if (!i2cSclAfter) {
      Serial.println("no ACK: SCL (D15) is held LOW. Check the SCL wire for a "
                     "short to GND and that the sensor has power.");
    } else if (!i2cSdaAfter) {
      Serial.println("no ACK: SDA (D14) is still held LOW. Unplug the USB cable "
                     "for 10 s to power-cycle the sensor, then check the SDA wire.");
    } else {
      Serial.println("no ACK: lines are idle HIGH but nothing answers. Unplug the USB "
                     "cable for 10 s to restart the sensor. If that doesn't help, check "
                     "sensor power (VDD, GND) and that SDA->D14, SCL->D15 (not swapped "
                     "or loose).");
    }
    return false;
  }
  scdLastProbe = millis();
  scdRetryImmediately = true;
  Serial.println("found, sending stop_periodic_measurement");
  if (!i2cScanDone) { i2cScan(); i2cScanDone = true; }
  scdSendCommand(SCD40_CMD_STOP_PERIODIC);
  scdSetState(SCD_STOPPING);
  return true;
}

// True once a detection attempt has finished (including the one immediate
// retry), so the boot line is not drawn mid-probe.
bool scdDetectSettled() {
  if (scdDetectPending) return false;
  if (scdState != SCD_ABSENT) return true;
  return scdLastProbe != 0;
}

// A failed read no longer drops the sensor. The last values stay on screen and
// the read is retried in 200 ms; the sensor keeps measuring the whole time, so
// nothing restarts and no "--" appears. Only if no data arrives for 60 s is the
// sensor treated as lost, and then detection (bus clear + restart) runs as before.
void scdReadFailed(const char* what) {
  scdErrorCount++;
  scdGlitches++;
  Serial.print("SCD40: ");
  Serial.print(what);
  Serial.print(" read failed (");
  Serial.print(scdErrorCount);
  Serial.print(" in a row, ");
  Serial.print(scdGlitches);
  Serial.println(" since boot)");
  scdLastPoll = millis() - SCD40_POLL_MS + SCD40_RETRY_FAST_MS;   // retry soon
}

void updateScd40() {
  unsigned long now = millis();

  switch (scdState) {
    case SCD_ABSENT:
      if (scdDetectPending) {
        if (now - scdWakeSentAt >= SCD40_WAKE_WAIT_MS) scdFinishDetect();
        return;
      }
      // Don't block: skip the probe until the sensor will answer, and let
      // loop() keep servicing the screen and touch.
      if (scdLastProbe == 0 && now < SCD40_POWERUP_MS) return;
      if (scdLastProbe != 0 && now - scdLastProbe < SCD40_RETRY_MS) return;
      scdStartDetect();
      return;

    case SCD_STOPPING:
      if (now - scdStateSince < SCD40_STOP_WAIT_MS) return;
      if (!scdSendCommand(SCD40_CMD_START_PERIODIC)) {
        if (scdQuickRestart) {          // keep the values; the next idle check retries
          Serial.println("SCD40: start command failed, will retry");
          scdQuickRestart = false;
          scdAnswering = false;
          scdRunSince = now;
          scdSetState(SCD_RUNNING);
          return;
        }
        scdMarkLost("start command failed");
        return;
      }
      scdQuickRestart = false;
      Serial.println("SCD40: periodic measurement started (first value in ~5 s)");
      scdErrorCount = 0;
      scdLastPoll = now;
      scdRunSince = now;              // scdLastData is NOT touched: old values stay "old"
      scdSetState(SCD_RUNNING);
      return;

    case SCD_RUNNING: {
      // Time since the last measurement, or since measuring (re)started.
      unsigned long since = now - (scdLastData > scdRunSince ? scdLastData : scdRunSince);
      if (readings.scdHasData && now - scdLastData > SCD40_STALE_MS) {
        scdMarkLost("no data for 60 s");
        return;
      }
      // Sensor answers but no new measurement: it most likely restarted after a
      // supply dip and is sitting idle. Stop + start measuring again right away.
      // (If reads are failing instead, it's a bus glitch: just keep retrying.)
      if (since > SCD40_IDLE_RESTART_MS && scdAnswering) {
        if (++scdQuickRestarts > SCD40_MAX_RESTARTS) {
          scdQuickRestarts = 0;
          scdMarkLost("no data after 3 quick restarts");
          return;
        }
        scdRestartsTotal++;
        Serial.print("SCD40: no new measurement for 12 s (sensor probably restarted after a power dip); ");
        Serial.print("restarting measurement (");
        Serial.print(scdRestartsTotal);
        Serial.println(" since boot)");
        if (!scdSendCommand(SCD40_CMD_STOP_PERIODIC)) {   // bus glitch right now: try later
          scdAnswering = false;
          scdRunSince = now;
          return;
        }
        scdQuickRestart = true;
        scdSetState(SCD_STOPPING);
        return;
      }
      // Fewer questions on the I2C bus than one a second, and new values arrive sooner.
      if (scdErrorCount == 0 && scdAnswering && since < SCD40_QUIET_MS) return;
      if (now - scdLastPoll < (scdErrorCount == 0 && since < 8000UL ? SCD40_DUE_POLL_MS : SCD40_POLL_MS)) return;
      scdLastPoll = now;

      uint16_t ready;
      if (!scdReadWords(SCD40_CMD_DATA_READY, &ready, 1)) {
        scdAnswering = false;
        scdReadFailed("data-ready");
        return;
      }
      scdAnswering = true;
      if ((ready & 0x07FF) == 0) return;  // no new measurement yet

      uint16_t w[3];
      if (!scdReadWords(SCD40_CMD_READ_MEAS, w, 3)) {
        scdReadFailed("measurement");
        return;
      }
      if (scdErrorCount) {
        Serial.print("SCD40: recovered after ");
        Serial.print(scdErrorCount);
        Serial.println(" failed read(s)");
      }
      scdErrorCount = 0;
      scdQuickRestarts = 0;
      scdLastData = now;
      readings.co2 = w[0];
      readings.tempC = -45.0f + 175.0f * (float)w[1] / 65536.0f;
      readings.humidity = 100.0f * (float)w[2] / 65536.0f;
      readings.scdHasData = true;

      Serial.print("SCD40: CO2=");
      Serial.print(readings.co2);
      Serial.print(" ppm  T=");
      Serial.print(readings.tempC, 1);
      Serial.print(" C  RH=");
      Serial.print(readings.humidity, 1);
      Serial.println(" %");
      return;
    }
  }
}

// ---------------------------------------------------------------------------
// RTC (Epson RX8130CE on Akizuki AE-RX8130CE-BO). I2C, address 0x32.
// ---------------------------------------------------------------------------
// The 32.768 kHz crystal is inside the IC. Header, pin 1 marked on the board:
//   1 +V     3.3V          8 VBAT   CR2032 + (and NOT to 3.3V)
//   2 SDA    D14           7 RESET  leave open
//   3 SCL    D15           6 FOUT   leave open
//   4 GND    GND           5 IRQ    leave open
// Akizuki AE-RX8130CE-BO schematic REV.1 (2026.09.10). CN2 pad 1 is the
// same backup + as pin 8; CN2 pad 2 is backup −.
// Do not tie FOUT, RESET, or IRQ to 3.3V or GND. CHGEN stays 0 so a primary
// coin cell is never charged. INIEN is set once so the cell can run the
// clock after VDD drops. A clock with VLF clear and a sensible date is left
// alone. VLF, or a date outside 2024-2099, is written once from the time
// this sketch was compiled, and so is a clock that is behind that time.
// The phone app then sets the exact time (applyPhoneClock).

#define RX8130_SEC   0x10
#define RX8130_EXT   0x1C
#define RX8130_FLAG  0x1D
#define RX8130_CTRL0 0x1E
#define RX8130_CTRL1 0x1F
#define RX8130_VLF   0x02  // flag register bit 1
#define RX8130_STOP  0x40  // control0 bit 6
#define RX8130_TE    0x10  // extension bit 4
#define RX8130_INIEN 0x10  // control1 bit 4; CHGEN (bit 5) stays 0
#define RX8130_EXT1  0x31  // bit 0 VBLFE: check VBAT once a second
#define RX8130_VBLF  0x80  // flag register bit 7: VBAT below about 2.4 V

uint8_t bcdToDec(uint8_t v) { return (uint8_t)(((v >> 4) * 10) + (v & 0x0F)); }
uint8_t decToBcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
bool bcdNibblesOk(uint8_t v) { return ((v >> 4) <= 9) && ((v & 0x0F) <= 9); }

bool rxWrite(uint8_t reg, const uint8_t* data, uint8_t len) {
  Wire.beginTransmission(RX8130_ADDR);
  Wire.write(reg);
  for (uint8_t i = 0; i < len; i++) Wire.write(data[i]);
  return Wire.endTransmission() == 0;
}

bool rxWrite1(uint8_t reg, uint8_t value) {
  return rxWrite(reg, &value, 1);
}

bool rxRead(uint8_t reg, uint8_t* data, uint8_t len) {
  Wire.beginTransmission(RX8130_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)RX8130_ADDR, len) != len) {
    while (Wire.available()) Wire.read();
    return false;
  }
  for (uint8_t i = 0; i < len; i++) data[i] = (uint8_t)Wire.read();
  return true;
}

// Reading the flag register is the presence test. One byte is always sent,
// because a zero-length write on this core clocks out a leftover buffer byte.
bool rtcProbe() {
  uint8_t flag = 0;
  return rxRead(RX8130_FLAG, &flag, 1);
}

// ---- backup battery ----
// The chip only changes over to VBAT after INIEN has been 1, so that bit is read
// back and checked again every minute. CHGEN stays 0 (never charge a CR2032).
bool rtcStopped = false;          // the clock had stopped while the power was off
bool rtcResetDone = false;
bool rtcBackupOn = false;         // INIEN was read back as 1
uint32_t rtcBatClearedAt = 0;     // VBLF was cleared then; the chip needs up to 1 s to set it again
uint32_t rtcBackupCheckedAt = 0;
uint8_t rtcBatLows = 0;

bool rtcPrepareBackup() {
  rtcBackupOn = false;
  for (uint8_t i = 0; i < 3 && !rtcBackupOn; i++) {
    uint8_t c = 0;
    rxWrite1(RX8130_CTRL1, RX8130_INIEN);
    rtcBackupOn = rxRead(RX8130_CTRL1, &c, 1) && (c & 0x30) == RX8130_INIEN;
  }
  uint8_t ext = 0;
  if (rxRead(RX8130_EXT, &ext, 1) && (ext & RX8130_TE)) {
    rxWrite1(RX8130_EXT, (uint8_t)(ext & (uint8_t)~RX8130_TE));
  }
  rxWrite1(RX8130_EXT1, 0x01);
  rtcBackupCheckedAt = millis();
  if (!rtcBackupOn) Serial.println("RTC: the battery switch (INIEN) could not be set");
  return rtcBackupOn;
}

// Epson's software reset (RX8130CE manual, 18.2). With a battery already fitted the
// chip's own power-on reset can fail. Only used when the time is lost anyway.
void rtcSoftReset() {
  uint8_t dummy;
  rxRead(RX8130_FLAG, &dummy, 1);
  rxWrite1(RX8130_CTRL0, 0x00);
  rxWrite1(RX8130_CTRL0, 0x80);
  rxWrite1(0x50, 0x6C);
  rxWrite1(0x53, 0x01);
  rxWrite1(0x66, 0x03);
  rxWrite1(0x6B, 0x02);
  rxWrite1(0x6B, 0x01);
  delay(130);
  rxWrite1(RX8130_CTRL0, 0x00);
}

// Called with every flag reading. Two low results in a row count.
void rtcCheckBattery(uint8_t flag) {
  const uint32_t now = millis();
  if (now - rtcBackupCheckedAt >= 60000UL) {
    uint8_t c = 0;
    rtcBackupCheckedAt = now;
    if (rxRead(RX8130_CTRL1, &c, 1) && (c & 0x30) != RX8130_INIEN) rtcPrepareBackup();
  }
  if (rtcBatClearedAt && now - rtcBatClearedAt < 1200) return;
  const bool first = rtcBatClearedAt == 0;
  const bool low = (flag & RX8130_VBLF) != 0;
  if (low || first) {
    rxWrite1(RX8130_FLAG, (uint8_t)(flag & (uint8_t)~RX8130_VBLF));
    rtcBatClearedAt = now ? now : 1;
  }
  if (first) return;                         // an old flag says nothing about now
  const RtcBattery before = rtcBattery;
  if (!low) { rtcBattery = BAT_OK; rtcBatLows = 0; }
  else if (++rtcBatLows >= 2) { rtcBattery = BAT_LOW; rtcBatLows = 2; }
  if (rtcBattery != before) {
    Serial.println(rtcBattery == BAT_OK ? "RTC: battery voltage at VBAT is OK"
                                        : "RTC: NO BATTERY VOLTAGE at VBAT (below 2.4 V). Check the cell, + and -, and the VBAT wire.");
  }
}

// Register order from 0x10: sec, min, hour, week, day, month, year.
// Week is a one-hot bit (bit 0 = Sunday), not BCD, and is not checked here.
bool rtcDecode(const uint8_t* r, uint8_t& hh, uint8_t& mm, uint8_t& ss,
               uint8_t& day, uint8_t& month, uint8_t& year) {
  uint8_t secR = r[0] & 0x7F;
  uint8_t minR = r[1] & 0x7F;
  uint8_t hourR = r[2] & 0x3F;
  uint8_t dateR = r[4] & 0x3F;
  uint8_t monR = r[5] & 0x1F;
  if (!bcdNibblesOk(secR) || !bcdNibblesOk(minR) || !bcdNibblesOk(hourR)) return false;
  if (!bcdNibblesOk(dateR) || !bcdNibblesOk(monR) || !bcdNibblesOk(r[6])) return false;
  ss = bcdToDec(secR);
  mm = bcdToDec(minR);
  hh = bcdToDec(hourR);
  day = bcdToDec(dateR);
  month = bcdToDec(monR);
  year = bcdToDec(r[6]);
  if (ss > 59 || mm > 59 || hh > 23) return false;
  if (month < 1 || month > 12 || day < 1 || day > 31) return false;
  if (year < 24 || year > 99) return false;  // 2024-2099
  return true;
}

// 0 = Sunday. The RX8130 week register stores that as a single bit.
uint8_t rtcWeekBit(int fullYear, uint8_t month, uint8_t day) {
  static const int shift[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int y = fullYear;
  if (month < 3) y -= 1;
  int w = (y + y / 4 - y / 100 + y / 400 + shift[month - 1] + day) % 7;
  return (uint8_t)(1u << w);
}

void printRtcStamp(int fullYear, uint8_t month, uint8_t day,
                   uint8_t hh, uint8_t mm, uint8_t ss) {
  Serial.print(fullYear);
  Serial.print('-');
  if (month < 10) Serial.print('0');
  Serial.print(month);
  Serial.print('-');
  if (day < 10) Serial.print('0');
  Serial.print(day);
  Serial.print(' ');
  if (hh < 10) Serial.print('0');
  Serial.print(hh);
  Serial.print(':');
  if (mm < 10) Serial.print('0');
  Serial.print(mm);
  Serial.print(':');
  if (ss < 10) Serial.print('0');
  Serial.print(ss);
}

// Writes a date and time into the RX8130.
bool rtcWriteChip(RtcTime t) {
  uint8_t regs[7];
  regs[0] = decToBcd((uint8_t)t.second());
  regs[1] = decToBcd((uint8_t)t.minute());
  regs[2] = decToBcd((uint8_t)t.hour());  // 24-hour
  regs[3] = rtcWeekBit(t.year(), (uint8_t)t.month(), (uint8_t)t.day());
  regs[4] = decToBcd((uint8_t)t.day());
  regs[5] = decToBcd((uint8_t)t.month());
  regs[6] = decToBcd((uint8_t)(t.year() - 2000));
  // STOP holds the counters while the seven bytes are written, then releases.
  if (!rxWrite1(RX8130_CTRL0, RX8130_STOP)) return false;
  bool ok = rxWrite(RX8130_SEC, regs, 7);
  if (!rxWrite1(RX8130_CTRL0, 0x00) || !ok) return false;
  return rxWrite1(RX8130_FLAG, 0x00);     // VLF clear after the set
}

bool rtcSetFromCompile() {
  return rtcWriteChip(RtcTime(__DATE__, __TIME__));
}

// The Spresense already has a clock. It runs while USB is plugged in and
// forgets the time when power is removed.
void boardClockBegin() {
  RTC.begin();
  RtcTime now = RTC.getTime();
  if (now.year() < 2024 || now.year() > 2099) {
    RtcTime compiled(__DATE__, __TIME__);
    RTC.setTime(compiled);
  }
}

void showBoardClock() {
  RtcTime now = RTC.getTime();
  rtcH = (uint8_t)now.hour();
  rtcM = (uint8_t)now.minute();
  rtcS = (uint8_t)now.second();
  rtcYear = (uint16_t)now.year();
  rtcMon = (uint8_t)now.month();
  rtcDay = (uint8_t)now.day();
  rtcClockOk = true;
  rtcUsingBoard = true;
}

void rtcUseBoardBecauseMissing() {
  if (!rtcAnnounced) {
    Serial.println("RTC: RX8130 not found at 0x32. Showing the Spresense clock.");
    Serial.println("RTC: that time resets when USB is unplugged.");
    Serial.println("RTC: +V to 3.3V, GND to GND, SDA to D14, SCL to D15.");
    Serial.println("RTC: leave FOUT, RESET, and IRQ open. VBAT (pin 8) goes to the + of the CR2032.");
    rtcAnnounced = true;
  }
  rtcPresent = false;
  rtcStuck = 0;
  showBoardClock();
}

// The app sent the phone's time (BluetoothMonitor.h): set both clocks.
void applyPhoneClock() {
  if (!clockFromPhoneNew) return;
  char s[15];
  memcpy(s, clockFromPhone, 15);
  const uint32_t age = millis() - clockFromPhoneAt;
  clockFromPhoneNew = false;
  int v[7];                                       // century, year, month, day, hour, minute, second
  for (int i = 0; i < 7; i++) v[i] = (s[i * 2] - '0') * 10 + (s[i * 2 + 1] - '0');
  if (v[0] != 20 || v[1] < 26 || v[2] < 1 || v[2] > 12 || v[3] < 1 || v[3] > 31 || v[4] > 23 || v[5] > 59 || v[6] > 59) {
    Serial.println("RTC: the phone sent an impossible time, ignored");
    return;
  }
  RtcTime t(2000 + v[1], v[2], v[3], v[4], v[5], v[6]);
  t = RtcTime(t.unixtime() + (age + 500) / 1000);   // time spent waiting for this loop
  RTC.setTime(t);
  bool chip = rtcPresent && rtcWriteChip(t);
  if (chip) rtcPrepareBackup();
  rtcGuess = false;
  rtcAgeChecked = true;
  rtcPrevH = 0xFF;
  rtcStuck = 0;
  rtcLastPoll = 0;                                // show it now
  Serial.print("RTC: set by the phone to ");
  printRtcStamp(t.year(), (uint8_t)t.month(), (uint8_t)t.day(), (uint8_t)t.hour(), (uint8_t)t.minute(), (uint8_t)t.second());
  Serial.println(chip ? " (RX8130)" : " (board clock only, no RX8130)");
}

void updateRtc() {
  applyPhoneClock();
  unsigned long now = millis();
  if (rtcLastPoll != 0 && (now - rtcLastPoll) < RTC_POLL_MS) return;
  rtcLastPoll = now;

  bool probeDue = !rtcPresent && (rtcLastProbe == 0 || (now - rtcLastProbe) >= RTC_RETRY_MS);
  if (probeDue) {
    rtcLastProbe = now;
    if (!rtcProbe()) {
      rtcUseBoardBecauseMissing();
      return;
    }
    rtcPresent = true;
    uint8_t f = 0, c1 = 0;
    if (!rtcResetDone && rxRead(RX8130_FLAG, &f, 1) && rxRead(RX8130_CTRL1, &c1, 1)) {
      char line[80];
      snprintf(line, sizeof line, "RTC: at start flags=0x%02X control1=0x%02X -> %s", f, c1,
               (f & RX8130_VLF) ? "the clock had STOPPED" : "the clock kept running");
      Serial.println(line);
      rtcResetDone = true;                    // once per power-up, never while running
      if (f & RX8130_VLF) { rtcStopped = true; rtcSoftReset(); }
    }
    rtcPrepareBackup();
    rtcBatClearedAt = 0;
    rtcVlfWaits = 0;
    rtcStopCleared = false;
  }
  if (!rtcPresent) {
    showBoardClock();
    return;
  }

  uint8_t flag = 0;
  uint8_t regs[7];
  if (!rxRead(RX8130_FLAG, &flag, 1) || !rxRead(RX8130_SEC, regs, 7)) {
    rtcPresent = false;
    showBoardClock();
    return;
  }

  rtcCheckBattery(flag);
  bool wasMissing = rtcUsingBoard;
  bool vlf = (flag & RX8130_VLF) != 0;
  if (vlf) {
    // VLF stays 1 until the internal crystal is running, even if cleared.
    rxWrite1(RX8130_FLAG, (uint8_t)(flag & (uint8_t)~RX8130_VLF));
    uint8_t again = RX8130_VLF;
    if (!rxRead(RX8130_FLAG, &again, 1) || (again & RX8130_VLF)) {
      if (rtcVlfWaits < 250) rtcVlfWaits++;
      if (rtcVlfWaits >= 3 && !rtcStallAnnounced) {
        rtcStallAnnounced = true;
        Serial.println("RTC: RX8130 answers, but its clock has not started.");
        Serial.println("RTC: showing the Spresense clock. VBAT (pin 8) goes to the + of the CR2032.");
      }
      showBoardClock();
      return;
    }
    rtcVlfWaits = 0;
    rtcStallAnnounced = false;
  }

  uint8_t hh, mm, ss, day, month, year;
  bool ok = !vlf && rtcDecode(regs, hh, mm, ss, day, month, year);
  // A clock that is behind this upload is certainly wrong: checked once.
  bool behind = false;
  if (ok && !rtcAgeChecked) {
    rtcAgeChecked = true;
    behind = RtcTime(2000 + year, month, day, hh, mm, ss).unixtime() + 60 < RtcTime(__DATE__, __TIME__).unixtime();
  }
  if (behind || (!ok && !rtcTriedSet)) {
    rtcTriedSet = true;
    rtcGuess = true;
    Serial.println(behind ? "RTC: the RX8130 is behind. Setting it from this upload; the app corrects it."
                          : "RTC: RX8130 found, time was not set. Setting it from this upload; the app corrects it.");
    if (!rtcSetFromCompile() || !rxRead(RX8130_SEC, regs, 7) ||
        !rtcDecode(regs, hh, mm, ss, day, month, year)) {
      Serial.println("RTC: could not set the RX8130. Showing the Spresense clock.");
      rtcAnnounced = true;
      showBoardClock();
      return;
    }
    Serial.print("RTC: clock set to ");
    printRtcStamp(2000 + year, month, day, hh, mm, ss);
    Serial.println(".");
    rtcAnnounced = true;
    ok = true;
    rtcPrevH = 0xFF;
    rtcStuck = 0;
    rtcStopCleared = true;
    rtcStallAnnounced = false;
  } else if (ok && (!rtcAnnounced || wasMissing)) {
    Serial.print("RTC: RX8130 found, keeping ");
    printRtcStamp(2000 + year, month, day, hh, mm, ss);
    Serial.println(". The charge circuit stays off.");
    rtcAnnounced = true;
  }

  if (!ok) {
    showBoardClock();
    return;
  }

  if (hh == rtcPrevH && mm == rtcPrevM && ss == rtcPrevS) {
    if (rtcStuck < 250) rtcStuck++;
  } else {
    rtcStuck = 0;
    rtcStallAnnounced = false;
  }
  rtcPrevH = hh;
  rtcPrevM = mm;
  rtcPrevS = ss;
  // Three polls with the same second means STOP is still set, or the chip
  // is not counting. Clear STOP once, then fall back to the board clock.
  if (rtcStuck >= 3) {
    if (!rtcStopCleared) {
      rtcStopCleared = true;
      rtcStuck = 0;
      rxWrite1(RX8130_CTRL0, 0x00);
      return;
    }
    if (!rtcStallAnnounced) {
      rtcStallAnnounced = true;
      Serial.println("RTC: RX8130 answers, but the seconds are not moving.");
      Serial.println("RTC: showing the Spresense clock.");
    }
    showBoardClock();
    return;
  }

  rtcUsingBoard = false;
  rtcH = hh;
  rtcM = mm;
  rtcS = ss;
  rtcYear = (uint16_t)(2000 + year);
  rtcMon = month;
  rtcDay = day;
  rtcClockOk = true;
}

// ---------------------------------------------------------------------------
// Setup / loop
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println(HAS_SOUND ? "=== Plant Monitor: SOUND board (PLANT-SOUND) ==="
                           : "=== Plant Monitor: SENSOR board (PLANT-SENSOR) ===");

  // Deselect every SPI device before talking to any of them.
  pinMode(TFT_CS, OUTPUT);
  digitalWrite(TFT_CS, HIGH);
  pinMode(TOUCH_CS, OUTPUT);
  digitalWrite(TOUCH_CS, HIGH);

  tftMHz = loadTftMHz();
  Serial.print("TFT: begin at "); Serial.print(tftMHz); Serial.println(" MHz");
  tft.begin((uint32_t)tftMHz * 1000000UL);
  uiBackdrop();
  Serial.println(tft.enablePageBuffer() ? "TFT: buffered page transitions enabled (75 KB)" : "TFT: page buffer unavailable; direct drawing");
  if (HAS_SOUND) tft.idle = serviceSound;   // keep draining audio during long screen redraws
  // SDO/MISO is not connected (it would block the touch controller), so the
  // display cannot be read back. If the screen stays white, check the wiring.
  Serial.println("TFT: ILI9488 480x320 initialised (no read-back)");
  drawBootScreen();

  Serial.println("Touch: begin");
  bool touchOk = ts.begin();
  ts.setRotation(1);
  Serial.println(touchOk ? "Touch: OK" : "Touch: begin() failed");
  if (tftMHz != 8 && ts.touched()) {            // finger on the screen at power-up: safe speed
    tftMHz = 8; saveTftMHz(8); tft.setSpeed(8000000UL);
    Serial.println("TFT: screen held at power-up, speed reset to 8 MHz");
    drawBootScreen();
  }
  drawBootStatus(touchOk ? TR("Touch: OK", "タッチ: OK") : TR("Touch: init failed", "タッチ: 初期化失敗"), 0);

  // Shared by the SCD40 and the RTC. Detection below may end and begin Wire
  // again while it clears a frozen bus.
  Wire.begin();
  Wire.setClock(100000);

  boardClockBegin();
  updateRtc();                               // starts the battery check; the result is shown below

  // Start Bluetooth first, while the 3.3 V supply is quiet. After a reset the
  // SCD40 may still be measuring from the last run (its power wasn't cut), and
  // its ~200 mA measurement pulses can make the BLE module time out. So ask it
  // to stop (harmless if it's idle or absent) and give it the 500 ms it needs.
#if HAS_SENSORS
  scdSendCommand(SCD40_CMD_STOP_PERIODIC);
  delay(SCD40_STOP_WAIT_MS);
#endif
  beginBluetooth();
#if HAS_SOUND
  drawBootStatus(TR("MIC: starts after Bluetooth", "マイク: Bluetoothの後に起動"), 1);
#else

  // Detection (bus clear, wake, probe) runs during the existing boot pause.
  // It returns immediately and is polled, so this wait is still just the
  // pause that lets the boot screen be read — not a sensor timeout.
  unsigned long bootUntil = millis() + 1200;
  bool scdLineDrawn = false;
  while (millis() < bootUntil) {
    updateScd40();
    if (!scdLineDrawn && scdDetectSettled()) {
      drawBootStatus(scdState == SCD_ABSENT ? TR("SCD40: not found, retrying",
                                               "SCD40: 未検出（10秒ごとに再試行）")
                                            : TR("SCD40: found", "SCD40: 検出"), 1);
      scdLineDrawn = true;
    }
    unsigned long now = millis();
    if (now >= bootUntil) break;
    unsigned long slice = bootUntil - now;
    if (slice > 10) slice = 10;
    delay(slice);
  }
  if (!scdLineDrawn) {
    drawBootStatus(scdState == SCD_ABSENT ? TR("SCD40: not found, retrying",
                                             "SCD40: 未検出（10秒ごとに再試行）")
                                          : TR("SCD40: found", "SCD40: 検出"), 1);
  }
#endif

  sdReady = sdPrepare();
  if (sdReady) {
    Serial.print("SD: logging to ");
    Serial.println(logName);
    if (strcmp(logName, LOG_NAME) != 0) {
      Serial.println("SD: log.csv has the old columns (no datetime), so it was left as it is");
    }
    drawBootStatus(String(TR("SD: logging ", "SD: 記録先 ")) + logName, 2);
  } else {
    Serial.print("SD: not used (menu keeps running): ");
    Serial.println(sdError);
    if (strcmp(sdError, "card not mounted") == 0) {
      Serial.println("SD: push the card into the extension-board slot until it clicks.");
      Serial.println("SD: use a FAT32 card (32 GB or smaller is safest), then reset.");
    } else if (strcmp(sdError, "log.csv-log9.csv all old format") == 0) {
      Serial.println("SD: the card works. Copy the old log*.csv files to a PC, delete them");
      Serial.println("SD: from the card, then reset.");
    }
    drawBootStatus(String("SD: ") + sdErrorShown(), 2);
  }

  updateRtc();
  for (uint32_t t = millis(); rtcPresent && rtcBattery == BAT_UNKNOWN && millis() - t < 4000;) { delay(50); updateRtc(); }
  const bool batLow = rtcPresent && rtcBattery == BAT_LOW, lost = rtcPresent && rtcStopped;
  drawBootStatus(batLow ? TR("RTC: no battery voltage (check VBAT)", "RTC: 電池の電圧がありません（VBATを確認）")
                 : lost ? TR("RTC: stopped while power was off", "RTC: 電源オフ中に時計が止まりました")
                 : rtcUsingBoard ? TR("RTC: board clock", "RTC: 内蔵時計") : "RTC: RX8130", 3);
  if (batLow || lost) for (int i = 0; i < 40; i++) { delay(100); updateRtc(); }   // time to read it

#if HAS_SENSORS
  readSoil();
  Serial.print("Soil: raw=");
  Serial.print(readings.soilRaw);
  Serial.print(" -> ");
  Serial.print(readings.soilPct);
  Serial.println(" %");
#endif

  showHome();
  lastUiRefresh = millis();
}

// Bluetooth failed to start: try again every 5 s (up to 6 attempts in total).
// The SCD40 pauses for the attempt so its pulses can't disturb the BLE module,
// then measuring restarts (values stay on screen). Never during audio.
void retryBluetooth() {
  if (!bluetoothRetryDue()) return;
  if (soundRunning) { telemetryRetryAt = millis() + 2000; return; }
  bool scdWasMeasuring = HAS_SENSORS && scdState == SCD_RUNNING;
  if (scdWasMeasuring) {
    scdSendCommand(SCD40_CMD_STOP_PERIODIC);
    delay(SCD40_STOP_WAIT_MS);
  }
  beginBluetooth();
  if (scdWasMeasuring) {
    scdQuickRestart = true;                   // start again, keep the values
    scdSetState(SCD_STOPPING);
    scdStateSince = millis() - SCD40_STOP_WAIT_MS;   // already waited
  }
}

// Always-on insect detection starts once Bluetooth has started (or given up),
// because a Bluetooth retry is never attempted while the mic is running.
void armInsectDetection() {
#if HAS_SOUND
  if (soundArmed) return;
  if (!(telemetryReady || telemetryAttempts >= BT_MAX_ATTEMPTS || millis() > 45000UL)) return;
  soundArmed = true;
  Serial.println("SOUND: starting always-on insect detection");
  soundPrintMemory("before always-on mic");
  if (!soundRunning) { soundStartPending = true; soundFails = 0; }
#endif
}

void loop() {
#if HAS_SOUND
  armInsectDetection();
  serviceSound();
  updateTouch();
  serviceSound();
  retryBluetooth();
  updateRtc();
  drawClock(false);
  serviceSound();
  serviceBluetooth();
  serviceSound();
  serviceInsectLog();
  soundHealthReport();
  drawSoundLive(false);
  unsigned long now = millis();
  static unsigned long lastFrame = 0;
  if (now - lastFrame >= 30) {                 // ~30 animation frames a second, small regions only
    lastFrame = now;
    soundHomeTick();
    if (currentScreen == SCREEN_HOME) updateTopBar();
  }
#else
  updateTouch();
  retryBluetooth();
  updateScd40();
  updateRtc();
  drawClock(false);
  sampleSoil();

  unsigned long now = millis();
  static unsigned long lastLive = 0;
  if (now - lastLive >= UI_LIVE_MS) {          // redraws only what changed
    lastLive = now;
    refreshScreenValues();
  }
  if (now - lastUiRefresh >= UI_REFRESH_MS) {
    lastUiRefresh = now;
    int n = readSoil();
    Serial.print("Soil: raw=");
    Serial.print(readings.soilRaw);
    Serial.print(" (median of ");
    Serial.print(n);
    Serial.print(") -> ");
    Serial.print(readings.soilPct);
    Serial.println(" %");
    if (now >= RECORD_AFTER_MS) {
      if (!recordStarted) {
        recordStarted = true;
        Serial.println("Log: warmup done, recording the graph and log.csv");
      }
      recordSample();
      logSample();
    }
  }
  serviceBluetooth();
  static unsigned long lastFrame = 0;
  if (millis() - lastFrame >= 25) {            // animation frame
    lastFrame = millis();
    if (currentScreen == SCREEN_HOME) { sensorHomeTick(); updateTopBar(); }
  }
#endif
  delay(1);
}
