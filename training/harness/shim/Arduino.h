#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <algorithm>
typedef bool boolean; typedef uint8_t byte;
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define HEX 16
#define DEC 10
#define A0 14
#define PIN_WIRE_SDA 14
#define PIN_WIRE_SCL 15
#define PROGMEM
#define F(x) x
class __FlashStringHelper;
#define radians(d) ((d) * 0.017453292519943295)
#define degrees(r) ((r) * 57.29577951308232)
extern uint32_t g_millis; extern int g_pin[64];
inline uint32_t millis(){ return g_millis; }
inline uint32_t micros(){ return g_millis*1000; }
inline void delay(uint32_t ms){ g_millis += ms; }
inline void delayMicroseconds(uint32_t){ }
inline void pinMode(int, int){}
inline void digitalWrite(int p, int v){ g_pin[p&63] = v; }
inline int digitalRead(int p){ return g_pin[p&63] ? 1 : 1; }
extern int g_analog; inline int analogRead(int){ return g_analog; }
inline long map(long x, long in_min, long in_max, long out_min, long out_max){ return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min; }
template<class T, class L, class H> auto constrain(T x, L lo, H hi) -> T { return x < (T)lo ? (T)lo : (x > (T)hi ? (T)hi : x); }
using std::min; using std::max;
#include "WString.h"
#include "Print.h"
struct HardwareSerial : public Print { void begin(long){} size_t write(uint8_t c) override { if (getenv("SERIAL")) fputc(c, stderr); return 1; } operator bool(){ return true; } };
extern HardwareSerial Serial;
