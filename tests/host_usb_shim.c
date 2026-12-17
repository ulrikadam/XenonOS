/* PC test harness only: never part of the kernel image. */
#include "usb.h"
#include "fat.h"
#include "app.h"
#include "sound.h"
#include "enet.h"
#include "dvd.h"

static u32 (*read_hook)(u32);
static void (*write_hook)(u32, u32);
static void (*delay_hook)(u32);

void xo_test_set_hooks(u32 (*r)(u32), void (*w)(u32, u32), void (*d)(u32)) {
    read_hook = r;
    write_hook = w;
    delay_hook = d;
}

u32 xo_mmio_read32le(u32 address) { return read_hook(address); }
void xo_mmio_write32le(u32 address, u32 value) { write_hook(address, value); }
void xo_delay_ms(u32 milliseconds) { delay_hook(milliseconds); }
/* V1.62.1: the eighths of a millisecond between two readings of the controller's port (kernel/smc.c): counted. */
static u32 eighths;
void xo_delay_eighth(void) { eighths++; }
u32 xo_test_eighths(void) { return eighths; }
/* Byte-wide registers have their own pair of hooks. The four bytes of a
 * data word are given to the 32-bit hooks first byte lowest, like every
 * other register value of the simulator. */
static u32 (*read8_hook)(u32);
static void (*write8_hook)(u32, u32);
void xo_test_set_hooks8(u32 (*r)(u32), void (*w)(u32, u32)) {
    read8_hook = r;
    write8_hook = w;
}
static u32 swap(u32 v) { return (v >> 24) | ((v >> 8) & 0xff00u) | ((v << 8) & 0xff0000u) | (v << 24); }
u32 xo_mmio_read8(u32 address) { return read8_hook ? read8_hook(address) & 0xffu : 0xffu; }
void xo_mmio_write8(u32 address, u32 value) { if (write8_hook) write8_hook(address, value & 0xffu); }
u32 xo_mmio_read32be(u32 address) { return swap(read_hook(address)); }
u32 xo_mmio_read64be_low(u32 address) { return read_hook(address); }     /* M113: the hook gives the low half. */
void xo_mmio_write32be(u32 address, u32 value) { write_hook(address, swap(value)); }
/* Fake bus address of the pool; the simulator maps it back to PC memory. */
u32 xo_bus_address(const void *memory) {
    const u8 *p = memory;
    if (p >= xo_sound_buffer && p < xo_sound_buffer + XO_SOUND_BUFFER_BYTES)
        return 0x00300000u + (u32)(p - xo_sound_buffer);
    if (p >= xo_sound_table && p < xo_sound_table + 256)
        return 0x00320000u + (u32)(p - xo_sound_table);
    if (p >= xo_enet_memory && p < xo_enet_memory + XO_ENET_MEMORY_BYTES)
        return 0x00500000u + (u32)(p - xo_enet_memory);
    return 0x00180000u + (u32)(p - xo_usb_pool);
}
u8 *xo_test_sound_buffer(void) { return xo_sound_buffer; }
u8 *xo_test_sound_table(void) { return xo_sound_table; }
/* No CPU cache to manage on the PC; calls are counted for the tests. V1.42.1: and told to the simulator, when
 * it asks: a flush is the moment the kernel's writes reach the memory a controller reads. */
static u32 sync_calls;
static void (*sync_hook)(u32, u32);
void xo_test_set_sync_hook(void (*hook)(u32, u32)) { sync_hook = hook; }
void xo_dma_sync(const void *memory, u32 bytes) {
    sync_calls++;
    if (sync_hook) sync_hook(xo_bus_address(memory), bytes);
}
/* V1.42.1: the first words of the memory, as a test says they are. */
static u32 low_words[4];
void xo_test_set_low(const u32 *words) { for (u32 i = 0; i < 4u; ++i) low_words[i] = words ? words[i] : 0; }
void xo_ram_low(u32 out[4]) { for (u32 i = 0; i < 4u; ++i) out[i] = low_words[i]; }
u32 xo_test_sync_calls(void) { return sync_calls; }
u8 *xo_test_pool(void) { return xo_usb_pool; }
u32 xo_test_fat_bytes(void) { return (u32)sizeof(struct xo_fat); }

/* Program area: PC memory standing in for 0x00400000-0x007fffff, with
 * 16 guard bytes on each side that the loader must never touch. */
