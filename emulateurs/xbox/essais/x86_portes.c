/* XBOX.XOA (GPL-2.0): the doors of the processor's own bench (essai_x86.py): x86.c, x87.c and sse.c alone.
 *
 * Built by essai_x86.py into build/x86/x86.dll with Zig and driven from Python (ctypes). It holds the machine's
 * struct, its memory and its page table, and stands for the other parts the processor calls: its own mem_read and
 * mem_write (the page table walked; a missing page or a write to a read-only one: a page fault left pending, as mem.c
 * does; a device's page: its bytes kept as written and read back), mem_host, the ports (recorded) and kernel_call
 * (recorded; EAX 0x4B000000 | its number, then a return as a stdcall without arguments; the number 0xFFFF ends the
 * run with XBOX_STOP_KERNEL; 0x0FFE, after m_kernel_alias, changes the page table under the running code). A device
 * access records what x->cpu and x->cycles held then (m_device_seen), and may set x->stop (m_device_stop).
 * PC only: it may use the C library. */
#include <string.h>
#include "xbox.h"

#define OUT __declspec(dllexport)

static struct xbox box;
static u8 ram[XBOX_RAM_BYTES];
static u32 pages[XBOX_PAGE_ENTRIES];
#define X (&box)

/* ---------------------------------------------------------------- the memory */
static u32 next_frame = 0x00100000u;                 /* the RAM pages given out (the first MiB kept for nothing) */
static u32 case_frames;                              /* 1 once the cases' pages are mapped (kept from case to case) */

#define DEVICE_BYTES 8192u
static u32 device_at[DEVICE_BYTES];                  /* a device's bytes as written (address + 1; 0: free) */
static u8 device_byte[DEVICE_BYTES];
static u32 device_reads, device_writes;
static u32 device_seen[3];                           /* at the last device access: x->cpu.eip, x->cpu.eflags, x->cycles */
static u32 device_stop;                              /* not 0: a device write sets x->stop to it */

static void page_fault(struct xbox *x, u32 va, u32 present, u32 write) {
    if (x->fault.pending) return;                    /* the first one of the instruction is kept */
    x->fault.pending = 1;
    x->fault.vector = X86_PF_FAULT;
    x->fault.code = (present ? 1u : 0u) | (write ? 2u : 0u);
    x->fault.address = va;
}
static u32 device_get(u32 va) {
    for (u32 i = 0; i < DEVICE_BYTES; ++i)
        if (device_at[i] == va + 1u) return device_byte[i];
    return 0;
}
static void device_put(u32 va, u32 v) {
    u32 free_slot = DEVICE_BYTES;
    for (u32 i = 0; i < DEVICE_BYTES; ++i) {
        if (device_at[i] == va + 1u) {
            device_byte[i] = (u8)v;
            return;
        }
        if (!device_at[i] && free_slot == DEVICE_BYTES) free_slot = i;
    }
    if (free_slot < DEVICE_BYTES) {
        device_at[free_slot] = va + 1u;
        device_byte[free_slot] = (u8)v;
    }
}

u32 mem_read(struct xbox *x, u32 va, u32 bytes) {
    u32 v = 0, device = 0;
    for (u32 i = 0; i < bytes; ++i) {
        u32 a = va + i, e = x->pages[a >> 12], b;
        if (!(e & XBOX_PTE_PRESENT)) {
            page_fault(x, a, 0, 0);
            return 0;
        }
        if (e & XBOX_PTE_DEVICE) {
            b = device_get(a);
            device = 1;
        } else {
            b = x->ram[(e & XBOX_PTE_RAM_FRAME) | (a & 0xFFFu)];
        }
        v |= b << (8u * i);
    }
    if (device) {
        device_reads++;
        device_seen[0] = x->cpu.eip;
        device_seen[1] = x->cpu.eflags;
        device_seen[2] = (u32)x->cycles;
    }
    return v;
}

void mem_write(struct xbox *x, u32 va, u32 bytes, u32 value) {
    u32 device = 0;
    for (u32 i = 0; i < bytes; ++i) {                /* all the pages checked first: nothing written on a fault */
        u32 a = va + i, e = x->pages[a >> 12];
        if (!(e & XBOX_PTE_PRESENT)) {
            page_fault(x, a, 0, 1);
            return;
        }
        if (!(e & XBOX_PTE_DEVICE) && !(e & XBOX_PTE_WRITE)) {
            page_fault(x, a, 1, 1);
            return;
        }
    }
    for (u32 i = 0; i < bytes; ++i) {
        u32 a = va + i, e = x->pages[a >> 12], b = (value >> (8u * i)) & 0xFFu;
        if (e & XBOX_PTE_DEVICE) {
            device_put(a, b);
            device = 1;
        } else {
            x->ram[(e & XBOX_PTE_RAM_FRAME) | (a & 0xFFFu)] = (u8)b;
        }
    }
    if (device) {
        device_writes++;
        device_seen[0] = x->cpu.eip;
        device_seen[1] = x->cpu.eflags;
        device_seen[2] = (u32)x->cycles;
        if (device_stop) x->stop = device_stop;
    }
}

