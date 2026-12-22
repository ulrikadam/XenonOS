/* XBOX.XOA (GPL-2.0): the doors of the memory-and-loaders module's own bench (essai_memoire.py, essai_chargeurs.py).
 *
 * mem.c, xbe.c and xiso.c alone, built as a Windows library with Zig and driven from Python (ctypes): what
 * xbox_start does for them (the struct emptied, `ram`, `pages` and the host given, mem_start), the one kernel function
 * they call (kernel_export_address) as a stub, guard areas of 64 KiB filled with a pattern before and after the RAM,
 * the page table and the machine's struct (m_guards checks them), and the host's disc from a file (fopen, _fseeki64)
 * or from bytes the bench keeps. PC only: it uses the C library. */
#include <stdio.h>
#include "xbox.h"
#include "mem_interne.h"

#define OUT __declspec(dllexport)
#define GUARD 65536u
#define GUARD_BYTE 0xA5u
#define GUARD_WORD 0xDEADBEEFu
#define ENTS 64u
#define NONE 0xFFFFFFFFu

static struct {
    u8 before[GUARD];
    struct xbox x;
    u8 after[GUARD];
} box;
static u8 ram_area[GUARD + XBOX_RAM_BYTES + GUARD];
static u32 page_area[GUARD / 4u + XBOX_PAGE_ENTRIES + GUARD / 4u];
#define X (&box.x)
#define RAM (ram_area + GUARD)
#define PAGES (page_area + GUARD / 4u)

/* ================================================================ the host */
static FILE *disc_file;
static const u8 *disc_memory;
static u64 disc_size;
static u32 disc_most;           /* the host gives at most this many bytes a call (0: as asked) */
static u32 exports_asked;

static u32 disc_read(void *self, u64 offset, void *out, u32 bytes) {
    (void)self;
    if (offset >= disc_size) return 0;
    if (bytes > disc_size - offset) bytes = (u32)(disc_size - offset);
    if (disc_most && bytes > disc_most) bytes = disc_most;
    if (disc_memory) {
        for (u32 i = 0; i < bytes; ++i) ((u8 *)out)[i] = disc_memory[offset + i];
        return bytes;
    }
    if (!disc_file || _fseeki64(disc_file, (long long)offset, SEEK_SET)) return 0;
    return (u32)fread(out, 1, bytes, disc_file);
}

static u32 utc(void *self) {
    (void)self;
    return 1797638400u;                 /* fixed */
}

u32 kernel_export_address(struct xbox *x, u32 ordinal) {
    (void)x;
    exports_asked++;
    return ordinal >= 1u && ordinal < XBOX_TRAPS ? XBOX_TRAP_ADDRESS(ordinal) : 0u;
}

static void host_given(void) {
    X->host.self = 0;
    X->host.disc_read = disc_read;
    X->host.disc_bytes = disc_size;
    X->host.utc = utc;
}

/* ================================================================ the machine and its guards */
OUT void m_start(void) {
    u8 *b = (u8 *)&box.x;
    for (size_t i = 0; i < sizeof(box.x); ++i) b[i] = 0;
    for (u32 i = 0; i < GUARD; ++i) {
        box.before[i] = box.after[i] = (u8)GUARD_BYTE;
        ram_area[i] = ram_area[GUARD + XBOX_RAM_BYTES + i] = (u8)GUARD_BYTE;
    }
    for (u32 i = 0; i < GUARD / 4u; ++i) page_area[i] = page_area[GUARD / 4u + XBOX_PAGE_ENTRIES + i] = GUARD_WORD;
    X->ram = RAM;
    X->pages = PAGES;
    host_given();
    exports_asked = 0;
    mem_start(X);
}

OUT u32 m_guards(void) {
    for (u32 i = 0; i < GUARD; ++i) {
        if (box.before[i] != GUARD_BYTE || box.after[i] != GUARD_BYTE) return 0;
        if (ram_area[i] != GUARD_BYTE || ram_area[GUARD + XBOX_RAM_BYTES + i] != GUARD_BYTE) return 0;
    }
    for (u32 i = 0; i < GUARD / 4u; ++i)
        if (page_area[i] != GUARD_WORD || page_area[GUARD / 4u + XBOX_PAGE_ENTRIES + i] != GUARD_WORD) return 0;
    return X->ram == RAM && X->pages == PAGES;
}

