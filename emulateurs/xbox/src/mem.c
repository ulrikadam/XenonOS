/* XBOX.XOA (GPL-2.0): the memory seen through its page table, the devices' registers and the I/O ports (stubs), the
 * memory manager behind the kernel's Nt and Mm functions, and the picture the screen shows.
 *
 * The page table (x->pages: one u32 for each 4 KiB page of the 4 GiB) has only this file as its writer:
 *   a RAM page:                  PRESENT | RAM | WRITE (when its protection allows it) | its frame | its code << 8;
 *   a committed NOACCESS page:   the same without PRESENT (every access faults, the frame stays);
 *   a reserved page:             RESERVED alone;
 *   a device's page:             PRESENT | WRITE | DEVICE | its own address (the devices' windows are fixed);
 *   nothing:                     0.
 * The protection codes (XBOX_PTE_PROTECT, 4 bits): 0 PAGE_READWRITE (the windows' pages are 0), 1 NOACCESS,
 * 2 READONLY, 3 EXECUTE, 4 EXECUTE_READ, 5 EXECUTE_READWRITE; 6-10 READONLY, READWRITE, EXECUTE, EXECUTE_READ and
 * EXECUTE_READWRITE with NOCACHE; 11-15 the same five with WRITECOMBINE.
 *
 * The address space is given out in regions (x->mem.region: sorted by base, never overlapping): user reservations
 * (RESERVED), the XBE's image (IMAGE), and inside the window at 0x80000000 the contiguous and the system allocations
 * (CONTIGUOUS, SYSTEM: physical pages kept whole, seen at 0x80000000 + their physical address). The physical pages are
 * a bitmap (x->mem.used): a user commit takes them one by one from the bottom up (a moving hint), the contiguous and
 * system allocations take runs from the top down (below the GPU's pages), so that the two stay apart.
 *
 * The devices are stubs: every register written is kept in a small store of cells (x->mem.cell, open addressing on
 * the register's address) and read back; a few registers are known (the NV2A's identity, its push buffer's PUT and
 * GET, its clock, the vertical blank, the screen's start). The I/O ports likewise (no PCI device answers). */
#include "xbox.h"
#include "mem_interne.h"

#define NONE 0xFFFFFFFFu
#define SHIFT 12u
#define PAGE_MASK (XBOX_PAGE - 1u)
#define GRAIN 0x00010000u                       /* a reservation starts on 64 KiB */
#define CONTIGUOUS_FIRST (XBOX_CONTIGUOUS >> SHIFT)
#define COMBINED_FIRST (XBOX_WRITE_COMBINED >> SHIFT)
#define LOW_KEPT_PAGES (0x00010000u >> SHIFT)   /* the first 64 KiB of the physical memory are never given out */
#define KERNEL_FIRST_PAGE (XBOX_KERNEL_PHYS >> SHIFT)
#define KERNEL_PAGES (XBOX_KERNEL_BYTES >> SHIFT)
#define GPU_FIRST_PAGE ((XBOX_RAM_BYTES - XBOX_GPU_INSTANCE_BYTES) >> SHIFT)
#define RAM_TOP_BYTE (XBOX_RAM_BYTES - XBOX_GPU_INSTANCE_BYTES - 1u)   /* the last byte an allocation may have */
#define FLASH_BYTES 0x01000000u
#define CELL_PROBES 64u                         /* a register's cell is among the 64 after its hashed one */
#define BAD_CODE 0xFFu
#define WRITABLE_CODES 0x94A1u                  /* the codes that allow writing: 0, 5, 7, 10, 12, 15 */
#define PUT_OK (XBOX_PTE_PRESENT | XBOX_PTE_RAM | XBOX_PTE_WRITE)

/* The PAGE_* protection of each code. */
static const u16 code_protect[16] = {
    XBOX_PAGE_READWRITE, XBOX_PAGE_NOACCESS, XBOX_PAGE_READONLY, XBOX_PAGE_EXECUTE, XBOX_PAGE_EXECUTE_READ,
    XBOX_PAGE_EXECUTE_READWRITE,
    XBOX_PAGE_NOCACHE | XBOX_PAGE_READONLY, XBOX_PAGE_NOCACHE | XBOX_PAGE_READWRITE, XBOX_PAGE_NOCACHE | XBOX_PAGE_EXECUTE,
    XBOX_PAGE_NOCACHE | XBOX_PAGE_EXECUTE_READ, XBOX_PAGE_NOCACHE | XBOX_PAGE_EXECUTE_READWRITE,
    XBOX_PAGE_WRITECOMBINE | XBOX_PAGE_READONLY, XBOX_PAGE_WRITECOMBINE | XBOX_PAGE_READWRITE,
    XBOX_PAGE_WRITECOMBINE | XBOX_PAGE_EXECUTE, XBOX_PAGE_WRITECOMBINE | XBOX_PAGE_EXECUTE_READ,
    XBOX_PAGE_WRITECOMBINE | XBOX_PAGE_EXECUTE_READWRITE};

/* The devices' windows: base, bytes (the flash's ends the 4 GiB). */
static const u32 device_window[][2] = {
    {XBOX_NV2A, XBOX_NV2A_BYTES}, {XBOX_APU, XBOX_APU_BYTES}, {XBOX_ACI, XBOX_PAGE}, {XBOX_USB0, XBOX_PAGE},
    {XBOX_USB1, XBOX_PAGE}, {XBOX_NIC, XBOX_PAGE}, {XBOX_FLASH, FLASH_BYTES}};
#define DEVICE_WINDOWS ((u32)(sizeof(device_window) / sizeof(device_window[0])))

/* ================================================================ protections and entries */

/* A PAGE_* protection as its code, or BAD_CODE when NtAllocateVirtualMemory would refuse it: one of NOACCESS,
 * READONLY, READWRITE, EXECUTE, EXECUTE_READ, EXECUTE_READWRITE (the WRITECOPY forms as their READWRITE forms), the
 * accessible ones optionally with NOCACHE or WRITECOMBINE (not both, no GUARD). */