u8 *mem_host(struct xbox *x, u32 va, u32 write) {
    u32 e = x->pages[va >> 12];
    if ((e & (XBOX_PTE_PRESENT | XBOX_PTE_RAM)) != (XBOX_PTE_PRESENT | XBOX_PTE_RAM)) return 0;
    if (write && ((e & (XBOX_PTE_WRITE | XBOX_PTE_CODE)) != XBOX_PTE_WRITE)) return 0;
    return x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu));
}

/* ---------------------------------------------------------------- the ports */
#define PORT_LOG 256u
static u32 port_log[PORT_LOG][4];                    /* 0 read 1 write, the port, its size, the value */
static u32 port_count, port_value = 0x12345678u;

u32 mem_port_read(struct xbox *x, u32 port, u32 bytes) {
    u32 v = bytes == 1u ? port_value & 0xFFu : bytes == 2u ? port_value & 0xFFFFu : port_value;
    (void)x;
    if (port_count < PORT_LOG) {
        port_log[port_count][0] = 0;
        port_log[port_count][1] = port;
        port_log[port_count][2] = bytes;
        port_log[port_count][3] = v;
    }
    port_count++;
    return v;
}
void mem_port_write(struct xbox *x, u32 port, u32 bytes, u32 value) {
    (void)x;
    if (port_count < PORT_LOG) {
        port_log[port_count][0] = 1;
        port_log[port_count][1] = port;
        port_log[port_count][2] = bytes;
        port_log[port_count][3] = value;
    }
    port_count++;
}

/* ---------------------------------------------------------------- the kernel */
#define KERNEL_LOG 256u
static u32 kernel_log[KERNEL_LOG][3];                /* its number, EIP then, x->cycles then (low) */
static u32 kernel_count, kernel_add_cycles, kernel_alias;    /* 0x0FFE: the return page sees kernel_alias's frame */

u32 kernel_call(struct xbox *x, u32 number) {
    u32 sp = x->cpu.r[X86_ESP];
    if (kernel_count < KERNEL_LOG) {
        kernel_log[kernel_count][0] = number;
        kernel_log[kernel_count][1] = x->cpu.eip;
        kernel_log[kernel_count][2] = (u32)x->cycles;
    }
    kernel_count++;
    x->cpu.r[X86_EAX] = 0x4B000000u | number;
    x->cpu.eip = mem_read(x, sp, 4);
    x->cpu.r[X86_ESP] = sp + 4u;
    x->cycles += kernel_add_cycles;
    if (number == 0x0FFEu && kernel_alias) {                 /* the page table changed under the running code */
        x->pages[x->cpu.eip >> 12] = x->pages[kernel_alias >> 12];
        x->mem.generation++;
    }
    return number == 0xFFFFu ? (u32)XBOX_STOP_KERNEL : 0u;
}

/* ---------------------------------------------------------------- the pages */
/* kind 0: RAM, read and write; 1: RAM read only; 2: a device's page; 3: none; 4: RAM read and write, holding code
 * (XBOX_PTE_CODE: written only through mem_write). Fresh RAM pages are zeros. */
static void map(u32 va, u32 count, u32 kind) {
    for (u32 i = 0; i < count; ++i) {
        u32 at = ((va >> 12) + i) & (XBOX_PAGE_ENTRIES - 1u), frame;
        if (kind == 3u) {
            pages[at] = 0;
            continue;
        }
        if (kind == 2u) {
            pages[at] = ((at << 12) & XBOX_PTE_FRAME) | XBOX_PTE_PRESENT | XBOX_PTE_DEVICE;
            continue;
        }
        frame = next_frame;
        next_frame = next_frame + XBOX_PAGE < XBOX_RAM_BYTES ? next_frame + XBOX_PAGE : 0x00100000u;
        memset(ram + frame, 0, XBOX_PAGE);
        pages[at] = frame | XBOX_PTE_PRESENT | XBOX_PTE_RAM | (kind == 1u ? 0u : XBOX_PTE_WRITE) |
                    (kind == 4u ? XBOX_PTE_CODE : 0u);
    }
    box.mem.generation++;
}

