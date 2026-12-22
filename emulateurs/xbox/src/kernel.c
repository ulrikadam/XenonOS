/* XBOX.XOA (GPL-2.0): the Xbox kernel rewritten (HLE): its exports' dispatch, its guest memory, its pool, handles and
 * objects, the disc's files, and the memory, video, HAL, debug, Rtl, crypto and settings exports.
 *
 * A game calls an export through its thunk: the export's trap stub (FE 38 lo hi) at XBOX_TRAP_ADDRESS(ordinal), which
 * the processor hands to kernel_call. The arguments are read from the guest's stack (and ECX, EDX for fastcall), the
 * work is done here or in kthread.c (threads, waits, time, timers, DPCs), the result goes in EAX (EDX:EAX), the
 * arguments are popped as the convention says and EIP is the return address. The guest is untrusted: every pointer,
 * handle, count and string is checked; its memory is reached only through mem_get, mem_put, mem_fill, xbox_peek and
 * xbox_poke, which never fault: a bad pointer gives STATUS_ACCESS_VIOLATION (or is ignored by a function that returns
 * nothing). No real key is ever given: every key export is zeros. */
#include "noyau_interne.h"

#define PATH_MOST 512u                  /* an object name's bytes, at most 511 */

/* ================================================================ the exports' table (from xbox.h's list) */
struct k_row { u8 kind, words; };
#define K_ROW(ordinal, name, kind, words) [ordinal] = {XBOX_KIND_##kind, words},
static const struct k_row k_rows[XBOX_EXPORTS_LAST + 1u] = {XBOX_KERNEL_EXPORTS(K_ROW)};
#undef K_ROW

/* ================================================================ small helpers */

static void zero_bytes(void *p, u32 n) {
    u8 *b = (u8 *)p;
    for (u32 i = 0; i < n; ++i) b[i] = 0;
}
static u32 round_up(u32 n, u32 to) { return (n + to - 1u) & ~(to - 1u); }
static u32 peek32(struct xbox *x, u32 va, u32 *ok) {
    u32 v = 0;
    if (!xbox_peek(x, va, 4u, &v)) *ok = 0;
    return v;
}
static u32 guest_u64(struct xbox *x, u32 va, u64 *v) {
    u8 b[8];
    if (!mem_get(x, va, b, 8u)) return 0;
    *v = le64(b);
    return 1;
}
u32 k_guest_s64(struct xbox *x, u32 va, s64 *value) {
    u64 v;
    if (!guest_u64(x, va, &v)) return 0;
    *value = (s64)v;
    return 1;
}
static u32 put_u64(struct xbox *x, u32 va, u64 v) {
    u8 b[8];
    put64(b, v);
    return mem_put(x, va, b, 8u);
}
static char lower(char ch) { return ch >= 'A' && ch <= 'Z' ? (char)(ch + 32) : ch; }
static char upper(char ch) { return ch >= 'a' && ch <= 'z' ? (char)(ch - 32) : ch; }
static u32 wupper(u32 w) {
    if ((w >= 'a' && w <= 'z') || (w >= 0xE0u && w <= 0xFEu && w != 0xF7u)) return w - 32u;
    return w;
}
static u32 wlower(u32 w) {
    if ((w >= 'A' && w <= 'Z') || (w >= 0xC0u && w <= 0xDEu && w != 0xD7u)) return w + 32u;
    return w;
}
static u32 is_sep(char ch) { return ch == '\\' || ch == '/'; }
static u32 text_bytes(const char *s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

/* A window on the guest's bytes read in order, refilled 64 bytes at a time inside one page; at most `budget` bytes
 * read in all (a format or a string the guest makes as long as it likes ends there). */
struct k_reader {
    struct xbox *x;
    u32 va, base, have, budget;
    u8 b[64];
};
static void reader_at(struct k_reader *r, struct xbox *x, u32 va) {
    r->x = x;
    r->va = va;
    r->base = 0;
    r->have = 0;
    r->budget = 0x20000u;
}
static u32 reader_byte(struct k_reader *r, u32 *out) {
    if (!r->budget) return 0;
    r->budget--;
    if (r->va - r->base >= r->have) {
        u32 chunk = 64u, left = XBOX_PAGE - (r->va & (XBOX_PAGE - 1u));
        if (chunk > left) chunk = left;
        if (!mem_get(r->x, r->va, r->b, chunk)) {
            r->have = 0;
            return 0;
        }
        r->base = r->va;
        r->have = chunk;
    }
    *out = r->b[r->va - r->base];
    r->va++;
    return 1;
}
static u32 reader_wide(struct k_reader *r, u32 *out) {
    u32 lo, hi;
    if (!reader_byte(r, &lo) || !reader_byte(r, &hi)) return 0;
    *out = lo | (hi << 8);
    return 1;
}

/* The length of the guest's zero-ended string at va (bytes, or u16 characters when wide), at most `most`. */
static u32 guest_strlen(struct xbox *x, u32 va, u32 wide, u32 most) {
    struct k_reader r;
    u32 n = 0, ch;
    reader_at(&r, x, va);
    while (n < most && (wide ? reader_wide(&r, &ch) : reader_byte(&r, &ch)) && ch) ++n;
    return n;
}

/* ANSI_STRING, UNICODE_STRING, OBJECT_STRING: u16 Length, u16 MaximumLength, the characters' address. */
struct k_string { u32 length, maximum, buffer; };
static u32 string_read(struct xbox *x, u32 va, struct k_string *s) {
    u8 b[8];
    if (!va || !mem_get(x, va, b, 8u)) return 0;
    s->length = le16(b);
    s->maximum = le16(b + 2);
    s->buffer = le32(b + 4);
    return 1;
}
static u32 string_write(struct xbox *x, u32 va, u32 length, u32 maximum, u32 buffer) {
    u8 b[8];
    put16(b, (u16)length);
    put16(b + 2, (u16)maximum);
    put32(b + 4, buffer);
    return mem_put(x, va, b, 8u);
}

/* Guest bytes copied (memmove: overlap allowed), through a small buffer; 1 when every byte was there. */
static u32 guest_move(struct xbox *x, u32 dst, u32 src, u32 n) {
    u8 b[512];
    if (!n || dst == src) return 1;
    if (dst < src || dst - src >= n) {
        for (u32 done = 0; done < n;) {
            u32 k = n - done > sizeof(b) ? (u32)sizeof(b) : n - done;
            if (!mem_get(x, src + done, b, k) || !mem_put(x, dst + done, b, k)) return 0;
            done += k;
        }
    } else {
        for (u32 left = n; left;) {
            u32 k = left > sizeof(b) ? (u32)sizeof(b) : left;
            left -= k;
            if (!mem_get(x, src + left, b, k) || !mem_put(x, dst + left, b, k)) return 0;
        }
    }
    return 1;
}

/* ================================================================ the end, the debug text */

void k_end(struct xbox *x, u32 reason, u32 code, u32 eip, u32 address) {
    if (x->state == XBOX_ENDED) return;
    x->state = XBOX_ENDED;
    x->end.reason = reason;
    x->end.code = code;
    x->end.eip = eip;
    x->end.address = address;
    x->end.thread = x->k.current;
}

void k_debug_text(struct xbox *x, const char *text, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) {
        x->k.debug[x->k.debug_total % XBOX_DEBUG_BYTES] = text[i];
        x->k.debug_total++;
        if (text[i] == '\n') x->k.debug_lines++;
    }
}

/* ================================================================ the kernel's guest memory */

static u32 data_address(u32 ordinal) {
    switch (ordinal) {
    case XK_ExEventObjectType: return KV_TYPE(KT_EVENT);
    case XK_ExMutantObjectType: return KV_TYPE(KT_MUTANT);
    case XK_ExSemaphoreObjectType: return KV_TYPE(KT_SEMAPHORE);
    case XK_ExTimerObjectType: return KV_TYPE(KT_TIMER);
    case XK_HalDiskCachePartitionCount: return KV_DISK_CACHE_PARTITIONS;
    case XK_HalDiskModelNumber: return KV_DISK_MODEL;
    case XK_HalDiskSerialNumber: return KV_DISK_SERIAL;
    case XK_IoCompletionObjectType: return KV_TYPE(KT_COMPLETION);
    case XK_IoDeviceObjectType: return KV_TYPE(KT_DEVICE);
    case XK_IoFileObjectType: return KV_TYPE(KT_FILE);
    case XK_KdDebuggerEnabled: return KV_DEBUGGER_ENABLED;
    case XK_KdDebuggerNotPresent: return KV_DEBUGGER_NOT_PRESENT;
    case XK_MmGlobalData: return KV_MM_GLOBAL_DATA;
    case XK_KeInterruptTime: return KV_INTERRUPT_TIME;
    case XK_KeSystemTime: return KV_SYSTEM_TIME;
    case XK_KeTickCount: return KV_TICK_COUNT;
    case XK_KeTimeIncrement: return KV_TIME_INCREMENT;
    case XK_KiBugCheckData: return KV_BUG_CHECK_DATA;
    case XK_LaunchDataPage: return KV_LAUNCH_DATA_PAGE;
    case XK_ObDirectoryObjectType: return KV_TYPE(KT_DIRECTORY);
    case XK_ObpObjectHandleTable: return KV_HANDLE_TABLE;
    case XK_ObSymbolicLinkObjectType: return KV_TYPE(KT_LINK);
    case XK_PsThreadObjectType: return KV_TYPE(KT_THREAD);
    case XK_XboxEEPROMKey: return KV_EEPROM_KEY;
    case XK_XboxHardwareInfo: return KV_HARDWARE_INFO;
    case XK_XboxHDKey: return KV_HD_KEY;
    case XK_XboxKrnlVersion: return KV_KRNL_VERSION;
    case XK_XboxSignatureKey: return KV_SIGNATURE_KEY;
    case XK_XeImageFileName: return KV_IMAGE_FILE_NAME;
    case XK_XboxLANKey: return KV_LAN_KEY;
    case XK_XboxAlternateSignatureKeys: return KV_ALTERNATE_KEYS;
    case XK_XePublicKeyData: return KV_PUBLIC_KEY;
    case XK_HalBootSMCVideoMode: return KV_SMC_VIDEO_MODE;
    case XK_IdexChannelObject: return KV_IDEX_CHANNEL;
    default: return 0;
    }
}

static void put_ostring(struct xbox *x, u32 at, u32 chars_at, const char *text) {
    u32 n = text_bytes(text);
    mem_put(x, chars_at, text, n + 1u);
    string_write(x, at, n, n + 1u, chars_at);
}

void k_build_memory(struct xbox *x) {
    u8 b[512];
    /* The trap stubs: FE 38, then the number (16 bits). */
    for (u32 n = 0; n < XBOX_TRAPS; n += 128u) {
        for (u32 j = 0; j < 128u; ++j) {
            b[4u * j] = XBOX_TRAP_BYTE0;
            b[4u * j + 1u] = XBOX_TRAP_BYTE1;
            b[4u * j + 2u] = (u8)(n + j);
            b[4u * j + 3u] = (u8)((n + j) >> 8);
        }
        mem_put(x, XBOX_TRAP_ADDRESS(n), b, 512u);
    }
    mem_fill(x, KV(XBOX_TRAPS * 4u), 0, KV_USED - XBOX_TRAPS * 4u);
    xbox_poke(x, KV_TIME_INCREMENT, 4u, 10000u);
    /* XboxKrnlVersion 1.0.5838.1. */
    xbox_poke(x, KV_KRNL_VERSION, 2u, 1u);
    xbox_poke(x, KV_KRNL_VERSION + 2u, 2u, 0u);
    xbox_poke(x, KV_KRNL_VERSION + 4u, 2u, 5838u);
    xbox_poke(x, KV_KRNL_VERSION + 6u, 2u, 1u);
    /* XboxHardwareInfo: Flags 0, GpuRevision 0, McpRevision 0 (no public page this project may read gives a retail
     * console's values). */
    xbox_poke(x, KV_DEBUGGER_ENABLED, 1u, 0);
    xbox_poke(x, KV_DEBUGGER_NOT_PRESENT, 1u, 1u);
    xbox_poke(x, KV_LAUNCH_DATA_PAGE, 4u, 0);
    xbox_poke(x, KV_DISK_CACHE_PARTITIONS, 4u, 3u);
    xbox_poke(x, KV_SMC_VIDEO_MODE, 4u, 0);
    put_ostring(x, KV_IMAGE_FILE_NAME, KV(0x1080), "\\Device\\CdRom0\\default.xbe");
    put_ostring(x, KV_DISK_MODEL, KV(0x10A8), "XENONOS");
    put_ostring(x, KV_DISK_SERIAL, KV(0x10B8), "0");
    /* What a file handle's waits see: a notification event, always signaled, behind a count that never ends. */
    xbox_poke(x, KV_FILE_OBJECT_HEADER + OH_POINTERS, 4u, 0x40000000u);
    xbox_poke(x, KV_FILE_OBJECT_HEADER + OH_HANDLES, 4u, 0x40000000u);
    xbox_poke(x, KV_FILE_OBJECT_HEADER + OH_TYPE, 4u, KV_TYPE(KT_FILE));
    xbox_poke(x, KV_FILE_OBJECT + DH_TYPE, 1u, XBOX_EVENT_NOTIFICATION_OBJECT);
    xbox_poke(x, KV_FILE_OBJECT + 2u, 1u, 4u);
    xbox_poke(x, KV_FILE_OBJECT + DH_SIGNAL, 4u, 1u);
    xbox_poke(x, KV_FILE_OBJECT + DH_WAIT_LIST, 4u, KV_FILE_OBJECT + DH_WAIT_LIST);
    xbox_poke(x, KV_FILE_OBJECT + DH_WAIT_LIST + 4u, 4u, KV_FILE_OBJECT + DH_WAIT_LIST);
    /* Where each thunk points: a function's trap stub, a variable's address. */
    x->k.export_address[0] = 0;
    for (u32 n = 1; n < XBOX_TRAPS; ++n) {
        u32 va = n <= XBOX_EXPORTS_LAST && k_rows[n].kind == XBOX_KIND_D ? data_address(n) : 0u;
        x->k.export_address[n] = va ? va : XBOX_TRAP_ADDRESS(n);
    }
}

/* Only the exports (1 to XBOX_EXPORTS_LAST): an XBE that imports any other number (the kernel's own traps from
 * XBOX_TRAP_THREAD_END on, or a number no kernel has) is refused by xbe_load, as no real kernel could load it. */
u32 kernel_export_address(struct xbox *x, u32 ordinal) {
    return ordinal >= 1u && ordinal <= XBOX_EXPORTS_LAST ? x->k.export_address[ordinal] : 0u;
}

/* ================================================================ the pool (ExAllocatePool)
 * x->k.pool: the blocks given and the free pieces of the pool's pages. bytes: the size (16-byte multiples), with
 * POOL_FREE (a free piece) or POOL_PAGES (a page or more, given whole by mem_system_alloc). pool_count: the entries
 * that may be in use. */
#define POOL_FREE 0x80000000u
#define POOL_PAGES 0x40000000u
#define POOL_SIZE 0x0FFFFFFFu

static u32 pool_slot(struct xbox *x) {
    for (u32 i = 0; i < x->k.pool_count; ++i)
        if (!x->k.pool[i].va) return i;
    if (x->k.pool_count < XBOX_POOL) return x->k.pool_count++;
    return XBOX_POOL;
}
static void pool_trim(struct xbox *x) {
    while (x->k.pool_count && !x->k.pool[x->k.pool_count - 1u].va) x->k.pool_count--;
}

u32 k_pool_alloc(struct xbox *x, u32 bytes) {
    if (bytes > (64u << 20)) return 0;
    u32 size = bytes ? round_up(bytes, 16u) : 16u;
    if (size >= XBOX_PAGE) {
        u32 s = pool_slot(x);
        if (s >= XBOX_POOL) return 0;
        u32 va = mem_system_alloc(x, round_up(size, XBOX_PAGE), XBOX_PAGE_READWRITE);
        if (!va) {
            pool_trim(x);
            return 0;
        }
        x->k.pool[s].va = va;
        x->k.pool[s].bytes = size | POOL_PAGES;
        return va;
    }
    u32 f = XBOX_POOL;
    for (u32 i = 0; i < x->k.pool_count && f == XBOX_POOL; ++i)
        if (x->k.pool[i].va && (x->k.pool[i].bytes & POOL_FREE) && (x->k.pool[i].bytes & POOL_SIZE) >= size) f = i;
    if (f == XBOX_POOL) {
        f = pool_slot(x);
        if (f >= XBOX_POOL) return 0;
        u32 page = mem_system_alloc(x, XBOX_PAGE, XBOX_PAGE_READWRITE);
        if (!page) {
            pool_trim(x);
            return 0;
        }
        x->k.pool[f].va = page;
        x->k.pool[f].bytes = XBOX_PAGE | POOL_FREE;
    }
    u32 piece = x->k.pool[f].bytes & POOL_SIZE, va = x->k.pool[f].va;
    if (piece == size) {
        x->k.pool[f].bytes = size;
        return va;
    }
    u32 s = pool_slot(x);
    if (s >= XBOX_POOL) return 0;
    x->k.pool[f].va = va + size;
    x->k.pool[f].bytes = (piece - size) | POOL_FREE;
    x->k.pool[s].va = va;
    x->k.pool[s].bytes = size;
    return va;
}

/* The block of the pool that starts at va and is given (XBOX_POOL: none). */
static u32 pool_find(struct xbox *x, u32 va) {
    if (!va) return XBOX_POOL;
    for (u32 i = 0; i < x->k.pool_count; ++i)
        if (x->k.pool[i].va == va && !(x->k.pool[i].bytes & POOL_FREE)) return i;
    return XBOX_POOL;
}

