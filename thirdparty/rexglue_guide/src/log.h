#pragma once
// The Guide's logging macros (ReXGlue SDK v0.10.0).

#include <rex/logging.h>

#define RG_INFO(...) REXLOG_INFO(__VA_ARGS__)
#define RG_WARN(...) REXLOG_WARN(__VA_ARGS__)
#define RG_ERROR(...) REXLOG_ERROR(__VA_ARGS__)
