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
  g_rx=SimRx(); g_rx.present=chip; g_rx.base=t; g_rx.at=g_millis; if(vlf) g_rx.r[0x1D]=2; rtcBattery=BAT_UNKNOWN; rtcStopped=rtcResetDone=rtcBackupOn=false; rtcBatClearedAt=0; rtcBatLows=0; RTC.base=0; RTC.at=g_millis; boardClockBegin(); updateRtc(); }

static void reboot(){ long long b=0; rtcPresent=rtcClockOk=rtcTriedSet=rtcAnnounced=rtcGuess=rtcAgeChecked=rtcStopCleared=rtcStallAnnounced=false; rtcUsingBoard=true; rtcPrevH=rtcPrevM=rtcPrevS=0xFF; rtcStuck=rtcVlfWaits=0; rtcLastPoll=rtcLastProbe=0; clockFromPhoneNew=false;
  rtcBattery=BAT_UNKNOWN; rtcStopped=rtcResetDone=rtcBackupOn=false; rtcBatClearedAt=0; rtcBatLows=0; RTC.base=b; RTC.at=g_millis; boardClockBegin(); updateRtc(); run(6000); }
static std::string st(){ return shown()+fmt(" bat=%d",rtcBattery)+fmt(" stopped=%d",rtcStopped)+fmt(" resets=%d",g_rx.resets)+fmt(" ctrl1=%02x",g_rx.r[0x1F]); }
int main(){ g_millis=5000; beginBluetooth(); const long long T=U(2027,6,1,10,0,0);
  auto phone=[&]{ g_ble.write("t=20270601100000"); run(1500); }; auto good=[&](uint32_t off){ return llabs(g_rx.now()-T)<off/1000+60 && shown().substr(0,10)=="2027-06-01"; };
  g_rx=SimRx(); g_rx.present=true; g_rx.r[0x1D]=6; g_rx.at=g_millis; reboot(); check("new chip, good cell: battery OK, switch on, 1 reset",rtcBattery==BAT_OK&&rtcBackupOn&&g_rx.resets==1&&rtcGuess,st());
  phone(); check("green after the phone",tbClockColor()==COL_OK,st()); g_rx.powerCycle(120000); reboot(); check("2 min off: time kept, green, no reset",good(130000)&&!rtcStopped&&tbClockColor()==COL_OK&&g_rx.resets==1,st());
  g_rx.vbat=0; run(4000); check("cell removed while running: found, amber",rtcBattery==BAT_LOW&&tbClockColor()==COL_WARN,st()); g_rx.vbat=3; run(4000); check("cell back: OK again",rtcBattery==BAT_OK&&tbClockColor()==COL_OK,st());
  g_rx.vbat=0; phone(); g_rx.powerCycle(120000); reboot(); check("no cell: stopped + no voltage reported",rtcStopped&&rtcBattery==BAT_LOW&&tbClockColor()==COL_WARN,st());
  g_rx.vbat=3; phone(); g_rx.powerCycle(120000,true,true); reboot(); check("VBAT still tied to 3.3V: stopped although voltage is OK",rtcStopped&&rtcBattery==BAT_OK,st());
  // battery fitted before the first power: the power-on reset failed and the switch stays dead until a software reset
  g_rx=SimRx(); g_rx.present=true; g_rx.r[0x1D]=6; g_rx.wedged=true; g_rx.at=g_millis; reboot(); phone(); g_rx.powerCycle(120000); reboot(); check("chip with a failed power-on reset: repaired, time kept",good(130000)&&!rtcStopped&&tbClockColor()==COL_OK,st());
  g_rx.r[0x1F]=0; run(61000); check("switch bit lost while running: set again within a minute",g_rx.r[0x1F]==0x10,st());
  check("cell is never charged",(g_rx.r[0x1F]&0x20)==0);
  g_rx=SimRx(); reboot(); check("no RX8130: no battery message",rtcBattery==BAT_UNKNOWN&&rtcUsingBoard,st());
  printf("RESULT: %d failed\n",fails); return fails; }
