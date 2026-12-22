"""XBOX.XOA (GPL-2.0): the bench (essais/banc.py): the whole machine (src/*.c) built for the PC as a library with
Zig and driven from Python with ctypes, as PS1.XOA's bench; and the processor trial's native helper. Importing it
builds nothing.

    banc.ROOT, banc.OUT (build/), banc.ZIG
    banc.core(name="banc", optimise="-O2", defines=()) -> ctypes.CDLL
        the machine and its doors (below), in build/<name>.dll (the doors' C file in build/banc/<name>.c)
    banc.x86ref() -> path of build/x86ref.exe (built when it is missing or older than essais/x86ref.c or src/xbox.h)
    banc.x86ref_run(cases: bytes) -> bytes: struct x86_case given to x86ref.exe, given back filled
    banc.debug_text(lib) -> str: the DbgPrint text kept
    banc.picture(lib) -> a Pillow RGB image of what the screen shows, or None
    banc.run_iso(lib, path, frames=600) -> dict: m_start, m_disc, m_boot, then pictures until the machine ends (or
        waits for nothing that will come: XBOX_STUCK) or `frames` ran: its state, the end's reason and code, the text

The doors (32-bit numbers unless said):
    m_start()                      a new machine (64 MiB, the page table), without a disc
    m_disc(path: bytes) -> 1/0     an image file (an XISO or a whole disc's image) as its disc
    m_boot() -> XBOX_BOOT_*        default.xbe found, loaded, its main thread made
    m_run(cycles) -> state         xbox_run
    m_frame() -> state             xbox_run_frame
    m_info(n) -> u32               0 the state, 1 the end's reason, 2 its code, 3 its EIP, 4 its address, 5 its thread,
                                   6 pictures, 7 threads alive, 8 kernel calls, 9-10 instructions run by every thread
                                   (low, high word), 11-12 cycles (low, high), 13 the current thread, 14 the missing
                                   exports called, 15 the timers refused (table full), 16 the DPCs refused
    m_debug(out, room) -> n        the DbgPrint text kept (the newest `room` bytes at most, oldest first); m_debug_total()
    m_display(six: u32[6]) -> 1/0  xbox_display: physical address, width, height, pitch, format, bytes a point
    m_ram() -> u8*                 the physical memory; m_get(va, out, n) / m_put(va, data, n) -> 1/0
    m_reg(i) -> u32                the current thread: 0-7 EAX...EDI, 8 EIP, 9 EFLAGS, 10 FS's base; m_set_reg(i, v)
    m_call(number) -> u32          kernel_call on the current state (the kernel tried without the processor)
    m_alloc(bytes) -> va           the kernel's memory (mem_system_alloc), for the trials
    m_calls(ordinal) -> u32        an export's calls; m_missing(i) -> u32 the missing ones called
    m_xbe(n) -> u32                0 kind of keys, 1 base, 2 image bytes, 3 entry, 4 kernel table, 5 title, 6 sections,
                                   7 libraries, 8 thunks resolved, 9 error, 10 TLS, 11 stack bytes
    m_thread(i, n) -> u32          0 state, 1 number, 2 priority, 3 EIP, 4 ESP, 5 instructions (low word)
    m_pad(i, buttons, triggers, lx, ly, rx, ry)
                                   pad i (0-3) present: buttons' bits 0-7 XBOX_PAD_UP...RIGHT_THUMB, bits 16-21 the
                                   analog buttons A, B, X, Y, BLACK, WHITE pressed (255); triggers: left | right << 8
    m_iso_open() -> 1/0            xiso_open on the disc m_disc gave (the file system alone, without booting)
    m_iso_info(n) -> u32           0 found, 1 partition, 2-3 its offset (low, high), 4 host reads, 5 short reads,
                                   6-7 bytes read, 8 the root's sector, 9 its bytes
    m_iso_find(path, four, name)   xiso_find from the root: four = sector, bytes, attributes, name's bytes; name (256)
    m_iso_list(path, cursor, four, name)   xiso_list of the directory at path, *cursor from 0
    m_iso_read(path, offset, out, n) / m_iso_read_guest(path, offset, va, n) -> bytes given
    m_cases(cases, n, one_by_one) -> n     struct x86_case run by the whole machine (as essais/x86_portes.c does)
banc.iso_find(lib, path) / banc.iso_list(lib, path) / banc.iso_read(lib, path, offset, n): the same from Python
"""
import ctypes
import os
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)
OUT = ROOT / "build"
SRC = ROOT / "src"

