/* Runs libxenon's edram.c the way libxenon itself does, for the tests only.
 *
 * tests/test_xe_edram.py takes the unchanged copy of that code out of
 * kernel/xe_edram.c and compiles it with this file instead of the kernel's
 * adaptation layer. Here nothing is softened: registers, command words and
 * round trips go straight to the test, and a failed assert, abort and
 * Xe_Fatal stop the code at once, as in libxenon: the test is told, and
 * this code never runs again (the test runs it on a thread of its own and
 * leaves that thread where it stopped). What this build sends the simulated
 * chip is what the kernel's build must send it too.
 */
typedef unsigned int u32;
typedef unsigned char u8;
typedef u32 uint32_t;
typedef unsigned short uint16_t;

struct XenosDevice {
    int unused;
};

static u32 (*hook_read)(u32 reg);
static void (*hook_write)(u32 reg, u32 value);
static void (*hook_put)(u32 word);
static void (*hook_sync)(void);
static void (*hook_stop)(u32 code, u32 line);
static u8 *block;
static u32 block_bus;

/* The test's function does not come back. */
__attribute__((noreturn)) static void leave(u32 code, u32 line) {
    for (;;) hook_stop(code, line);
}

u32 xenos_id;

static uint32_t xenos_read32(int reg) { return hook_read((u32)reg); }
static void xenos_write32(int reg, uint32_t val) { hook_write((u32)reg, val); }
static void udelay(int microseconds) { (void)microseconds; }
static void print(const char *format, ...) { (void)format; }

static void *Xe_pAlloc(struct XenosDevice *xe, u32 *phys, int size, int align) {
    (void)xe;
    (void)size;
    (void)align;
    *phys = block_bus;
    return block;
}

static void Xe_pSyncToDevice(struct XenosDevice *xe, volatile void *data, int len) {
    (void)xe;
    (void)data;
    (void)len;
}

static void Xe_pSyncFromDevice(struct XenosDevice *xe, volatile void *data, int len) {
    (void)xe;
    (void)data;
    (void)len;
}

static void Xe_pDebugSync(struct XenosDevice *xe) {
    (void)xe;
    hook_sync();
}

void *memcpy(void *to, const void *from, __SIZE_TYPE__ count) {
    volatile u8 *d = to;
    const volatile u8 *s = from;
    while (count--) *d++ = *s++;
    return to;
}

void *memset(void *to, int value, __SIZE_TYPE__ count) {
    volatile u8 *d = to;
    while (count--) *d++ = (u8)value;
    return to;
}

#define r32(o) hook_read(o)
#define w32(o, v) hook_write((o), (v))
#define rput32(d) hook_put(d);
#define printf print
#define assert(x) do { if (!(x)) leave(2, __LINE__); } while (0)
#define abort() leave(3, __LINE__)
#define Xe_Fatal(xe, ...) leave(4, __LINE__)

#include "edram_body.inc"

void ref_hooks(u32 (*read)(u32), void (*write)(u32, u32), void (*put)(u32), void (*sync)(void),
               void (*stop)(u32, u32)) {
    hook_read = read;
    hook_write = write;
    hook_put = put;
    hook_sync = sync;
    hook_stop = stop;
}

/* Returns only when edram_init returned. A failed assert (2), abort (3) and
 * Xe_Fatal (4), the numbers the kernel uses, go to the stop function with
 * the line of edram.c they happened at. */
void ref_run(u8 *memory, u32 bus, u32 chip) {
    static struct XenosDevice device;
    block = memory;
    block_bus = bus;
    xenos_id = chip;
    edram_init(&device);
}

u32 ref_id(void) { return edram_id; }
