/*
 * eez-framework tests: core/memory (the static buffer layout, allocBuffer) and
 * core/alloc on the CM5 path (alloc and free are malloc and free)
 */

#include <stdint.h>
#include <string.h>

#include <eez/conf-internal.h>
#include <eez/core/alloc.h>
#include <eez/core/memory.h>
#include <eez/core/value.h>

#include "test.h"

using namespace eez;

namespace {

const uint32_t KB = 1024;
const uint32_t VRAM_BUFFER_SIZE = DISPLAY_WIDTH * DISPLAY_HEIGHT * DISPLAY_BPP / 8;

uint32_t roundUpKB(uint32_t size) {
    return (size + KB - 1) / KB * KB;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////
// memory layout

TEST("core/memory: the buffers are laid out in g_memory in order") {
    uint8_t *p = g_memory;
    CHECK(DECOMPRESSED_ASSETS_START_ADDRESS == p);
    p += roundUpKB(MAX_DECOMPRESSED_ASSETS_SIZE);
    CHECK(FLOW_TO_DEBUGGER_MESSAGE_BUFFER == p);
    p += roundUpKB(FLOW_TO_DEBUGGER_MESSAGE_BUFFER_SIZE);
    CHECK(VRAM_BUFFER1_START_ADDRESS == p);
    p += roundUpKB(VRAM_BUFFER_SIZE);
    CHECK(VRAM_BUFFER2_START_ADDRESS == p);
    p += roundUpKB(VRAM_BUFFER_SIZE);
    for (size_t i = 0; i < NUM_AUX_BUFFERS; i++) {
        CHECK(VRAM_AUX_BUFFER_START_ADDRESSES[i] == p);
        p += roundUpKB(VRAM_BUFFER_SIZE);
    }
#if EEZ_OPTION_GUI_ANIMATIONS
    CHECK(VRAM_ANIMATION_BUFFER1_START_ADDRESS == p);
    p += roundUpKB(VRAM_BUFFER_SIZE);
    CHECK(VRAM_ANIMATION_BUFFER2_START_ADDRESS == p);
    p += roundUpKB(VRAM_BUFFER_SIZE);
    CHECK(SCREENSHOOT_BUFFER_START_ADDRESS == VRAM_ANIMATION_BUFFER1_START_ADDRESS);
#endif
    CHECK(GUI_STATE_BUFFER == p);
    p += roundUpKB(GUI_STATE_BUFFER_SIZE);
    // the rest is the heap of the custom allocator (not used on CM5)
    CHECK(ALLOC_BUFFER == p);
    CHECK_EQ((uint64_t)ALLOC_BUFFER_SIZE, (uint64_t)(g_memory + MEMORY_SIZE - p));
}

TEST("core/memory: allocBuffer rounds up to 1 KB") {
    uint8_t *start = ALLOC_BUFFER;
    uint32_t size = ALLOC_BUFFER_SIZE;
    uint8_t *a = allocBuffer(1);
    uint8_t *b = allocBuffer(KB);
    uint8_t *c = allocBuffer(KB + 1);
    CHECK(a == start);
    CHECK(b == start + KB);
    CHECK(c == start + 2 * KB);
    CHECK(ALLOC_BUFFER == start + 4 * KB);
    CHECK_EQ(ALLOC_BUFFER_SIZE, size - 4 * KB);
}

TEST("core/memory: allocBuffer of 0 bytes returns the current position") {
    uint8_t *start = ALLOC_BUFFER;
    CHECK(allocBuffer(0) == start);
    CHECK(ALLOC_BUFFER == start);
}

TEST("core/memory: allocBuffer of all but 1 KB of the rest") {
    uint32_t size = ALLOC_BUFFER_SIZE;
    uint8_t *start = ALLOC_BUFFER;
    CHECK(allocBuffer(size - KB) == start);
    CHECK_EQ(ALLOC_BUFFER_SIZE, KB);
}

TEST_BUG("core/memory: allocBuffer of exactly the rest of the memory", "CM1") {
    // assert(ALLOC_BUFFER_SIZE > size) should be >=: an exact fit aborts
    uint32_t size = ALLOC_BUFFER_SIZE;
    uint8_t *start = ALLOC_BUFFER;
    CHECK(allocBuffer(size) == start);
    CHECK_EQ(ALLOC_BUFFER_SIZE, 0u);
}

TEST("core/memory: the decompressed assets buffer holds the test assets") {
    CHECK(MAX_DECOMPRESSED_ASSETS_SIZE == CONF_MAX_DECOMPRESSED_ASSETS_SIZE);
    CHECK(MEMORY_SIZE == (uint32_t)CONF_MEMORY_SIZE);
}

////////////////////////////////////////////////////////////////////////////////
// alloc (CM5: malloc)

TEST("core/alloc: alloc and free") {
    uint8_t *p = (uint8_t *)eez::alloc(100, 0x1234);
    REQUIRE(p != nullptr);
    memset(p, 0x5A, 100);
    CHECK_EQ((int)p[99], 0x5A);
    eez::free(p);
}

TEST("core/alloc: free of nullptr does nothing") {
    eez::free(nullptr);
    CHECK(true);
}

TEST("core/alloc: alloc of 0 bytes returns a pointer on CM5") {
    // malloc(0); the simulator allocator returns nullptr (CP1)
    void *p = eez::alloc(0, 0);
    CHECK(p != nullptr);
    eez::free(p);
}

TEST("core/alloc: many allocations are independent") {
    const int N = 1000;
    static uint8_t *blocks[N];
    for (int i = 0; i < N; i++) {
        blocks[i] = (uint8_t *)eez::alloc(16 + i % 64, i);
        REQUIRE(blocks[i] != nullptr);
        memset(blocks[i], i & 0xFF, 16 + i % 64);
    }
    bool ok = true;
    for (int i = 0; i < N; i++) {
        for (int j = 0; j < 16 + i % 64; j++) {
            if (blocks[i][j] != (i & 0xFF)) {
                ok = false;
            }
        }
        eez::free(blocks[i]);
    }
    CHECK(ok);
}

namespace {

int g_constructed;
int g_destructed;

struct Counted {
    int value = 42;
    Counted() { g_constructed++; }
    ~Counted() { g_destructed++; }
};

} // namespace

TEST("core/alloc: ObjectAllocator constructs and destroys") {
    Counted *obj = ObjectAllocator<Counted>::allocate(0x55);
    REQUIRE(obj != nullptr);
    CHECK_EQ(g_constructed, 1);
    CHECK_EQ(obj->value, 42);
    ObjectAllocator<Counted>::deallocate(obj);
    CHECK_EQ(g_destructed, 1);
    ObjectAllocator<Counted>::deallocate(nullptr);
    CHECK_EQ(g_destructed, 1);
}

TEST("core/alloc: getAllocInfo reports the system memory on CM5") {
    uint32_t freeMemory = 0, allocMemory = 0;
    getAllocInfo(freeMemory, allocMemory);
    // free includes MemAvailable of /proc/meminfo
    CHECK(freeMemory > 0);
}

TEST("core/alloc: string refs are freed with their last value") {
    // AddressSanitizer reports a double free or a use after free here
    for (int i = 0; i < 100; i++) {
        Value a = Value::makeStringRef("abc", -1, i);
        Value b = a;
        Value c = Value::concatenateString(a, b);
        a = c;
        CHECK_STR(a.getString(), "abcabc");
    }
}
