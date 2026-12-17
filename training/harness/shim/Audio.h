#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
typedef int err_t;
#define AUDIOLIB_ECODE_OK 0
#define AUDIOLIB_ECODE_INSUFFICIENT_BUFFER_AREA 8
#define AUDIOLIB_ECODE_BUFFER_AREA_ERROR 6
#define AS_CHANNEL_4CH 4
#define AS_ATTENTION_CODE_WARNING 1
#define AS_SETRECDR_STS_INPUTDEVICE_MIC 0
#define AS_CODECTYPE_WAV 0
struct ErrorAttentionParam { uint8_t error_code; uint8_t module_id; uint32_t error_att_sub_code; uint16_t line_number; };
#define AS_ATTENTION_CODE_ERROR 2
extern int g_audioReads;
struct AudioClass { static AudioClass* getInstance(){ static AudioClass a; return &a; }
  err_t begin(void(*)(const ErrorAttentionParam*)){ return 0; } err_t setRecorderMode(int, int){ extern int g_audioModeErr; return g_audioModeErr; } err_t setRecorderMode(int, int, uint32_t bufsize){ extern int g_audioModeErr; extern uint32_t g_audioFifo; g_audioFifo = bufsize; return g_audioModeErr; }
  err_t initRecorder(int, const char*, uint32_t, int, int){ return 0; } err_t startRecorder(){ extern uint32_t g_millis, g_audioT0; extern size_t g_audioPos; extern int g_audioStarts; g_audioT0 = g_millis; g_audioPos = 0; g_audioStarts++; return 0; }
  // Real-time fake mic: plays g_audioData (4-ch int16) at 48 kHz of simulated time once started.
  err_t readFrames(char* out, uint32_t cap, uint32_t* got){
    extern uint32_t g_millis; extern std::vector<int16_t> g_audioData; extern size_t g_audioPos; extern uint32_t g_audioT0;
    g_audioReads++; *got = 0;
    if (g_audioData.empty()) return 0;
    size_t due = (size_t)(g_millis - g_audioT0) * 48 * 4;            // samples that "arrived" so far
    if (due > g_audioData.size()) due = g_audioData.size();
    size_t n = due > g_audioPos ? due - g_audioPos : 0;
    if (n > cap / 2) n = cap / 2; n -= n % 4;
    memcpy(out, g_audioData.data() + g_audioPos, n * 2); g_audioPos += n; *got = (uint32_t)(n * 2); return 0; }
  err_t stopRecorder(){ return 0; } err_t setReadyMode(){ return 0; } void end(){} };
