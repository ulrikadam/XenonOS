/* XBOX.XOA (GPL-2.0): the XBE loader: an Xbox program's headers read and checked, its image mapped at its base, its
 * sections read in, its kernel imports resolved, as the real kernel starts a title.
 *
 * The XBE's layout is xbox.h's (from xboxdevwiki's public description). Everything in the file is untrusted: the
 * image header is read into a local copy and checked (its base, sizes and the addresses into its headers), the keys
 * that hide the entry point and the kernel thunk table must give addresses inside the image, every section must lie
 * inside the image and its bytes inside the file, the thunk table ends within XBOX_TRAPS entries inside the image.
 * After the headers are copied to the base, the rest is read from that guest copy with mem_get, so that nothing is
 * ever read or written outside the machine. The certificate's keys are never read. */
#include "xbox.h"
#include "mem_interne.h"

#define HEADER_READ 0x184u                      /* the image header as read (older ones are 0x178 bytes) */
#define HEADER_LEAST 0x178u
#define IMAGE_MOST (256u << 20)
#define SECTION_HEADER 0x38u
#define SECTION_READ 0x24u                      /* a section header up to its tail page's counter (not its digest) */
#define CERTIFICATE_READ 0xB0u                  /* the certificate up to its version: never its keys */
#define TLS_BYTES 0x18u
#define LIBRARY_BYTES 0x10u

static const u32 entry_key[3] = {XBOX_XBE_ENTRY_RETAIL, XBOX_XBE_ENTRY_DEBUG, XBOX_XBE_ENTRY_BETA};
static const u32 thunk_key[3] = {XBOX_XBE_THUNK_RETAIL, XBOX_XBE_THUNK_DEBUG, XBOX_XBE_THUNK_BETA};
/* The image header's other addresses into the headers, checked when not 0: the debug path, its file name, its
 * UTF-16 file name, the kernel's and XAPI's library versions, the logo. */
static const u16 header_address[6] = {0x14Cu, 0x150u, 0x154u, 0x168u, 0x16Cu, 0x170u};

static u32 refuse(struct xbox *x, u32 why) {
    x->xbe.error = why;
    return why;
}

/* 1 when [a, a + n) lies inside the headers (their guest copy at base), or inside the image. */
static u32 in_headers(const struct xbox_xbe *b, u32 a, u32 n) {
    return a >= b->base && n <= b->header_bytes && a - b->base <= b->header_bytes - n;
}

static u32 in_image(const struct xbox_xbe *b, u32 a, u32 n) {
    return a >= b->base && n <= b->image_bytes && a - b->base <= b->image_bytes - n;
}

static u32 peek32(struct xbox *x, u32 va) {
    u32 v;
    xbox_peek(x, va, 4u, &v);
    return v;
}

/* A shared page's u16 reference count (inside the headers) + 1. */
static void count_up(struct xbox *x, u32 a) {
    u32 v;
    if (!in_headers(&x->xbe, a, 2u) || !xbox_peek(x, a, 2u, &v)) return;
    xbox_poke(x, a, 2u, (v + 1u) & 0xFFFFu);
}

/* 1 when section i shares a byte with another section. */
static u32 overlaps_another(const struct xbox_xbe *b, u32 i) {
    const struct xbox_xbe_section *s = &b->section[i];
    if (s->vsize == 0u) return 0;
    for (u32 j = 0; j < b->sections && j < XBOX_XBE_SECTIONS; ++j) {
        const struct xbox_xbe_section *t = &b->section[j];
        if (j == i || t->vsize == 0u) continue;
        if (s->va < t->va + t->vsize && t->va < s->va + s->vsize) return 1;
    }
    return 0;
}

/* Section i's bytes from the file, then zeros up to its virtual size: 1 when every byte was put. */
static u32 section_bytes(struct xbox *x, u32 i) {
    struct xbox_xbe_section *s = &x->xbe.section[i];
    u32 n = s->rsize < s->vsize ? s->rsize : s->vsize;
    s->loaded = 0;
    if (n && xiso_read_guest(x, &x->xbe.file, s->raw, s->va, n) != n) return 0;
    if (s->vsize > n && !mem_fill(x, s->va + n, 0u, s->vsize - n)) return 0;
    s->loaded = 1;
    return 1;
}