u32 k_pool_free(struct xbox *x, u32 va) {
    u32 i = pool_find(x, va);
    if (i >= XBOX_POOL) {
        if (va) x->k.own[KO_BAD_FREES]++;
        return 0;
    }
    struct xbox_block *b = &x->k.pool[i];
    if (b->bytes & POOL_PAGES) {
        mem_free(x, va);
        b->va = 0;
        b->bytes = 0;
        pool_trim(x);
        return 1;
    }
    b->bytes = (b->bytes & POOL_SIZE) | POOL_FREE;
    /* The free piece that follows it joins it; then it joins the free piece before it. */
    for (u32 j = 0; j < x->k.pool_count; ++j) {
        struct xbox_block *o = &x->k.pool[j];
        if (j != i && o->va && (o->bytes & POOL_FREE) && o->va == b->va + (b->bytes & POOL_SIZE)) {
            b->bytes = ((b->bytes & POOL_SIZE) + (o->bytes & POOL_SIZE)) | POOL_FREE;
            o->va = 0;
            o->bytes = 0;
            break;
        }
    }
    for (u32 j = 0; j < x->k.pool_count; ++j) {
        struct xbox_block *o = &x->k.pool[j];
        if (j != i && o->va && (o->bytes & POOL_FREE) && o->va + (o->bytes & POOL_SIZE) == b->va) {
            o->bytes = ((o->bytes & POOL_SIZE) + (b->bytes & POOL_SIZE)) | POOL_FREE;
            b->va = 0;
            b->bytes = 0;
            break;
        }
    }
    pool_trim(x);
    return 1;
}

/* ================================================================ the handles and the objects */

u32 k_handle_new(struct xbox *x, u32 kind, u32 object, u32 extra) {
    for (u32 i = 0; i < XBOX_HANDLES; ++i) {
        struct xbox_handle *h = &x->k.handle[i];
        if (h->kind == KH_FREE) {
            h->kind = kind;
            h->object = object;
            h->refs = 0;
            h->extra = extra;
            return (i + 1u) * 4u;
        }
    }
    return 0;
}

struct xbox_handle *k_handle(struct xbox *x, u32 value) {
    if (!value || (value & 3u) || value / 4u > XBOX_HANDLES) return 0;
    struct xbox_handle *h = &x->k.handle[value / 4u - 1u];
    return h->kind != KH_FREE ? h : 0;
}

static u32 kind_type(u32 kind) {
    switch (kind) {
    case KH_EVENT: return KV_TYPE(KT_EVENT);
    case KH_SEMAPHORE: return KV_TYPE(KT_SEMAPHORE);
    case KH_MUTANT: return KV_TYPE(KT_MUTANT);
    case KH_TIMER: return KV_TYPE(KT_TIMER);
    case KH_THREAD: return KV_TYPE(KT_THREAD);
    case KH_FILE: return KV_TYPE(KT_FILE);
    case KH_LINK: return KV_TYPE(KT_LINK);
    default: return KV_TYPE(KT_DIRECTORY);
    }
}

/* An object of the pool with its header: PointerCount 1, HandleCount 1 (the handle about to be made). */
static u32 object_new(struct xbox *x, u32 body_bytes, u32 type) {
    u32 va = k_pool_alloc(x, OBJECT_HEADER_BYTES + body_bytes);
    if (!va) return 0;
    mem_fill(x, va, 0, OBJECT_HEADER_BYTES + body_bytes);
    xbox_poke(x, va + OH_POINTERS, 4u, 1u);
    xbox_poke(x, va + OH_HANDLES, 4u, 1u);
    xbox_poke(x, va + OH_TYPE, 4u, KV_TYPE(type));
    return va + OBJECT_HEADER_BYTES;
}

static void object_destroy(struct xbox *x, u32 object) {
    u32 type;
    if (!xbox_peek(x, object - OBJECT_HEADER_BYTES + OH_TYPE, 4u, &type)) return;
    if (type == KV_TYPE(KT_THREAD)) {
        for (u32 i = 0; i < XBOX_THREADS; ++i)
            if (x->k.thread[i].state != XBOX_THREAD_FREE && !x->k.thread[i].internal &&
                x->k.thread[i].ethread == object)
                kt_thread_object_gone(x, i);
        return;
    }
    if (type == KV_TYPE(KT_TIMER)) kt_timer_cancel(x, object);
    if (type == KV_TYPE(KT_MUTANT)) kt_mutant_unlink(x, object);   /* off its owner's list (NT abandons it) */
    k_pool_free(x, object - OBJECT_HEADER_BYTES);
}

void k_object_reference(struct xbox *x, u32 object) {
    u32 n;
    if (object && xbox_peek(x, object - OBJECT_HEADER_BYTES + OH_POINTERS, 4u, &n))
        xbox_poke(x, object - OBJECT_HEADER_BYTES + OH_POINTERS, 4u, n + 1u);
}

void k_object_dereference(struct xbox *x, u32 object) {
    u32 n;
    if (!object || !xbox_peek(x, object - OBJECT_HEADER_BYTES + OH_POINTERS, 4u, &n)) return;
    n -= 1u;
    xbox_poke(x, object - OBJECT_HEADER_BYTES + OH_POINTERS, 4u, n);
    if ((s32)n <= 0) object_destroy(x, object);
}

static void object_handles_add(struct xbox *x, u32 object, s32 by) {
    u32 n;
    if (xbox_peek(x, object - OBJECT_HEADER_BYTES + OH_HANDLES, 4u, &n))
        xbox_poke(x, object - OBJECT_HEADER_BYTES + OH_HANDLES, 4u, n + (u32)by);
}

/* A handle closed: its object loses the reference the handle held. */
static u32 handle_close(struct xbox *x, u32 value) {
    struct xbox_handle *h = k_handle(x, value);
    if (!h) return XBOX_STATUS_INVALID_HANDLE;
    struct xbox_handle copy = *h;
    h->kind = KH_FREE;
    h->object = h->refs = h->extra = 0;
    switch (copy.kind) {
    case KH_FILE:
        if (copy.extra < XBOX_FILES && x->k.file[copy.extra].used) x->k.file[copy.extra].used--;
        break;
    case KH_LINK:
    case KH_DIRECTORY:
        break;
    case KH_THREAD:
        if (copy.extra < XBOX_THREADS && x->k.thread[copy.extra].handles) x->k.thread[copy.extra].handles--;
        object_handles_add(x, copy.object, -1);
        k_object_dereference(x, copy.object);
        break;
    default:
        object_handles_add(x, copy.object, -1);
        k_object_dereference(x, copy.object);
        break;
    }
    return XBOX_STATUS_SUCCESS;
}

u32 k_handle_waitable(struct xbox *x, u32 value, u32 *object) {
    if (value == K_CURRENT_THREAD) {
        *object = kt_current_kthread(x);
        return *object ? XBOX_STATUS_SUCCESS : XBOX_STATUS_INVALID_HANDLE;
    }
    struct xbox_handle *h = k_handle(x, value);
    if (!h) return XBOX_STATUS_INVALID_HANDLE;
    switch (h->kind) {
    case KH_EVENT:
    case KH_SEMAPHORE:
    case KH_MUTANT:
    case KH_TIMER:
    case KH_THREAD:
        *object = h->object;
        return XBOX_STATUS_SUCCESS;
    case KH_FILE:
        xbox_poke(x, KV_FILE_OBJECT + DH_SIGNAL, 4u, 1u);
        *object = KV_FILE_OBJECT;
        return XBOX_STATUS_SUCCESS;
    default:
        return XBOX_STATUS_OBJECT_TYPE_MISMATCH;
    }
}

/* The object of a handle of the given kind (0: none, *status why). */
static u32 handle_object(struct xbox *x, u32 value, u32 kind, u32 *status) {
    struct xbox_handle *h = k_handle(x, value);
    if (!h) {
        *status = XBOX_STATUS_INVALID_HANDLE;
        return 0;
    }
    if (h->kind != kind) {
        *status = XBOX_STATUS_OBJECT_TYPE_MISMATCH;
        return 0;
    }
    *status = XBOX_STATUS_SUCCESS;
    return h->object;
}

/* ================================================================ the dispatcher objects */

static void dispatcher_init(struct xbox *x, u32 object, u32 type, u32 words, s32 state) {
    u8 h[16];
    h[0] = (u8)type;
    h[1] = 0;
    h[2] = (u8)words;
    h[3] = 0;
    put32(h + DH_SIGNAL, (u32)state);
    put32(h + DH_WAIT_LIST, object + DH_WAIT_LIST);
    put32(h + DH_WAIT_LIST + 4u, object + DH_WAIT_LIST);
    mem_put(x, object, h, 16u);
}

s32 k_event_set(struct xbox *x, u32 event, struct kcall *c) {
    u32 old;
    if (!xbox_peek(x, event + DH_SIGNAL, 4u, &old)) return 0;
    xbox_poke(x, event + DH_SIGNAL, 4u, 1u);
    kt_wake(x, c);
    return (s32)old;
}

static s32 event_reset(struct xbox *x, u32 event) {
    u32 old = 0;
    if (xbox_peek(x, event + DH_SIGNAL, 4u, &old)) xbox_poke(x, event + DH_SIGNAL, 4u, 0);
    return (s32)old;
}

static s32 event_pulse(struct xbox *x, u32 event, struct kcall *c) {
    u32 old;
    if (!xbox_peek(x, event + DH_SIGNAL, 4u, &old)) return 0;
    xbox_poke(x, event + DH_SIGNAL, 4u, 1u);
    kt_wake(x, c);
    xbox_poke(x, event + DH_SIGNAL, 4u, 0);
    return (s32)old;
}

/* A semaphore released by `by`: XBOX_STATUS_SUCCESS and *previous, or why not (its count unchanged). */
static u32 semaphore_release(struct xbox *x, u32 semaphore, s32 by, s32 *previous, struct kcall *c) {
    u32 state, limit;
    if (!xbox_peek(x, semaphore + DH_SIGNAL, 4u, &state) || !xbox_peek(x, semaphore + SEMAPHORE_LIMIT, 4u, &limit))
        return XBOX_STATUS_ACCESS_VIOLATION;
    *previous = (s32)state;
    s64 next = (s64)(s32)state + by;
    if (by <= 0 || next > (s32)limit) return XBOX_STATUS_SEMAPHORE_LIMIT_EXCEEDED;
    xbox_poke(x, semaphore + DH_SIGNAL, 4u, (u32)(s32)next);
    kt_wake(x, c);
    return XBOX_STATUS_SUCCESS;
}

/* A mutant released by the current thread (abandoned: by anyone): XBOX_STATUS_SUCCESS and *previous, or why not. */
static u32 mutant_release(struct xbox *x, u32 mutant, u32 abandoned, s32 *previous, struct kcall *c) {
    u32 state, owner;
    if (!xbox_peek(x, mutant + DH_SIGNAL, 4u, &state) || !xbox_peek(x, mutant + MUTANT_OWNER, 4u, &owner))
        return XBOX_STATUS_ACCESS_VIOLATION;
    *previous = (s32)state;
    s32 next;
    if (abandoned) {
        next = 1;
        xbox_poke(x, mutant + MUTANT_ABANDONED, 1u, 1u);
    } else {
        if (owner != kt_current_kthread(x) || (s32)state > 0) return XBOX_STATUS_MUTANT_NOT_OWNED;
        next = (s32)state + 1;
    }
    xbox_poke(x, mutant + DH_SIGNAL, 4u, (u32)next);
    if (next == 1) {
        if ((s32)state <= 0) kt_mutant_unlink(x, mutant);  /* it was owned: off its owner's list */
        xbox_poke(x, mutant + MUTANT_OWNER, 4u, 0);
        kt_wake(x, c);
    }
    return XBOX_STATUS_SUCCESS;
}

u32 k_signal_handle(struct xbox *x, u32 value, struct kcall *c) {
    struct xbox_handle *h = k_handle(x, value);
    s32 previous;
    if (!h) return XBOX_STATUS_INVALID_HANDLE;
    switch (h->kind) {
    case KH_EVENT:
        k_event_set(x, h->object, c);
        return XBOX_STATUS_SUCCESS;
    case KH_SEMAPHORE:
        return semaphore_release(x, h->object, 1, &previous, c);
    case KH_MUTANT:
        return mutant_release(x, h->object, 0, &previous, c);
    default:
        return XBOX_STATUS_OBJECT_TYPE_MISMATCH;
    }
}

/* NtCreateEvent, NtCreateSemaphore, NtCreateMutant, NtCreateTimer: the object, its handle written at `at`. */
static u32 create_object(struct xbox *x, u32 at, u32 kind, u32 type, u32 bytes, u32 *object) {
    u32 status = XBOX_STATUS_SUCCESS;
    if (!xbox_poke(x, at, 4u, 0)) return XBOX_STATUS_ACCESS_VIOLATION;
    u32 o = object_new(x, bytes, type);
    if (!o) return XBOX_STATUS_INSUFFICIENT_RESOURCES;
    u32 h = k_handle_new(x, kind, o, 0);
    if (!h) {
        k_pool_free(x, o - OBJECT_HEADER_BYTES);
        return XBOX_STATUS_INSUFFICIENT_RESOURCES;
    }
    xbox_poke(x, at, 4u, h);
    *object = o;
    return status;
}

/* ================================================================ the files of the disc */

struct k_name {
    u32 root;                   /* ObjectAttributes.RootDirectory */
    u32 bytes;
    char text[PATH_MOST];
};

/* OBJECT_ATTRIBUTES (RootDirectory, ObjectName, Attributes) and its OBJECT_STRING read. */
static u32 name_read(struct xbox *x, u32 attributes, struct k_name *n) {
    u8 b[12];
    struct k_string s;
    if (!mem_get(x, attributes, b, 12u)) return XBOX_STATUS_ACCESS_VIOLATION;
    n->root = le32(b);
    n->bytes = 0;
    n->text[0] = 0;
    u32 name = le32(b + 4);
    if (!name) return n->root ? XBOX_STATUS_SUCCESS : XBOX_STATUS_OBJECT_NAME_INVALID;
    if (!string_read(x, name, &s)) return XBOX_STATUS_ACCESS_VIOLATION;
    if (s.length >= PATH_MOST) return XBOX_STATUS_OBJECT_NAME_INVALID;
    if (s.length && !mem_get(x, s.buffer, n->text, s.length)) return XBOX_STATUS_ACCESS_VIOLATION;
    for (u32 i = 0; i < s.length; ++i)
        if (!n->text[i]) return XBOX_STATUS_OBJECT_NAME_INVALID;
    n->text[s.length] = 0;
    n->bytes = s.length;
    return XBOX_STATUS_SUCCESS;
}

/* 1: the name (n bytes) begins with `prefix` (no case, '\' and '/' alike), then a separator or its end. */
static u32 prefix_is(const char *s, u32 n, const char *prefix) {
    u32 i = 0;
    for (; prefix[i]; ++i) {
        if (i >= n) return 0;
        if (is_sep(prefix[i]) ? !is_sep(s[i]) : lower(s[i]) != lower(prefix[i])) return 0;
    }
    return i == n || is_sep(s[i]);
}

u32 k_link_make(struct xbox *x, const char *name, const char *target) {
    u32 n = text_bytes(name), t = text_bytes(target), free_at = XBOX_LINKS;
    if (!n || n >= 64u || t >= 64u) return XBOX_STATUS_OBJECT_NAME_INVALID;
    for (u32 i = 0; i < XBOX_LINKS; ++i) {
        struct xbox_link *l = &x->k.link[i];
        if (!l->name[0]) {
            if (free_at == XBOX_LINKS) free_at = i;
            continue;
        }
        if (text_bytes(l->name) == n && prefix_is(l->name, n, name)) {
            free_at = i;
            break;
        }
    }
    if (free_at >= XBOX_LINKS) return XBOX_STATUS_INSUFFICIENT_RESOURCES;
    struct xbox_link *l = &x->k.link[free_at];
    for (u32 i = 0; i <= n; ++i) l->name[i] = name[i];
    for (u32 i = 0; i <= t; ++i) l->target[i] = target[i];
    return XBOX_STATUS_SUCCESS;
}

static u32 link_find(struct xbox *x, const char *name, u32 n) {
    for (u32 i = 0; i < XBOX_LINKS; ++i)
        if (x->k.link[i].name[0] && text_bytes(x->k.link[i].name) == n && prefix_is(name, n, x->k.link[i].name))
            return i;
    return XBOX_LINKS;
}

/* The disc's file or directory a name designates: XBOX_STATUS_SUCCESS and *out, or why not. */
static u32 path_find(struct xbox *x, const struct k_name *name, struct xbox_dirent *out) {
    char a[PATH_MOST], b[PATH_MOST];
    u32 an = name->bytes;
    struct xbox_dirent base;
    const struct xbox_dirent *from = 0;
    const char *rest;
    u32 rn;
    for (u32 i = 0; i <= an; ++i) a[i] = name->text[i];
    if (name->root) {
        struct xbox_handle *h = k_handle(x, name->root);
        if (!h || h->kind != KH_FILE || h->extra >= XBOX_FILES || !x->k.file[h->extra].used)
            return XBOX_STATUS_INVALID_HANDLE;
        base = x->k.file[h->extra].entry;
        if (!(base.attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY)) return XBOX_STATUS_OBJECT_PATH_NOT_FOUND;
        from = &base;
        rest = a;
        rn = an;
    } else {
        /* "D:\..." without "\??\". */
        if (an >= 2u && ((a[0] | 0x20) >= 'a' && (a[0] | 0x20) <= 'z') && a[1] == ':' && (an == 2u || is_sep(a[2]))) {
            if (an + 4u >= PATH_MOST) return XBOX_STATUS_OBJECT_NAME_INVALID;
            b[0] = '\\';
            b[1] = '?';
            b[2] = '?';
            b[3] = '\\';
            for (u32 i = 0; i <= an; ++i) b[4u + i] = a[i];
            an += 4u;
            for (u32 i = 0; i <= an; ++i) a[i] = b[i];
        }
        /* The symbolic links, a few rounds (a link may name another). */
        for (u32 round = 0; round < 4u; ++round) {
            u32 found = XBOX_LINKS, ln = 0;
            for (u32 i = 0; i < XBOX_LINKS && found == XBOX_LINKS; ++i) {
                if (!x->k.link[i].name[0]) continue;
                if (prefix_is(a, an, x->k.link[i].name)) {
                    found = i;
                    ln = text_bytes(x->k.link[i].name);
                }
            }
            if (found == XBOX_LINKS) break;
            const char *t = x->k.link[found].target;
            u32 tn = text_bytes(t);
            if (tn + (an - ln) >= PATH_MOST) return XBOX_STATUS_OBJECT_NAME_INVALID;
            for (u32 i = 0; i < tn; ++i) b[i] = t[i];
            for (u32 i = ln; i <= an; ++i) b[tn + i - ln] = a[i];
            an = tn + an - ln;
            for (u32 i = 0; i <= an; ++i) a[i] = b[i];
        }
        if (!prefix_is(a, an, "\\Device\\CdRom0")) return XBOX_STATUS_OBJECT_PATH_NOT_FOUND;
        if (!x->disc.found) return XBOX_STATUS_DEVICE_NOT_READY;
        rest = a + 14;
        rn = an - 14u;
    }
    while (rn && is_sep(rest[0])) {
        ++rest;
        --rn;
    }
    while (rn && is_sep(rest[rn - 1u])) --rn;
    for (u32 i = 0; i < rn; ++i) b[i] = rest[i];
    b[rn] = 0;
    if (xiso_find(x, from, b, out)) return XBOX_STATUS_SUCCESS;
    u32 last = rn;
    while (last && !is_sep(b[last - 1u])) --last;
    if (!last) return XBOX_STATUS_OBJECT_NAME_NOT_FOUND;
    b[last - 1u] = 0;
    if (!xiso_find(x, from, b, &base) || !(base.attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY))
        return XBOX_STATUS_OBJECT_PATH_NOT_FOUND;
    return XBOX_STATUS_OBJECT_NAME_NOT_FOUND;
}