static u8 app_window[XO_APP_END - XO_APP_BASE + 32], app_second[XO_APP_END - XO_APP_BASE + 32];
static u32 flush_calls;
u8 *xo_app_memory(u32 address, u32 bytes) {
    u32 size = XO_APP_END - XO_APP_BASE;
    if (address >= XO_APP_SECOND && address - XO_APP_SECOND <= size && bytes <= size - (address - XO_APP_SECOND))
        return app_second + 16 + (address - XO_APP_SECOND);
    if (address < XO_APP_BASE || address > XO_APP_END || bytes > XO_APP_END - address) return 0;
    return app_window + 16 + (address - XO_APP_BASE);
}
u8 *xo_test_app_second(void) { return app_second; }
void xo_flush_code(u32 address, u32 bytes) {
    (void)address;
    (void)bytes;
    flush_calls++;
}
u8 *xo_test_app_window(void) { return app_window; }
u32 xo_test_flush_calls(void) { return flush_calls; }
u8 *xo_test_enet_memory(void) { return xo_enet_memory; }

/* kernel/main.c provides this from its clocks; here a counter is enough to
 * make every call different. */
void xo_wifi_entropy(u8 out[16]) {
    static u32 calls;
    ++calls;
    for (u32 i = 0; i < 16u; ++i) out[i] = (u8)(calls * 37u + i * 11u);
}

u32 xo_test_wifi_ticks;
void xo_wifi_tick(void) { ++xo_test_wifi_ticks; }

/* The PC's compiler asks for this symbol as soon as a file computes with
 * floating point (kernel/xe_draw.c does); its C library is not linked here. */
int _fltused = 0;

/* The table of segments of kernel/vm.c, for tests/test_vm.py. */
extern const unsigned int xo_vm_table[16];
const unsigned int *xo_test_vm_table(void) { return xo_vm_table; }
extern unsigned int xo_vm_tables[8][16], xo_vm_user_pages[2][4096];
extern volatile unsigned int xo_vm_program[8];
unsigned int *xo_test_vm_program(void) { return (unsigned int *)xo_vm_program; }
unsigned int *xo_test_vm_tables(void) { return &xo_vm_tables[0][0]; }
unsigned int *xo_test_vm_user_pages(void) { return &xo_vm_user_pages[0][0]; }

/* Stand-ins for arch/powerpc/wide.S, for tests/test_wide.py: the same
 * effect, the blocks counted, wrong addresses noted, and three faults on
 * demand (1: a word wrong, 2: a word written too far, 3: a block missed). */
static u32 wide_blocks, wide_wrong, wide_fault;
void xo_test_wide_reset(void) { wide_blocks = wide_wrong = wide_fault = 0; }
u32 xo_test_wide_blocks(void) { return wide_blocks; }
u32 xo_test_wide_wrong(void) { return wide_wrong; }
void xo_test_wide_fault(u32 fault) { wide_fault = fault; }
static void wide_run(volatile u32 *to, const u32 *from, u32 blocks, u32 value) {
    wide_blocks += blocks;
    if ((__UINTPTR_TYPE__)to & 7u || (from && (__UINTPTR_TYPE__)from & 7u)) ++wide_wrong;
    if (!blocks) return;
    u32 done = wide_fault == 3u ? blocks - 1u : blocks;
    for (u32 i = 0; i < done * 32u; ++i) to[i] = from ? from[i] : value;
    if (wide_fault == 1u) to[5] ^= 1u;
    if (wide_fault == 2u) to[blocks * 32u] ^= 1u;
}
void xo_wide_copy(volatile u32 *to, const u32 *from, u32 blocks) { wide_run(to, from, blocks, 0); }
void xo_wide_fill(volatile u32 *to, u32 blocks, u32 value) { wide_run(to, 0, blocks, value); }
/* V1.9.0: the vector unit's, counted apart; a wrong address (not a multiple of 16) counted too. */
static u32 vmx_blocks, vmx_wrong;
u32 xo_test_vmx_blocks(void) { return vmx_blocks; }
u32 xo_test_vmx_wrong(void) { return vmx_wrong; }
static void vmx_run(volatile u32 *to, const u32 *from, u32 blocks, u32 value) {
    vmx_blocks += blocks;
    if ((__UINTPTR_TYPE__)to & 15u || (from && (__UINTPTR_TYPE__)from & 15u)) ++vmx_wrong;
    if (!blocks) return;
    u32 done = wide_fault == 3u ? blocks - 1u : blocks;
    for (u32 i = 0; i < done * 32u; ++i) to[i] = from ? from[i] : value;
    if (wide_fault == 1u) to[5] ^= 1u;
    if (wide_fault == 2u) to[blocks * 32u] ^= 1u;
}
void xo_vmx_copy(volatile u32 *to, const u32 *from, u32 blocks) { vmx_run(to, from, blocks, 0); }
void xo_vmx_fill(volatile u32 *to, u32 blocks, u32 value) { vmx_run(to, 0, blocks, value); }