static u32 protect_code(u32 protect) {
    u32 extra = protect & ~0xFFu, kind, base;
    if (extra == 0u) kind = 0u;
    else if (extra == XBOX_PAGE_NOCACHE) kind = 1u;
    else if (extra == XBOX_PAGE_WRITECOMBINE) kind = 2u;
    else return BAD_CODE;
    switch (protect & 0xFFu) {
    case XBOX_PAGE_NOACCESS: return kind ? BAD_CODE : MEMI_CODE_NOACCESS;
    case XBOX_PAGE_READONLY: base = 0u; break;
    case XBOX_PAGE_READWRITE: case XBOX_PAGE_WRITECOPY: base = 1u; break;
    case XBOX_PAGE_EXECUTE: base = 2u; break;
    case XBOX_PAGE_EXECUTE_READ: base = 3u; break;
    case XBOX_PAGE_EXECUTE_READWRITE: case XBOX_PAGE_EXECUTE_WRITECOPY: base = 4u; break;
    default: return BAD_CODE;
    }
    if (kind == 0u) return base == 1u ? MEMI_CODE_READWRITE : base == 0u ? 2u : base + 1u;
    return 1u + 5u * kind + base;
}

static u32 entry_code(u32 e) { return (e & XBOX_PTE_PROTECT) >> 8; }

/* The entry of a RAM page at physical `phys` with protection `code`. */
static u32 ram_entry(u32 phys, u32 code) {
    u32 e = XBOX_PTE_RAM | (phys & XBOX_PTE_RAM_FRAME) | ((code & 15u) << 8);
    if (code != MEMI_CODE_NOACCESS) e |= XBOX_PTE_PRESENT;
    if ((WRITABLE_CODES >> (code & 15u)) & 1u) e |= XBOX_PTE_WRITE;
    return e;
}

/* ================================================================ physical pages */

static u32 page_used(const struct xbox *x, u32 p) { return (x->mem.used[(p >> 5) & (XBOX_RAM_PAGES / 32u - 1u)] >> (p & 31u)) & 1u; }

static void page_take(struct xbox *x, u32 p) {
    p &= XBOX_RAM_PAGES - 1u;
    if (page_used(x, p)) return;
    x->mem.used[p >> 5] |= 1u << (p & 31u);
    x->mem.free_pages--;
}

static void page_give(struct xbox *x, u32 p) {
    p &= XBOX_RAM_PAGES - 1u;
    if (!page_used(x, p)) return;
    x->mem.used[p >> 5] &= ~(1u << (p & 31u));
    x->mem.free_pages++;
}

/* A free page for a user commit, taken: the first from the hint up (round), or NONE. */
static u32 page_low(struct xbox *x) {
    u32 p = x->mem.own[MEMI_OWN_HINT] & (XBOX_RAM_PAGES - 1u), seen = 0;
    while (seen < XBOX_RAM_PAGES) {
        if ((p & 31u) == 0u && x->mem.used[p >> 5] == 0xFFFFFFFFu) {
            seen += 32u;
            p = (p + 32u) & (XBOX_RAM_PAGES - 1u);
            continue;
        }
        if (!page_used(x, p)) {
            page_take(x, p);
            x->mem.own[MEMI_OWN_HINT] = (p + 1u) & (XBOX_RAM_PAGES - 1u);
            return p;
        }
        seen++;
        p = (p + 1u) & (XBOX_RAM_PAGES - 1u);
    }
    return NONE;
}

/* The highest first page of `pages` free pages in a row, a multiple of `align` (a power of two), between the pages
 * `low` and `top` (both kept inside), or NONE. Pages are looked at from `top` down, the free run counted upward. */
static u32 run_from_top(const struct xbox *x, u32 pages, u32 align, u32 low, u32 top) {
    u32 run = 0, p = top + 1u;
    while (p > low) {
        --p;
        if ((p & 31u) == 31u && p - low >= 31u && x->mem.used[p >> 5] == 0xFFFFFFFFu) {
            run = 0;
            p -= 31u;
            continue;
        }
        if (page_used(x, p)) {
            run = 0;
            continue;
        }
        if (++run >= pages && (p & (align - 1u)) == 0u) return p;
    }
    return NONE;
}

/* ================================================================ regions */

static u32 region_count(const struct xbox *x) { return x->mem.regions < XBOX_REGIONS ? x->mem.regions : XBOX_REGIONS; }

static u32 region_last(const struct xbox_region *r) { return r->base + ((r->pages - 1u) << SHIFT) + PAGE_MASK; }

/* The last region whose base is at most va, NONE when none is. */
static u32 region_floor(const struct xbox *x, u32 va) {
    u32 lo = 0, hi = region_count(x);
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2u;
        if (x->mem.region[mid].base <= va) lo = mid + 1u;
        else hi = mid;
    }
    return lo ? lo - 1u : NONE;
}

/* The region that holds va, NONE when none does. */
static u32 region_at(const struct xbox *x, u32 va) {
    u32 i = region_floor(x, va);
    if (i != NONE && ((va - x->mem.region[i].base) >> SHIFT) < x->mem.region[i].pages) return i;
    return NONE;
}

/* The region that starts at va, NONE when none does. */
static u32 region_exact(const struct xbox *x, u32 va) {
    u32 i = region_floor(x, va);
    return i != NONE && x->mem.region[i].base == va ? i : NONE;
}

/* 1 when a region has a byte in [first, last]. */
static u32 region_overlaps(const struct xbox *x, u32 first, u32 last) {
    u32 i = region_floor(x, last);
    return i != NONE && region_last(&x->mem.region[i]) >= first;
}

static u32 region_insert(struct xbox *x, u32 base, u32 pages, u32 kind, u32 protect) {
    u32 n = region_count(x), at = region_floor(x, base), i;
    if (n >= XBOX_REGIONS) return NONE;
    at = at == NONE ? 0u : at + 1u;
    for (i = n; i > at; --i) x->mem.region[i] = x->mem.region[i - 1u];
    x->mem.region[at].base = base;
    x->mem.region[at].pages = pages;
    x->mem.region[at].kind = kind;
    x->mem.region[at].protect = protect;
    x->mem.regions = n + 1u;
    return at;
}

static void region_remove(struct xbox *x, u32 at) {
    u32 n = region_count(x), i;
    if (at >= n) return;
    for (i = at; i + 1u < n; ++i) x->mem.region[i] = x->mem.region[i + 1u];
    x->mem.region[n - 1u].base = x->mem.region[n - 1u].pages = 0;
    x->mem.region[n - 1u].kind = x->mem.region[n - 1u].protect = 0;
    x->mem.regions = n - 1u;
}

