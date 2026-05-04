# EXTRAM (SDRAM) Migration Guide

## Current Status

Your firmware has a **RAM overflow of 49,536 bytes** (49 KB). To fix this, large variables need to be moved from main RAM to external SDRAM (EXTRAM).

### Available Memory

- **Main RAM (0x24000000)**: 465 KB total, currently overflowed by 49 KB
- **External RAM (SDRAM, 0x90000000)**: 32 MB available, essentially unlimited for this project

## Largest Candidates for Migration to EXTRAM

| Variable | Size | File | Status |
|----------|------|------|--------|
| `g_savedDevConf` | 43 KB | persist_conf.cpp | ✅ **MOVED** |
| Profile buffers (3x) | 18 KB each | profile.cpp | ⏳ Candidate |
| MQTT sendbuf | 4 KB | mqtt.cpp | ⏳ Candidate |
| MQTT recvbuf | 2 KB | mqtt.cpp | ⏳ Candidate |

## How to Move a Variable to EXTRAM

### Step 1: Include the header
```cpp
#include <extram.h>
```

### Step 2: Add EXTRAM_DATA attribute
```cpp
// Before:
static uint8_t g_sendbuf[4096];

// After:
static uint8_t EXTRAM_DATA g_sendbuf[4096];
```

## Variables Already Moved to EXTRAM

- ✅ `g_savedDevConf` (43 KB) - device configuration saved state

## Checking EXTRAM Usage at Runtime

```cpp
#include <extram.h>

// Get usage info
printf("EXTRAM used: %lu KB\n", extram_used_size() / 1024);
printf("EXTRAM available: %lu KB\n", extram_available_size() / 1024);

// Use remaining free space (e.g., for DMA buffers)
uint32_t free_start = extram_get_free_begin();   // 0x90000000 + used_size
uint32_t free_size = extram_get_free_size();     // Remaining bytes
```

## Next Steps

1. **Rebuild** - With `g_savedDevConf` moved, you should have recovered ~43 KB
2. **Verify** - Check if the linker error is resolved
3. **Reduce FreeRTOS heap** - Edit `FreeRTOSConfig.h`:
   - Find `configTOTAL_HEAP_SIZE`
   - Change from `0x20000` (128 KB) to `0x8000` (32 KB)
   - This frees another 96 KB in main RAM

## Linker Script Changes

The linker script has been updated with:
- New `.extram_data` section in EXTRAM memory
- Symbols: `__EXTRAM_DATA_BEGIN`, `__EXTRAM_DATA_END`, `__EXTRAM_DATA_SIZE`

## Memory Map After Changes

```
Main RAM (465 KB):
  - .data section: ~18 KB
  - .bss section: ~323 KB (after moving g_savedDevConf)
  - Heap: 32 KB (after FreeRTOS reduction)
  - Stack: 4 KB
  Total: ~377 KB → 88 KB available

External RAM (32 MB):
  - g_savedDevConf: 43 KB
  - Future buffers: TBD
  - Remaining: ~32 MB
```