OUT u32 m_struct_bytes(void) { return (u32)sizeof(struct xbox); }
OUT u8 *m_ram(void) { return RAM; }
OUT u32 *m_pages(void) { return PAGES; }
OUT u32 *m_used(void) { return X->mem.used; }
OUT u32 m_pte(u32 page) { return PAGES[page & (XBOX_PAGE_ENTRIES - 1u)]; }
OUT u32 m_exports(void) { return exports_asked; }

/* 0 pending, 1 vector, 2 code, 3 address, 4 eip */
OUT u32 m_fault(u32 i) {
    const struct xbox_fault *f = &X->fault;
    return i == 0 ? f->pending : i == 1 ? f->vector : i == 2 ? f->code : i == 3 ? f->address : f->eip;
}
OUT void m_fault_clear(void) { X->fault.pending = X->fault.vector = X->fault.code = X->fault.address = X->fault.eip = 0; }

/* 0 mode, 1 format, 2 pitch, 3 frame, 4 set, 5 crtc_start, 6 flips, 7 vblank */
OUT u32 m_video(u32 i) {
    const struct xbox_video *v = &X->video;
    const u32 f[8] = {v->mode, v->format, v->pitch, v->frame, v->set, v->crtc_start, v->flips, v->vblank};
    return f[i & 7u];
}
OUT void m_video_set(u32 i, u32 value) {
    struct xbox_video *v = &X->video;
    u32 *f[8] = {&v->mode, &v->format, &v->pitch, &v->frame, &v->set, &v->crtc_start, &v->flips, &v->vblank};
    *f[i & 7u] = value;
}
OUT void m_cycles_set(u64 c) { X->cycles = c; }

/* x->mem: 0 free_pages, 1 regions, 2 generation, 3 dma_put, 4 dma_get, 5 crtc_intr, 6 pci_address, 7 device_reads,
 * 8 device_writes, 9 port_reads, 10 port_writes, 11 device_last, 12 port_last; 64 + k: own[k]. */
OUT u32 m_mem(u32 i) {
    const struct xbox_mem *m = &X->mem;
    const u32 f[13] = {m->free_pages, m->regions, m->generation, m->dma_put, m->dma_get, m->crtc_intr, m->pci_address,
                       m->device_reads, m->device_writes, m->port_reads, m->port_writes, m->device_last, m->port_last};
    if (i >= 64u && i < 128u) return m->own[i - 64u];
    return i < 13u ? f[i] : 0u;
}
OUT void m_region(u32 i, u32 *out) {
    const struct xbox_region *r = &X->mem.region[i % XBOX_REGIONS];
    out[0] = r->base;
    out[1] = r->pages;
    out[2] = r->kind;
    out[3] = r->protect;
}
/* The whole table (XBOX_REGIONS x 4 u32: base, pages, kind, protect), and the devices' cells (2 u32 each). */
OUT u32 *m_region_table(void) { return &X->mem.region[0].base; }
OUT u32 *m_cell_table(void) { return &X->mem.cell[0].address; }

/* ================================================================ mem.c */
OUT u32 m_read(u32 va, u32 n) { return mem_read(X, va, n); }
OUT void m_write(u32 va, u32 n, u32 value) { mem_write(X, va, n, value); }
OUT long long m_host(u32 va, u32 write) {
    u8 *p = mem_host(X, va, write);
    return p ? (long long)(p - RAM) : -1;
}
OUT u32 m_port_read(u32 port, u32 n) { return mem_port_read(X, port, n); }
OUT void m_port_write(u32 port, u32 n, u32 value) { mem_port_write(X, port, n, value); }
OUT u32 m_get(u32 va, u8 *out, u32 n) { return mem_get(X, va, out, n); }
OUT u32 m_put(u32 va, const u8 *in, u32 n) { return mem_put(X, va, in, n); }
OUT u32 m_put_count(u32 va, const u8 *in, u32 n) { return memi_put_count(X, va, in, n); }
OUT u32 m_fill(u32 va, u32 value, u32 n) { return mem_fill(X, va, value, n); }
/* io: base, bytes (and old for m_vprotect), in and out */
OUT u32 m_valloc(u32 *io, u32 type, u32 protect) { return mem_virtual_alloc(X, &io[0], &io[1], type, protect); }
OUT u32 m_vfree(u32 *io, u32 type) { return mem_virtual_free(X, &io[0], &io[1], type); }
OUT u32 m_vprotect(u32 *io, u32 protect) { return mem_virtual_protect(X, &io[0], &io[1], protect, &io[2]); }
OUT u32 m_vquery(u32 va, u32 *info) { return mem_virtual_query(X, va, info); }
OUT u32 m_calloc(u32 bytes, u32 lowest, u32 highest, u32 align, u32 protect) {
    return mem_contiguous_alloc(X, bytes, lowest, highest, align, protect);
}
OUT u32 m_salloc(u32 bytes, u32 protect) { return mem_system_alloc(X, bytes, protect); }
OUT u32 m_free(u32 va) { return mem_free(X, va); }
OUT u32 m_asize(u32 va) { return mem_allocation_bytes(X, va); }
OUT u32 m_phys(u32 va) { return mem_physical(X, va); }
OUT u32 m_prot(u32 va) { return mem_protect_of(X, va); }
OUT u32 m_setprot(u32 va, u32 bytes, u32 protect) { return mem_set_protect(X, va, bytes, protect); }
OUT u32 m_mapio(u32 physical, u32 bytes, u32 protect) { return mem_map_io(X, physical, bytes, protect); }
OUT void m_stats(u32 *out) { mem_statistics(X, out); }
/* Speed: n accesses of one kind in a loop here (the caller takes the time): 0 reads across two pages, 1 writes across
 * two pages, 2 a device's registers read, 3 written, 4 the fast path (xbox_read32 inside a page), 5 the fast path's
 * writes (xbox_write32). Returns a sum of what was read, so that nothing is left out by the compiler. */