static u32 region_is_user(const struct xbox_region *r) {
    return r->kind == XBOX_REGION_RESERVED || r->kind == XBOX_REGION_IMAGE;
}

/* A free range of `size` bytes (whole pages) for a reservation, starting on 64 KiB: the lowest from
 * XBOX_USER_LOWEST up, or with `top_down` the highest; NONE when there is none. */
static u32 user_free_range(const struct xbox *x, u32 size, u32 top_down) {
    u32 n = region_count(x), users = 0, i;
    while (users < n && x->mem.region[users].base <= XBOX_USER_HIGHEST) users++;
    if (!top_down) {
        u32 at = XBOX_USER_LOWEST;
        for (i = 0; i < users; ++i) {
            const struct xbox_region *r = &x->mem.region[i];
            u32 after = (region_last(r) + 1u + (GRAIN - 1u)) & ~(GRAIN - 1u);
            if (r->base >= at && r->base - at >= size) return at;
            if (after > at) at = after;
        }
        if (at <= XBOX_USER_HIGHEST && XBOX_USER_HIGHEST - at + 1u >= size) return at;
        return NONE;
    }
    {
        u32 limit = XBOX_USER_HIGHEST;          /* the highest byte the range may take */
        i = users;
        for (;;) {
            u32 lo = i ? region_last(&x->mem.region[i - 1u]) + 1u : XBOX_USER_LOWEST;
            if (lo <= limit && limit - lo + 1u >= size) {
                u32 start = (limit + 1u - size) & ~(GRAIN - 1u);
                if (start >= lo) return start;
            }
            if (i == 0u) return NONE;
            --i;
            if (x->mem.region[i].base < XBOX_USER_LOWEST + 1u) return NONE;
            limit = x->mem.region[i].base - 1u;
        }
    }
}

/* ================================================================ the user pages */

/* The pages [first, first + count) committed with `code`: those committed already keep their frame and bytes, the
 * others take a fresh physical page of zeros (the caller counted them free). */
static void commit_pages(struct xbox *x, u32 first, u32 count, u32 code) {
    for (u32 k = 0; k < count; ++k) {
        u32 *e = &x->pages[(first + k) & (XBOX_PAGE_ENTRIES - 1u)], phys;
        if (*e & XBOX_PTE_RAM) {
            phys = *e & XBOX_PTE_RAM_FRAME;
        } else {
            u32 p = page_low(x);
            if (p == NONE) {
                *e = XBOX_PTE_RESERVED;
                continue;
            }
            phys = p << SHIFT;
            for (u32 i = 0; i < XBOX_PAGE; ++i) x->ram[phys + i] = 0;
        }
        *e = ram_entry(phys, code) | (*e & XBOX_PTE_CODE);
    }
}

static u32 uncommitted_pages(const struct xbox *x, u32 first, u32 count) {
    u32 n = 0;
    for (u32 k = 0; k < count; ++k)
        if (!(x->pages[(first + k) & (XBOX_PAGE_ENTRIES - 1u)] & XBOX_PTE_RAM)) n++;
    return n;
}

/* The pages [first, first + count) back to `entry` (RESERVED, or 0), their physical pages freed. */
static void uncommit_pages(struct xbox *x, u32 first, u32 count, u32 entry) {
    for (u32 k = 0; k < count; ++k) {
        u32 *e = &x->pages[(first + k) & (XBOX_PAGE_ENTRIES - 1u)];
        if (*e & XBOX_PTE_RAM) page_give(x, (*e & XBOX_PTE_RAM_FRAME) >> SHIFT);
        *e = entry;
    }
}

/* Their protection changed (all committed: RAM). */
static void protect_pages(struct xbox *x, u32 first, u32 count, u32 code) {
    for (u32 k = 0; k < count; ++k) {
        u32 *e = &x->pages[(first + k) & (XBOX_PAGE_ENTRIES - 1u)];
        if (*e & XBOX_PTE_RAM) *e = ram_entry(*e & XBOX_PTE_RAM_FRAME, code) | (*e & XBOX_PTE_CODE);
    }
}

static u32 committed_pages(const struct xbox *x, const struct xbox_region *r) {
    u32 n = 0, first = r->base >> SHIFT;
    for (u32 k = 0; k < r->pages; ++k)
        if (x->pages[(first + k) & (XBOX_PAGE_ENTRIES - 1u)] & XBOX_PTE_RAM) n++;
    return n;
}

/* ================================================================ the start */

void mem_start(struct xbox *x) {
    u8 *m = (u8 *)&x->mem;
    for (u32 i = 0; i < (u32)sizeof(x->mem); ++i) m[i] = 0;
    for (u32 i = 0; i < XBOX_RAM_BYTES; ++i) x->ram[i] = 0;
    for (u32 i = 0; i < XBOX_PAGE_ENTRIES; ++i) x->pages[i] = 0;
    for (u32 p = 0; p < XBOX_RAM_PAGES; ++p) {
        x->pages[CONTIGUOUS_FIRST + p] = ram_entry(p << SHIFT, MEMI_CODE_READWRITE);
        x->pages[COMBINED_FIRST + p] = ram_entry(p << SHIFT, MEMI_CODE_READWRITE);
    }
    for (u32 w = 0; w < DEVICE_WINDOWS; ++w)
        for (u32 off = 0; off < device_window[w][1]; off += XBOX_PAGE) {
            u32 a = device_window[w][0] + off;
            x->pages[a >> SHIFT] = XBOX_PTE_PRESENT | XBOX_PTE_WRITE | XBOX_PTE_DEVICE | (a & XBOX_PTE_FRAME);
        }
    x->mem.free_pages = XBOX_RAM_PAGES;
    for (u32 p = 0; p < LOW_KEPT_PAGES; ++p) page_take(x, p);
    for (u32 p = 0; p < KERNEL_PAGES; ++p) page_take(x, KERNEL_FIRST_PAGE + p);
    for (u32 p = GPU_FIRST_PAGE; p < XBOX_RAM_PAGES; ++p) page_take(x, p);
    region_insert(x, XBOX_KERNEL_BASE, KERNEL_PAGES, XBOX_REGION_SYSTEM, XBOX_PAGE_READWRITE);
    x->mem.own[MEMI_OWN_HINT] = 0;
    x->mem.own[MEMI_OWN_VBLANK] = x->video.vblank;
    x->mem.generation = 1;
}