# src/xbox.h's numbers the trials need.
XBOX_RAM_BYTES = 64 << 20
XBOX_DEBUG_BYTES = 4096
XBOX_OFF, XBOX_RUNNING, XBOX_STUCK, XBOX_ENDED = 0, 1, 2, 3
END_NAMES = ["AUCUNE", "RETOUR", "FILS FINIS", "FAUTE", "ARRET DU NOYAU", "FONCTION MANQUANTE", "INT3", "DEMARRAGE"]
XBOX_END_NONE, XBOX_END_RETURN, XBOX_END_THREADS, XBOX_END_FAULT, XBOX_END_BUGCHECK, XBOX_END_MISSING, \
    XBOX_END_INT3, XBOX_END_BOOT = range(8)
BOOT_NAMES = ["OK", "PAS DE DISQUE", "PAS DE VOLUME", "PAS DE DEFAULT.XBE", "XBE REFUSE", "PAS DE MEMOIRE"]
FMT_A1R5G5B5, FMT_R5G6B5, FMT_A8R8G8B8, FMT_X1R5G5B5, FMT_X8R8G8B8 = 0x10, 0x11, 0x12, 0x1C, 0x1E
XBOX_CPU_HZ = 733333333
# The processor's differential trial (struct x86_case): its size and where its fields are.
X86_CASE_BYTES = 3404
X86_CASE_CODE_AT = 0x30000000
X86_CASE_DATA_AT = 0x30100000
X86_CASE = {"code_bytes": 0, "most": 4, "r_in": 8, "eflags_in": 40, "code": 44, "data_in": 284, "fx_in": 1308,
            "r_out": 1820, "eflags_out": 1852, "eip_out": 1856, "fault": 1860, "executed": 1864, "data_out": 1868,
            "fx_out": 2892}
# x86ref's own fault values (besides 0 and 1 + a vector): an exception of another kind, a case stopped after 2 s,
# and (given here) a case that killed the helper (its stack left no room for Windows' exception frame).
X86_FAULT_OTHER, X86_FAULT_ENDLESS, X86_FAULT_HELPER_DIED = 0x100, 0xFFFFFFFF, 0xFFFFFFFE

