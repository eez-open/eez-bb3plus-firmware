#pragma once

#include <stdint.h>

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)

// Load/save persist conf using local file system
bool loadPersistConfFile();
void tickPersistConfFile(uint64_t now);

#endif