/* ================================================================ the devices */

static u32 bytes_mask(u32 n) { return n >= 4u ? 0xFFFFFFFFu : (1u << (8u * n)) - 1u; }

static u32 cell_slot(u32 key) { return ((key * 0x9E3779B1u) >> 16) % XBOX_MMIO_CELLS; }

/* The cell of a register (a device's word address, or 0x10000 | an I/O port), 0 when it was never written. */
static struct xbox_mmio_cell *cell_find(struct xbox *x, u32 key) {
    u32 h = cell_slot(key);
    for (u32 i = 0; i < CELL_PROBES && i < XBOX_MMIO_CELLS; ++i) {
        struct xbox_mmio_cell *c = &x->mem.cell[(h + i) % XBOX_MMIO_CELLS];
        if (c->address == key) return c;
        if (c->address == 0u) return 0;
    }
    return 0;
}

/* The same, made when there was none: the first free cell after its hashed one; when none of them is free, the
 * hashed one is taken back from its register (never fails). */
static struct xbox_mmio_cell *cell_make(struct xbox *x, u32 key) {
    u32 h = cell_slot(key);
    struct xbox_mmio_cell *c;
    for (u32 i = 0; i < CELL_PROBES && i < XBOX_MMIO_CELLS; ++i) {
        c = &x->mem.cell[(h + i) % XBOX_MMIO_CELLS];
        if (c->address == key) return c;
        if (c->address == 0u) {
            c->address = key;
            c->value = 0;
            x->mem.own[MEMI_OWN_CELLS]++;
            return c;
        }
    }
    c = &x->mem.cell[h];
    c->address = key;
    c->value = 0;
    x->mem.own[MEMI_OWN_EVICTED]++;
    return c;
}

/* The machine's time in nanoseconds: 733.33 MHz is 15/11 of a nanosecond a cycle. */
static u64 nanoseconds(const struct xbox *x) { return xbox_udiv64(x->cycles * 15u, 11u, 0); }

/* A device's 32-bit register at physical `a` (a multiple of 4) as a read sees it. */
static u32 device_word(struct xbox *x, u32 a) {
    const struct xbox_mmio_cell *c;
    switch (a) {
    case XBOX_NV2A_DMA_PUT: return x->mem.dma_put;
    case XBOX_NV2A_DMA_GET: return x->mem.dma_get;
    case XBOX_NV2A_PTIMER_TIME_0: return (u32)nanoseconds(x) & ~0x1Fu;
    case XBOX_NV2A_PTIMER_TIME_1: return (u32)(nanoseconds(x) >> 32);
    case XBOX_NV2A_PCRTC_INTR:
        x->mem.crtc_intr = x->video.vblank != x->mem.own[MEMI_OWN_VBLANK] ? 1u : 0u;
        return x->mem.crtc_intr;
    case XBOX_NV2A_PCRTC_START: return x->video.crtc_start;
    default: break;
    }
    if (a - XBOX_FLASH < FLASH_BYTES) return 0;
    c = cell_find(x, a);
    if (c) return c->value;
    if (a == XBOX_NV2A_PMC_BOOT_0) return MEMI_NV2A_IDENTITY;
    return 0;
}

/* A device's 32-bit register at physical `a` written whole (`value`: the merged word for a smaller write). */
static void device_word_write(struct xbox *x, u32 a, u32 value) {
    if (a - XBOX_FLASH < FLASH_BYTES) return;
    cell_make(x, a)->value = value;
    switch (a) {
    case XBOX_NV2A_DMA_PUT:
        x->mem.dma_put = x->mem.dma_get = value;
        break;
    case XBOX_NV2A_DMA_GET:
        x->mem.dma_get = value;
        break;
    case XBOX_NV2A_PCRTC_INTR:
        if (value & 1u) x->mem.own[MEMI_OWN_VBLANK] = x->video.vblank;
        x->mem.crtc_intr = x->video.vblank != x->mem.own[MEMI_OWN_VBLANK] ? 1u : 0u;
        break;
    case XBOX_NV2A_PCRTC_START:
        x->video.crtc_start = value;
        x->video.flips += 1u;
        break;
    default: break;
    }
}

/* n bytes (1-4, inside one page) of a device at physical `a`, little-endian: each 32-bit register's bytes. */
static u32 device_read(struct xbox *x, u32 a, u32 n) {
    u32 v = 0, i = 0;
    while (i < n) {
        u32 at = a + i, off = at & 3u, take = 4u - off;
        if (take > n - i) take = n - i;
        v |= ((device_word(x, at & ~3u) >> (8u * off)) & bytes_mask(take)) << (8u * i);
        i += take;
    }
    return v;
}

static void device_write(struct xbox *x, u32 a, u32 n, u32 value) {
    u32 i = 0;
    while (i < n) {
        u32 at = a + i, off = at & 3u, take = 4u - off, word;
        if (take > n - i) take = n - i;
        if (take == 4u) {
            word = value;
        } else {
            u32 mask = bytes_mask(take) << (8u * off);
            word = (device_word(x, at & ~3u) & ~mask) | (((value >> (8u * i)) << (8u * off)) & mask);
        }
        device_word_write(x, at & ~3u, word);
        i += take;
    }
}

/* ================================================================ the processor's slow path */

static void page_fault(struct xbox *x, u32 address, u32 code) {
    if (x->fault.pending) return;               /* the first fault of the instruction is the one */
    x->fault.pending = 1;
    x->fault.vector = X86_PF_FAULT;
    x->fault.code = code;
    x->fault.address = address;
}

static u32 can_read(u32 e) { return (e & XBOX_PTE_PRESENT) && (e & (XBOX_PTE_RAM | XBOX_PTE_DEVICE)); }

static u32 can_write(u32 e) {
    return (e & (XBOX_PTE_PRESENT | XBOX_PTE_WRITE)) == (XBOX_PTE_PRESENT | XBOX_PTE_WRITE) &&
           (e & (XBOX_PTE_RAM | XBOX_PTE_DEVICE));
}

