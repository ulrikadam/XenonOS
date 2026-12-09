#include "dns.h"

/* The only names the kernel may ask for (M103, the user's choice of
 * 2026-12-04): the CD titles' service of step M105. Nothing else is ever
 * asked, whoever wants it. */
static const char *const allowed[] = {"gnudb.gnudb.org", "pool.ntp.org"};      /* V1.29.0: the time. */
#define NAME_ROOM 256u                      /* A name read back, with its dots: 255 at most. */
#define RECORDS_READ 32u
#define ALIASES_MOST 8u

static u32 be16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static u32 be32(const u8 *p) { return (be16(p) << 16) | be16(p + 2); }

static u32 same_text(const char *a, const char *b) {
    u32 i = 0;
    for (; a[i] && b[i] && i < NAME_ROOM; ++i)
        if (a[i] != b[i]) return 0;
    return a[i] == b[i];
}

u32 xo_dns_allowed(const char *name) {
    if (!name) return 0;
    for (u32 i = 0; i < sizeof(allowed) / sizeof(allowed[0]); ++i)
        if (same_text(name, allowed[i])) return 1;
    return 0;
}

u32 xo_dns_name_valid(const char *name) {
    if (!name) return 0;
    u32 length = 0, label = 0, labels = 0, digits_only = 1;
    for (;; ++length) {
        char c = name[length];
        if (length > 253u) return 0;
        if (c == '.' || !c) {
            if (!label || label > 63u || name[length - 1u] == '-') return 0;
            ++labels;
            if (!c) break;
            label = 0;
            digits_only = 1;
            continue;
        }
        u32 letter = c >= 'a' && c <= 'z', digit = c >= '0' && c <= '9';
        if (!letter && !digit && c != '-') return 0;
        if (c == '-' && !label) return 0;
        if (!digit) digits_only = 0;
        ++label;
    }
    return labels >= 2u && !digits_only;
}

static u32 question(u8 *out, u32 capacity, u32 id, const char *name, u32 most) {
    u32 length = 0;
    while (name[length] && length < 254u) ++length;
    u32 total = 12u + length + 2u + 4u;
    if (capacity < total || total > most) return 0;
    for (u32 i = 0; i < 12u; ++i) out[i] = 0;
    out[0] = (u8)(id >> 8);
    out[1] = (u8)id;
    out[2] = 0x01;                          /* A standard question; the server may ask further. */
    out[5] = 1;                             /* One question. */
    u32 at = 12, start = 0;
    for (u32 i = 0; i <= length; ++i) {
        if (i < length && name[i] != '.') continue;
        u32 label = i - start;
        if (!label || label > 63u) return 0;
        out[at++] = (u8)label;
        for (u32 k = start; k < i; ++k) out[at++] = (u8)name[k];
        start = i + 1u;
    }
    out[at++] = 0;
    out[at++] = 0;
    out[at++] = 1;                          /* Type A: an IPv4 address. */
    out[at++] = 0;
    out[at++] = 1;                          /* Class IN. */
    return at;
}

u32 xo_dns_query(u8 *out, u32 capacity, u32 id, const char *name) {
    if (!out || !xo_dns_allowed(name)) return 0;
    return question(out, capacity, id, name, XO_DNS_QUERY_MAX);
}

u32 xo_dns_query_name(u8 *out, u32 capacity, u32 id, const char *name) {
    if (!out || !xo_dns_name_valid(name)) return 0;
    return question(out, capacity, id, name, XO_DNS_NAME_QUERY_MAX);
}

/* The name at `at`, its pointers followed (16 at most), in lower case with
 * dots into `out` (NAME_ROOM bytes). Returns 1, with *after just past it
 * where it began. */
