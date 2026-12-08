#pragma once

#include "RE/Skyrim.h"
#include "SKSE/SKSE.h"

#include <spdlog/sinks/basic_file_sink.h>

#include <Windows.h>

#ifdef GetObject
#    undef GetObject
#endif
#ifdef small
#    undef small
#endif

// FLICK's settings helpers, which read and write through SimpleIni
#define FUCK_API_ENABLE_SIMPLEINI
#include <SimpleIni.h>

// Matches the CommonLibSSE-NG template convention (""sv literals in the
// auto-generated plugin declaration).
using namespace std::literals;
