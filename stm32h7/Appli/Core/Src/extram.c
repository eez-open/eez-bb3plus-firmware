#include <extram.h>
#include <stdio.h>

void extram_print_usage(void) {
    uint32_t used = extram_used_size();
    uint32_t available = extram_available_size();
    uint32_t total = EXTRAM_SIZE;
    uint32_t percent = (used * 100) / total;

    printf("EXTRAM (SDRAM) Usage:\n");
    printf("  Total:     0x%lx (%lu MB)\n", total, total / (1024*1024));
    printf("  Used:      0x%lx (%lu KB) - %lu%%\n", used, used / 1024, percent);
    printf("  Available: 0x%lx (%lu MB)\n", available, available / (1024*1024));
    printf("  Used from: 0x%lx\n", EXTRAM_BASE);
    printf("  Used until: 0x%lx\n", extram_used_end());
    printf("  Free from: 0x%lx until 0x%lx\n", extram_available_begin(), EXTRAM_END);
}

uint32_t extram_get_free_begin(void) {
    return extram_available_begin();
}

uint32_t extram_get_free_size(void) {
    return extram_available_size();
}