/* n bytes at va, inside the page of entry e. */
static u32 part_read(struct xbox *x, u32 e, u32 va, u32 n) {
    u32 v = 0;
    if (e & XBOX_PTE_RAM) {
        const u8 *p = x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & PAGE_MASK));
        for (u32 i = 0; i < n; ++i) v |= (u32)p[i] << (8u * i);
        return v;
    }
    return device_read(x, (e & XBOX_PTE_FRAME) | (va & PAGE_MASK), n);
}

static void part_write(struct xbox *x, u32 e, u32 va, u32 n, u32 value) {
    if (e & XBOX_PTE_RAM) {
        u8 *p = x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & PAGE_MASK));
        for (u32 i = 0; i < n; ++i) p[i] = (u8)(value >> (8u * i));
        return;
    }
    device_write(x, (e & XBOX_PTE_FRAME) | (va & PAGE_MASK), n, value);
}

u32 mem_read(struct xbox *x, u32 va, u32 bytes) {
    u32 n = bytes > 4u ? 4u : bytes, first, va2, e1, e2, v;
    if (n == 0u) return 0;
    first = XBOX_PAGE - (va & PAGE_MASK);
    if (first > n) first = n;
    va2 = va + first;                           /* the second page's first byte (round at 4 GiB) */
    e1 = x->pages[va >> SHIFT];
    e2 = first < n ? x->pages[va2 >> SHIFT] : 0u;
    if (!can_read(e1)) {
        page_fault(x, va, e1 & XBOX_PTE_PRESENT ? 1u : 0u);
        return 0;
    }
    if (first < n && !can_read(e2)) {
        page_fault(x, va2, e2 & XBOX_PTE_PRESENT ? 1u : 0u);
        return 0;
    }
    v = part_read(x, e1, va, first);
    if (first < n) v |= part_read(x, e2, va2, n - first) << (8u * first);
    if ((e1 | e2) & XBOX_PTE_DEVICE) {
        x->mem.device_reads++;
        x->mem.device_last = e1 & XBOX_PTE_DEVICE ? va : va2;
    }
    return v;
}

void mem_write(struct xbox *x, u32 va, u32 bytes, u32 value) {
    u32 n = bytes > 4u ? 4u : bytes, first, va2, e1, e2;
    if (n == 0u) return;
    first = XBOX_PAGE - (va & PAGE_MASK);
    if (first > n) first = n;
    va2 = va + first;
    e1 = x->pages[va >> SHIFT];
    e2 = first < n ? x->pages[va2 >> SHIFT] : 0u;
    if (!can_write(e1)) {
        page_fault(x, va, e1 & XBOX_PTE_PRESENT ? 3u : 2u);
        return;
    }
    if (first < n && !can_write(e2)) {
        page_fault(x, va2, e2 & XBOX_PTE_PRESENT ? 3u : 2u);
        return;
    }
    part_write(x, e1, va, first, value);
    if (first < n) part_write(x, e2, va2, n - first, value >> (8u * first));
    if ((e1 | e2) & XBOX_PTE_DEVICE) {
        x->mem.device_writes++;
        x->mem.device_last = e1 & XBOX_PTE_DEVICE ? va : va2;
    }
}

u8 *mem_host(struct xbox *x, u32 va, u32 write) {
    u32 e = x->pages[va >> SHIFT];
    if (write ? (e & XBOX_PTE_WRITE_MASK) != XBOX_PTE_WRITE_FAST : (e & XBOX_PTE_READ_FAST) != XBOX_PTE_READ_FAST) return 0;
    return x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & PAGE_MASK));
}

/* ================================================================ the I/O ports */

u32 mem_port_read(struct xbox *x, u32 port, u32 bytes) {
    u32 n = bytes > 4u ? 4u : bytes;
    const struct xbox_mmio_cell *c;
    port &= 0xFFFFu;
    x->mem.port_reads++;
    x->mem.port_last = port;
    if (n == 0u) return 0;
    if (port >= 0xCF8u && port <= 0xCFBu) return (x->mem.pci_address >> (8u * (port - 0xCF8u))) & bytes_mask(n);
    if (port >= 0xCFCu && port <= 0xCFFu) return bytes_mask(n);       /* no PCI device answers */
    c = cell_find(x, 0x10000u | port);
    return c ? c->value & bytes_mask(n) : 0u;
}

void mem_port_write(struct xbox *x, u32 port, u32 bytes, u32 value) {
    u32 n = bytes > 4u ? 4u : bytes;
    port &= 0xFFFFu;
    x->mem.port_writes++;
    x->mem.port_last = port;
    if (n == 0u) return;
    if (port >= 0xCF8u && port <= 0xCFBu) {
        u32 shift = 8u * (port - 0xCF8u), mask = bytes_mask(n) << shift;
        x->mem.pci_address = (x->mem.pci_address & ~mask) | ((value << shift) & mask);
        return;
    }
    if (port >= 0xCFCu && port <= 0xCFFu) return;
    cell_make(x, 0x10000u | port)->value = value & bytes_mask(n);
}

/* ================================================================ the kernel's and the loaders' copies */

u32 mem_get(struct xbox *x, u32 va, void *out, u32 bytes) {
    u8 *o = (u8 *)out;
    u32 done = 0;
    while (done < bytes) {
        u32 a = va + done, e = x->pages[a >> SHIFT], off = a & PAGE_MASK, take = XBOX_PAGE - off;
        const u8 *p;
        if ((e & XBOX_PTE_READ_FAST) != XBOX_PTE_READ_FAST) return 0;
        if (take > bytes - done) take = bytes - done;
        p = x->ram + ((e & XBOX_PTE_RAM_FRAME) | off);
        for (u32 i = 0; i < take; ++i) o[done + i] = p[i];
        done += take;
    }
    return 1;
}

u32 memi_put_count(struct xbox *x, u32 va, const void *in, u32 bytes) {
    const u8 *s = (const u8 *)in;
    u32 done = 0;
    while (done < bytes) {
        u32 a = va + done, e = x->pages[a >> SHIFT], off = a & PAGE_MASK, take = XBOX_PAGE - off;
        u8 *p;
        if ((e & PUT_OK) != PUT_OK) break;
        if (take > bytes - done) take = bytes - done;
        p = x->ram + ((e & XBOX_PTE_RAM_FRAME) | off);
        for (u32 i = 0; i < take; ++i) p[i] = s[done + i];
        done += take;
    }
    return done;
}