#define FILE_F_DIRECTORY 0x01u
#define FILE_F_LISTING 0x02u            /* a directory listing began (its mask kept) */
#define FILE_F_LISTED 0x04u             /* the listing gave at least one entry */
#define FILE_F_SYNCHRONOUS 0x08u

static struct xbox_file *file_of(struct xbox *x, u32 handle, u32 *status) {
    struct xbox_handle *h = k_handle(x, handle);
    if (!h || h->kind != KH_FILE || h->extra >= XBOX_FILES || !x->k.file[h->extra].used) {
        *status = h && h->kind != KH_FILE ? XBOX_STATUS_OBJECT_TYPE_MISMATCH : XBOX_STATUS_INVALID_HANDLE;
        return 0;
    }
    *status = XBOX_STATUS_SUCCESS;
    return &x->k.file[h->extra];
}

static void io_status(struct xbox *x, u32 iosb, u32 status, u32 information) {
    if (!iosb) return;
    xbox_poke(x, iosb, 4u, status);
    xbox_poke(x, iosb + 4u, 4u, information);
}

static u32 file_attributes(const struct xbox_dirent *e) {
    u32 a = e->attributes & 0xFFu;
    return a ? a : XBOX_FILE_ATTRIBUTE_NORMAL;
}

/* NtCreateFile, NtOpenFile, IoCreateFile. */
static u32 file_open(struct xbox *x, u32 handle_at, u32 access, u32 attributes, u32 iosb, u32 disposition,
                     u32 options) {
    struct k_name name;
    struct xbox_dirent e;
    u32 status = name_read(x, attributes, &name);
    if (status) return status;
    status = path_find(x, &name, &e);
    if (status && status != XBOX_STATUS_OBJECT_NAME_NOT_FOUND) return status;
    if (access & (XBOX_GENERIC_WRITE | 0x2u | 0x4u | 0x10u | 0x100u | 0x10000u)) return XBOX_STATUS_ACCESS_DENIED;
    if (disposition > XBOX_FILE_OVERWRITE_IF) return XBOX_STATUS_INVALID_PARAMETER;
    if (disposition != XBOX_FILE_OPEN && disposition != XBOX_FILE_OPEN_IF) return XBOX_STATUS_MEDIA_WRITE_PROTECTED;
    if (status) return disposition == XBOX_FILE_OPEN_IF ? XBOX_STATUS_MEDIA_WRITE_PROTECTED : status;
    u32 directory = (e.attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY) != 0;
    if ((options & XBOX_FILE_DIRECTORY_FILE) && !directory) return XBOX_STATUS_NOT_A_DIRECTORY;
    if ((options & XBOX_FILE_NON_DIRECTORY_FILE) && directory) return XBOX_STATUS_FILE_IS_A_DIRECTORY;
    if (!xbox_poke(x, handle_at, 4u, 0)) return XBOX_STATUS_ACCESS_VIOLATION;
    u32 f = 0;
    while (f < XBOX_FILES && x->k.file[f].used) ++f;
    if (f >= XBOX_FILES) return XBOX_STATUS_TOO_MANY_OPENED_FILES;
    u32 h = k_handle_new(x, KH_FILE, KV_FILE_OBJECT, f);
    if (!h) return XBOX_STATUS_INSUFFICIENT_RESOURCES;
    struct xbox_file *file = &x->k.file[f];
    zero_bytes(file, (u32)sizeof(*file));
    file->used = 1;
    file->device = 1;
    file->flags = (directory ? FILE_F_DIRECTORY : 0u) |
                  (options & (XBOX_FILE_SYNCHRONOUS_IO_ALERT | XBOX_FILE_SYNCHRONOUS_IO_NONALERT) ? FILE_F_SYNCHRONOUS
                                                                                                    : 0u);
    file->entry = e;
    xbox_poke(x, handle_at, 4u, h);
    io_status(x, iosb, XBOX_STATUS_SUCCESS, XBOX_FILE_OPENED);
    return XBOX_STATUS_SUCCESS;
}

/* FILE_NETWORK_OPEN_INFORMATION (56 bytes): four times, AllocationSize, EndOfFile, FileAttributes. */
static void network_info(const struct xbox_dirent *e, u8 out[56]) {
    zero_bytes(out, 56u);
    u32 directory = (e->attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY) != 0;
    u64 size = directory ? 0u : e->bytes, alloc = (size + 2047u) & ~(u64)2047u;
    put64(out + 32, alloc);
    put64(out + 40, size);
    put32(out + 48, file_attributes(e));
}

static u32 file_read(struct xbox *x, const u32 *a) {
    u32 status, iosb = a[4], buffer = a[5], length = a[6];
    struct xbox_file *f = file_of(x, a[0], &status);
    if (!f) return status;
    if (f->flags & FILE_F_DIRECTORY) return XBOX_STATUS_INVALID_DEVICE_REQUEST;
    u32 event = 0;
    if (a[1]) {
        event = handle_object(x, a[1], KH_EVENT, &status);
        if (!event) return status;
    }
    u64 offset = f->position;
    if (a[7]) {
        u8 b[8];
        if (!mem_get(x, a[7], b, 8u)) return XBOX_STATUS_ACCESS_VIOLATION;
        u32 lo = le32(b), hi = le32(b + 4);
        if (!(lo == 0xFFFFFFFEu && hi == 0xFFFFFFFFu)) {
            if (hi & 0x80000000u) return XBOX_STATUS_INVALID_PARAMETER;
            offset = le64(b);
        }
    }
    if (a[2]) x->k.own[KO_APCS]++;
    u32 got = 0;
    u64 size = f->entry.bytes;
    if (!length) {
        status = XBOX_STATUS_SUCCESS;
    } else if (offset >= size) {
        status = XBOX_STATUS_END_OF_FILE;
    } else {
        u32 want = size - offset < length ? (u32)(size - offset) : length;
        got = xiso_read_guest(x, &f->entry, (u32)offset, buffer, want);
        status = XBOX_STATUS_SUCCESS;
        if (got < want) {
            u8 probe;
            if (!mem_get(x, buffer + got, &probe, 1u) || !mem_put(x, buffer + got, &probe, 1u))
                status = got ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
            else if (!got)
                status = XBOX_STATUS_DEVICE_DATA_ERROR;
        }
        f->position = offset + got;
    }
    io_status(x, iosb, status, got);
    if (event) {
        struct kcall none;
        zero_bytes(&none, (u32)sizeof(none));
        k_event_set(x, event, &none);
    }
    return status;
}

/* A mask (from NtQueryDirectoryFile) matched against a name: '*', '?', no case. */
static u32 mask_match(const char *mask, const char *name) {
    const char *star = 0, *back = 0;
    if (mask[0] == '*' && mask[1] == '.' && mask[2] == '*' && !mask[3]) return 1;   /* "*.*": everything, as DOS */
    while (*name) {
        if (*mask == '*') {
            star = ++mask;
            back = name;
        } else if (*mask == '?' || (*mask && lower(*mask) == lower(*name))) {
            ++mask;
            ++name;
        } else if (star) {
            mask = star;
            name = ++back;
        } else {
            return 0;
        }
    }
    while (*mask == '*') ++mask;
    return !*mask;
}

static u32 directory_query(struct xbox *x, const u32 *a) {
    u32 status, iosb = a[4], out = a[5], length = a[6];
    struct xbox_file *f = file_of(x, a[0], &status);
    if (!f) return status;
    if (!(f->flags & FILE_F_DIRECTORY)) return XBOX_STATUS_INVALID_PARAMETER;
    if (a[7] != XBOX_FILE_DIRECTORY_INFORMATION) return XBOX_STATUS_INVALID_INFO_CLASS;
    if (length < 0x40u) return XBOX_STATUS_INFO_LENGTH_MISMATCH;
    if (a[2]) x->k.own[KO_APCS]++;
    if (!(f->flags & FILE_F_LISTING) || (a[9] & 0xFFu)) {
        struct k_string m;
        f->mask[0] = '*';
        f->mask[1] = 0;
        if (a[8]) {
            if (!string_read(x, a[8], &m)) return XBOX_STATUS_ACCESS_VIOLATION;
            if (m.length >= sizeof(f->mask)) return XBOX_STATUS_OBJECT_NAME_INVALID;
            if (m.length) {
                if (!mem_get(x, m.buffer, f->mask, m.length)) return XBOX_STATUS_ACCESS_VIOLATION;
                f->mask[m.length] = 0;
            }
        }
        f->cursor = 0;
        f->flags = (f->flags | FILE_F_LISTING) & ~FILE_F_LISTED;
    }
    struct xbox_dirent e;
    for (u32 guard = 0; guard < 65536u; ++guard) {
        u32 index = f->cursor;
        if (!xiso_list(x, &f->entry, &f->cursor, &e)) {
            status = f->flags & FILE_F_LISTED ? XBOX_STATUS_NO_MORE_FILES : XBOX_STATUS_NO_SUCH_FILE;
            io_status(x, iosb, status, 0);
            return status;
        }
        if (!mask_match(f->mask, e.name)) continue;
        f->flags |= FILE_F_LISTED;
        u8 b[0x40];
        zero_bytes(b, sizeof(b));
        u32 directory = (e.attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY) != 0;
        u64 size = directory ? 0u : e.bytes;
        put32(b + 4, index);
        put64(b + 0x28, size);
        put64(b + 0x30, (size + 2047u) & ~(u64)2047u);
        put32(b + 0x38, file_attributes(&e));
        u32 nb = e.name_bytes <= XBOX_NAME_MOST ? e.name_bytes : XBOX_NAME_MOST;
        put32(b + 0x3C, nb);
        if (!mem_put(x, out, b, sizeof(b))) return XBOX_STATUS_ACCESS_VIOLATION;
        u32 room = length - 0x40u, put = nb <= room ? nb : room;
        if (put && !mem_put(x, out + 0x40u, e.name, put)) return XBOX_STATUS_ACCESS_VIOLATION;
        status = put < nb ? XBOX_STATUS_BUFFER_OVERFLOW : XBOX_STATUS_SUCCESS;
        io_status(x, iosb, status, 0x40u + put);
        if (a[1]) {
            u32 event = handle_object(x, a[1], KH_EVENT, &status);
            if (event) {
                struct kcall none;
                zero_bytes(&none, (u32)sizeof(none));
                k_event_set(x, event, &none);
            }
            status = put < nb ? XBOX_STATUS_BUFFER_OVERFLOW : XBOX_STATUS_SUCCESS;
        }
        return status;
    }
    io_status(x, iosb, XBOX_STATUS_NO_MORE_FILES, 0);
    return XBOX_STATUS_NO_MORE_FILES;
}

static u32 file_query(struct xbox *x, const u32 *a) {
    u32 status, iosb = a[1], out = a[2], length = a[3], n;
    struct xbox_file *f = file_of(x, a[0], &status);
    if (!f) return status;
    u8 b[56];
    zero_bytes(b, sizeof(b));
    const struct xbox_dirent *e = &f->entry;
    u32 directory = (f->flags & FILE_F_DIRECTORY) != 0;
    u64 size = directory ? 0u : e->bytes;
    switch (a[4]) {
    case XBOX_FILE_BASIC_INFORMATION:
        put32(b + 32, file_attributes(e));
        n = 40u;
        break;
    case XBOX_FILE_STANDARD_INFORMATION:
        put64(b, (size + 2047u) & ~(u64)2047u);
        put64(b + 8, size);
        put32(b + 16, 1u);
        b[21] = (u8)directory;
        n = 24u;
        break;
    case XBOX_FILE_POSITION_INFORMATION:
        put64(b, f->position);
        n = 8u;
        break;
    case 16u:                           /* FileModeInformation */
        put32(b, f->flags & FILE_F_SYNCHRONOUS ? XBOX_FILE_SYNCHRONOUS_IO_NONALERT : 0u);
        n = 4u;
        break;
    case 17u:                           /* FileAlignmentInformation */
        n = 4u;
        break;
    case XBOX_FILE_NETWORK_OPEN_INFORMATION:
        network_info(e, b);
        n = 56u;
        break;
    default:
        return XBOX_STATUS_INVALID_INFO_CLASS;
    }
    if (length < n) return XBOX_STATUS_INFO_LENGTH_MISMATCH;
    if (!mem_put(x, out, b, n)) return XBOX_STATUS_ACCESS_VIOLATION;
    io_status(x, iosb, XBOX_STATUS_SUCCESS, n);
    return XBOX_STATUS_SUCCESS;
}

static u32 file_set(struct xbox *x, const u32 *a) {
    u32 status;
    struct xbox_file *f = file_of(x, a[0], &status);
    if (!f) return status;
    switch (a[4]) {
    case XBOX_FILE_POSITION_INFORMATION: {
        u64 v;
        if (a[3] < 8u) return XBOX_STATUS_INFO_LENGTH_MISMATCH;
        if (!guest_u64(x, a[2], &v)) return XBOX_STATUS_ACCESS_VIOLATION;
        if (v >> 63) return XBOX_STATUS_INVALID_PARAMETER;
        f->position = v;
        io_status(x, a[1], XBOX_STATUS_SUCCESS, 0);
        return XBOX_STATUS_SUCCESS;
    }
    case XBOX_FILE_BASIC_INFORMATION:
        return XBOX_STATUS_ACCESS_DENIED;
    case 10u:                           /* FileRenameInformation */
    case 11u:                           /* FileLinkInformation */
    case 13u:                           /* FileDispositionInformation */
    case 19u:                           /* FileAllocationInformation */
    case XBOX_FILE_END_OF_FILE_INFORMATION:
        return XBOX_STATUS_MEDIA_WRITE_PROTECTED;
    default:
        return XBOX_STATUS_INVALID_INFO_CLASS;
    }
}

static u32 volume_query(struct xbox *x, const u32 *a) {
    u32 status, out = a[2], length = a[3], n, need;
    struct xbox_file *f = file_of(x, a[0], &status);
    if (!f) return status;
    u8 b[32];
    zero_bytes(b, sizeof(b));
    status = XBOX_STATUS_SUCCESS;
    switch (a[4]) {
    case XBOX_FILE_FS_SIZE_INFORMATION:
        put64(b, x->host.disc_bytes >> 11);
        put32(b + 16, 1u);
        put32(b + 20, XBOX_XISO_SECTOR);
        n = need = 24u;
        break;
    case XBOX_FILE_FS_DEVICE_INFORMATION:
        put32(b, 2u);                   /* FILE_DEVICE_CD_ROM */
        put32(b + 4, 1u);               /* FILE_REMOVABLE_MEDIA */
        n = need = 8u;
        break;
    case XBOX_FILE_FS_VOLUME_INFORMATION:
        n = 0x12u;                      /* creation time, serial number, label length 0, SupportsObjects: zeros */
        need = 0x12u;
        break;
    case XBOX_FILE_FS_ATTRIBUTE_INFORMATION:
        put32(b + 4, 255u);
        put32(b + 8, 6u);
        for (u32 i = 0; i < 6u; ++i) b[12u + i] = (u8)"XDVDFS"[i];
        n = 18u;
        need = 12u;
        break;
    default:
        return XBOX_STATUS_INVALID_INFO_CLASS;
    }
    if (length < need) return XBOX_STATUS_INFO_LENGTH_MISMATCH;
    if (length < n) {
        n = length;
        status = XBOX_STATUS_BUFFER_OVERFLOW;
    }
    if (!mem_put(x, out, b, n)) return XBOX_STATUS_ACCESS_VIOLATION;
    io_status(x, a[1], status, n);
    return status;
}

/* ================================================================ DbgPrint's formatting */

/* Where the characters go: a host buffer of `most` characters (s: DbgPrint, RtlAssert), or the guest's buffer at
 * `guest` (s 0: RtlSprintf and its siblings, `most` characters at most, written as they are made through `buf`).
 * n counts the characters made, up to most + 1: one more than kept says the text was cut (then nothing more is made). */
struct k_text {
    char *s;
    u32 n, most;
    struct xbox *x;
    u32 guest, at, held;
    char buf[128];
};
#define K_SPRINTF_MOST 0x100000u        /* RtlSprintf's characters at most (1 MiB: a runaway format's guard) */
static void text_on_host(struct k_text *o, char *s, u32 most) {
    zero_bytes(o, (u32)sizeof(*o));
    o->s = s;
    o->most = most;
}
static void out_flush(struct k_text *o) {
    if (!o->held) return;
    mem_put(o->x, o->guest + o->at, o->buf, o->held);
    o->at += o->held;
    o->held = 0;
}
static void out_c(struct k_text *o, char ch) {
    if (o->n >= o->most) {
        if (o->n == o->most) o->n++;                                /* cut: counted once more */
        return;
    }
    if (o->s) {
        o->s[o->n] = ch;
    } else {
        o->buf[o->held++] = ch;
        if (o->held == sizeof(o->buf)) out_flush(o);
    }
    o->n++;
}
static void out_pad(struct k_text *o, char ch, s32 n) {
    while (n-- > 0 && o->n <= o->most) out_c(o, ch);
}

#define F_MINUS 1u
#define F_PLUS 2u
#define F_SPACE 4u
#define F_HASH 8u
#define F_ZERO 16u