static u32 read_name(const u8 *m, u32 length, u32 at, char *out, u32 *after) {
    u32 n = 0, jumps = 0, moved = 0;
    for (;;) {
        if (at >= length) return 0;
        u32 label = m[at];
        if ((label & 0xc0u) == 0xc0u) {     /* A pointer to a name written earlier. */
            if (at + 1u >= length || ++jumps > 16u) return 0;
            if (!moved) *after = at + 2u;
            moved = 1;
            at = ((label & 0x3fu) << 8) | m[at + 1];
            continue;
        }
        if (label & 0xc0u) return 0;        /* No other kind is in use. */
        if (!label) {
            if (!moved) *after = at + 1u;
            if (n) --n;                     /* The last dot. */
            out[n] = 0;
            return 1;
        }
        if (at + 1u + label > length || n + label + 1u > NAME_ROOM - 1u) return 0;
        for (u32 i = 0; i < label; ++i) {
            u8 c = m[at + 1u + i];
            if (!c || c == '.') return 0;   /* Would read as another name. */
            if (c >= 'A' && c <= 'Z') c = (u8)(c + 32u);
            out[n++] = (char)c;
        }
        out[n++] = '.';
        at += 1u + label;
    }
}

u32 xo_dns_public(u32 a) {
    u32 top = a >> 24;
    if (!top || top == 10u || top == 127u || top >= 224u) return 0;
    if ((a & 0xffc00000u) == 0x64400000u) return 0;     /* 100.64/10, shared by providers. */
    if ((a & 0xffff0000u) == 0xa9fe0000u) return 0;     /* 169.254/16, link-local. */
    if ((a & 0xfff00000u) == 0xac100000u) return 0;     /* 172.16/12. */
    if ((a & 0xffffff00u) == 0xc0000000u) return 0;     /* 192.0.0/24. */
    if ((a & 0xffffff00u) == 0xc0000200u) return 0;     /* 192.0.2/24, documentation. */
    if ((a & 0xffff0000u) == 0xc0a80000u) return 0;     /* 192.168/16. */
    if ((a & 0xfffe0000u) == 0xc6120000u) return 0;     /* 198.18/15, benchmarks. */
    if ((a & 0xffffff00u) == 0xc6336400u) return 0;     /* 198.51.100/24, documentation. */
    if ((a & 0xffffff00u) == 0xcb007100u) return 0;     /* 203.0.113/24, documentation. */
    return 1;
}

u32 xo_dns_answer(const u8 *m, u32 length, u32 id, const char *name, u32 *address) {
    char owner[NAME_ROOM], wanted[NAME_ROOM];
    u32 after = 0;
    if (address) *address = 0;
    if (!m || !name || !address || length < 12u || length > 4096u) return XO_DNS_IGNORED;
    /* Our number, an answer, to a standard question, with our question in it. */
    if (be16(m) != (id & 0xffffu) || !(m[2] & 0x80u) || (m[2] & 0x78u) || be16(m + 4) != 1u)
        return XO_DNS_IGNORED;
    if (!read_name(m, length, 12, owner, &after) || !same_text(owner, name)) return XO_DNS_IGNORED;
    u32 at = after;
    if (at + 4u > length || be16(m + at) != 1u || be16(m + at + 2) != 1u) return XO_DNS_IGNORED;
    at += 4u;
    if (m[2] & 0x02u) return XO_DNS_FAILED;             /* Cut short: never used. */
    u32 code = m[3] & 15u;
    if (code == 3u) return XO_DNS_NO_SUCH_NAME;
    if (code) return XO_DNS_FAILED;
    u32 n = 0;
    for (; name[n] && n < NAME_ROOM - 1u; ++n) wanted[n] = name[n];
    wanted[n] = 0;
    /* The records answering it: aliases followed in order, then an address. */
    u32 records = be16(m + 6), aliases = 0;
    if (records > RECORDS_READ) records = RECORDS_READ;
    for (u32 r = 0; r < records; ++r) {
        if (!read_name(m, length, at, owner, &after)) return XO_DNS_IGNORED;
        at = after;
        if (at + 10u > length) return XO_DNS_IGNORED;
        u32 type = be16(m + at), kind = be16(m + at + 2), size = be16(m + at + 8);
        at += 10u;
        if (size > length - at) return XO_DNS_IGNORED;
        if (kind == 1u && same_text(owner, wanted)) {
            if (type == 5u) {                           /* An alias: the name to look for now. */
                u32 unused = 0;
                if (++aliases > ALIASES_MOST || !read_name(m, length, at, wanted, &unused)) return XO_DNS_IGNORED;
            } else if (type == 1u && size == 4u && xo_dns_public(be32(m + at))) {
                *address = be32(m + at);
                return XO_DNS_FOUND;
            }
        }
        at += size;
    }
    return XO_DNS_NO_ADDRESS;
}