u32 mem_put(struct xbox *x, u32 va, const void *in, u32 bytes) { return memi_put_count(x, va, in, bytes) == bytes; }

u32 mem_fill(struct xbox *x, u32 va, u32 value, u32 bytes) {
    u32 done = 0;
    while (done < bytes) {
        u32 a = va + done, e = x->pages[a >> SHIFT], off = a & PAGE_MASK, take = XBOX_PAGE - off;
        u8 *p;
        if ((e & PUT_OK) != PUT_OK) return 0;
        if (take > bytes - done) take = bytes - done;
        p = x->ram + ((e & XBOX_PTE_RAM_FRAME) | off);
        for (u32 i = 0; i < take; ++i) p[i] = (u8)value;
        done += take;
    }
    return 1;
}

/* ================================================================ NtAllocateVirtualMemory and its family */

u32 mem_virtual_alloc(struct xbox *x, u32 *base, u32 *bytes, u32 type, u32 protect) {
    u32 code, first, last, pages;
    if (!(type & (XBOX_MEM_RESERVE | XBOX_MEM_COMMIT)) ||
        (type & ~(XBOX_MEM_RESERVE | XBOX_MEM_COMMIT | XBOX_MEM_TOP_DOWN | XBOX_MEM_NOZERO)))
        return XBOX_STATUS_INVALID_PARAMETER;
    code = protect_code(protect);
    if (code == BAD_CODE) return XBOX_STATUS_INVALID_PAGE_PROTECTION;
    if (*bytes == 0u) return XBOX_STATUS_INVALID_PARAMETER;
    if (*base == 0u) {
        if (*bytes > XBOX_USER_HIGHEST + 1u - XBOX_USER_LOWEST) return XBOX_STATUS_INVALID_PARAMETER;
        type |= XBOX_MEM_RESERVE;               /* a commit with no address reserves too, as NT does */
    } else if (*base < XBOX_USER_LOWEST || *base > XBOX_USER_HIGHEST || *bytes - 1u > XBOX_USER_HIGHEST - *base) {
        return XBOX_STATUS_INVALID_PARAMETER;
    }
    if (type & XBOX_MEM_RESERVE) {
        if (*base == 0u) {
            u32 size = (*bytes + PAGE_MASK) & ~PAGE_MASK;
            first = user_free_range(x, size, type & XBOX_MEM_TOP_DOWN);
            if (first == NONE) return XBOX_STATUS_NO_MEMORY;
            last = first + size - 1u;
        } else {
            first = *base & ~(GRAIN - 1u);
            last = (*base + *bytes - 1u) | PAGE_MASK;
            if (region_overlaps(x, first, last)) return XBOX_STATUS_CONFLICTING_ADDRESSES;
        }
        pages = ((last - first) >> SHIFT) + 1u;
        if (region_count(x) >= XBOX_REGIONS) return XBOX_STATUS_NO_MEMORY;
        if ((type & XBOX_MEM_COMMIT) && pages > x->mem.free_pages) return XBOX_STATUS_NO_MEMORY;
        region_insert(x, first, pages, XBOX_REGION_RESERVED, code_protect[code]);
        for (u32 k = 0; k < pages; ++k) x->pages[(first >> SHIFT) + k] = XBOX_PTE_RESERVED;
        if (type & XBOX_MEM_COMMIT) commit_pages(x, first >> SHIFT, pages, code);
        x->mem.generation++;
        *base = first;
        *bytes = pages << SHIFT;
        return XBOX_STATUS_SUCCESS;
    }
    {
        u32 i, need;
        const struct xbox_region *r;
        first = *base & ~PAGE_MASK;
        last = (*base + *bytes - 1u) | PAGE_MASK;
        i = region_at(x, first);
        if (i == NONE) return XBOX_STATUS_CONFLICTING_ADDRESSES;
        r = &x->mem.region[i];
        if (!region_is_user(r) || last > region_last(r)) return XBOX_STATUS_CONFLICTING_ADDRESSES;
        pages = ((last - first) >> SHIFT) + 1u;
        need = uncommitted_pages(x, first >> SHIFT, pages);
        if (need > x->mem.free_pages) return XBOX_STATUS_NO_MEMORY;
        commit_pages(x, first >> SHIFT, pages, code);
        x->mem.generation++;
        *base = first;
        *bytes = pages << SHIFT;
        return XBOX_STATUS_SUCCESS;
    }
}

u32 mem_virtual_free(struct xbox *x, u32 *base, u32 *bytes, u32 type) {
    u32 kind = type & (XBOX_MEM_DECOMMIT | XBOX_MEM_RELEASE), first, last, i;
    const struct xbox_region *r;
    if ((type & ~(XBOX_MEM_DECOMMIT | XBOX_MEM_RELEASE)) || kind == 0u || kind == (XBOX_MEM_DECOMMIT | XBOX_MEM_RELEASE))
        return XBOX_STATUS_INVALID_PARAMETER;
    if (*base > XBOX_USER_HIGHEST || (*bytes != 0u && *bytes - 1u > XBOX_USER_HIGHEST - *base))
        return XBOX_STATUS_INVALID_PARAMETER;
    if (kind == XBOX_MEM_RELEASE && *bytes != 0u) return XBOX_STATUS_INVALID_PARAMETER;
    first = *base & ~PAGE_MASK;
    i = region_at(x, first);
    if (i == NONE || !region_is_user(&x->mem.region[i])) return XBOX_STATUS_MEMORY_NOT_ALLOCATED;
    r = &x->mem.region[i];
    if (kind == XBOX_MEM_RELEASE) {
        u32 pages = r->pages;
        if (first != r->base) return XBOX_STATUS_FREE_VM_NOT_AT_BASE;
        uncommit_pages(x, first >> SHIFT, pages, 0u);
        region_remove(x, i);
        x->mem.generation++;
        *base = first;
        *bytes = pages << SHIFT;
        return XBOX_STATUS_SUCCESS;
    }
    last = *bytes == 0u ? region_last(r) : (*base + *bytes - 1u) | PAGE_MASK;
    if (last > region_last(r)) return XBOX_STATUS_UNABLE_TO_FREE_VM;
    uncommit_pages(x, first >> SHIFT, ((last - first) >> SHIFT) + 1u, XBOX_PTE_RESERVED);
    x->mem.generation++;
    *base = first;
    *bytes = last - first + 1u;
    return XBOX_STATUS_SUCCESS;
}