DOORS = r'''/* XBOX.XOA (GPL-2.0): the bench's doors into the whole machine. Written by essais/banc.py (core()): never
 * edited by hand. */
#include <stdio.h>
#include <time.h>
#include "xbox.h"
#define OUT __declspec(dllexport)

static struct xbox machine;
static u8 ram[XBOX_RAM_BYTES];
static u32 pages[XBOX_PAGE_ENTRIES];
static FILE *disc;
static u64 disc_size;

/* The host: the disc's bytes from the file m_disc opened; the time of day from the PC. */
static u32 host_disc_read(void *self, u64 offset, void *out, u32 bytes) {
    (void)self;
    if (!disc || !out || offset >= disc_size) return 0;
    if ((u64)bytes > disc_size - offset) bytes = (u32)(disc_size - offset);
    if (_fseeki64(disc, (long long)offset, SEEK_SET)) return 0;
    return (u32)fread(out, 1, bytes, disc);
}
static u32 host_utc(void *self) {
    (void)self;
    return (u32)time(0);
}

static u32 cases_ready;                 /* m_cases: its windows made in this machine (below) */

OUT void m_start(void) {
    struct xbox_host host;
    cases_ready = 0;
    if (disc) fclose(disc);
    disc = 0;
    disc_size = 0;
    host.self = 0;
    host.disc_read = host_disc_read;
    host.disc_bytes = 0;
    host.utc = host_utc;
    xbox_start(&machine, ram, pages, &host);
}
OUT u32 m_disc(const char *path) {
    if (disc) fclose(disc);
    disc = path && path[0] ? fopen(path, "rb") : 0;
    disc_size = 0;
    if (disc && !_fseeki64(disc, 0, SEEK_END)) {
        long long n = _ftelli64(disc);
        disc_size = n > 0 ? (u64)n : 0u;
    }
    machine.host.self = 0;
    machine.host.disc_read = host_disc_read;
    machine.host.disc_bytes = disc ? disc_size : 0u;
    machine.host.utc = host_utc;
    return disc != 0;
}
OUT u32 m_boot(void) { return xbox_boot(&machine); }
OUT u32 m_run(u32 cycles) { return xbox_run(&machine, cycles); }
OUT u32 m_frame(void) { return xbox_run_frame(&machine); }
static u64 instructions(void) {
    u64 all = 0;
    for (u32 i = 0; i < XBOX_THREADS; ++i) all += machine.k.thread[i].instructions;
    return all;
}
OUT u32 m_info(u32 n) {
    switch (n) {
    case 0: return machine.state;
    case 1: return machine.end.reason;
    case 2: return machine.end.code;
    case 3: return machine.end.eip;
    case 4: return machine.end.address;
    case 5: return machine.end.thread;
    case 6: return machine.frames;
    case 7: return machine.k.alive;
    case 8: return machine.k.calls_total;
    case 9: return (u32)instructions();
    case 10: return (u32)(instructions() >> 32);
    case 11: return (u32)machine.cycles;
    case 12: return (u32)(machine.cycles >> 32);
    case 13: return machine.k.current;
    case 14: return machine.k.missing_count;
    case 15: return machine.k.timers_refused;
    case 16: return machine.k.dpcs_refused;
    default: return 0;
    }
}
OUT u32 m_debug(char *out, u32 room) {
    u32 total = machine.k.debug_total, kept = total < XBOX_DEBUG_BYTES ? total : XBOX_DEBUG_BYTES, first;
    if (!out) return 0;
    if (kept > room) kept = room;
    first = total - kept;
    for (u32 i = 0; i < kept; ++i) out[i] = machine.k.debug[(first + i) % XBOX_DEBUG_BYTES];
    return kept;
}
OUT u32 m_debug_total(void) { return machine.k.debug_total; }
OUT u32 m_display(u32 *six) {
    struct xbox_display d = {0, 0, 0, 0, 0, 0};
    u32 shown = xbox_display(&machine, &d);
    six[0] = d.phys;
    six[1] = d.width;
    six[2] = d.height;
    six[3] = d.pitch;
    six[4] = d.format;
    six[5] = d.bytes;
    return shown;
}
OUT u8 *m_ram(void) { return ram; }
OUT u32 m_get(u32 va, void *out, u32 n) { return mem_get(&machine, va, out, n); }
OUT u32 m_put(u32 va, const void *in, u32 n) { return mem_put(&machine, va, in, n); }
OUT u32 m_reg(u32 i) {
    if (i < 8u) return machine.cpu.r[i];
    return i == 8u ? machine.cpu.eip : i == 9u ? machine.cpu.eflags : i == 10u ? machine.cpu.fs_base : 0u;
}
OUT void m_set_reg(u32 i, u32 v) {
    if (i < 8u) machine.cpu.r[i] = v;
    else if (i == 8u) machine.cpu.eip = v;
    else if (i == 9u) machine.cpu.eflags = v;
    else if (i == 10u) machine.cpu.fs_base = v;
}
OUT u32 m_call(u32 number) { return kernel_call(&machine, number); }
OUT u32 m_alloc(u32 bytes) { return mem_system_alloc(&machine, bytes, XBOX_PAGE_READWRITE); }
OUT u32 m_calls(u32 ordinal) { return ordinal < XBOX_TRAPS ? machine.k.calls[ordinal] : 0u; }
OUT u32 m_missing(u32 i) { return i < XBOX_MISSING ? machine.k.missing[i] : 0u; }
OUT u32 m_xbe(u32 n) {
    const struct xbox_xbe *b = &machine.xbe;
    switch (n) {
    case 0: return b->kind;
    case 1: return b->base;
    case 2: return b->image_bytes;
    case 3: return b->entry;
    case 4: return b->thunk;
    case 5: return b->title_id;
    case 6: return b->sections;
    case 7: return b->libraries;
    case 8: return b->imports;
    case 9: return b->error;
    case 10: return b->tls;
    case 11: return b->stack_bytes;
    default: return 0;
    }
}
OUT u32 m_thread(u32 i, u32 n) {
    const struct xbox_thread *t;
    const struct x86 *c;
    if (i >= XBOX_THREADS) return 0;
    t = &machine.k.thread[i];
    c = i == machine.k.current ? &machine.cpu : &t->cpu;
    switch (n) {
    case 0: return t->state;
    case 1: return t->id;
    case 2: return (u32)t->priority;
    case 3: return c->eip;
    case 4: return c->r[X86_ESP];
    case 5: return (u32)t->instructions;
    default: return 0;
    }
}
/* ---- the disc's file system alone (xiso.c), after m_disc: the trials of essai_xiso.py */
OUT u32 m_iso_open(void) { return xiso_open(&machine); }
/* 0 found, 1 the partition's index, 2-3 its byte offset (low, high), 4 the host's reads, 5 those that gave less,
 * 6-7 the bytes read (low, high), 8 the root table's sector, 9 its bytes. */
OUT u32 m_iso_info(u32 n) {
    const struct xbox_disc *d = &machine.disc;
    switch (n) {
    case 0: return d->found;
    case 1: return d->partition;
    case 2: return (u32)d->base;
    case 3: return (u32)(d->base >> 32);
    case 4: return d->reads;
    case 5: return d->failures;
    case 6: return (u32)d->bytes_read;
    case 7: return (u32)(d->bytes_read >> 32);
    case 8: return d->root.sector;
    case 9: return d->root.bytes;
    default: return 0;
    }
}
static void entry_out(const struct xbox_dirent *e, u32 *four, char *name) {
    four[0] = e->sector;
    four[1] = e->bytes;
    four[2] = e->attributes;
    four[3] = e->name_bytes;
    for (u32 i = 0; i <= XBOX_NAME_MOST; ++i) name[i] = e->name[i];
}
/* The entry at `path` (from the root): its sector, bytes, attributes, name's bytes, and its name (256 bytes). */
OUT u32 m_iso_find(const char *path, u32 *four, char *name) {
    struct xbox_dirent e;
    if (!xiso_find(&machine, 0, path, &e)) return 0;
    entry_out(&e, four, name);
    return 1;
}
/* The directory at `path`, entry after entry: *cursor from 0; 1 with the next one, 0 at the end (or no such
 * directory). */
OUT u32 m_iso_list(const char *path, u32 *cursor, u32 *four, char *name) {
    struct xbox_dirent dir, e;
    if (!xiso_find(&machine, 0, path, &dir) || !xiso_list(&machine, &dir, cursor, &e)) return 0;
    entry_out(&e, four, name);
    return 1;
}
/* The file at `path` from `offset`, at most n bytes, into out (the host's) or the guest's memory at va. */
OUT u32 m_iso_read(const char *path, u32 offset, void *out, u32 n) {
    struct xbox_dirent e;
    return xiso_find(&machine, 0, path, &e) ? xiso_read(&machine, &e, offset, out, n) : 0u;
}
OUT u32 m_iso_read_guest(const char *path, u32 offset, u32 va, u32 n) {
    struct xbox_dirent e;
    return xiso_find(&machine, 0, path, &e) ? xiso_read_guest(&machine, &e, offset, va, n) : 0u;
}

/* ---- the processor's differential cases run by the whole machine (essai_x86.py): the same as the processor's own
 * bench (essais/x86_portes.c) does, but in this machine's memory (mem.c: its page table, its fast and slow paths, its
 * faults). The code's window (16 pages at X86_CASE_CODE_AT) and the data's (32 pages from 64 KiB below
 * X86_CASE_DATA_AT, as x86ref keeps) are reserved and committed by mem_virtual_alloc in the user space, emptied before
 * each case; the code is followed by INT3. Returns the cases run. */
static u32 cases_pages(void) {
    u32 base = X86_CASE_CODE_AT, bytes = 16u * XBOX_PAGE;
    if (!cases_ready) {
        if (mem_virtual_alloc(&machine, &base, &bytes, XBOX_MEM_RESERVE | XBOX_MEM_COMMIT, XBOX_PAGE_EXECUTE_READWRITE))
            return 0;
        base = X86_CASE_DATA_AT - 0x10000u;
        bytes = 32u * XBOX_PAGE;
        if (mem_virtual_alloc(&machine, &base, &bytes, XBOX_MEM_RESERVE | XBOX_MEM_COMMIT, XBOX_PAGE_EXECUTE_READWRITE))
            return 0;
        cases_ready = 1;
    }
    return mem_fill(&machine, X86_CASE_CODE_AT, 0, 16u * XBOX_PAGE) &&
           mem_fill(&machine, X86_CASE_DATA_AT - 0x10000u, 0, 32u * XBOX_PAGE);
}
/* While the cases run, the page table holds only the two windows (it is kept aside, then put back): x86ref's process
 * and the processor's bench have nothing else at an address a case reaches by chance (the Xbox has its memory again
 * at 0x80000000, its devices at 0xFD000000...). */
static u32 kept_pages[XBOX_PAGE_ENTRIES];
static void cases_alone(u32 alone) {
    const u32 code = X86_CASE_CODE_AT >> 12, data = (X86_CASE_DATA_AT - 0x10000u) >> 12;
    if (alone) {
        for (u32 i = 0; i < XBOX_PAGE_ENTRIES; ++i) {
            kept_pages[i] = pages[i];
            if (i - code >= 16u && i - data >= 32u) pages[i] = 0;
        }
    } else {
        for (u32 i = 0; i < XBOX_PAGE_ENTRIES; ++i) pages[i] = kept_pages[i];
    }
    machine.mem.generation++;
}
static u32 cases_run(struct x86_case *cases, u32 n, u32 one_by_one);
OUT u32 m_cases(struct x86_case *cases, u32 n, u32 one_by_one) {
    u32 done;
    if (!cases_pages()) return 0;
    cases_alone(1);
    done = cases_run(cases, n, one_by_one);
    cases_alone(0);
    return done;
}
static u32 cases_run(struct x86_case *cases, u32 n, u32 one_by_one) {
    struct xbox *x = &machine;
    for (u32 k = 0; k < n; ++k) {
        struct x86_case *c = &cases[k];
        u32 end = X86_CASE_CODE_AT + c->code_bytes, most = c->most ? c->most : 100000u, stop = XBOX_STOP_DONE, total = 0;
        u8 cc = 0xCC;
        if (c->code_bytes < 1u || c->code_bytes > X86_CASE_CODE || !cases_pages()) return k;
        mem_put(x, X86_CASE_CODE_AT, c->code, c->code_bytes);
        mem_put(x, end, &cc, 1);
        mem_put(x, X86_CASE_DATA_AT, c->data_in, X86_CASE_DATA);
        x86_thread_state(&x->cpu, X86_CASE_CODE_AT, c->r_in[X86_ESP], 0);
        for (u32 i = 0; i < 8u; ++i) x->cpu.r[i] = c->r_in[i];
        x->cpu.eflags = (c->eflags_in & X86_CASE_EFLAGS_IN) | 0x202u;
        x86_fx_load(&x->cpu, c->fx_in);
        x->fault.pending = 0;
        x->stop = 0;
        x->executed = 0;
        for (;;) {
            stop = x86_run(x, one_by_one ? 1u : most - total);
            total += x->executed;
            if (stop != XBOX_STOP_DONE || total >= most) break;
        }
        for (u32 i = 0; i < 8u; ++i) c->r_out[i] = x->cpu.r[i];
        c->eflags_out = x->cpu.eflags;
        c->executed = total;
        if (stop == XBOX_STOP_INT3 && x->cpu.eip == end + 1u) {
            c->eip_out = end;
            c->fault = 0;
            c->executed = total - 1u;
        } else if (stop == XBOX_STOP_INT3) {
            c->eip_out = x->cpu.eip - 1u;
            c->fault = 1u + X86_BP;
        } else if (stop == XBOX_STOP_FAULT) {
            c->eip_out = x->fault.eip;
            c->fault = 1u + x->fault.vector;
        } else if (stop == XBOX_STOP_DONE) {
            c->eip_out = x->cpu.eip;
            c->fault = X86_CASE_FAULT_ENDLESS;
        } else {
            c->eip_out = x->cpu.eip;
            c->fault = 0x1000u | stop;                   /* HLT, the kernel: never in a differential case */
        }
        mem_get(x, X86_CASE_DATA_AT, c->data_out, X86_CASE_DATA);
        x86_fx_save(&x->cpu, c->fx_out);
    }
    return n;
}

OUT void m_pad(u32 i, u32 buttons, u32 triggers, s32 lx, s32 ly, s32 rx, s32 ry) {
    struct xbox_pad *p;
    if (i >= 4u) return;
    p = &machine.pad[i];
    p->present = 1;
    p->buttons = buttons & 0xFFu;
    for (u32 k = 0; k < 6u; ++k) p->analog[k] = ((buttons >> (16u + k)) & 1u) ? 255u : 0u;
    p->analog[XBOX_PAD_LEFT_TRIGGER] = (u8)triggers;
    p->analog[XBOX_PAD_RIGHT_TRIGGER] = (u8)(triggers >> 8);
    p->lx = (s16)lx;
    p->ly = (s16)ly;
    p->rx = (s16)rx;
    p->ry = (s16)ry;
}
'''