OUT u32 m_bench(u32 kind, u32 n) {
    u32 sum = 0;
    for (u32 i = 0; i < n; ++i) {
        switch (kind) {
        case 0: sum += mem_read(X, 0x80100FFEu + ((i & 255u) << 12), 4u); break;
        case 1: mem_write(X, 0x80100FFEu + ((i & 255u) << 12), 4u, i); break;
        case 2: sum += mem_read(X, 0xFD100000u + ((i & 1023u) << 2), 4u); break;
        case 3: mem_write(X, 0xFD100000u + ((i & 1023u) << 2), 4u, i); break;
        case 4: sum += xbox_read32(X, 0x80100000u + ((i & 0xFFFFu) << 2)); break;
        default: xbox_write32(X, 0x80100000u + ((i & 0xFFFFu) << 2), i); break;
        }
    }
    return sum;
}
OUT u32 m_mark_image(u32 base) { return memi_mark_image(X, base); }
/* phys, width, height, pitch, format, bytes */
OUT u32 m_display(u32 *out) {
    struct xbox_display d = {0, 0, 0, 0, 0, 0};
    u32 r = xbox_display(X, &d);
    out[0] = d.phys;
    out[1] = d.width;
    out[2] = d.height;
    out[3] = d.pitch;
    out[4] = d.format;
    out[5] = d.bytes;
    return r;
}

/* ================================================================ the disc (xiso.c) */
static struct xbox_dirent ents[ENTS];

static void disc_close(void) {
    if (disc_file) fclose(disc_file);
    disc_file = 0;
    disc_memory = 0;
    disc_size = 0;
}
OUT u32 m_disc(const char *path) {
    disc_close();
    if (path) {
        disc_file = fopen(path, "rb");
        if (disc_file && !_fseeki64(disc_file, 0, SEEK_END)) disc_size = (u64)_ftelli64(disc_file);
    }
    host_given();
    return disc_file != 0;
}
OUT void m_disc_memory(const u8 *data, u64 size) {
    disc_close();
    disc_memory = data;
    disc_size = data ? size : 0u;
    host_given();
}
OUT void m_disc_none(void) {           /* no callback at all */
    X->host.disc_read = 0;
    X->host.disc_bytes = 0;
}
OUT void m_disc_bytes(u64 n) { X->host.disc_bytes = n; }   /* the size the host says (to lie) */
OUT void m_disc_most(u32 n) { disc_most = n; }
/* A volume as if found (for the XBE trials: a file is then any range of the image), the cache emptied. */
OUT void m_disc_found(u32 found, u64 base) {
    X->disc.found = found;
    X->disc.base = base;
    for (u32 i = 0; i < XBOX_DISC_CACHE; ++i) {
        X->disc.cache_at[i] = ~0ull;
        X->disc.cache_age[i] = 0;
    }
}
OUT u32 m_xiso_open(void) { return xiso_open(X); }
/* 0 found, 1 partition, 2-3 base (low, high), 4 reads, 5 failures, 6-7 bytes read (low, high), 8 root sector,
 * 9 root bytes, 10 root attributes, 11 root name bytes */
