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


// Writes the picture as it sits on the GLASS (native 320x480 pixels, from MADCTL), and where fixed finger positions land.
int main(int n,char**v){ g_millis=5000; g_pin[7]=1; tft.begin(8000000); readings={405,38.6f,true,26.8f,32.3f,772}; scdState=SCD_RUNNING; sdReady=true; rtcClockOk=true; rtcUsingBoard=false; rtcYear=2026;rtcMon=12;rtcDay=24;rtcH=11;rtcM=43; showHome();
  static uint32_t glass[480][320]; uint8_t m=g_lcd.madctl; for(int y=0;y<320;y++)for(int x=0;x<480;x++){ int c=y,p=x; if(m&0x40)c=319-c; if(m&0x80)p=479-p; glass[p][c]=g_lcd.fb[y*480+x]; }
  FILE*f=fopen(v[1],"wb"); fwrite(glass,1,sizeof glass,f); fclose(f); printf("madctl %02x lcd errors %d\n",m,(int)g_lcd.errors.size());
  for(auto p:{std::pair<int,int>{400,500},{3800,500},{2100,2100},{900,3000}}){ g_touch=true; g_touchPoint.x=p.first; g_touchPoint.y=p.second; g_touchPoint.z=500; int x=-1,y=-1; readTouch(x,y); printf("T %d %d\n",x,y);} }
