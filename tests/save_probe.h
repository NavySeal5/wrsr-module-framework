#pragma once
#include <stdint.h>

// Disposable offline probe. All storage belongs to the calling process.
// The client uses its own decoder to check the required prefix and both payload modes.
typedef uint64_t (*ProbePrefix)(const char* bytes, uint64_t size);
typedef int (*ProbeValidate)(const char* bytes, uint64_t size, int damaged);
typedef int (*ProbeRun)(const char* run, const char* owner, const char* generation, const char* payload,
                        uint64_t size, int step, ProbePrefix prefix, ProbeValidate validate);