def _run(command):
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        sys.exit(" ".join(str(c) for c in command[:3]) + " ...\n" + r.stdout + r.stderr)
    return r


def core(name="banc", optimise="-O2", defines=()):
    """The machine as a library, with its doors (see above). `defines`: -D for every file (built then under its own
    `name`, so that two builds do not share a library)."""
    (OUT / "banc").mkdir(parents=True, exist_ok=True)
    doors = OUT / "banc" / (name + ".c")
    doors.write_text(DOORS, encoding="utf-8")
    sources = sorted(str(p) for p in SRC.glob("*.c"))
    _run([ZIG, "cc", "-shared", optimise, "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror", "-I", str(SRC),
          *["-D" + d for d in defines], str(doors), *sources, "-o", str(OUT / (name + ".dll"))])
    lib = ctypes.CDLL(str(OUT / (name + ".dll")))
    u32, s32 = ctypes.c_uint32, ctypes.c_int32
    doors_types = {
        "m_start": ([], None), "m_disc": ([ctypes.c_char_p], u32), "m_boot": ([], u32), "m_run": ([u32], u32),
        "m_frame": ([], u32), "m_info": ([u32], u32), "m_debug": ([ctypes.c_void_p, u32], u32),
        "m_debug_total": ([], u32), "m_display": ([ctypes.POINTER(u32 * 6)], u32),
        "m_ram": ([], ctypes.POINTER(ctypes.c_uint8)), "m_get": ([u32, ctypes.c_void_p, u32], u32),
        "m_put": ([u32, ctypes.c_char_p, u32], u32), "m_reg": ([u32], u32), "m_set_reg": ([u32, u32], None),
        "m_call": ([u32], u32), "m_alloc": ([u32], u32), "m_calls": ([u32], u32), "m_missing": ([u32], u32),
        "m_xbe": ([u32], u32), "m_thread": ([u32, u32], u32),
        "m_pad": ([u32, u32, u32, s32, s32, s32, s32], None),
        "m_iso_open": ([], u32), "m_iso_info": ([u32], u32),
        "m_iso_find": ([ctypes.c_char_p, ctypes.POINTER(u32 * 4), ctypes.c_void_p], u32),
        "m_iso_list": ([ctypes.c_char_p, ctypes.POINTER(u32), ctypes.POINTER(u32 * 4), ctypes.c_void_p], u32),
        "m_iso_read": ([ctypes.c_char_p, u32, ctypes.c_void_p, u32], u32),
        "m_iso_read_guest": ([ctypes.c_char_p, u32, u32, u32], u32),
        "m_cases": ([ctypes.c_void_p, u32, u32], u32)}
    for door, (args, result) in doors_types.items():
        getattr(lib, door).argtypes = args
        getattr(lib, door).restype = result
    return lib


