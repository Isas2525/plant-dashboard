#pragma once
struct RtcTime { int y = 2026, mo = 12, d = 3, h = 13, mi = 45, s = 7; RtcTime(){} RtcTime(const char*, const char*){}
  int year(){ return y; } int month(){ return mo; } int day(){ return d; } int hour(){ return h; } int minute(){ return mi; } int second(){ return s; } };
struct RTCClass { void begin(){} RtcTime getTime(){ return RtcTime(); } void setTime(RtcTime){} };
extern RTCClass RTC;