u32 xbe_load(struct xbox *x, const struct xbox_dirent *file) {
    struct xbox_xbe *b = &x->xbe;
    const struct xbox_dirent f = *file;         /* (file may be x->xbe.file itself) */
    u8 h[HEADER_READ];
    u32 n, base, header_bytes, image_bytes, sections, cert, sh, count, address;
    {
        u8 *z = (u8 *)b;
        for (u32 i = 0; i < (u32)sizeof(*b); ++i) z[i] = 0;
    }
    b->file = f;

    /* (1) The image header. */
    for (u32 i = 0; i < HEADER_READ; ++i) h[i] = 0;
    n = f.bytes < HEADER_READ ? f.bytes : HEADER_READ;
    if (xiso_read(x, &f, 0u, h, n) != n) return refuse(x, XBOX_XBE_READ);
    if (n < 4u || le32(h) != XBOX_XBE_MAGIC) return refuse(x, XBOX_XBE_MAGIC_BAD);
    base = le32(h + 0x104);
    header_bytes = le32(h + 0x108);
    image_bytes = le32(h + 0x10C);
    sections = le32(h + 0x11C);
    if (f.bytes < HEADER_LEAST || base < XBOX_USER_LOWEST || (base & 0xFFFFu) || base > XBOX_USER_HIGHEST ||
        image_bytes > IMAGE_MOST || image_bytes > XBOX_USER_HIGHEST + 1u - base || header_bytes < HEADER_LEAST ||
        header_bytes > image_bytes || header_bytes > f.bytes)
        return refuse(x, XBOX_XBE_HEADER);
    b->base = base;
    b->header_bytes = header_bytes;
    b->image_bytes = image_bytes;
    if (sections > XBOX_XBE_SECTIONS) return refuse(x, XBOX_XBE_TOO_MANY);
    cert = le32(h + 0x118);
    sh = le32(h + 0x120);
    if (!in_headers(b, cert, CERTIFICATE_READ) || (sections && !in_headers(b, sh, sections * SECTION_HEADER)))
        return refuse(x, XBOX_XBE_HEADER);
    for (u32 i = 0; i < 6u; ++i) {
        u32 a = le32(h + header_address[i]);
        if (a && !in_headers(b, a, 1u)) return refuse(x, XBOX_XBE_HEADER);
    }
    if (le32(h + 0x160) && !in_headers(b, le32(h + 0x164), LIBRARY_BYTES)) return refuse(x, XBOX_XBE_HEADER);

    /* (2) The keys: the first that puts both the entry point and the thunk table inside the image. */
    for (u32 k = 0; k < 3u; ++k) {
        u32 entry = le32(h + 0x128) ^ entry_key[k], thunk = le32(h + 0x158) ^ thunk_key[k];
        if (in_image(b, entry, 1u) && in_image(b, thunk, 1u)) {
            b->kind = XBOX_XBE_RETAIL + k;
            b->entry = entry;
            b->thunk = thunk;
            break;
        }
    }
    if (b->kind == XBOX_XBE_NONE) return refuse(x, XBOX_XBE_KEYS);

    /* (3) The image's memory, at exactly its base, then (4) its headers there. */
    {
        u32 at = base, size = image_bytes;
        if (mem_virtual_alloc(x, &at, &size, XBOX_MEM_RESERVE | XBOX_MEM_COMMIT, XBOX_PAGE_EXECUTE_READWRITE) !=
                XBOX_STATUS_SUCCESS || at != base)
            return refuse(x, XBOX_XBE_MEMORY);
        memi_mark_image(x, base);
    }
    if (xiso_read_guest(x, &f, 0u, base, header_bytes) != header_bytes) return refuse(x, XBOX_XBE_READ);
    b->cert = cert;
    b->title_id = peek32(x, cert + 0x008u);
    b->media = peek32(x, cert + 0x09Cu);
    b->region = peek32(x, cert + 0x0A0u);
    b->disc_number = peek32(x, cert + 0x0A8u);
    b->version = peek32(x, cert + 0x0ACu);
    b->sections = sections;
    for (u32 i = 0; i < sections; ++i) {
        struct xbox_xbe_section *t = &b->section[i];
        u8 s[SECTION_READ];
        u32 at = sh + i * SECTION_HEADER, least;
        if (!mem_get(x, at, s, SECTION_READ)) return refuse(x, XBOX_XBE_SECTION);
        t->flags = le32(s);
        t->va = le32(s + 4);
        t->vsize = le32(s + 8);
        t->raw = le32(s + 12);
        t->rsize = le32(s + 16);
        t->header = at;
        least = t->rsize < t->vsize ? t->rsize : t->vsize;
        if (!in_image(b, t->va, t->vsize) || (u64)t->raw + least > f.bytes) return refuse(x, XBOX_XBE_SECTION);
    }

    /* (5) The sections loaded at once: those marked to be, and those that overlap no other. */
    for (u32 i = 0; i < sections; ++i) {
        const struct xbox_xbe_section *t = &b->section[i];
        if (!(t->flags & XBOX_XBE_SECTION_PRELOAD) && overlaps_another(b, i)) continue;
        if (!section_bytes(x, i)) return refuse(x, XBOX_XBE_READ);
        xbox_poke(x, t->header + 0x18u, 4u, 1u);
        count_up(x, peek32(x, t->header + 0x1Cu));
        count_up(x, peek32(x, t->header + 0x20u));
    }

    /* (6) The kernel thunks: 0x80000000 | ordinal each, up to a 0, all inside the image. */
    for (count = 0;; ++count) {
        u32 at = b->thunk + 4u * count, v, ordinal, target;
        if (!in_image(b, at, 4u) || !xbox_peek(x, at, 4u, &v)) return refuse(x, XBOX_XBE_IMPORTS);
        if (v == 0u) break;
        ordinal = v & 0x7FFFFFFFu;
        if (count >= XBOX_TRAPS || !(v & 0x80000000u) || ordinal == 0u || ordinal >= XBOX_TRAPS)
            return refuse(x, XBOX_XBE_IMPORTS);
        target = kernel_export_address(x, ordinal);
        if (target == 0u || !xbox_poke(x, at, 4u, target)) return refuse(x, XBOX_XBE_IMPORTS);
    }
    b->imports = count;

    /* (7) The TLS directory, when inside the image: its fields kept, its index's slot made 0. */
    address = le32(h + 0x12C);
    if (address && in_image(b, address, TLS_BYTES)) {
        u8 t[TLS_BYTES];
        if (mem_get(x, address, t, TLS_BYTES)) {
            b->tls = address;
            b->tls_start = le32(t);
            b->tls_end = le32(t + 4);
            b->tls_index = le32(t + 8);
            b->tls_callbacks = le32(t + 12);
            b->tls_zero = le32(t + 16);
            if (in_image(b, b->tls_index, 4u)) xbox_poke(x, b->tls_index, 4u, 0u);
        }
    }

    /* (8) The libraries' versions (the first XBOX_XBE_LIBRARIES inside the headers). */
    count = le32(h + 0x160);
    address = le32(h + 0x164);
    for (u32 i = 0; i < count && b->libraries < XBOX_XBE_LIBRARIES; ++i) {
        struct xbox_xbe_library *lib = &b->library[b->libraries];
        u8 l[LIBRARY_BYTES];
        u32 at = address + i * LIBRARY_BYTES, flags, j;
        if (!in_headers(b, at, LIBRARY_BYTES) || !mem_get(x, at, l, LIBRARY_BYTES)) break;
        for (j = 0; j < 8u && l[j]; ++j) lib->name[j] = (char)l[j];
        for (; j < 9u; ++j) lib->name[j] = 0;
        lib->major = le16(l + 8);
        lib->minor = le16(l + 10);
        lib->build = le16(l + 12);
        flags = le16(l + 14);
        lib->qfe = (u16)(flags & 0x1FFFu);
        lib->debug = (u8)(flags >> 15);
        b->libraries++;
    }

    /* (9) The rest. */
    b->stack_bytes = le32(h + 0x130);
    b->init_flags = le32(h + 0x124);
    b->file = f;
    b->loaded = 1;
    b->error = XBOX_XBE_OK;
    return XBOX_XBE_OK;
}

u32 xbe_load_section(struct xbox *x, u32 index) {
    if (!x->xbe.loaded || index >= x->xbe.sections || index >= XBOX_XBE_SECTIONS) return 0;
    return section_bytes(x, index);
}