def debug_text(lib):
    """The DbgPrint text the kernel kept (its last 4 KiB), as a str."""
    out = ctypes.create_string_buffer(XBOX_DEBUG_BYTES + 1)
    n = lib.m_debug(out, XBOX_DEBUG_BYTES)
    return out.raw[:n].decode("latin-1")


def display(lib):
    """xbox_display's six numbers (phys, width, height, pitch, format, bytes a point), or None."""
    six = (ctypes.c_uint32 * 6)()
    return tuple(six) if lib.m_display(ctypes.byref(six)) else None


def picture(lib):
    """What the screen shows (xbox_display), as a Pillow RGB image, or None: 32 bits a point are blue, green, red
    (then unused) in memory order; R5G6B5; X1R5G5B5 (and A1R5G5B5)."""
    import numpy
    from PIL import Image
    shown = display(lib)
    if not shown:
        return None
    phys, width, height, pitch, kind, each = shown
    if not width or not height or each not in (2, 4) or phys + (height - 1) * pitch + width * each > XBOX_RAM_BYTES:
        return None
    ram = numpy.ctypeslib.as_array(lib.m_ram(), shape=(XBOX_RAM_BYTES,))
    at = phys + numpy.arange(height, dtype=numpy.int64)[:, None] * pitch + numpy.arange(width * each)[None, :]
    rows = ram[at]
    if each == 4:
        rgb = rows.reshape(height, width, 4)[:, :, [2, 1, 0]]
    else:
        v = rows.reshape(height, width, 2).astype(numpy.uint32)
        v = v[:, :, 0] | (v[:, :, 1] << 8)
        if kind == FMT_R5G6B5:
            r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
            g8 = (g << 2) | (g >> 4)
        else:
            r, g, b = (v >> 10) & 31, (v >> 5) & 31, v & 31
            g8 = (g << 3) | (g >> 2)
        rgb = numpy.stack([(r << 3) | (r >> 2), g8, (b << 3) | (b >> 2)], axis=-1)
    return Image.fromarray(numpy.ascontiguousarray(rgb, dtype=numpy.uint8), "RGB")


