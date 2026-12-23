// Simulator tests for firmware v18 (design A, phone link), both boards.
// Build: g++ -std=gnu++17 -O1 -Ishim -I<gfx> -I<sketch> -DARDUINO=10819 -DBOARD_ROLE=1|2 main17.cpp Adafruit_GFX.cpp
#include "Arduino.h"
#include "SPI.h"
#include "Wire.h"
#include "XPT2046_Touchscreen.h"
#include "RTC.h"
uint32_t g_millis = 0; int g_pin[64]; int g_analog = 410; bool g_touch = false; TS_Point g_touchPoint;
bool (*g_touchScript)() = nullptr;
bool g_sdPresent = true; int g_audioReads = 0; bool notifyOn = false;
bool g_spiTiming = false; uint32_t g_readGapMax = 0, g_lastRead = 0, g_backlogMax = 0;
int g_missing = 0;
#define UI_MISSING_GLYPH() (g_missing++)
int g_overflow = 0;
#define UI_TEXT_OVERFLOW(s) (g_overflow++, printf("   TEXT TOO WIDE: %s\n", (s)))
HardwareSerial Serial; SimILI9488 g_lcd; SPIClass SPI; TwoWire Wire; RTCClass RTC;
#include "simrx.h"
int g_i2cFailNext = 0; uint16_t g_scdCo2 = 0x0320, g_scdT = 0x6666, g_scdRh = 0x5000; bool g_scdDataReady = false; int g_busClears = 0; bool g_scdMeasuring = false; uint32_t g_scdStartedAt = 0;
int g_audioModeErr = 0; uint32_t g_audioFifo = 0;
std::vector<int16_t> g_audioData; size_t g_audioPos = 0; uint32_t g_audioT0 = 0; int g_audioStarts = 0;
int g_bleFailNext = 0, g_bleBeginCalls = 0, g_bleBeganWhileScdMeasuring = 0;
#ifndef SKETCH
#define SKETCH "../v16/src/main.ino"
#endif
#include SKETCH

static int fails = 0;
static void check(const char* what, bool ok, const std::string& extra = "") {
  printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", what, extra.empty() ? "" : "  -> ", extra.c_str());
  if (!ok) fails++;
}
static std::string fmt(const char* f, ...) { char b[512]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); return b; }
static void dump(const char* name) {
  int W = g_lcd.W(), H = g_lcd.H(); FILE* f = fopen(name, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { uint32_t c = g_lcd.fb[y * 480 + x]; unsigned char px[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c}; fwrite(px, 1, 3, f); }
  fclose(f);
}

static long long U(int y,int mo,int d,int h,int mi,int se){ return RtcTime(y,mo,d,h,mi,se).unixtime(); }
static void run(uint32_t ms){ uint32_t e=g_millis+ms; while(g_millis<e){ g_millis+=20; updateRtc(); } }
static std::string shown(){ char b[20]; formatDateTime(b); return b; }
static void fresh(bool chip, long long t, bool vlf){ rtcPresent=rtcClockOk=rtcTriedSet=rtcAnnounced=rtcGuess=rtcAgeChecked=rtcStopCleared=rtcStallAnnounced=false; rtcUsingBoard=true; rtcPrevH=rtcPrevM=rtcPrevS=0xFF; rtcStuck=rtcVlfWaits=0; rtcLastPoll=rtcLastProbe=0; clockFromPhoneNew=false;
  g_rx=SimRx(); g_rx.present=chip; g_rx.base=t; g_rx.at=g_millis; if(vlf) g_rx.r[0x1D]=2; RTC.base=0; RTC.at=g_millis; boardClockBegin(); updateRtc(); }
int main(){ g_millis=5000; const long long C=RtcTime(__DATE__,__TIME__).unixtime(); extern bool g_weekOk;
  beginBluetooth();
  fresh(true,C+86400,false); run(3000); check("a clock that is ahead of the upload is kept", llabs(g_rx.now()-(C+86403))<=1&&shown().substr(0,10)==[&]{RtcTime t((uint32_t)(C+86403));char b[20];snprintf(b,20,"%04d-%02d-%02d %02d:%02d:%02d",t.year(),t.month(),t.day(),t.hour(),t.minute(),t.second());return std::string(b).substr(0,10);}()&&!rtcGuess, shown());
  fresh(true,C-5*3600,false); run(2000); check("5 h behind: raised to the upload time, icon amber", llabs(g_rx.now()-C)<5&&rtcGuess&&tbClockColor()==COL_WARN, shown());
  g_ble.write("t=20270104235958"); run(200); check("phone sets it: exact, icon green", llabs(g_rx.now()-U(2027,1,4,23,59,58))<=1&&!rtcGuess&&tbClockColor()==COL_OK&&g_weekOk, shown());
  run(4000); check("runs on over midnight", shown().substr(0,17)=="2027-01-05 00:00:", shown());
  g_ble.write("t=20280229120000"); run(100); check("leap day + weekday bit", shown().substr(0,16)=="2028-02-29 12:00"&&g_weekOk, shown());
  auto before=shown(); for(const char* bad:{"t=20281329120000","t=20280229250000","t=2028022912000","x=20280229120000","t=2028022912000a","t=19990229120000",""}) { g_ble.write(bad); run(40);} check("garbage from the phone is ignored", shown().substr(0,16)==before.substr(0,16), shown());
  g_ble.write("t=20270601100000"); g_millis+=7000; run(100); check("loop was busy 7 s: the wait is added", shown().substr(0,18)=="2027-06-01 10:00:0"&&shown()[18]>='7', shown());
  fresh(true,0,true); run(2000); check("power was lost (VLF): upload time, amber", rtcGuess&&llabs(g_rx.now()-C)<5, shown());
  g_ble.write("t=20270601100000"); run(1200); check("... then phone fixes it", shown().substr(0,16)=="2027-06-01 10:00"&&!rtcGuess, shown());
  fresh(false,0,false); run(500); g_ble.write("t=20270601100000"); run(3000); check("no RX8130: Spresense clock is set", (shown()=="2027-06-01 10:00:03"||shown()=="2027-06-01 10:00:02")&&rtcUsingBoard, shown());
  fresh(true,C+100000,false); g_rx.failWrite=true; g_ble.write("t=20270601100000"); run(100); g_rx.failWrite=false; run(1100); check("I2C glitch while setting: chip keeps running", !g_rx.stop, shown()); g_ble.write("t=20270601100010"); run(1200); check("... second try works", shown().substr(0,17)=="2027-06-01 10:00:", shown());
  readings = {405, 38.6f, true, 26.8f, 32.3f, 772}; scdState = SCD_RUNNING; scdLastData = millis(); sdReady = true; recordStarted = true; rtcClockOk = true; rtcUsingBoard = false; rtcYear = 2026; rtcMon = 12; rtcDay = 22; rtcH=9; rtcM=5; rtcS=7; snapshotBluetooth(); bool has=false,len=true; for(int i=0;i<telemetryRowCount;i++){ has|=!strcmp(telemetryLines[i],"clk=261222090507\n"); len&=strlen(telemetryLines[i])<=20; } check("snapshot has clk=, fits", has&&len&&telemetryRowCount<=TELEMETRY_ROWS&&!strncmp(telemetryLines[telemetryRowCount-1],"audio=",6), fmt("%d lines",telemetryRowCount));
  printf("RESULT: %d failed\n",fails); return fails; }