OUT u32 m_disc_info(u32 i) {
    const struct xbox_disc *d = &X->disc;
    switch (i) {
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
    case 10: return d->root.attributes;
    case 11: return d->root.name_bytes;
    default: return 0;
    }
}
OUT void m_root(u32 slot) { ents[slot % ENTS] = X->disc.root; }
OUT u32 m_find(u32 from, const char *path, u32 to) {
    return xiso_find(X, from == NONE ? 0 : &ents[from % ENTS], path, &ents[to % ENTS]);
}
OUT u32 m_list(u32 dir, u32 *cursor, u32 to) { return xiso_list(X, &ents[dir % ENTS], cursor, &ents[to % ENTS]); }
/* sector, bytes, attributes, name_bytes; the name (256 bytes with its 0) */
OUT void m_ent(u32 slot, u32 *out, char *name) {
    const struct xbox_dirent *e = &ents[slot % ENTS];
    out[0] = e->sector;
    out[1] = e->bytes;
    out[2] = e->attributes;
    out[3] = e->name_bytes;
    for (u32 i = 0; i <= XBOX_NAME_MOST; ++i) name[i] = e->name[i];
}
OUT void m_ent_set(u32 slot, u32 sector, u32 bytes, u32 attributes) {
    struct xbox_dirent *e = &ents[slot % ENTS];
    e->sector = sector;
    e->bytes = bytes;
    e->attributes = attributes;
    e->name_bytes = 0;
    e->name[0] = 0;
}
OUT u32 m_xread(u32 slot, u32 offset, u8 *out, u32 bytes) { return xiso_read(X, &ents[slot % ENTS], offset, out, bytes); }
OUT u32 m_xread_guest(u32 slot, u32 offset, u32 va, u32 bytes) {
    return xiso_read_guest(X, &ents[slot % ENTS], offset, va, bytes);
}

/* ================================================================ the loader (xbe.c) */
OUT u32 m_xbe_load(u32 slot) { return xbe_load(X, &ents[slot % ENTS]); }
OUT u32 m_xbe_load_self(void) { return xbe_load(X, &X->xbe.file); }   /* (the file given is x->xbe.file itself) */
OUT u32 m_xbe_section(u32 i) { return xbe_load_section(X, i); }
/* 0 loaded, 1 kind, 2 error, 3 base, 4 image bytes, 5 header bytes, 6 entry, 7 thunk, 8 stack, 9 init flags, 10 tls,
 * 11 tls_start, 12 tls_end, 13 tls_index, 14 tls_callbacks, 15 tls_zero, 16 cert, 17 title, 18 region, 19 media,
 * 20 version, 21 disc number, 22 imports, 23 sections, 24 libraries, 25 file sector, 26 file bytes */
OUT u32 m_xbe(u32 i) {
    const struct xbox_xbe *b = &X->xbe;
    const u32 f[27] = {b->loaded, b->kind, b->error, b->base, b->image_bytes, b->header_bytes, b->entry, b->thunk,
                       b->stack_bytes, b->init_flags, b->tls, b->tls_start, b->tls_end, b->tls_index, b->tls_callbacks,
                       b->tls_zero, b->cert, b->title_id, b->region, b->media, b->version, b->disc_number, b->imports,
                       b->sections, b->libraries, b->file.sector, b->file.bytes};
    return i < 27u ? f[i] : 0u;
}
/* flags, va, vsize, raw, rsize, header, loaded */
OUT void m_xbe_sec(u32 i, u32 *out) {
    const struct xbox_xbe_section *s = &X->xbe.section[i % XBOX_XBE_SECTIONS];
    out[0] = s->flags;
    out[1] = s->va;
    out[2] = s->vsize;
    out[3] = s->raw;
    out[4] = s->rsize;
    out[5] = s->header;
    out[6] = s->loaded;
}
/* the name (9 bytes with its 0); debug, major, minor, build, qfe */
OUT void m_xbe_lib(u32 i, char *name, u32 *out) {
    const struct xbox_xbe_library *l = &X->xbe.library[i % XBOX_XBE_LIBRARIES];
    for (u32 k = 0; k < 9u; ++k) name[k] = l->name[k];
    out[0] = l->debug;
    out[1] = l->major;
    out[2] = l->minor;
    out[3] = l->build;
    out[4] = l->qfe;
}