def iso_find(lib, path):
    """xiso_find from the root: (sector, bytes, attributes, name) or None."""
    four, name = (ctypes.c_uint32 * 4)(), ctypes.create_string_buffer(256)
    if not lib.m_iso_find(path.encode("latin-1"), ctypes.byref(four), name):
        return None
    return four[0], four[1], four[2], name.raw[:four[3]].decode("latin-1")


def iso_list(lib, path, most=100000):
    """Every entry of the directory at `path`, in its table's order: [(name, sector, bytes, attributes)]."""
    cursor, four, name, out = ctypes.c_uint32(0), (ctypes.c_uint32 * 4)(), ctypes.create_string_buffer(256), []
    while len(out) < most and lib.m_iso_list(path.encode("latin-1"), ctypes.byref(cursor), ctypes.byref(four), name):
        out.append((name.raw[:four[3]].decode("latin-1"), four[0], four[1], four[2]))
    return out


def iso_read(lib, path, offset, n):
    """Up to n bytes of the file at `path` from `offset`, as xiso_read gives them."""
    out = ctypes.create_string_buffer(max(n, 1))
    got = lib.m_iso_read(path.encode("latin-1"), offset, out, n)
    return out.raw[:got]


def run_iso(lib, path, frames=600):
    """A disc's image started as the console starts a game, run picture after picture until the machine ends (or is
    stuck: every thread waits for what will not come) or `frames` pictures ran. What happened, as a dict."""
    lib.m_start()
    if not lib.m_disc(str(path).encode()):
        raise FileNotFoundError("banc : l'image %s ne s'ouvre pas" % path)
    boot = lib.m_boot()
    began = time.perf_counter()
    state, ran = lib.m_info(0), 0
    while state == XBOX_RUNNING and ran < frames:
        state = lib.m_frame()
        ran += 1
    seconds = time.perf_counter() - began
    reason = lib.m_info(1)
    return {"boot": boot, "state": state, "reason": reason, "reason_name": END_NAMES[reason] if reason < 8 else "?",
            "code": lib.m_info(2), "eip": lib.m_info(3), "address": lib.m_info(4), "thread": lib.m_info(5),
            "text": debug_text(lib), "frames": lib.m_info(6), "frames_run": ran, "threads": lib.m_info(7),
            "calls": lib.m_info(8), "instructions": lib.m_info(9) | (lib.m_info(10) << 32),
            "cycles": lib.m_info(11) | (lib.m_info(12) << 32),
            "missing": [lib.m_missing(i) for i in range(min(lib.m_info(14), 16))], "seconds": seconds}


