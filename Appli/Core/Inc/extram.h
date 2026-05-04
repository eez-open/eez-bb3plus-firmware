#ifndef __EXTRAM_H__
#define __EXTRAM_H__

#include <stdint.h>
#include <stddef.h>

/* External RAM (SDRAM) Configuration */
#define EXTRAM_BASE         0x90000000
#define EXTRAM_SIZE         0x02000000  /* 32 MB */
#define EXTRAM_END          (EXTRAM_BASE + EXTRAM_SIZE)

/* Symbols provided by linker script */
extern uint32_t __EXTRAM_DATA_BEGIN;
extern uint32_t __EXTRAM_DATA_END;
extern uint32_t __EXTRAM_DATA_SIZE;

/* Helper functions to get EXTRAM usage info */
static inline uint32_t extram_used_begin(void) {
    return (uint32_t)&__EXTRAM_DATA_BEGIN;
}

static inline uint32_t extram_used_end(void) {
    return (uint32_t)&__EXTRAM_DATA_END;
}

static inline uint32_t extram_used_size(void) {
    return (uint32_t)&__EXTRAM_DATA_SIZE;
}

static inline uint32_t extram_available_begin(void) {
    return (uint32_t)&__EXTRAM_DATA_END;
}

static inline uint32_t extram_available_size(void) {
    return EXTRAM_END - (uint32_t)&__EXTRAM_DATA_END;
}

#endif /* __EXTRAM_H__ */