static void out_number(struct k_text *o, u64 v, u32 negative, u32 base, u32 upcase, s32 width, s32 precision,
                       u32 flags, u32 is_signed) {
    char d[24], prefix[3];
    u32 n = 0, pn = 0;
    const char *digits = upcase ? "0123456789ABCDEF" : "0123456789abcdef";
    u32 nonzero = v != 0;
    while (v && n < sizeof(d)) {
        if (base == 10u) {
            u32 r;
            v = xbox_udiv64(v, 10u, &r);
            d[n++] = (char)('0' + r);
        } else {
            u32 shift = base == 16u ? 4u : 3u;
            d[n++] = digits[(u32)v & (base - 1u)];
            v >>= shift;
        }
    }
    s32 zeros = precision > (s32)n ? precision - (s32)n : 0;
    if (precision < 0 && !n) zeros = 1;
    if (is_signed) {
        if (negative) prefix[pn++] = '-';
        else if (flags & F_PLUS) prefix[pn++] = '+';
        else if (flags & F_SPACE) prefix[pn++] = ' ';
    }
    if ((flags & F_HASH) && base == 16u && nonzero) {
        prefix[pn++] = '0';
        prefix[pn++] = upcase ? 'X' : 'x';
    }
    if ((flags & F_HASH) && base == 8u && zeros == 0 && (n == 0 || d[n - 1u] != '0')) zeros = 1;
    s32 len = (s32)(pn + (u32)zeros + n), pad = width > len ? width - len : 0;
    u32 zero_pad = (flags & F_ZERO) && !(flags & F_MINUS) && precision < 0;
    if (!(flags & F_MINUS) && !zero_pad) out_pad(o, ' ', pad);
    for (u32 i = 0; i < pn; ++i) out_c(o, prefix[i]);
    if (zero_pad) out_pad(o, '0', pad);
    out_pad(o, '0', zeros);
    while (n) out_c(o, d[--n]);
    if (flags & F_MINUS) out_pad(o, ' ', pad);
}

/* A string conversion's characters one after the other: the guest's (bytes, or UTF-16 shown as ASCII, '?' beyond),
 * at most `most`, up to a 0 unless counted (an ANSI_STRING's); "(null)" for 0, "(?)" when the first cannot be read
 * (the reader's budget, 128 KiB, bounds the rest). */
struct k_chars {
    struct k_reader r;
    const char *fixed;
    u32 wide, counted, most, n;
};
static void chars_at(struct k_chars *s, struct xbox *x, u32 va, u32 wide, u32 counted, u32 most) {
    reader_at(&s->r, x, va);
    s->fixed = va ? 0 : "(null)";
    s->wide = wide;
    s->counted = counted;
    s->most = most;
    s->n = 0;
}
static u32 chars_next(struct k_chars *s, char *out) {
    u32 ch;
    if (s->n >= s->most) return 0;
    if (!s->fixed && !(s->wide ? reader_wide(&s->r, &ch) : reader_byte(&s->r, &ch))) {
        if (s->n) return 0;
        s->fixed = "(?)";
    }
    if (s->fixed) {
        if (!s->fixed[s->n]) return 0;
        *out = s->fixed[s->n++];
        return 1;
    }
    if (!ch && !s->counted) return 0;
    *out = s->wide ? (ch < 128u ? (char)ch : '?') : (char)ch;
    s->n++;
    return 1;
}
/* A string conversion: its characters as they come (no host buffer: nothing cut but by the precision, the count, the
 * output's room); right-justified, its length counted first (up to the width: beyond, no padding). */
static void out_string(struct k_text *o, struct xbox *x, u32 va, u32 wide, u32 counted, u32 count, s32 width,
                       s32 precision, u32 flags) {
    struct k_chars s;
    u32 most = precision >= 0 ? (u32)precision : 0xFFFFFFFFu, n = 0;
    char ch;
    if (counted && count < most) most = count;
    if (!(flags & F_MINUS) && width > 0) {
        chars_at(&s, x, va, wide, counted, most < (u32)width ? most : (u32)width);
        while (chars_next(&s, &ch)) ++n;
        out_pad(o, ' ', width - (s32)n);
    }
    chars_at(&s, x, va, wide, counted, most);
    for (n = 0; o->n <= o->most && chars_next(&s, &ch); ++n) out_c(o, ch);
    if (flags & F_MINUS) out_pad(o, ' ', width - (s32)n);
}

/* printf as the Xbox's DbgPrint and RtlSprintf know it: the format at `format`, its arguments from the guest word at
 * `args` on; at most o->most characters (one more counted when the text is cut, then it stops). */
static void k_format(struct xbox *x, u32 format, u32 args, struct k_text *o) {
    struct k_reader r;
    u32 ch, at = args;
    reader_at(&r, x, format);
    r.budget = 65536u;                  /* the format's characters read, flags and digits included */
    for (u32 guard = 0; guard < 65536u && o->n <= o->most; ++guard) {
        if (!reader_byte(&r, &ch) || !ch) break;
        if (ch != '%') {
            out_c(o, (char)ch);
            continue;
        }
        u32 flags = 0, size = 0, wide = 0;    /* size: 0 int, 1 short, 2 char, 3 64-bit */
        s32 width = 0, precision = -1;
        if (!reader_byte(&r, &ch)) break;
        for (;;) {
            if (ch == '-') flags |= F_MINUS;
            else if (ch == '+') flags |= F_PLUS;
            else if (ch == ' ') flags |= F_SPACE;
            else if (ch == '#') flags |= F_HASH;
            else if (ch == '0') flags |= F_ZERO;
            else break;
            if (!reader_byte(&r, &ch)) return;
        }
        if (ch == '*') {
            u32 v = 0;
            xbox_peek(x, at, 4u, &v);
            at += 4u;
            width = (s32)v;
            if (width < 0) {
                flags |= F_MINUS;
                width = width < -4096 ? 4096 : -width;
            }
            if (!reader_byte(&r, &ch)) return;
        } else {
            while (ch >= '0' && ch <= '9') {
                if (width < 4096) width = width * 10 + (s32)(ch - '0');
                if (!reader_byte(&r, &ch)) return;
            }
        }
        if (width > 4096) width = 4096;
        if (ch == '.') {
            precision = 0;
            if (!reader_byte(&r, &ch)) return;
            if (ch == '*') {
                u32 v = 0;
                xbox_peek(x, at, 4u, &v);
                at += 4u;
                precision = (s32)v < 0 ? -1 : (s32)v > 4096 ? 4096 : (s32)v;
                if (!reader_byte(&r, &ch)) return;
            } else {
                while (ch >= '0' && ch <= '9') {
                    if (precision < 4096) precision = precision * 10 + (s32)(ch - '0');
                    if (!reader_byte(&r, &ch)) return;
                }
            }
        }
        for (u32 k = 0; k < 4u; ++k) {
            if (ch == 'h') {
                size = size == 1u ? 2u : 1u;
            } else if (ch == 'l') {
                if (size == 4u) size = 3u;
                else size = 4u;         /* 'l': 32 bits, or a wide character or string */
            } else if (ch == 'L' || ch == 'q' || ch == 'j') {
                size = 3u;
            } else if (ch == 'w') {
                wide = 1;
            } else if (ch == 'z' || ch == 't') {
                size = 0;
            } else if (ch == 'I') {
                u32 c1, c2;
                struct k_reader save = r;
                if (reader_byte(&r, &c1) && reader_byte(&r, &c2) && c1 == '6' && c2 == '4') size = 3u;
                else if ((r = save, reader_byte(&r, &c1)) && reader_byte(&r, &c2) && c1 == '3' && c2 == '2') size = 0;
                else r = save;
            } else {
                break;
            }
            if (!reader_byte(&r, &ch)) return;
        }
        if (size == 4u) {
            wide = wide || ch == 'c' || ch == 's';
            size = 0;
        }
        switch (ch) {
        case 'd':
        case 'i': {
            u32 lo = 0, hi = 0;
            xbox_peek(x, at, 4u, &lo);
            at += 4u;
            s64 v;
            if (size == 3u) {
                xbox_peek(x, at, 4u, &hi);
                at += 4u;
                v = (s64)((u64)lo | ((u64)hi << 32));
            } else if (size == 1u) {
                v = (s16)lo;
            } else if (size == 2u) {
                v = (s8)lo;
            } else {
                v = (s32)lo;
            }
            u64 m = v < 0 ? (u64)0 - (u64)v : (u64)v;
            out_number(o, m, v < 0, 10u, 0, width, precision, flags, 1);
            break;
        }
        case 'u':
        case 'x':
        case 'X':
        case 'o':
        case 'p': {
            u32 lo = 0, hi = 0;
            xbox_peek(x, at, 4u, &lo);
            at += 4u;
            u64 v = lo;
            if (size == 3u && ch != 'p') {
                xbox_peek(x, at, 4u, &hi);
                at += 4u;
                v |= (u64)hi << 32;
            } else if (size == 1u) {
                v &= 0xFFFFu;
            } else if (size == 2u) {
                v &= 0xFFu;
            }
            if (ch == 'p') out_number(o, v, 0, 16u, 1, width, 8, flags & ~F_HASH, 0);
            else out_number(o, v, 0, ch == 'u' ? 10u : ch == 'o' ? 8u : 16u, ch == 'X', width, precision, flags, 0);
            break;
        }
        case 'c':
        case 'C': {
            u32 v = 0;
            xbox_peek(x, at, 4u, &v);
            at += 4u;
            if (ch == 'C' || wide) v = (v & 0xFFFFu) < 128u ? v & 0x7Fu : '?';
            s32 pad = width > 1 ? width - 1 : 0;
            if (!(flags & F_MINUS)) out_pad(o, ' ', pad);
            out_c(o, (char)v);
            if (flags & F_MINUS) out_pad(o, ' ', pad);
            break;
        }
        case 's':
        case 'S': {
            u32 v = 0;
            xbox_peek(x, at, 4u, &v);
            at += 4u;
            out_string(o, x, v, ch == 'S' || wide, 0, 0, width, precision, flags);
            break;
        }
        case 'Z': {
            u32 v = 0;
            struct k_string s;
            xbox_peek(x, at, 4u, &v);
            at += 4u;
            if (!v) out_string(o, x, 0, 0, 0, 0, width, precision, flags);
            else if (!string_read(x, v, &s)) out_string(o, x, 0xFFFFFFFFu, 0, 1, 0, width, precision, flags);
            else out_string(o, x, s.buffer, wide, 1, wide ? s.length / 2u : s.length, width, precision, flags);
            break;
        }
        case 'n':
            at += 4u;                   /* never written: the count goes nowhere */
            break;
        case '%':
            out_c(o, '%');
            break;
        default:
            out_c(o, '%');
            out_c(o, (char)ch);
            break;
        }
    }
}

/* RtlSprintf and its siblings: the text written straight into the guest's buffer as it is made. Unlimited (RtlSprintf,
 * RtlVsprintf): the characters and a 0, their count (K_SPRINTF_MOST at most: there the text is cut). Limited to `room`
 * bytes (RtlSnprintf, RtlVsnprintf), as _snprintf: fewer characters than room, them and a 0, their count; exactly
 * room, them without a 0, the count; more, room characters without a 0, and -1. */
static u32 sprintf_to(struct xbox *x, u32 buffer, u32 limited, u32 room, u32 format, u32 args) {
    struct k_text o;
    zero_bytes(&o, (u32)sizeof(o));
    o.x = x;
    o.guest = buffer;
    o.most = limited ? room : K_SPRINTF_MOST;
    k_format(x, format, args, &o);
    out_flush(&o);
    if (o.n > o.most) {
        if (limited) return 0xFFFFFFFFu;
        o.n = o.most;
    }
    if (!limited || o.n < room) xbox_poke(x, buffer + o.n, 1u, 0);
    return o.n;
}

/* ================================================================ SHA-1, HMAC, RC4 (XcSHA*, XcHMAC, XcRC4*)
 * A context in the guest's memory (games give 116 bytes or more; this one uses 96): h[5], the bytes hashed (64 bits),
 * the bytes waiting in its block, the block. */
struct k_sha { u32 h[5], lo, hi, used; u8 block[64]; };