# ---------------------------------------------------------------- the native helper (essais/x86ref.c)

def x86ref():
    """build/x86ref.exe, built when it is missing or older than its source or src/xbox.h."""
    exe = OUT / "x86ref.exe"
    source = HERE / "x86ref.c"
    if not exe.is_file() or exe.stat().st_mtime < max(source.stat().st_mtime, (SRC / "xbox.h").stat().st_mtime):
        OUT.mkdir(parents=True, exist_ok=True)
        _run([ZIG, "cc", "-target", "x86-windows-gnu", "-O1", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(SRC),
              str(source), "-o", str(exe)])
    return exe


def _x86ref_once(cases):
    work = OUT / "banc"
    work.mkdir(parents=True, exist_ok=True)
    given = work / ("x86ref-cas-%d.bin" % os.getpid())
    found = work / ("x86ref-resultats-%d.bin" % os.getpid())
    given.write_bytes(cases)
    if found.exists():
        found.unlink()
    r = subprocess.run([str(x86ref()), str(given), str(found)], capture_output=True, text=True)
    if r.returncode == 1:
        raise RuntimeError("x86ref : " + (r.stderr or r.stdout).strip())
    if r.returncode == 0 and found.is_file() and found.stat().st_size == len(cases):
        return found.read_bytes()
    return None                                 # it died on one of them


def x86ref_run(cases):
    """struct x86_case, one after the other (X86_CASE_BYTES each), run by the PC's own processor: given back with what
    was found. A case that kills the helper (a fault with its ESP where Windows cannot put the exception's frame) is
    found by running the cases again in halves: its fault is then X86_FAULT_HELPER_DIED, its outputs zeros."""
    cases = bytes(cases)
    if len(cases) % X86_CASE_BYTES:
        raise ValueError("banc : les cas ne font pas des struct x86_case entieres")
    if not cases:
        return b""
    got = _x86ref_once(cases)
    if got is not None:
        return got
    count = len(cases) // X86_CASE_BYTES
    if count == 1:
        dead = bytearray(cases)
        at = X86_CASE["r_out"]
        dead[at:X86_CASE_BYTES] = bytes(X86_CASE_BYTES - at)
        dead[X86_CASE["fault"]:X86_CASE["fault"] + 4] = X86_FAULT_HELPER_DIED.to_bytes(4, "little")
        return bytes(dead)
    half = count // 2 * X86_CASE_BYTES
    return x86ref_run(cases[:half]) + x86ref_run(cases[half:])
