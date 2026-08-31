#pragma once

#include <stdint.h>

// Load/save persist conf using local file system
bool loadPersistConfFile();
void tickPersistConfFile(uint64_t now);