static u32 rol(u32 v, u32 n) { return (v << n) | (v >> (32u - n)); }
static void sha_block(u32 h[5], const u8 *p) {
    u32 w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (u32 i = 0; i < 16u; ++i)
        w[i] = ((u32)p[4u * i] << 24) | ((u32)p[4u * i + 1u] << 16) | ((u32)p[4u * i + 2u] << 8) | p[4u * i + 3u];
    for (u32 i = 16; i < 80u; ++i) w[i] = rol(w[i - 3u] ^ w[i - 8u] ^ w[i - 14u] ^ w[i - 16u], 1);
    for (u32 i = 0; i < 80u; ++i) {
        u32 f, k;
        if (i < 20u) {
            f = (b & c) | (~b & d);
            k = 0x5A827999u;
        } else if (i < 40u) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60u) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        u32 t = rol(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rol(b, 30);
        b = a;
        a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
}
static void sha_init(struct k_sha *s) {
    s->h[0] = 0x67452301u;
    s->h[1] = 0xEFCDAB89u;
    s->h[2] = 0x98BADCFEu;
    s->h[3] = 0x10325476u;
    s->h[4] = 0xC3D2E1F0u;
    s->lo = s->hi = s->used = 0;
}
static void sha_bytes(struct k_sha *s, const u8 *p, u32 n) {
    for (u32 i = 0; i < n; ++i) {
        s->block[s->used++] = p[i];
        if (s->used == 64u) {
            sha_block(s->h, s->block);
            s->used = 0;
        }
    }
    u32 lo = s->lo + n;
    if (lo < s->lo) s->hi++;
    s->lo = lo;
}
static void sha_final(struct k_sha *s, u8 digest[20]) {
    u32 hi = (s->hi << 3) | (s->lo >> 29), lo = s->lo << 3;
    u8 pad = 0x80u, z = 0, len[8];
    sha_bytes(s, &pad, 1u);
    while (s->used != 56u) sha_bytes(s, &z, 1u);
    for (u32 i = 0; i < 4u; ++i) {
        len[i] = (u8)(hi >> (24u - 8u * i));
        len[4u + i] = (u8)(lo >> (24u - 8u * i));
    }
    sha_bytes(s, len, 8u);
    for (u32 i = 0; i < 20u; ++i) digest[i] = (u8)(s->h[i / 4u] >> (24u - 8u * (i % 4u)));
}
/* Guest bytes hashed, 64 at a time; 1 when every byte was there. */
static u32 sha_guest(struct xbox *x, struct k_sha *s, u32 va, u32 n) {
    u8 b[64];
    for (u32 done = 0; done < n;) {
        u32 k = n - done > 64u ? 64u : n - done;
        if (!mem_get(x, va + done, b, k)) return 0;
        sha_bytes(s, b, k);
        done += k;
    }
    return 1;
}
static u32 sha_load(struct xbox *x, u32 va, struct k_sha *s) {
    u8 b[96];
    if (!mem_get(x, va, b, 96u)) return 0;
    for (u32 i = 0; i < 5u; ++i) s->h[i] = le32(b + 4u * i);
    s->lo = le32(b + 20);
    s->hi = le32(b + 24);
    s->used = le32(b + 28) & 63u;
    for (u32 i = 0; i < 64u; ++i) s->block[i] = b[32u + i];
    return 1;
}
static u32 sha_store(struct xbox *x, u32 va, const struct k_sha *s) {
    u8 b[96];
    for (u32 i = 0; i < 5u; ++i) put32(b + 4u * i, s->h[i]);
    put32(b + 20, s->lo);
    put32(b + 24, s->hi);
    put32(b + 28, s->used);
    for (u32 i = 0; i < 64u; ++i) b[32u + i] = s->block[i];
    return mem_put(x, va, b, 96u);
}

/* XcHMAC: HMAC-SHA1 of two pieces of data under a key. */
static void hmac(struct xbox *x, const u32 *a) {
    u8 key[64], inner[20], digest[20];
    struct k_sha s;
    zero_bytes(key, sizeof(key));
    if (a[1] > 64u) {
        sha_init(&s);
        if (!sha_guest(x, &s, a[0], a[1])) return;
        sha_final(&s, key);
    } else if (a[1] && !mem_get(x, a[0], key, a[1])) {
        return;
    }
    for (u32 i = 0; i < 64u; ++i) key[i] ^= 0x36u;
    sha_init(&s);
    sha_bytes(&s, key, 64u);
    if ((a[3] && !sha_guest(x, &s, a[2], a[3])) || (a[5] && !sha_guest(x, &s, a[4], a[5]))) return;
    sha_final(&s, inner);
    for (u32 i = 0; i < 64u; ++i) key[i] ^= 0x36u ^ 0x5Cu;
    sha_init(&s);
    sha_bytes(&s, key, 64u);
    sha_bytes(&s, inner, 20u);
    sha_final(&s, digest);
    mem_put(x, a[6], digest, 20u);
}

/* XcRC4Key, XcRC4Crypt: the key's state in the guest's structure (S[256], then i and j). */
static void rc4_key(struct xbox *x, u32 state, u32 bytes, u32 key) {
    u8 s[258], k[256];
    if (!bytes || bytes > 256u || !mem_get(x, key, k, bytes)) return;
    for (u32 i = 0; i < 256u; ++i) s[i] = (u8)i;
    for (u32 i = 0, j = 0; i < 256u; ++i) {
        j = (j + s[i] + k[i % bytes]) & 0xFFu;
        u8 t = s[i];
        s[i] = s[j];
        s[j] = t;
    }
    s[256] = s[257] = 0;
    mem_put(x, state, s, 258u);
}
static void rc4_crypt(struct xbox *x, u32 state, u32 bytes, u32 data) {
    u8 s[258], b[256];
    if (!mem_get(x, state, s, 258u)) return;
    u32 i = s[256], j = s[257];
    for (u32 done = 0; done < bytes;) {
        u32 k = bytes - done > 256u ? 256u : bytes - done;
        if (!mem_get(x, data + done, b, k)) break;
        for (u32 n = 0; n < k; ++n) {
            i = (i + 1u) & 0xFFu;
            j = (j + s[i]) & 0xFFu;
            u8 t = s[i];
            s[i] = s[j];
            s[j] = t;
            b[n] ^= s[(s[i] + s[j]) & 0xFFu];
        }
        mem_put(x, data + done, b, k);
        done += k;
    }
    s[256] = (u8)i;
    s[257] = (u8)j;
    mem_put(x, state, s, 258u);
}

/* ================================================================ the EEPROM's settings (ExQueryNonVolatileSetting)
 * The indexes as the Xbox's XC_* values are commonly published (xboxdevwiki's EEPROM page gives the layout, not the
 * indexes: to be confirmed); the offsets in the 256 bytes as that page gives them. Never a real console's data: every
 * key and serial number is zero. */
struct k_setting { u16 index; u8 offset, bytes, type; };
#define REG_BINARY 3u
#define REG_DWORD 4u
static const struct k_setting k_settings[] = {
    {0x00u, 0x64u, 4u, REG_DWORD},  {0x01u, 0x68u, 4u, REG_BINARY}, {0x02u, 0x78u, 4u, REG_BINARY},
    {0x03u, 0x88u, 4u, REG_DWORD},  {0x04u, 0x6Cu, 4u, REG_BINARY}, {0x05u, 0x7Cu, 4u, REG_BINARY},
    {0x06u, 0x8Cu, 4u, REG_DWORD},  {0x07u, 0x90u, 4u, REG_DWORD},  {0x08u, 0x94u, 4u, REG_DWORD},
    {0x09u, 0x98u, 4u, REG_DWORD},  {0x0Au, 0x9Cu, 4u, REG_DWORD},  {0x0Bu, 0xA0u, 4u, REG_DWORD},
    {0x0Cu, 0xA4u, 4u, REG_DWORD},  {0x0Du, 0xA8u, 4u, REG_DWORD},  {0x0Eu, 0xACu, 4u, REG_DWORD},
    {0x0Fu, 0xB0u, 4u, REG_DWORD},  {0x10u, 0xB4u, 4u, REG_DWORD},  {0x11u, 0xB8u, 4u, REG_DWORD},
    {0x12u, 0xBCu, 4u, REG_DWORD},  {0x100u, 0x34u, 12u, REG_BINARY}, {0x101u, 0x40u, 6u, REG_BINARY},
    {0x102u, 0x48u, 16u, REG_BINARY}, {0x103u, 0x58u, 4u, REG_DWORD}, {0x104u, 0x2Cu, 4u, REG_DWORD},
};
#define K_SETTINGS (sizeof(k_settings) / sizeof(k_settings[0]))

static void eeprom_build(struct xbox *x, u8 e[256]) {
    zero_bytes(e, 256u);
    u32 region = x->xbe.region & 7u;
    region = region & 1u ? 1u : region & 2u ? 2u : region & 4u ? 4u : 1u;
    put32(e + 0x2C, region);
    put32(e + 0x58, 0x00400100u);       /* NTSC-M */
    put32(e + 0x90, 4u);                /* French */
    for (u32 i = 0; i < x->k.settings && i < XBOX_SETTINGS; ++i)
        for (u32 j = 0; j < K_SETTINGS; ++j)
            if (k_settings[j].index == x->k.setting_index[i] && k_settings[j].bytes == 4u)
                put32(e + k_settings[j].offset, x->k.setting_value[i]);
}

static u32 setting_query(struct xbox *x, const u32 *a) {
    u8 e[256];
    u32 offset, bytes, type;
    if (a[0] == 0xFFFFu) {
        offset = 0;
        bytes = 256u;
        type = REG_BINARY;
    } else if (a[0] == 0xFFFEu) {
        offset = 0;
        bytes = 0x30u;
        type = REG_BINARY;
    } else {
        u32 j = 0;
        while (j < K_SETTINGS && k_settings[j].index != a[0]) ++j;
        if (j >= K_SETTINGS) return XBOX_STATUS_INVALID_PARAMETER;
        offset = k_settings[j].offset;
        bytes = k_settings[j].bytes;
        type = k_settings[j].type;
    }
    if (a[4]) xbox_poke(x, a[4], 4u, bytes);
    if (a[3] < bytes) return XBOX_STATUS_BUFFER_TOO_SMALL;
    eeprom_build(x, e);
    if (!mem_put(x, a[2], e + offset, bytes)) return XBOX_STATUS_ACCESS_VIOLATION;
    if (a[1]) xbox_poke(x, a[1], 4u, type);
    return XBOX_STATUS_SUCCESS;
}

static u32 setting_save(struct xbox *x, const u32 *a) {
    u32 v, j = 0;
    while (j < K_SETTINGS && k_settings[j].index != a[0]) ++j;
    if (j >= K_SETTINGS || a[0] >= 0x100u || k_settings[j].bytes != 4u) return XBOX_STATUS_INVALID_PARAMETER;
    if (a[3] < 4u) return XBOX_STATUS_INVALID_PARAMETER;
    if (!xbox_peek(x, a[2], 4u, &v)) return XBOX_STATUS_ACCESS_VIOLATION;
    u32 i = 0;
    while (i < x->k.settings && i < XBOX_SETTINGS && x->k.setting_index[i] != a[0]) ++i;
    if (i >= XBOX_SETTINGS) return XBOX_STATUS_INSUFFICIENT_RESOURCES;
    if (i == x->k.settings) x->k.settings++;
    x->k.setting_index[i] = a[0];
    x->k.setting_value[i] = v;
    return XBOX_STATUS_SUCCESS;
}

/* ================================================================ XeLoadSection, XeUnloadSection */

static u32 section_change(struct xbox *x, u32 header, s32 by) {
    u32 i = 0, count;
    while (i < x->xbe.sections && i < XBOX_XBE_SECTIONS && x->xbe.section[i].header != header) ++i;
    if (!header || i >= x->xbe.sections || i >= XBOX_XBE_SECTIONS) return XBOX_STATUS_INVALID_PARAMETER;
    if (!xbox_peek(x, header + 0x18u, 4u, &count)) return XBOX_STATUS_ACCESS_VIOLATION;
    if (by > 0) {
        if (count == 0 && !x->xbe.section[i].loaded && !xbe_load_section(x, i)) return XBOX_STATUS_NO_MEMORY;
    } else if (count == 0) {
        return XBOX_STATUS_INVALID_PARAMETER;
    }
    u32 next = count + (u32)by;
    xbox_poke(x, header + 0x18u, 4u, next);
    if ((by > 0 && count == 0) || (by < 0 && next == 0)) {
        /* The head and tail shared pages' counts follow the section's loading. */
        for (u32 k = 0; k < 2u; ++k) {
            u32 at, n;
            if (xbox_peek(x, header + 0x1Cu + 4u * k, 4u, &at) && at && xbox_peek(x, at, 2u, &n))
                xbox_poke(x, at, 2u, (n + (u32)by) & 0xFFFFu);
        }
    }
    if (by > 0) x->xbe.section[i].loaded = 1;
    else if (next == 0) x->xbe.section[i].loaded = 0;
    return XBOX_STATUS_SUCCESS;
}

/* ================================================================ RtlNtStatusToDosError (NT's public table) */
static const u32 k_dos_errors[][2] = {
    {XBOX_STATUS_SUCCESS, 0u},
    {XBOX_STATUS_TIMEOUT, 1460u},
    {XBOX_STATUS_PENDING, 997u},
    {XBOX_STATUS_BUFFER_OVERFLOW, 234u},
    {XBOX_STATUS_NO_MORE_FILES, 18u},
    {XBOX_STATUS_UNSUCCESSFUL, 31u},
    {XBOX_STATUS_NOT_IMPLEMENTED, 1u},
    {XBOX_STATUS_INVALID_INFO_CLASS, 87u},
    {XBOX_STATUS_INFO_LENGTH_MISMATCH, 24u},
    {XBOX_STATUS_ACCESS_VIOLATION, 998u},
    {XBOX_STATUS_INVALID_HANDLE, 6u},
    {XBOX_STATUS_INVALID_PARAMETER, 87u},
    {XBOX_STATUS_NO_SUCH_FILE, 2u},
    {XBOX_STATUS_INVALID_DEVICE_REQUEST, 1u},
    {XBOX_STATUS_END_OF_FILE, 38u},
    {XBOX_STATUS_NO_MEMORY, 8u},
    {XBOX_STATUS_CONFLICTING_ADDRESSES, 487u},
    {XBOX_STATUS_UNABLE_TO_FREE_VM, 87u},
    {XBOX_STATUS_NOT_COMMITTED, 487u},
    {XBOX_STATUS_ACCESS_DENIED, 5u},
    {XBOX_STATUS_BUFFER_TOO_SMALL, 122u},
    {XBOX_STATUS_OBJECT_TYPE_MISMATCH, 6u},
    {XBOX_STATUS_OBJECT_NAME_INVALID, 123u},
    {XBOX_STATUS_OBJECT_NAME_NOT_FOUND, 2u},
    {XBOX_STATUS_OBJECT_NAME_COLLISION, 183u},
    {XBOX_STATUS_OBJECT_PATH_NOT_FOUND, 3u},
    {XBOX_STATUS_INVALID_PAGE_PROTECTION, 87u},
    {XBOX_STATUS_MUTANT_NOT_OWNED, 288u},
    {XBOX_STATUS_SEMAPHORE_LIMIT_EXCEEDED, 298u},
    {XBOX_STATUS_DISK_FULL, 112u},
    {XBOX_STATUS_INSUFFICIENT_RESOURCES, 1450u},
    {XBOX_STATUS_FREE_VM_NOT_AT_BASE, 487u},
    {XBOX_STATUS_MEMORY_NOT_ALLOCATED, 487u},
    {XBOX_STATUS_MEDIA_WRITE_PROTECTED, 19u},
    {XBOX_STATUS_DEVICE_NOT_READY, 21u},
    {XBOX_STATUS_FILE_IS_A_DIRECTORY, 5u},
    {XBOX_STATUS_NOT_SUPPORTED, 50u},
    {XBOX_STATUS_NOT_A_DIRECTORY, 267u},
    {XBOX_STATUS_CANCELLED, 995u},
    {XBOX_STATUS_UNRECOGNIZED_VOLUME, 1005u},
    {XBOX_STATUS_DEVICE_DATA_ERROR, 23u},
    {XBOX_STATUS_TOO_MANY_OPENED_FILES, 4u},
};

static u32 dos_error(u32 status) {
    for (u32 i = 0; i < sizeof(k_dos_errors) / sizeof(k_dos_errors[0]); ++i)
        if (k_dos_errors[i][0] == status) return k_dos_errors[i][1];
    if ((status & 0xFFFF0000u) == 0x80070000u || (status & 0xFFFF0000u) == 0xC0070000u) return status & 0xFFFFu;
    return 317u;                        /* ERROR_MR_MID_NOT_FOUND */
}

/* ================================================================ the Rtl strings */

/* A counted string's characters converted into another (bytes <-> UTF-16), with a case: 0 none, 1 upper, 2 lower.
 * dst_wide, src_wide: the units; n: the characters. 1 when every one was read and written. */
static u32 convert_chars(struct xbox *x, u32 dst, u32 dst_wide, u32 src, u32 src_wide, u32 n, u32 fold) {
    u8 in[256], out[256];
    u32 per = 128u;                     /* characters a round (fits both buffers) */
    for (u32 done = 0; done < n;) {
        u32 k = n - done > per ? per : n - done;
        if (!mem_get(x, src + done * (src_wide ? 2u : 1u), in, k * (src_wide ? 2u : 1u))) return 0;
        for (u32 i = 0; i < k; ++i) {
            u32 ch = src_wide ? le16(in + 2u * i) : in[i];
            if (fold == 1u) ch = src_wide || dst_wide ? wupper(ch) : (u8)upper((char)ch);
            else if (fold == 2u) ch = src_wide || dst_wide ? wlower(ch) : (u8)lower((char)ch);
            if (dst_wide) put16(out + 2u * i, (u16)ch);
            else out[i] = (u8)(ch < 256u ? ch : '?');
        }
        if (!mem_put(x, dst + done * (dst_wide ? 2u : 1u), out, k * (dst_wide ? 2u : 1u))) return 0;
        done += k;
    }
    return 1;
}

/* RtlAnsiStringToUnicodeString, RtlUnicodeStringToAnsiString, RtlUpcase/DowncaseUnicodeString. */
static u32 string_convert(struct xbox *x, u32 dst, u32 src, u32 allocate, u32 src_wide, u32 dst_wide, u32 fold) {
    struct k_string s, d;
    if (!string_read(x, src, &s)) return XBOX_STATUS_ACCESS_VIOLATION;
    u32 chars = src_wide ? s.length / 2u : s.length, bytes = chars * (dst_wide ? 2u : 1u), unit = dst_wide ? 2u : 1u;
    if (bytes + unit > 0xFFFFu) return XBOX_STATUS_INVALID_PARAMETER;
    if (allocate & 0xFFu) {
        d.buffer = k_pool_alloc(x, bytes + unit);
        if (!d.buffer) return XBOX_STATUS_NO_MEMORY;
        d.maximum = bytes + unit;
    } else {
        if (!string_read(x, dst, &d)) return XBOX_STATUS_ACCESS_VIOLATION;
        if (d.maximum < bytes) return XBOX_STATUS_BUFFER_OVERFLOW;
    }
    if (!convert_chars(x, d.buffer, dst_wide, s.buffer, src_wide, chars, fold)) return XBOX_STATUS_ACCESS_VIOLATION;
    if (d.maximum >= bytes + unit) mem_fill(x, d.buffer + bytes, 0, unit);
    if (!string_write(x, dst, bytes, d.maximum, d.buffer)) return XBOX_STATUS_ACCESS_VIOLATION;
    return XBOX_STATUS_SUCCESS;
}

/* Two counted strings compared (bytes or UTF-16): <0, 0, >0. */
static s32 string_compare(struct xbox *x, u32 a, u32 b, u32 wide, u32 no_case) {
    struct k_string s, t;
    struct k_reader ra, rb;
    if (!string_read(x, a, &s) || !string_read(x, b, &t)) return 0;
    u32 n = s.length < t.length ? s.length : t.length, unit = wide ? 2u : 1u;
    reader_at(&ra, x, s.buffer);
    reader_at(&rb, x, t.buffer);
    for (u32 i = 0; i < n / unit; ++i) {
        u32 c1, c2;
        if (!(wide ? reader_wide(&ra, &c1) : reader_byte(&ra, &c1)) ||
            !(wide ? reader_wide(&rb, &c2) : reader_byte(&rb, &c2)))
            return 0;
        if (no_case) {
            c1 = wide ? wupper(c1) : (u8)upper((char)c1);
            c2 = wide ? wupper(c2) : (u8)upper((char)c2);
        }
        if (c1 != c2) return (s32)c1 - (s32)c2;
    }
    return (s32)s.length - (s32)t.length;
}

/* RtlAppend*: `bytes` from `src` after the destination's text; a zero after it when there is room (wide). */
static u32 string_append(struct xbox *x, u32 dst, u32 src, u32 bytes, u32 wide) {
    struct k_string d;
    if (!string_read(x, dst, &d)) return XBOX_STATUS_ACCESS_VIOLATION;
    if (d.length + bytes > d.maximum) return XBOX_STATUS_BUFFER_TOO_SMALL;
    if (!guest_move(x, d.buffer + d.length, src, bytes)) return XBOX_STATUS_ACCESS_VIOLATION;
    d.length += bytes;
    if (wide && d.length + 2u <= d.maximum) mem_fill(x, d.buffer + d.length, 0, 2u);
    string_write(x, dst, d.length, d.maximum, d.buffer);
    return XBOX_STATUS_SUCCESS;
}

/* RtlCharToInteger, RtlUnicodeStringToInteger: the text's number (spaces, a sign, 0x 0o 0b when base 0). */
static u32 text_to_integer(struct xbox *x, u32 va, u32 wide, u32 count, u32 base, u32 out) {
    struct k_reader r;
    u32 ch = 0, have = 0, negative = 0, v = 0, n = 0;
    reader_at(&r, x, va);
#define NEXT() (have = n < count && (wide ? reader_wide(&r, &ch) : reader_byte(&r, &ch)) && ch, n++, have)
    NEXT();
    while (have && ch <= ' ') NEXT();
    if (have && (ch == '+' || ch == '-')) {
        negative = ch == '-';
        NEXT();
    }
    if (!base) {
        base = 10u;
        if (have && ch == '0') {
            NEXT();
            if (have && (ch == 'x' || ch == 'X')) base = 16u;
            else if (have && (ch == 'o' || ch == 'O')) base = 8u;
            else if (have && (ch == 'b' || ch == 'B')) base = 2u;
            if (base != 10u) NEXT();
        }
    } else if (base != 2u && base != 8u && base != 10u && base != 16u) {
        return XBOX_STATUS_INVALID_PARAMETER;
    }
    while (have) {
        u32 d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10u
                : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10u : 99u;
        if (d >= base) break;
        v = v * base + d;
        NEXT();
    }
#undef NEXT
    if (!xbox_poke(x, out, 4u, negative ? 0u - v : v)) return XBOX_STATUS_ACCESS_VIOLATION;
    return XBOX_STATUS_SUCCESS;
}

/* RtlIntegerToChar's digits: their count (at most 33). */
static u32 integer_text(u32 v, u32 base, char *out) {
    char d[33];
    u32 n = 0;
    do {
        d[n++] = "0123456789ABCDEF"[v % base];
        v /= base;
    } while (v && n < sizeof(d));
    for (u32 i = 0; i < n; ++i) out[i] = d[n - 1u - i];
    return n;
}

/* The high 64 bits of a 64 x 64 bits product (RtlExtendedMagicDivide), with 32-bit pieces. */
static u64 mul_high(u64 a, u64 b) {
    u64 al = (u32)a, ah = a >> 32, bl = (u32)b, bh = b >> 32;
    u64 p0 = al * bl, p1 = al * bh, p2 = ah * bl, p3 = ah * bh;
    u64 mid = (p0 >> 32) + (u32)p1 + (u32)p2;
    return p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
}

/* ================================================================ the exports of this file */

static u32 interlocked_list(struct xbox *x, struct kcall *c) {
    const u32 *a = c->a;
    u32 ok = 1;
    switch (c->number) {
    case XK_InterlockedCompareExchange: {
        u32 v = peek32(x, a[0], &ok);
        if (ok && v == a[2]) xbox_poke(x, a[0], 4u, a[1]);
        c->eax = v;
        return 1;
    }
    case XK_InterlockedIncrement:
    case XK_InterlockedDecrement: {
        u32 v = peek32(x, a[0], &ok) + (c->number == XK_InterlockedIncrement ? 1u : 0xFFFFFFFFu);
        if (ok) xbox_poke(x, a[0], 4u, v);
        c->eax = v;
        return 1;
    }
    case XK_InterlockedExchange:
    case XK_InterlockedExchangeAdd: {
        u32 v = peek32(x, a[0], &ok);
        if (ok) xbox_poke(x, a[0], 4u, c->number == XK_InterlockedExchange ? a[1] : v + a[1]);
        c->eax = v;
        return 1;
    }
    case XK_InterlockedFlushSList: {
        u32 first = peek32(x, a[0], &ok);
        if (ok) {
            xbox_poke(x, a[0], 4u, 0);
            xbox_poke(x, a[0] + 4u, 2u, 0);
        }
        c->eax = ok ? first : 0u;
        return 1;
    }
    case XK_InterlockedPopEntrySList: {
        u8 h[8];
        c->eax = 0;
        if (!mem_get(x, a[0], h, 8u)) return 1;
        u32 first = le32(h), next;
        if (!first || !xbox_peek(x, first, 4u, &next)) return 1;
        put32(h, next);
        put16(h + 4, (u16)(le16(h + 4) - 1u));
        mem_put(x, a[0], h, 8u);
        c->eax = first;
        return 1;
    }
    case XK_InterlockedPushEntrySList: {
        u8 h[8];
        c->eax = 0;
        if (!mem_get(x, a[0], h, 8u) || !xbox_poke(x, a[1], 4u, le32(h))) return 1;
        c->eax = le32(h);
        put32(h, a[1]);
        put16(h + 4, (u16)(le16(h + 4) + 1u));
        put16(h + 6, (u16)(le16(h + 6) + 1u));
        mem_put(x, a[0], h, 8u);
        return 1;
    }
    case XK_ExfInterlockedInsertHeadList:
    case XK_ExfInterlockedInsertTailList: {
        u32 head = a[0], entry = a[1], tail = c->number == XK_ExfInterlockedInsertTailList;
        u32 first = peek32(x, head, &ok), last = peek32(x, head + 4u, &ok);
        c->eax = 0;
        if (!ok) return 1;
        if (tail) {
            xbox_poke(x, entry, 4u, head);
            xbox_poke(x, entry + 4u, 4u, last);
            xbox_poke(x, last, 4u, entry);
            xbox_poke(x, head + 4u, 4u, entry);
            c->eax = last == head ? 0u : last;
        } else {
            xbox_poke(x, entry, 4u, first);
            xbox_poke(x, entry + 4u, 4u, head);
            xbox_poke(x, first + 4u, 4u, entry);
            xbox_poke(x, head, 4u, entry);
            c->eax = first == head ? 0u : first;
        }
        return 1;
    }
    case XK_ExfInterlockedRemoveHeadList: {
        u32 head = a[0], first = peek32(x, head, &ok);
        c->eax = 0;
        if (!ok || first == head || !first) return 1;
        u32 next = peek32(x, first, &ok);
        if (!ok) return 1;
        xbox_poke(x, head, 4u, next);
        xbox_poke(x, next + 4u, 4u, head);
        c->eax = first;
        return 1;
    }
    case XK_ExInterlockedAddLargeStatistic: {
        u64 v;
        if (guest_u64(x, a[0], &v)) put_u64(x, a[0], v + a[1]);
        return 1;
    }
    case XK_ExInterlockedCompareExchange64: {
        u64 old = 0, exchange, comparand;
        if (guest_u64(x, a[0], &old) && guest_u64(x, a[1], &exchange) && guest_u64(x, a[2], &comparand) &&
            old == comparand)
            put_u64(x, a[0], exchange);
        c->eax = (u32)old;
        c->edx = (u32)(old >> 32);
        return 1;
    }
    case XK_ExInterlockedAddLargeInteger: {
        u64 old = 0;
        if (guest_u64(x, a[0], &old)) put_u64(x, a[0], old + ((u64)a[1] | ((u64)a[2] << 32)));
        c->eax = (u32)old;
        c->edx = (u32)(old >> 32);
        return 1;
    }
    default:
        return 0;
    }
}

static u32 memory_exports(struct xbox *x, struct kcall *c) {
    const u32 *a = c->a;
    switch (c->number) {
    case XK_NtAllocateVirtualMemory:
    case XK_NtFreeVirtualMemory: {
        u32 base, bytes, at = c->number == XK_NtAllocateVirtualMemory ? a[2] : a[1];
        if (!xbox_peek(x, a[0], 4u, &base) || !xbox_peek(x, at, 4u, &bytes)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        c->eax = c->number == XK_NtAllocateVirtualMemory ? mem_virtual_alloc(x, &base, &bytes, a[3], a[4])
                                                          : mem_virtual_free(x, &base, &bytes, a[2]);
        if (c->eax == XBOX_STATUS_SUCCESS) {
            xbox_poke(x, a[0], 4u, base);
            xbox_poke(x, at, 4u, bytes);
        }
        return 1;
    }
    case XK_NtQueryVirtualMemory: {
        u32 info[7];
        u8 b[28];
        zero_bytes(info, sizeof(info));
        c->eax = mem_virtual_query(x, a[0], info);
        if (c->eax == XBOX_STATUS_SUCCESS) {
            for (u32 i = 0; i < 7u; ++i) put32(b + 4u * i, info[i]);
            if (!mem_put(x, a[1], b, 28u)) c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        }
        return 1;
    }
    case XK_NtProtectVirtualMemory: {
        u32 base, bytes, old = 0;
        if (!xbox_peek(x, a[0], 4u, &base) || !xbox_peek(x, a[1], 4u, &bytes)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        c->eax = mem_virtual_protect(x, &base, &bytes, a[2], &old);
        if (c->eax == XBOX_STATUS_SUCCESS) {
            xbox_poke(x, a[0], 4u, base);
            xbox_poke(x, a[1], 4u, bytes);
            if (a[3] && !xbox_poke(x, a[3], 4u, old)) c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        }
        return 1;
    }
    case XK_MmAllocateContiguousMemory:
        c->eax = mem_contiguous_alloc(x, a[0], 0, 0xFFFFFFFFu, 0, XBOX_PAGE_READWRITE);
        return 1;
    case XK_MmAllocateContiguousMemoryEx:
        c->eax = mem_contiguous_alloc(x, a[0], a[1], a[2], a[3], a[4]);
        return 1;
    case XK_MmFreeContiguousMemory:
        mem_free(x, a[0]);
        return 1;
    case XK_MmAllocateSystemMemory:
        c->eax = mem_system_alloc(x, a[0], a[1]);
        return 1;
    case XK_MmFreeSystemMemory:
        c->eax = mem_free(x, a[0]) >> 12;
        return 1;
    case XK_MmCreateKernelStack: {
        u32 bytes = a[0] > (32u << 20) ? 0u : round_up(a[0] ? a[0] : XBOX_PAGE, XBOX_PAGE);
        u32 va = bytes ? mem_system_alloc(x, bytes, XBOX_PAGE_READWRITE) : 0u;
        c->eax = va ? va + bytes : 0u;
        return 1;
    }
    case XK_MmDeleteKernelStack:
        mem_free(x, a[1]);
        return 1;
    case XK_MmGetPhysicalAddress:
        c->eax = mem_physical(x, a[0]);
        return 1;
    case XK_MmQueryAllocationSize:
        c->eax = mem_allocation_bytes(x, a[0]);
        return 1;
    case XK_MmQueryAddressProtect:
        c->eax = mem_protect_of(x, a[0]);
        return 1;
    case XK_MmSetAddressProtect:
        mem_set_protect(x, a[0], a[1], a[2]);
        return 1;
    case XK_MmIsAddressValid:
        /* The page table itself: a device's page (the NV2A's registers...) is valid, as on the real console,
         * where mem_get would count it as absent. */
        c->eax = (x->pages[a[0] >> 12] & XBOX_PTE_PRESENT) ? 1u : 0u;
        return 1;
    case XK_MmPersistContiguousMemory:
    case XK_MmLockUnlockBufferPages:
    case XK_MmLockUnlockPhysicalPage:
    case XK_MmUnmapIoSpace:
        return 1;
    case XK_MmMapIoSpace:
        c->eax = mem_map_io(x, a[0], a[1], a[2]);
        return 1;
    case XK_MmQueryStatistics: {
        u32 length, s[9];
        u8 b[36];
        if (!xbox_peek(x, a[0], 4u, &length)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        } else if (length != 36u) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
        } else {
            mem_statistics(x, s);
            s[0] = 36u;
            for (u32 i = 0; i < 9u; ++i) put32(b + 4u * i, s[i]);
            c->eax = mem_put(x, a[0], b, 36u) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        }
        return 1;
    }
    case XK_MmClaimGpuInstanceMemory: {
        /* No public document this project may read gives its exact result: the top of the memory minus the bytes
         * asked, kept inside the instance memory, no padding. */
        u32 n = a[0] > XBOX_GPU_INSTANCE_BYTES ? XBOX_GPU_INSTANCE_BYTES : a[0];
        if (a[1]) xbox_poke(x, a[1], 4u, 0);
        c->eax = XBOX_CONTIGUOUS + XBOX_RAM_BYTES - n;
        return 1;
    }
    case XK_ExAllocatePool:
    case XK_ExAllocatePoolWithTag:
        c->eax = k_pool_alloc(x, a[0]);
        return 1;
    case XK_ExFreePool:
        k_pool_free(x, a[0]);
        return 1;
    case XK_ExQueryPoolBlockSize: {
        u32 i = pool_find(x, a[0]);
        c->eax = i < XBOX_POOL ? x->k.pool[i].bytes & POOL_SIZE : 0u;
        return 1;
    }
    default:
        return 0;
    }
}

static u32 object_exports(struct xbox *x, struct kcall *c) {
    const u32 *a = c->a;
    u32 status, object;
    s32 previous;
    switch (c->number) {
    case XK_KeInitializeEvent:
        dispatcher_init(x, a[0], a[1] & 1u, 4u, (s32)(a[2] & 0xFFu));
        return 1;
    case XK_KeSetEvent:
    case XK_KeSetEventBoostPriority:
        c->eax = (u32)k_event_set(x, a[0], c);
        return 1;
    case XK_KeResetEvent:
        c->eax = (u32)event_reset(x, a[0]);
        return 1;
    case XK_KePulseEvent:
        c->eax = (u32)event_pulse(x, a[0], c);
        return 1;
    case XK_KeInitializeSemaphore:
        dispatcher_init(x, a[0], XBOX_SEMAPHORE_OBJECT, 5u, (s32)a[1]);
        xbox_poke(x, a[0] + SEMAPHORE_LIMIT, 4u, a[2]);
        return 1;
    case XK_KeReleaseSemaphore:
        semaphore_release(x, a[0], (s32)a[2], &previous, c);
        c->eax = (u32)previous;
        return 1;
    case XK_KeInitializeMutant: {
        u32 owner = a[1] & 0xFFu ? kt_current_kthread(x) : 0u;
        dispatcher_init(x, a[0], XBOX_MUTANT_OBJECT, 8u, owner ? 0 : 1);
        xbox_poke(x, a[0] + MUTANT_LIST_ENTRY, 4u, a[0] + MUTANT_LIST_ENTRY);
        xbox_poke(x, a[0] + MUTANT_LIST_ENTRY + 4u, 4u, a[0] + MUTANT_LIST_ENTRY);
        xbox_poke(x, a[0] + MUTANT_OWNER, 4u, owner);
        xbox_poke(x, a[0] + MUTANT_ABANDONED, 4u, 0);
        if (owner) kt_mutant_link(x, a[0], owner);
        return 1;
    }
    case XK_KeReleaseMutant: {
        previous = 0;
        mutant_release(x, a[0], a[2] & 0xFFu, &previous, c);
        c->eax = (u32)previous;
        return 1;
    }
    case XK_NtCreateEvent:
        if (a[2] > 1u) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
            return 1;
        }
        c->eax = create_object(x, a[0], KH_EVENT, KT_EVENT, 16u, &object);
        if (!c->eax) dispatcher_init(x, object, a[2], 4u, (s32)(a[3] & 0xFFu));
        return 1;
    case XK_NtSetEvent:
    case XK_NtPulseEvent:
        object = handle_object(x, a[0], KH_EVENT, &status);
        if (!object) {
            c->eax = status;
            return 1;
        }
        previous = c->number == XK_NtSetEvent ? k_event_set(x, object, c) : event_pulse(x, object, c);
        if (a[1]) xbox_poke(x, a[1], 4u, (u32)previous);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    case XK_NtClearEvent:
        object = handle_object(x, a[0], KH_EVENT, &status);
        if (object) event_reset(x, object);
        c->eax = status;
        return 1;
    case XK_NtQueryEvent: {
        u8 h[8], b[8];
        object = handle_object(x, a[0], KH_EVENT, &status);
        if (!object) c->eax = status;
        else if (!mem_get(x, object, h, 8u)) c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        else {
            put32(b, h[DH_TYPE]);
            put32(b + 4, le32(h + DH_SIGNAL));
            c->eax = mem_put(x, a[1], b, 8u) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        }
        return 1;
    }
    case XK_NtCreateSemaphore:
        if ((s32)a[3] <= 0 || (s32)a[2] < 0 || (s32)a[2] > (s32)a[3]) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
            return 1;
        }
        c->eax = create_object(x, a[0], KH_SEMAPHORE, KT_SEMAPHORE, 20u, &object);
        if (!c->eax) {
            dispatcher_init(x, object, XBOX_SEMAPHORE_OBJECT, 5u, (s32)a[2]);
            xbox_poke(x, object + SEMAPHORE_LIMIT, 4u, a[3]);
        }
        return 1;
    case XK_NtReleaseSemaphore:
        object = handle_object(x, a[0], KH_SEMAPHORE, &status);
        if (!object) {
            c->eax = status;
            return 1;
        }
        if ((s32)a[1] <= 0) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
            return 1;
        }
        c->eax = semaphore_release(x, object, (s32)a[1], &previous, c);
        if (!c->eax && a[2]) xbox_poke(x, a[2], 4u, (u32)previous);
        return 1;
    case XK_NtQuerySemaphore: {
        u8 b[8];
        u32 state, limit;
        object = handle_object(x, a[0], KH_SEMAPHORE, &status);
        if (!object) c->eax = status;
        else if (!xbox_peek(x, object + DH_SIGNAL, 4u, &state) || !xbox_peek(x, object + SEMAPHORE_LIMIT, 4u, &limit))
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        else {
            put32(b, state);
            put32(b + 4, limit);
            c->eax = mem_put(x, a[1], b, 8u) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        }
        return 1;
    }
    case XK_NtCreateMutant: {
        c->eax = create_object(x, a[0], KH_MUTANT, KT_MUTANT, 32u, &object);
        if (!c->eax) {
            u32 owner = a[2] & 0xFFu ? kt_current_kthread(x) : 0u;
            dispatcher_init(x, object, XBOX_MUTANT_OBJECT, 8u, owner ? 0 : 1);
            xbox_poke(x, object + MUTANT_LIST_ENTRY, 4u, object + MUTANT_LIST_ENTRY);
            xbox_poke(x, object + MUTANT_LIST_ENTRY + 4u, 4u, object + MUTANT_LIST_ENTRY);
            xbox_poke(x, object + MUTANT_OWNER, 4u, owner);
            if (owner) kt_mutant_link(x, object, owner);
        }
        return 1;
    }
    case XK_NtReleaseMutant:
        object = handle_object(x, a[0], KH_MUTANT, &status);
        if (!object) {
            c->eax = status;
            return 1;
        }
        c->eax = mutant_release(x, object, 0, &previous, c);
        if (!c->eax && a[1]) xbox_poke(x, a[1], 4u, (u32)previous);
        return 1;
    case XK_NtQueryMutant: {
        u8 b[8];
        u32 state, owner, abandoned;
        object = handle_object(x, a[0], KH_MUTANT, &status);
        if (!object) {
            c->eax = status;
        } else if (!xbox_peek(x, object + DH_SIGNAL, 4u, &state) || !xbox_peek(x, object + MUTANT_OWNER, 4u, &owner) ||
                   !xbox_peek(x, object + MUTANT_ABANDONED, 1u, &abandoned)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        } else {
            zero_bytes(b, sizeof(b));
            put32(b, state);
            b[4] = (u8)(owner && owner == kt_current_kthread(x));
            b[5] = (u8)(abandoned != 0);
            c->eax = mem_put(x, a[1], b, 8u) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        }
        return 1;
    }
    case XK_NtCreateTimer:
        if (a[2] > 1u) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
            return 1;
        }
        c->eax = create_object(x, a[0], KH_TIMER, KT_TIMER, 0x28u, &object);
        if (!c->eax) dispatcher_init(x, object, XBOX_TIMER_NOTIFICATION_OBJECT + a[2], 10u, 0);
        return 1;
    case XK_NtSetTimerEx: {
        s64 due;
        u32 state = 0;
        object = handle_object(x, a[0], KH_TIMER, &status);
        if (!object) {
            c->eax = status;
            return 1;
        }
        if ((s32)a[6] < 0) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
            return 1;
        }
        if (!k_guest_s64(x, a[1], &due)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        xbox_peek(x, object + DH_SIGNAL, 4u, &state);
        if (a[2]) x->k.own[KO_APCS]++;
        if (kt_timer_set(x, object, due, a[6], 0, c) == K_TIMER_REFUSED) {
            c->eax = XBOX_STATUS_INSUFFICIENT_RESOURCES;       /* the table is full (counted, said by the journal) */
            return 1;
        }
        if (a[7]) xbox_poke(x, a[7], 1u, (s32)state > 0);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_NtCancelTimer: {
        u32 state = 0;
        object = handle_object(x, a[0], KH_TIMER, &status);
        if (!object) {
            c->eax = status;
            return 1;
        }
        kt_timer_cancel(x, object);
        xbox_peek(x, object + DH_SIGNAL, 4u, &state);
        if (a[1]) xbox_poke(x, a[1], 1u, (s32)state > 0);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_NtQueryTimer: {
        u8 b[12];
        u32 state = 0;
        object = handle_object(x, a[0], KH_TIMER, &status);
        if (!object) {
            c->eax = status;
            return 1;
        }
        xbox_peek(x, object + DH_SIGNAL, 4u, &state);
        zero_bytes(b, sizeof(b));
        put64(b, kt_timer_remaining(x, object));
        b[8] = (u8)((s32)state > 0);
        c->eax = mem_put(x, a[1], b, 12u) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        return 1;
    }
    case XK_NtClose:
        c->eax = handle_close(x, a[0]);
        return 1;
    case XK_NtDuplicateObject: {
        struct xbox_handle copy;
        if (a[0] == K_CURRENT_THREAD) {
            u32 k = kt_current_kthread(x), i = 0;
            if (!k) {
                c->eax = XBOX_STATUS_INVALID_HANDLE;
                return 1;
            }
            while (i < XBOX_THREADS && x->k.thread[i].ethread != k) ++i;
            copy.kind = KH_THREAD;
            copy.object = k;
            copy.extra = i;
        } else {
            struct xbox_handle *h = k_handle(x, a[0]);
            if (!h) {
                c->eax = XBOX_STATUS_INVALID_HANDLE;
                return 1;
            }
            copy = *h;
        }
        u32 n = k_handle_new(x, copy.kind, copy.object, copy.extra);
        if (!n) {
            c->eax = XBOX_STATUS_INSUFFICIENT_RESOURCES;
            return 1;
        }
        if (!xbox_poke(x, a[1], 4u, n)) {
            struct xbox_handle *h = k_handle(x, n);
            h->kind = KH_FREE;
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        if (copy.kind == KH_FILE) {
            x->k.file[copy.extra].used++;
        } else if (copy.kind != KH_LINK && copy.kind != KH_DIRECTORY) {
            if (copy.kind == KH_THREAD && copy.extra < XBOX_THREADS) x->k.thread[copy.extra].handles++;
            object_handles_add(x, copy.object, 1);
            k_object_reference(x, copy.object);
        }
        if (a[2] & 1u) handle_close(x, a[0]);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_ObReferenceObjectByHandle: {
        u32 type, counted = 1;
        if (a[0] == K_CURRENT_THREAD) {
            object = kt_current_kthread(x);
            type = KV_TYPE(KT_THREAD);
            if (!object) {
                c->eax = XBOX_STATUS_INVALID_HANDLE;
                return 1;
            }
        } else {
            struct xbox_handle *h = k_handle(x, a[0]);
            if (!h) {
                c->eax = XBOX_STATUS_INVALID_HANDLE;
                return 1;
            }
            object = h->object ? h->object : KV_FILE_OBJECT;
            type = kind_type(h->kind);
            counted = h->kind != KH_FILE && h->kind != KH_LINK && h->kind != KH_DIRECTORY;
        }
        if (a[1] && a[1] != type) {
            c->eax = XBOX_STATUS_OBJECT_TYPE_MISMATCH;
            return 1;
        }
        if (!xbox_poke(x, a[2], 4u, object)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        if (counted) k_object_reference(x, object);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_ObReferenceObjectByPointer: {
        u32 type;
        if (!xbox_peek(x, a[0] - OBJECT_HEADER_BYTES + OH_TYPE, 4u, &type)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        } else if (a[1] && a[1] != type) {
            c->eax = XBOX_STATUS_OBJECT_TYPE_MISMATCH;
        } else {
            k_object_reference(x, a[0]);
            c->eax = XBOX_STATUS_SUCCESS;
        }
        return 1;
    }
    case XK_ObfReferenceObject:
        k_object_reference(x, a[0]);
        return 1;
    case XK_ObfDereferenceObject:
        k_object_dereference(x, a[0]);
        return 1;
    /* ---- critical sections */
    case XK_RtlInitializeCriticalSection:
        dispatcher_init(x, a[0], XBOX_EVENT_SYNCHRONIZATION_OBJECT, 4u, 0);
        xbox_poke(x, a[0] + CS_LOCK_COUNT, 4u, 0xFFFFFFFFu);
        xbox_poke(x, a[0] + CS_RECURSION, 4u, 0);
        xbox_poke(x, a[0] + CS_OWNER, 4u, 0);
        return 1;
    case XK_RtlEnterCriticalSection:
    case XK_RtlEnterCriticalSectionAndRegion: {
        u32 cs = a[0], lock, owner, me = kt_current_kthread(x), ok = 1;
        lock = peek32(x, cs + CS_LOCK_COUNT, &ok) + 1u;
        if (!ok) return 1;
        xbox_poke(x, cs + CS_LOCK_COUNT, 4u, lock);
        if (lock == 0) {
            xbox_poke(x, cs + CS_OWNER, 4u, me);
            xbox_poke(x, cs + CS_RECURSION, 4u, 1u);
            return 1;
        }
        owner = peek32(x, cs + CS_OWNER, &ok);
        if (me && owner == me) {
            xbox_poke(x, cs + CS_RECURSION, 4u, peek32(x, cs + CS_RECURSION, &ok) + 1u);
            return 1;
        }
        kt_wait(x, c, &cs, 1, 0, 0, KW_CRITICAL_SECTION);
        if (!c->stop && c->eax == XBOX_STATUS_SUCCESS) {
            xbox_poke(x, cs + CS_OWNER, 4u, me);
            xbox_poke(x, cs + CS_RECURSION, 4u, 1u);
        }
        c->eax = 0;
        return 1;
    }
    case XK_RtlLeaveCriticalSection:
    case XK_RtlLeaveCriticalSectionAndRegion: {
        u32 cs = a[0], ok = 1;
        s32 recursion = (s32)peek32(x, cs + CS_RECURSION, &ok) - 1;
        u32 lock = peek32(x, cs + CS_LOCK_COUNT, &ok) - 1u;
        if (!ok) return 1;
        if (recursion > 0) {
            xbox_poke(x, cs + CS_RECURSION, 4u, (u32)recursion);
            xbox_poke(x, cs + CS_LOCK_COUNT, 4u, lock);
            return 1;
        }
        xbox_poke(x, cs + CS_RECURSION, 4u, 0);
        xbox_poke(x, cs + CS_OWNER, 4u, 0);
        xbox_poke(x, cs + CS_LOCK_COUNT, 4u, lock);
        if ((s32)lock >= 0) k_event_set(x, cs, c);
        return 1;
    }
    case XK_RtlTryEnterCriticalSection: {
        u32 cs = a[0], ok = 1, me = kt_current_kthread(x);
        u32 lock = peek32(x, cs + CS_LOCK_COUNT, &ok), owner = peek32(x, cs + CS_OWNER, &ok);
        c->eax = 0;
        if (!ok) return 1;
        if (lock == 0xFFFFFFFFu) {
            xbox_poke(x, cs + CS_LOCK_COUNT, 4u, 0);
            xbox_poke(x, cs + CS_OWNER, 4u, me);
            xbox_poke(x, cs + CS_RECURSION, 4u, 1u);
            c->eax = 1;
        } else if (me && owner == me) {
            xbox_poke(x, cs + CS_LOCK_COUNT, 4u, lock + 1u);
            xbox_poke(x, cs + CS_RECURSION, 4u, peek32(x, cs + CS_RECURSION, &ok) + 1u);
            c->eax = 1;
        }
        return 1;
    }
    default:
        return interlocked_list(x, c);
    }
}

static u32 file_exports(struct xbox *x, struct kcall *c) {
    const u32 *a = c->a;
    u32 status;
    switch (c->number) {
    case XK_NtCreateFile:
        c->eax = file_open(x, a[0], a[1], a[2], a[3], a[7], a[8]);
        return 1;
    case XK_IoCreateFile:
        c->eax = file_open(x, a[0], a[1], a[2], a[3], a[7], a[8]);
        return 1;
    case XK_NtOpenFile:
        c->eax = file_open(x, a[0], a[1], a[2], a[3], XBOX_FILE_OPEN, a[5]);
        return 1;
    case XK_NtReadFile:
        c->eax = file_read(x, a);
        return 1;
    case XK_NtWriteFile:
    case XK_NtWriteFileGather:
        c->eax = file_of(x, a[0], &status) ? XBOX_STATUS_MEDIA_WRITE_PROTECTED : status;
        return 1;
    case XK_NtFlushBuffersFile:
        c->eax = file_of(x, a[0], &status) ? XBOX_STATUS_SUCCESS : status;
        if (!c->eax) io_status(x, a[1], XBOX_STATUS_SUCCESS, 0);
        return 1;
    case XK_NtDeleteFile: {
        struct k_name name;
        struct xbox_dirent e;
        status = name_read(x, a[0], &name);
        if (!status) status = path_find(x, &name, &e);
        c->eax = status ? status : XBOX_STATUS_MEDIA_WRITE_PROTECTED;
        return 1;
    }
    case XK_NtQueryInformationFile:
        c->eax = file_query(x, a);
        return 1;
    case XK_NtSetInformationFile:
        c->eax = file_set(x, a);
        return 1;
    case XK_NtQueryFullAttributesFile: {
        struct k_name name;
        struct xbox_dirent e;
        u8 b[56];
        status = name_read(x, a[0], &name);
        if (!status) status = path_find(x, &name, &e);
        if (!status) {
            network_info(&e, b);
            if (!mem_put(x, a[1], b, 56u)) status = XBOX_STATUS_ACCESS_VIOLATION;
        }
        c->eax = status;
        return 1;
    }
    case XK_NtQueryVolumeInformationFile:
        c->eax = volume_query(x, a);
        return 1;
    case XK_NtQueryDirectoryFile:
        c->eax = directory_query(x, a);
        return 1;
    case XK_IoCreateSymbolicLink:
    case XK_IoDeleteSymbolicLink: {
        char name[64], target[64];
        struct k_string s, t;
        if (!string_read(x, a[0], &s)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        if (!s.length || s.length >= 64u) {
            c->eax = XBOX_STATUS_OBJECT_NAME_INVALID;
            return 1;
        }
        if (!mem_get(x, s.buffer, name, s.length)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        name[s.length] = 0;
        if (c->number == XK_IoDeleteSymbolicLink) {
            u32 i = link_find(x, name, s.length);
            if (i >= XBOX_LINKS) {
                c->eax = XBOX_STATUS_OBJECT_NAME_NOT_FOUND;
            } else {
                zero_bytes(&x->k.link[i], (u32)sizeof(x->k.link[i]));
                c->eax = XBOX_STATUS_SUCCESS;
            }
            return 1;
        }
        if (!string_read(x, a[1], &t)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        if (t.length >= 64u) {
            c->eax = XBOX_STATUS_OBJECT_NAME_INVALID;
            return 1;
        }
        if (t.length && !mem_get(x, t.buffer, target, t.length)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        target[t.length] = 0;
        for (u32 i = 0; i < s.length; ++i)
            if (!name[i]) s.length = i;
        c->eax = k_link_make(x, name, target);
        return 1;
    }
    case XK_NtOpenSymbolicLinkObject: {
        struct k_name name;
        status = name_read(x, a[1], &name);
        if (status) {
            c->eax = status;
            return 1;
        }
        u32 i = link_find(x, name.text, name.bytes);
        if (i >= XBOX_LINKS) {
            c->eax = XBOX_STATUS_OBJECT_NAME_NOT_FOUND;
            return 1;
        }
        if (!xbox_poke(x, a[0], 4u, 0)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        u32 h = k_handle_new(x, KH_LINK, 0, i);
        if (!h) {
            c->eax = XBOX_STATUS_INSUFFICIENT_RESOURCES;
            return 1;
        }
        xbox_poke(x, a[0], 4u, h);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_NtQuerySymbolicLinkObject: {
        struct xbox_handle *h = k_handle(x, a[0]);
        struct k_string t;
        if (!h || h->kind != KH_LINK || h->extra >= XBOX_LINKS || !x->k.link[h->extra].name[0]) {
            c->eax = h && h->kind != KH_LINK ? XBOX_STATUS_OBJECT_TYPE_MISMATCH : XBOX_STATUS_INVALID_HANDLE;
            return 1;
        }
        const char *target = x->k.link[h->extra].target;
        u32 n = text_bytes(target);
        if (!string_read(x, a[1], &t)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        if (a[2]) xbox_poke(x, a[2], 4u, n);
        if (t.maximum < n) {
            c->eax = XBOX_STATUS_BUFFER_TOO_SMALL;
            return 1;
        }
        if (!mem_put(x, t.buffer, target, n < t.maximum ? n + 1u : n)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        string_write(x, a[1], n, t.maximum, t.buffer);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    default:
        return 0;
    }
}

static u32 rtl_exports(struct xbox *x, struct kcall *c) {
    const u32 *a = c->a;
    struct k_string s, d;
    switch (c->number) {
    case XK_RtlInitAnsiString:
    case XK_RtlInitUnicodeString: {
        u32 wide = c->number == XK_RtlInitUnicodeString;
        u32 n = a[1] ? guest_strlen(x, a[1], wide, wide ? 0x7FFEu : 0xFFFEu) * (wide ? 2u : 1u) : 0u;
        string_write(x, a[0], n, a[1] ? n + (wide ? 2u : 1u) : 0u, a[1]);
        return 1;
    }
    case XK_RtlAnsiStringToUnicodeString:
        c->eax = string_convert(x, a[0], a[1], a[2], 0, 1, 0);
        return 1;
    case XK_RtlUnicodeStringToAnsiString:
        c->eax = string_convert(x, a[0], a[1], a[2], 1, 0, 0);
        return 1;
    case XK_RtlUpcaseUnicodeString:
    case XK_RtlDowncaseUnicodeString:
        c->eax = string_convert(x, a[0], a[1], a[2], 1, 1, c->number == XK_RtlUpcaseUnicodeString ? 1u : 2u);
        return 1;
    case XK_RtlFreeAnsiString:
    case XK_RtlFreeUnicodeString:
        if (string_read(x, a[0], &s)) {
            k_pool_free(x, s.buffer);
            string_write(x, a[0], 0, 0, 0);
        }
        return 1;
    case XK_RtlCopyString:
    case XK_RtlCopyUnicodeString:
    case XK_RtlUpperString: {
        u32 wide = c->number == XK_RtlCopyUnicodeString;
        if (!string_read(x, a[0], &d)) return 1;
        if (!a[1] || !string_read(x, a[1], &s)) {
            string_write(x, a[0], 0, d.maximum, d.buffer);
            return 1;
        }
        u32 n = s.length < d.maximum ? s.length : d.maximum;
        if (wide) n &= ~1u;
        if (c->number == XK_RtlUpperString) convert_chars(x, d.buffer, 0, s.buffer, 0, n, 1);
        else guest_move(x, d.buffer, s.buffer, n);
        if (wide && n + 2u <= d.maximum) mem_fill(x, d.buffer + n, 0, 2u);
        string_write(x, a[0], n, d.maximum, d.buffer);
        return 1;
    }
    case XK_RtlEqualString:
    case XK_RtlEqualUnicodeString: {
        u32 wide = c->number == XK_RtlEqualUnicodeString;
        c->eax = 0;
        if (string_read(x, a[0], &s) && string_read(x, a[1], &d) && s.length == d.length)
            c->eax = string_compare(x, a[0], a[1], wide, a[2] & 0xFFu) == 0;
        return 1;
    }
    case XK_RtlCompareString:
    case XK_RtlCompareUnicodeString:
        c->eax = (u32)string_compare(x, a[0], a[1], c->number == XK_RtlCompareUnicodeString, a[2] & 0xFFu);
        return 1;
    case XK_RtlAppendStringToString:
    case XK_RtlAppendUnicodeStringToString:
        if (!string_read(x, a[1], &s)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        c->eax = string_append(x, a[0], s.buffer, s.length, c->number == XK_RtlAppendUnicodeStringToString);
        return 1;
    case XK_RtlAppendUnicodeToString:
        c->eax = a[1] ? string_append(x, a[0], a[1], 2u * guest_strlen(x, a[1], 1, 0x7FFEu), 1) : XBOX_STATUS_SUCCESS;
        return 1;
    case XK_RtlCreateUnicodeString: {
        u32 n = 2u * guest_strlen(x, a[1], 1, 0x7FFEu), va = k_pool_alloc(x, n + 2u);
        c->eax = 0;
        if (!va) return 1;
        if (!guest_move(x, va, a[1], n)) {
            k_pool_free(x, va);
            return 1;
        }
        mem_fill(x, va + n, 0, 2u);
        c->eax = string_write(x, a[0], n, n + 2u, va);
        return 1;
    }
    case XK_RtlCompareMemory: {
        u8 p[64], q[64];
        u32 n = 0;
        while (n < a[2]) {
            u32 k = a[2] - n > 64u ? 64u : a[2] - n, i = 0;
            if (!mem_get(x, a[0] + n, p, k) || !mem_get(x, a[1] + n, q, k)) break;
            while (i < k && p[i] == q[i]) ++i;
            n += i;
            if (i < k) break;
        }
        c->eax = n;
        return 1;
    }
    case XK_RtlCompareMemoryUlong: {
        u32 n = 0, v;
        while (n + 4u <= a[1] && xbox_peek(x, a[0] + n, 4u, &v) && v == a[2]) n += 4u;
        c->eax = n;
        return 1;
    }
    case XK_RtlZeroMemory:
        mem_fill(x, a[0], 0, a[1]);
        return 1;
    case XK_RtlFillMemory:
        mem_fill(x, a[0], a[2] & 0xFFu, a[1]);
        return 1;
    case XK_RtlFillMemoryUlong: {
        u8 b[256];
        for (u32 i = 0; i < 64u; ++i) put32(b + 4u * i, a[2]);
        for (u32 done = 0, n = a[1] & ~3u; done < n;) {
            u32 k = n - done > 256u ? 256u : n - done;
            if (!mem_put(x, a[0] + done, b, k)) break;
            done += k;
        }
        return 1;
    }
    case XK_RtlMoveMemory:
        guest_move(x, a[0], a[1], a[2]);
        return 1;
    case XK_RtlNtStatusToDosError:
        c->eax = dos_error(a[0]);
        return 1;
    case XK_RtlCharToInteger:
        c->eax = text_to_integer(x, a[0], 0, 0xFFFFu, a[1], a[2]);
        return 1;
    case XK_RtlUnicodeStringToInteger:
        if (!string_read(x, a[0], &s)) c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        else c->eax = text_to_integer(x, s.buffer, 1, s.length / 2u, a[1], a[2]);
        return 1;
    case XK_RtlIntegerToChar:
    case XK_RtlIntegerToUnicodeString: {
        char t[34];
        u32 base = a[1] ? a[1] : 10u;
        if (base != 2u && base != 8u && base != 10u && base != 16u) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
            return 1;
        }
        u32 n = integer_text(a[0], base, t);
        if (c->number == XK_RtlIntegerToChar) {
            if ((s32)a[2] < (s32)n) {
                c->eax = XBOX_STATUS_BUFFER_OVERFLOW;
                return 1;
            }
            t[n] = 0;
            c->eax = mem_put(x, a[3], t, n < a[2] ? n + 1u : n) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        if (!string_read(x, a[2], &d)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        if (d.maximum < 2u * n) {
            c->eax = XBOX_STATUS_BUFFER_OVERFLOW;
            return 1;
        }
        u8 w[68];
        for (u32 i = 0; i < n; ++i) put16(w + 2u * i, (u16)(u8)t[i]);
        put16(w + 2u * n, 0);
        mem_put(x, d.buffer, w, 2u * n + (2u * n + 2u <= d.maximum ? 2u : 0u));
        string_write(x, a[2], 2u * n, d.maximum, d.buffer);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_RtlLowerChar:
        c->eax = (u8)lower((char)a[0]);
        return 1;
    case XK_RtlUpperChar:
        c->eax = (u8)upper((char)a[0]);
        return 1;
    case XK_RtlUpcaseUnicodeChar:
        c->eax = wupper(a[0] & 0xFFFFu);
        return 1;
    case XK_RtlDowncaseUnicodeChar:
        c->eax = wlower(a[0] & 0xFFFFu);
        return 1;
    case XK_RtlMultiByteToUnicodeN: {
        u32 n = a[4] < a[1] / 2u ? a[4] : a[1] / 2u;
        c->eax = convert_chars(x, a[0], 1, a[3], 0, n, 0) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        if (a[2]) xbox_poke(x, a[2], 4u, 2u * n);
        return 1;
    }
    case XK_RtlMultiByteToUnicodeSize:
        c->eax = xbox_poke(x, a[0], 4u, 2u * a[2]) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        return 1;
    case XK_RtlUnicodeToMultiByteN:
    case XK_RtlUpcaseUnicodeToMultiByteN: {
        u32 n = a[4] / 2u < a[1] ? a[4] / 2u : a[1];
        u32 fold = c->number == XK_RtlUpcaseUnicodeToMultiByteN ? 1u : 0u;
        c->eax = convert_chars(x, a[0], 0, a[3], 1, n, fold) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        if (a[2]) xbox_poke(x, a[2], 4u, n);
        return 1;
    }
    case XK_RtlUnicodeToMultiByteSize:
        c->eax = xbox_poke(x, a[0], 4u, a[2] / 2u) ? XBOX_STATUS_SUCCESS : XBOX_STATUS_ACCESS_VIOLATION;
        return 1;
    case XK_RtlMapGenericMask: {
        u32 m, map[4], ok = 1;
        m = peek32(x, a[0], &ok);
        for (u32 i = 0; i < 4u; ++i) map[i] = peek32(x, a[1] + 4u * i, &ok);
        if (!ok) return 1;
        if (m & 0x80000000u) m |= map[0];
        if (m & 0x40000000u) m |= map[1];
        if (m & 0x20000000u) m |= map[2];
        if (m & 0x10000000u) m |= map[3];
        xbox_poke(x, a[0], 4u, m & 0x0FFFFFFFu);
        return 1;
    }
    case XK_RtlUlongByteSwap:
        c->eax = (a[0] >> 24) | ((a[0] >> 8) & 0xFF00u) | ((a[0] << 8) & 0xFF0000u) | (a[0] << 24);
        return 1;
    case XK_RtlUshortByteSwap:
        c->eax = ((a[0] & 0xFFu) << 8) | ((a[0] >> 8) & 0xFFu);
        return 1;
    case XK_RtlExtendedIntegerMultiply: {
        u64 v = ((u64)a[0] | ((u64)a[1] << 32)) * (u64)(s64)(s32)a[2];
        c->eax = (u32)v;
        c->edx = (u32)(v >> 32);
        return 1;
    }
    case XK_RtlExtendedLargeIntegerDivide: {
        u32 r = 0;
        u64 q = a[2] ? xbox_udiv64((u64)a[0] | ((u64)a[1] << 32), a[2], &r) : 0u;
        if (a[3]) xbox_poke(x, a[3], 4u, r);
        c->eax = (u32)q;
        c->edx = (u32)(q >> 32);
        return 1;
    }
    case XK_RtlExtendedMagicDivide: {
        s64 v = (s64)((u64)a[0] | ((u64)a[1] << 32));
        u64 m = v < 0 ? (u64)0 - (u64)v : (u64)v;
        u64 q = mul_high(m, (u64)a[2] | ((u64)a[3] << 32)) >> (a[4] & 63u);
        if (v < 0) q = (u64)0 - q;
        c->eax = (u32)q;
        c->edx = (u32)(q >> 32);
        return 1;
    }
    case XK_RtlCaptureContext: {
        /* The Xbox's CONTEXT (0x238 bytes) as published, not confirmed by a document this project may read: to be
         * confirmed with a real game. ContextFlags, FloatSave (FXSAVE's 512 bytes, then Cr0NpxState), Edi, Esi, Ebx,
         * Edx, Ecx, Eax, Ebp, Eip, SegCs, EFlags, Esp, SegSs: the caller's registers after its call returned. */
        u8 b[0x238];
        static const u8 order[8] = {X86_EDI, X86_ESI, X86_EBX, X86_EDX, X86_ECX, X86_EAX, X86_EBP, X86_ESP};
        zero_bytes(b, sizeof(b));
        put32(b, 0x00010003u);          /* CONTEXT_CONTROL | CONTEXT_INTEGER */
        x86_fx_save(&x->cpu, b + 4);
        for (u32 i = 0; i < 7u; ++i) put32(b + 0x208u + 4u * i, x->cpu.r[order[i]]);
        put32(b + 0x224u, x->cpu.eip);
        put32(b + 0x228u, x->cpu.sreg[X86_CS]);
        put32(b + 0x22Cu, x->cpu.eflags);
        put32(b + 0x230u, x->cpu.r[order[7]]);
        put32(b + 0x234u, x->cpu.sreg[X86_SS]);
        mem_put(x, a[0], b, sizeof(b));
        c->eax = x->cpu.r[X86_EAX];
        return 1;
    }
    case XK_RtlGetCallersAddress: {
        u32 ebp = x->cpu.r[X86_EBP], caller = 0, callers_caller = 0, frame = 0;
        xbox_peek(x, ebp + 4u, 4u, &caller);
        if (xbox_peek(x, ebp, 4u, &frame)) xbox_peek(x, frame + 4u, 4u, &callers_caller);
        if (a[0]) xbox_poke(x, a[0], 4u, caller);
        if (a[1]) xbox_poke(x, a[1], 4u, callers_caller);
        return 1;
    }
    default:
        return 0;
    }
}

static u32 misc_exports(struct xbox *x, struct kcall *c) {
    const u32 *a = c->a;
    switch (c->number) {
    /* ---- video */
    case XK_AvSetDisplayMode:
        x->video.mode = a[2];
        x->video.format = a[3];
        x->video.pitch = a[4];
        x->video.frame = a[5];
        x->video.set += 1u;
        x->video.crtc_start = a[5];
        c->eax = 0;
        return 1;
    case XK_AvGetSavedDataAddress:
        c->eax = x->k.own[KO_AV_SAVED];
        return 1;
    case XK_AvSetSavedDataAddress:
        x->k.own[KO_AV_SAVED] = a[0];
        return 1;
    case XK_AvSendTVEncoderOption:
        if (a[3]) xbox_poke(x, a[3], 4u, 0);   /* no public document this project may read gives an answer */
        return 1;
    /* ---- the end */
    case XK_HalReturnToFirmware:
        k_end(x, XBOX_END_RETURN, a[0], x->cpu.eip, 0);
        c->stop = XBOX_STOP_KERNEL;
        return 1;
    case XK_HalInitiateShutdown:
        k_end(x, XBOX_END_RETURN, XBOX_HAL_HALT, x->cpu.eip, 0);
        c->stop = XBOX_STOP_KERNEL;
        return 1;
    case XK_HalIsResetOrShutdownPending:
        c->eax = 0;
        return 1;
    case XK_KeBugCheck:
    case XK_KeBugCheckEx: {
        u8 b[20];
        zero_bytes(b, sizeof(b));
        u32 words = c->number == XK_KeBugCheckEx ? 5u : 1u;
        for (u32 i = 0; i < words; ++i) put32(b + 4u * i, a[i]);
        mem_put(x, KV_BUG_CHECK_DATA, b, 20u);
        k_end(x, XBOX_END_BUGCHECK, a[0], x->cpu.eip, words == 5u ? a[1] : 0u);
        c->stop = XBOX_STOP_KERNEL;
        return 1;
    }
    case XK_RtlRaiseException:
    case XK_ExRaiseException: {
        u32 code = XBOX_STATUS_ACCESS_VIOLATION;
        xbox_peek(x, a[0], 4u, &code);
        k_end(x, XBOX_END_BUGCHECK, code, x->cpu.eip, a[0]);
        c->stop = XBOX_STOP_KERNEL;
        return 1;
    }
    case XK_RtlRaiseStatus:
    case XK_ExRaiseStatus:
        k_end(x, XBOX_END_BUGCHECK, a[0], x->cpu.eip, 0);
        c->stop = XBOX_STOP_KERNEL;
        return 1;
    /* ---- the SMC, the PCI space, the interrupts (kept, never called in this step) */
    case XK_HalReadSMCTrayState:
        /* The tray closed with a disc in: 0x60 (no public page this project may read gives the values). */
        if (a[0]) xbox_poke(x, a[0], 4u, 0x60u);
        if (a[1]) xbox_poke(x, a[1], 4u, 1u);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    case XK_HalReadSMBusValue: {
        u32 v = 0;
        if ((a[0] & 0xFEu) == 0x20u) {         /* the SMC (the PIC), xboxdevwiki's PIC page */
            switch (a[1] & 0xFFu) {
            case 0x01u:                         /* the version string, a character each read: "P01" */
                v = (u32)(u8)"P01"[x->k.own[KO_SMC_VERSION] % 3u];
                x->k.own[KO_SMC_VERSION]++;
                break;
            case 0x03u: v = 0x60u; break;       /* the tray: closed, a disc in */
            case 0x04u: v = 0x06u; break;       /* the A/V pack: standard */
            default: v = 0; break;
            }
        }
        if (a[3]) xbox_poke(x, a[3], 4u, v);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_HalWriteSMBusValue:
        if ((a[0] & 0xFEu) == 0x20u && (a[1] & 0xFFu) == 0x01u) x->k.own[KO_SMC_VERSION] = 0;
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    case XK_HalReadWritePCISpace:
        if (!(a[5] & 0xFFu)) mem_fill(x, a[3], 0xFFu, a[4] > 256u ? 256u : a[4]);
        return 1;
    case XK_HalGetInterruptVector:
        if (a[1]) xbox_poke(x, a[1], 1u, a[0] < 26u ? 26u - a[0] : 0u);
        c->eax = 0x30u + a[0];
        return 1;
    case XK_HalEnableSystemInterrupt:
    case XK_HalDisableSystemInterrupt:
    case XK_KeInitializeInterrupt:
    case XK_HalRegisterShutdownNotification:
        if (c->number == XK_HalRegisterShutdownNotification) x->k.own[KO_SHUTDOWN_NOTIFY] = a[0];
        c->eax = 0;
        return 1;
    case XK_KeConnectInterrupt:
    case XK_KeDisconnectInterrupt:
        c->eax = 1;
        return 1;
    /* ---- the debugger's */
    case XK_DbgPrint: {
        char t[512];
        struct k_text o;
        text_on_host(&o, t, 512u);                                  /* 512 characters a call at most */
        k_format(x, a[0], c->esp + 8u, &o);
        k_debug_text(x, t, o.n > 512u ? 512u : o.n);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_RtlSprintf:
        c->eax = sprintf_to(x, a[0], 0, 0, a[1], c->esp + 12u);
        return 1;
    case XK_RtlSnprintf:
        c->eax = sprintf_to(x, a[0], 1, a[1], a[2], c->esp + 16u);
        return 1;
    case XK_RtlVsprintf:
        c->eax = sprintf_to(x, a[0], 0, 0, a[1], a[2]);
        return 1;
    case XK_RtlVsnprintf:
        c->eax = sprintf_to(x, a[0], 1, a[1], a[2], a[3]);
        return 1;
    case XK_RtlAssert:
    case XK_RtlRip: {
        char t[512];
        struct k_text o;
        const char *head = c->number == XK_RtlAssert ? "ASSERT: " : "RIP: ";
        text_on_host(&o, t, 512u);
        for (u32 i = 0; head[i]; ++i) out_c(&o, head[i]);
        out_string(&o, x, a[0], 0, 0, 0, 0, 200, 0);
        out_c(&o, ' ');
        out_string(&o, x, a[1], 0, 0, 0, 0, 200, 0);
        if (c->number == XK_RtlAssert) {
            out_c(&o, ':');
            out_number(&o, a[2], 0, 10u, 0, 0, -1, 0, 0);
        }
        if (c->number == XK_RtlRip || a[3]) {
            out_c(&o, ' ');
            out_string(&o, x, c->number == XK_RtlRip ? a[2] : a[3], 0, 0, 0, 0, 200, 0);
        }
        out_c(&o, '\n');
        k_debug_text(x, t, o.n > 512u ? 512u : o.n);
        return 1;
    }
    case XK_DbgBreakPoint:
    case XK_DbgBreakPointWithStatus:
        x->k.own[KO_BREAKS]++;
        return 1;
    /* ---- the settings, the sections */
    case XK_ExQueryNonVolatileSetting:
        c->eax = setting_query(x, a);
        return 1;
    case XK_ExSaveNonVolatileSetting:
        c->eax = setting_save(x, a);
        return 1;
    case XK_XeLoadSection:
        c->eax = section_change(x, a[0], 1);
        return 1;
    case XK_XeUnloadSection:
        c->eax = section_change(x, a[0], -1);
        return 1;
    /* ---- crypto */
    case XK_XcSHAInit: {
        struct k_sha s;
        sha_init(&s);
        for (u32 i = 0; i < 64u; ++i) s.block[i] = 0;
        sha_store(x, a[0], &s);
        return 1;
    }
    case XK_XcSHAUpdate: {
        struct k_sha s;
        if (sha_load(x, a[0], &s)) {
            sha_guest(x, &s, a[1], a[2]);
            sha_store(x, a[0], &s);
        }
        return 1;
    }
    case XK_XcSHAFinal: {
        struct k_sha s;
        u8 digest[20];
        if (sha_load(x, a[0], &s)) {
            sha_final(&s, digest);
            mem_put(x, a[1], digest, 20u);
        }
        return 1;
    }
    case XK_XcHMAC:
        hmac(x, a);
        return 1;
    case XK_XcRC4Key:
        rc4_key(x, a[0], a[1], a[2]);
        return 1;
    case XK_XcRC4Crypt:
        rc4_crypt(x, a[0], a[1], a[2]);
        return 1;
    default:
        return 0;
    }
}

/* ================================================================ the dispatch */

/* 1: the export returns an NTSTATUS (from the prototypes published for the Xbox's kernel and NT's): one not written
 * yet then gives STATUS_NOT_IMPLEMENTED, not 0 (STATUS_SUCCESS), so that the game does not take its outputs (a handle,
 * an IO_STATUS_BLOCK, a buffer, never written) for real ones. The others (VOID, BOOLEAN, a pointer, a count) give 0. */
static u32 returns_status(u32 ordinal) {
    static const u16 ranges[][2] = {{9, 9}, {24, 25}, {29, 29}, {37, 37}, {45, 45}, {50, 50}, {63, 63}, {65, 67},
                                    {69, 69}, {74, 76}, {79, 79}, {84, 86}, {90, 91}, {99, 99}, {139, 139},
                                    {142, 142}, {158, 159}, {181, 181}, {184, 231}, {233, 239}, {241, 241},
                                    {243, 244}, {246, 248}, {253, 257}, {260, 263}, {267, 267}, {276, 276},
                                    {292, 293}, {299, 300}, {308, 311}, {314, 315}, {327, 328}};
    for (u32 i = 0; i < sizeof(ranges) / sizeof(ranges[0]); ++i)
        if (ordinal >= ranges[i][0] && ordinal <= ranges[i][1]) return 1;
    return 0;
}

static void missing(struct xbox *x, u32 ordinal) {
    u32 w = KO_MISSING_SEEN + (ordinal >> 5), bit = 1u << (ordinal & 31u);
    if (ordinal > XBOX_EXPORTS_LAST || (x->k.own[w] & bit)) return;
    x->k.own[w] |= bit;
    if (x->k.missing_count < XBOX_MISSING) x->k.missing[x->k.missing_count] = ordinal;
    x->k.missing_count++;
}

u32 kernel_call(struct xbox *x, u32 number) {
    struct kcall c;
    if (number < XBOX_TRAPS) x->k.calls[number] += 1u;
    x->k.calls_total += 1u;
    if (number == XBOX_TRAP_THREAD_END || number == XBOX_TRAP_DPC_DONE) return kt_trap(x, number);
    if (number == 0 || number > XBOX_EXPORTS_LAST || k_rows[number].kind == XBOX_KIND_U ||
        k_rows[number].kind == XBOX_KIND_D || k_rows[number].kind == 0) {
        k_end(x, XBOX_END_MISSING, number, x->cpu.eip, 0);
        return XBOX_STOP_KERNEL;
    }
    zero_bytes(&c, (u32)sizeof(c));
    c.number = number;
    u32 kind = k_rows[number].kind, words = k_rows[number].words;
    u32 fast = kind == XBOX_KIND_F || kind == XBOX_KIND_G;
    u32 stack_words = fast ? (words > 2u ? words - 2u : 0u) : words;
    u32 esp = x->cpu.r[X86_ESP];
    u8 b[4u * 12u];
    if (stack_words > 11u || !mem_get(x, esp, b, 4u + 4u * stack_words)) {
        k_end(x, XBOX_END_FAULT, X86_PF_FAULT, x->cpu.eip, esp);
        return XBOX_STOP_KERNEL;
    }
    u32 n = 0;
    if (fast) {
        if (words >= 1u) c.a[n++] = x->cpu.r[X86_ECX];
        if (words >= 2u) c.a[n++] = x->cpu.r[X86_EDX];
    }
    for (u32 i = 0; i < stack_words; ++i) c.a[n++] = le32(b + 4u + 4u * i);
    c.esp = esp;
    /* Popped first: a thread that waits resumes at the return address, its result in EAX when it is woken. */
    x->cpu.eip = le32(b);
    x->cpu.r[X86_ESP] = esp + 4u + (kind == XBOX_KIND_C ? 0u : 4u * stack_words);
    if (!memory_exports(x, &c) && !object_exports(x, &c) && !file_exports(x, &c) && !rtl_exports(x, &c) &&
        !misc_exports(x, &c) && !kt_export(x, &c)) {
        missing(x, number);
        c.eax = returns_status(number) ? XBOX_STATUS_NOT_IMPLEMENTED : 0u;   /* nothing written */
    }
    x->cpu.r[X86_EAX] = c.eax;
    if (kind == XBOX_KIND_Q || kind == XBOX_KIND_G) x->cpu.r[X86_EDX] = c.edx;
    return c.stop;
}
