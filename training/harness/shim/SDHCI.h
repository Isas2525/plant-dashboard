#pragma once
#include "File.h"
extern bool g_sdPresent;
struct SDClass { bool begin(){ return g_sdPresent; } bool exists(const char* n){ return !strcmp(n, "sounds3.csv") && g_fileText.find("millis,datetime,sound") != std::string::npos; } File open(const char*, int = 0){ File f; f.ok = g_sdPresent; return f; } };