OUT void m_start(void) {
    memset(&box, 0, sizeof(box));
    memset(pages, 0, sizeof(pages));
    memset(device_at, 0, sizeof(device_at));
    box.ram = ram;
    box.pages = pages;
    next_frame = 0x00100000u;
    case_frames = 0;
    device_reads = device_writes = port_count = kernel_count = kernel_add_cycles = kernel_alias = device_stop = 0;
    port_value = 0x12345678u;
    x86_reset(X);
}
OUT void m_map(u32 va, u32 count, u32 kind) { map(va, count, kind); }

/* Guest bytes through the page table (RAM pages only): 1 when all were there. */
OUT u32 m_put(u32 va, const u8 *in, u32 n) {
    for (u32 i = 0; i < n; ++i) {
        u32 a = va + i, e = pages[a >> 12];
        if ((e & (XBOX_PTE_PRESENT | XBOX_PTE_RAM)) != (XBOX_PTE_PRESENT | XBOX_PTE_RAM)) return 0;
        ram[(e & XBOX_PTE_RAM_FRAME) | (a & 0xFFFu)] = in[i];
    }
    return 1;
}
OUT u32 m_get(u32 va, u8 *out, u32 n) {
    for (u32 i = 0; i < n; ++i) {
        u32 a = va + i, e = pages[a >> 12];
        if ((e & (XBOX_PTE_PRESENT | XBOX_PTE_RAM)) != (XBOX_PTE_PRESENT | XBOX_PTE_RAM)) return 0;
        out[i] = ram[(e & XBOX_PTE_RAM_FRAME) | (a & 0xFFFu)];
    }
    return 1;
}

/* Registers: 0-7 EAX-EDI, 8 EIP, 9 EFLAGS, 10 FS base, 11 GS base, 12-17 the selectors ES CS SS DS FS GS, 18 FCW,
 * 19 FSW, 20 the empty registers, 21 MXCSR, 22 the registers kept as 80-bit images (raw_live). */
static u32 *reg_slot(u32 i) {
    struct x86 *c = &box.cpu;
    if (i < 8u) return &c->r[i];
    switch (i) {
    case 8: return &c->eip;
    case 9: return &c->eflags;
    case 10: return &c->fs_base;
    case 11: return &c->gs_base;
    case 18: return &c->fcw;
    case 19: return &c->fsw;
    case 20: return &c->fpu_empty;
    case 21: return &c->mxcsr;
    case 22: return &c->raw_live;
    default: return i >= 12u && i < 18u ? &c->sreg[i - 12u] : 0;
    }
}
OUT u32 m_reg(u32 i) {
    u32 *s = reg_slot(i);
    return s ? *s : 0;
}
OUT void m_set_reg(u32 i, u32 v) {
    u32 *s = reg_slot(i);
    if (s) *s = v;
}
OUT void m_thread(u32 eip, u32 esp, u32 fs_base) { x86_thread_state(&box.cpu, eip, esp, fs_base); }
OUT void m_fx(u8 *out) { x86_fx_save(&box.cpu, out); }
OUT void m_set_fx(const u8 *in) { x86_fx_load(&box.cpu, in); }
OUT u32 m_run(u32 n) { return x86_run(X, n); }
OUT void m_stop(u32 v) { box.stop = v; }

/* 0-4 x->fault (pending, vector, code, address, eip), 5 x->executed, 6-7 x->cycles (low, high), 8 x->stop,
 * 9-12 CR0 CR2 CR3 CR4, 13 the devices' reads, 14 their writes, 15 the kernel's calls, 16 the ports' accesses,
 * 17 + i: x->sys.counts[i] (i < 16), 33 the MSRs kept, 34 the memory's generation. */
OUT u32 m_info(u32 n) {
    struct xbox *x = X;
    switch (n) {
    case 0: return x->fault.pending;
    case 1: return x->fault.vector;
    case 2: return x->fault.code;
    case 3: return x->fault.address;
    case 4: return x->fault.eip;
    case 5: return x->executed;
    case 6: return (u32)x->cycles;
    case 7: return (u32)(x->cycles >> 32);
    case 8: return x->stop;
    case 9: return x->sys.cr0;
    case 10: return x->sys.cr2;
    case 11: return x->sys.cr3;
    case 12: return x->sys.cr4;
    case 13: return device_reads;
    case 14: return device_writes;
    case 15: return kernel_count;
    case 16: return port_count;
    case 33: return x->sys.msrs;
    case 34: return x->mem.generation;
    default: return n >= 17u && n < 33u ? x->sys.counts[n - 17u] : 0u;
    }
}
OUT void m_set_cycles(u32 lo, u32 hi) { box.cycles = ((u64)hi << 32) | lo; }
OUT void m_kernel_time(u32 add) { kernel_add_cycles = add; }
OUT u32 m_kernel(u32 i, u32 j) { return i < KERNEL_LOG && j < 3u ? kernel_log[i][j] : 0u; }
OUT u32 m_port(u32 i, u32 j) { return i < PORT_LOG && j < 4u ? port_log[i][j] : 0u; }
OUT void m_port_value(u32 v) { port_value = v; }
OUT u32 m_device(u32 va) { return device_get(va); }
OUT u32 m_device_seen(u32 i) { return i < 3u ? device_seen[i] : 0u; }
OUT void m_device_stop(u32 v) { device_stop = v; }
OUT void m_kernel_alias(u32 va) { kernel_alias = va; }