u32 mem_virtual_protect(struct xbox *x, u32 *base, u32 *bytes, u32 protect, u32 *old) {
    u32 code = protect_code(protect), first, last, pages, i;
    const struct xbox_region *r;
    if (code == BAD_CODE) return XBOX_STATUS_INVALID_PAGE_PROTECTION;
    if (*bytes == 0u || *base > XBOX_USER_HIGHEST || *bytes - 1u > XBOX_USER_HIGHEST - *base)
        return XBOX_STATUS_INVALID_PARAMETER;
    first = *base & ~PAGE_MASK;
    last = (*base + *bytes - 1u) | PAGE_MASK;
    i = region_at(x, first);
    if (i == NONE) return XBOX_STATUS_CONFLICTING_ADDRESSES;
    r = &x->mem.region[i];
    if (!region_is_user(r) || last > region_last(r)) return XBOX_STATUS_CONFLICTING_ADDRESSES;
    pages = ((last - first) >> SHIFT) + 1u;
    if (uncommitted_pages(x, first >> SHIFT, pages)) return XBOX_STATUS_NOT_COMMITTED;
    *old = code_protect[entry_code(x->pages[first >> SHIFT])];
    protect_pages(x, first >> SHIFT, pages, code);
    x->mem.generation++;
    *base = first;
    *bytes = last - first + 1u;
    return XBOX_STATUS_SUCCESS;
}

u32 mem_virtual_query(struct xbox *x, u32 va, u32 info[7]) {
    u32 page = va & ~PAGE_MASK, i, e, committed, code, run, p, last;
    const struct xbox_region *r;
    if (va > XBOX_USER_HIGHEST) return XBOX_STATUS_INVALID_PARAMETER;
    i = region_at(x, page);
    if (i == NONE) {
        u32 next = region_floor(x, page), limit = XBOX_USER_HIGHEST + 1u;
        next = next == NONE ? 0u : next + 1u;   /* the first region after it */
        if (next < region_count(x) && x->mem.region[next].base <= XBOX_USER_HIGHEST) limit = x->mem.region[next].base;
        info[0] = page;
        info[1] = 0;
        info[2] = 0;
        info[3] = limit - page;
        info[4] = XBOX_MEM_FREE;
        info[5] = XBOX_PAGE_NOACCESS;
        info[6] = 0;
        return XBOX_STATUS_SUCCESS;
    }
    r = &x->mem.region[i];
    e = x->pages[page >> SHIFT];
    committed = (e & XBOX_PTE_RAM) != 0u;
    code = entry_code(e);
    last = (r->base >> SHIFT) + r->pages - 1u;
    run = 1;
    for (p = (page >> SHIFT) + 1u; p <= last; ++p) {
        u32 f = x->pages[p & (XBOX_PAGE_ENTRIES - 1u)];
        if (((f & XBOX_PTE_RAM) != 0u) != committed || (committed && entry_code(f) != code)) break;
        run++;
    }
    info[0] = page;
    info[1] = r->base;
    info[2] = r->protect;
    info[3] = run << SHIFT;
    info[4] = committed ? XBOX_MEM_COMMIT : XBOX_MEM_RESERVE;
    info[5] = committed ? code_protect[code] : 0u;
    info[6] = r->kind == XBOX_REGION_IMAGE ? XBOX_MEM_IMAGE : XBOX_MEM_PRIVATE;
    return XBOX_STATUS_SUCCESS;
}

u32 memi_mark_image(struct xbox *x, u32 base) {
    u32 i = region_exact(x, base);
    if (i == NONE || x->mem.region[i].kind != XBOX_REGION_RESERVED) return 0;
    x->mem.region[i].kind = XBOX_REGION_IMAGE;
    return 1;
}

/* ================================================================ the kernel's own memory (Mm functions) */

static u32 pages_of(u32 bytes) { return (bytes >> SHIFT) + ((bytes & PAGE_MASK) != 0u); }

/* The physical pages [first, first + pages) given out as one allocation of `kind`, seen at 0x80000000 + their
 * physical address with protection `code`; zeros when `zero`. Its address, or 0 when the regions' table is full. */
static u32 window_alloc(struct xbox *x, u32 first, u32 pages, u32 kind, u32 code, u32 zero) {
    u32 base = XBOX_CONTIGUOUS + (first << SHIFT);
    if (region_insert(x, base, pages, kind, code_protect[code]) == NONE) return 0;
    for (u32 k = 0; k < pages; ++k) {
        u32 p = first + k;
        page_take(x, p);
        x->pages[CONTIGUOUS_FIRST + p] = ram_entry(p << SHIFT, code);
        if (zero)
            for (u32 i = 0; i < XBOX_PAGE; ++i) x->ram[(p << SHIFT) + i] = 0;
    }
    x->mem.generation++;
    return base;
}

u32 mem_contiguous_alloc(struct xbox *x, u32 bytes, u32 lowest, u32 highest, u32 align, u32 protect) {
    u32 pages = pages_of(bytes), step = 1, code = protect_code(protect), low, top, first;
    if (bytes == 0u || pages > XBOX_RAM_PAGES) return 0;
    if (align > XBOX_PAGE) {
        u32 a = XBOX_PAGE;
        while (a < align && a < 0x80000000u) a <<= 1;
        if (a < align) return 0;
        step = a >> SHIFT;
    }
    if (highest > RAM_TOP_BYTE) highest = RAM_TOP_BYTE;
    if (highest < PAGE_MASK) return 0;
    top = ((highest + 1u) >> SHIFT) - 1u;       /* the last page whose last byte is at most highest */
    low = (lowest >> SHIFT) + ((lowest & PAGE_MASK) != 0u);
    if (low > top || top - low + 1u < pages) return 0;
    first = run_from_top(x, pages, step, low, top);
    if (first == NONE) return 0;
    if (code == BAD_CODE) code = MEMI_CODE_READWRITE;
    return window_alloc(x, first, pages, XBOX_REGION_CONTIGUOUS, code, 0);
}