/* ---------------------------------------------------------------- the differential trial's cases */
#define CODE_PAGES 16u
#define DATA_LOW (X86_CASE_DATA_AT - 0x10000u)
#define DATA_PAGES 32u

static void case_pages(void) {
    if (!case_frames) {
        map(X86_CASE_CODE_AT, CODE_PAGES, 0);
        map(DATA_LOW, DATA_PAGES, 0);
        case_frames = 1;
    }
    for (u32 i = 0; i < CODE_PAGES; ++i) memset(ram + (pages[(X86_CASE_CODE_AT >> 12) + i] & XBOX_PTE_RAM_FRAME), 0, 4096);
    for (u32 i = 0; i < DATA_PAGES; ++i) memset(ram + (pages[(DATA_LOW >> 12) + i] & XBOX_PTE_RAM_FRAME), 0, 4096);
}

/* Each case run: the code at X86_CASE_CODE_AT and INT3 after it, data_in at X86_CASE_DATA_AT, the registers, the flags
 * (X86_CASE_EFLAGS_IN, IF), the x87/MMX/SSE state; then x86_run with its limit (0: 100 000), in one call or (one_by_one)
 * one instruction a call. Returns the cases run. */
OUT u32 m_cases(struct x86_case *cases, u32 n, u32 one_by_one) {
    struct xbox *x = X;
    if (!box.ram) m_start();
    for (u32 k = 0; k < n; ++k) {
        struct x86_case *c = &cases[k];
        u32 end = X86_CASE_CODE_AT + c->code_bytes, most = c->most ? c->most : 100000u, stop = XBOX_STOP_DONE, total = 0;
        u8 cc = 0xCC;
        if (c->code_bytes < 1u || c->code_bytes > X86_CASE_CODE) return k;
        case_pages();
        m_put(X86_CASE_CODE_AT, c->code, c->code_bytes);
        m_put(end, &cc, 1);
        m_put(X86_CASE_DATA_AT, c->data_in, X86_CASE_DATA);
        x86_thread_state(&x->cpu, X86_CASE_CODE_AT, c->r_in[X86_ESP], 0);
        for (u32 i = 0; i < 8u; ++i) x->cpu.r[i] = c->r_in[i];
        x->cpu.eflags = (c->eflags_in & X86_CASE_EFLAGS_IN) | 0x202u;
        x86_fx_load(&x->cpu, c->fx_in);
        x->fault.pending = 0;
        x->stop = 0;
        x->executed = 0;
        for (;;) {
            u32 left = most - total;
            stop = x86_run(x, one_by_one ? 1u : left);
            total += x->executed;
            if (stop != XBOX_STOP_DONE || total >= most) break;
        }
        for (u32 i = 0; i < 8u; ++i) c->r_out[i] = x->cpu.r[i];
        c->eflags_out = x->cpu.eflags;
        if (stop == XBOX_STOP_INT3 && x->cpu.eip == end + 1u) {
            c->eip_out = end;
            c->fault = 0;
            c->executed = total - 1u;
        } else if (stop == XBOX_STOP_INT3) {
            c->eip_out = x->cpu.eip - 1u;
            c->fault = 1u + X86_BP;
            c->executed = total;
        } else if (stop == XBOX_STOP_FAULT) {
            c->eip_out = x->fault.eip;
            c->fault = 1u + x->fault.vector;
            c->executed = total;
        } else if (stop == XBOX_STOP_DONE) {
            c->eip_out = x->cpu.eip;
            c->fault = 0xFFFFFFFFu;
            c->executed = total;
        } else {
            c->eip_out = x->cpu.eip;
            c->fault = 0x1000u | stop;                       /* HLT, the kernel: never in a differential case */
            c->executed = total;
        }
        m_get(X86_CASE_DATA_AT, c->data_out, X86_CASE_DATA);
        x86_fx_save(&x->cpu, c->fx_out);
    }
    return n;
}