u32 mem_system_alloc(struct xbox *x, u32 bytes, u32 protect) {
    u32 pages = pages_of(bytes), code = protect_code(protect), first;
    if (bytes == 0u || pages > XBOX_RAM_PAGES) return 0;
    first = run_from_top(x, pages, 1u, 0u, GPU_FIRST_PAGE - 1u);
    if (first == NONE) return 0;
    if (code == BAD_CODE) code = MEMI_CODE_READWRITE;
    return window_alloc(x, first, pages, XBOX_REGION_SYSTEM, code, 1);
}

u32 mem_free(struct xbox *x, u32 va) {
    u32 i = region_exact(x, va), first, pages;
    const struct xbox_region *r;
    if (i == NONE) return 0;
    r = &x->mem.region[i];
    if ((r->kind != XBOX_REGION_CONTIGUOUS && r->kind != XBOX_REGION_SYSTEM) || va == XBOX_KERNEL_BASE ||
        va < XBOX_CONTIGUOUS)
        return 0;
    first = (va - XBOX_CONTIGUOUS) >> SHIFT;
    pages = r->pages;
    if (first >= XBOX_RAM_PAGES || pages > XBOX_RAM_PAGES - first) return 0;
    for (u32 k = 0; k < pages; ++k) {
        page_give(x, first + k);
        x->pages[CONTIGUOUS_FIRST + first + k] = ram_entry((first + k) << SHIFT, MEMI_CODE_READWRITE);
    }
    region_remove(x, i);
    x->mem.generation++;
    return pages << SHIFT;
}

u32 mem_allocation_bytes(struct xbox *x, u32 va) {
    u32 i = region_exact(x, va);
    return i == NONE ? 0u : x->mem.region[i].pages << SHIFT;
}

u32 mem_physical(struct xbox *x, u32 va) {
    u32 e = x->pages[va >> SHIFT];
    if ((e & XBOX_PTE_READ_FAST) != XBOX_PTE_READ_FAST) return 0;
    return (e & XBOX_PTE_RAM_FRAME) | (va & PAGE_MASK);
}

u32 mem_protect_of(struct xbox *x, u32 va) {
    u32 e = x->pages[va >> SHIFT];
    if (!(e & XBOX_PTE_PRESENT)) return 0;
    if (e & XBOX_PTE_RAM) return code_protect[entry_code(e)];
    if (e & XBOX_PTE_DEVICE) return XBOX_PAGE_READWRITE | XBOX_PAGE_NOCACHE;
    return 0;
}

/* Every page of the range must be committed RAM (a user page, or the windows' pages); then all take the protection.
 * 1 when done, 0 (nothing changed) otherwise. */
u32 mem_set_protect(struct xbox *x, u32 va, u32 bytes, u32 protect) {
    u32 code = protect_code(protect), first, count;
    if (code == BAD_CODE || bytes == 0u || bytes - 1u > 0xFFFFFFFFu - va) return 0;
    first = va >> SHIFT;
    count = ((va + bytes - 1u) >> SHIFT) - first + 1u;
    for (u32 k = 0; k < count; ++k)
        if (!(x->pages[first + k] & XBOX_PTE_RAM)) return 0;
    protect_pages(x, first, count, code);
    x->mem.generation++;
    return 1;
}

u32 mem_map_io(struct xbox *x, u32 physical, u32 bytes, u32 protect) {
    (void)x;
    (void)protect;
    if (bytes == 0u || bytes - 1u > 0xFFFFFFFFu - physical) return 0;
    for (u32 w = 0; w < DEVICE_WINDOWS; ++w)
        if (physical - device_window[w][0] < device_window[w][1] &&
            bytes <= device_window[w][1] - (physical - device_window[w][0]))
            return physical;
    if (physical < XBOX_RAM_BYTES && bytes <= XBOX_RAM_BYTES - physical) return XBOX_CONTIGUOUS + physical;
    return 0;
}

void mem_statistics(struct xbox *x, u32 out[9]) {
    u32 committed = 0, reserved = 0, image = 0, system = 0, n = region_count(x);
    for (u32 i = 0; i < n; ++i) {
        const struct xbox_region *r = &x->mem.region[i];
        if (r->kind == XBOX_REGION_RESERVED) {
            reserved += r->pages;
            committed += committed_pages(x, r);
        } else if (r->kind == XBOX_REGION_IMAGE) {
            image += committed_pages(x, r);
        } else if (r->kind == XBOX_REGION_SYSTEM) {
            system += r->pages;
        }
    }
    out[0] = 36u;
    out[1] = XBOX_RAM_PAGES;
    out[2] = x->mem.free_pages;
    out[3] = committed << SHIFT;
    out[4] = reserved << SHIFT;
    out[5] = 0;
    out[6] = system;
    out[7] = 0;
    out[8] = image;
}

/* ================================================================ the picture shown */

u32 xbox_display(const struct xbox *x, struct xbox_display *d) {
    u32 bytes, pitch, width, height, phys, row, rows;
    if (x->video.set == 0u && x->video.flips == 0u) return 0;
    switch (x->video.format) {
    case XBOX_FMT_LIN_A8R8G8B8: case XBOX_FMT_LIN_X8R8G8B8: bytes = 4u; break;
    case XBOX_FMT_LIN_A1R5G5B5: case XBOX_FMT_LIN_R5G6B5: case XBOX_FMT_LIN_X1R5G5B5: bytes = 2u; break;
    default: return 0;
    }
    pitch = x->video.pitch ? x->video.pitch : 640u * bytes;
    if (pitch > 8192u) return 0;
    width = pitch / bytes;
    if (width > 1920u) width = 1920u;
    if (width == 0u) return 0;
    height = width <= 720u ? 480u : width <= 1280u ? 720u : 1080u;
    phys = x->video.crtc_start & (XBOX_RAM_BYTES - 1u);
    row = width * bytes;
    if (row > XBOX_RAM_BYTES - phys) return 0;
    rows = (XBOX_RAM_BYTES - phys - row) / pitch + 1u;
    if (rows < height) height = rows;
    d->phys = phys;
    d->width = width;
    d->height = height;
    d->pitch = pitch;
    d->format = x->video.format;
    d->bytes = bytes;
    return 1;
}
