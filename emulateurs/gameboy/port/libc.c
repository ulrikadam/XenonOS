/* VIDEO.XOA's own small C library (the headers are in apps/video/libc):
 * what FFmpeg's decoders and demuxers call, since no library is linked to a
 * program. The memory is one large piece the kernel lent at the start
 * (memory_take), shared out by a boundary-tag allocator with free lists by
 * size: FFmpeg allocates and frees all the time (packets, frames), unlike
 * the sound player's decoders. Written for this program; no code of others. */
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <time.h>
#include <locale.h>
#include <inttypes.h>
#include <limits.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "port.h"

int errno;

/* ---------------------------------------------------------------- files: none */

int open(const char *path, int flags, ...) { (void)path; (void)flags; errno = ENOSYS; return -1; }
int stat(const char *path, struct stat *out) { (void)path; (void)out; errno = ENOSYS; return -1; }
int fstat(int descriptor, struct stat *out) { (void)descriptor; (void)out; errno = ENOSYS; return -1; }
int mkdir(const char *path, mode_t mode) { (void)path; (void)mode; errno = ENOSYS; return -1; }
FILE *fopen(const char *path, const char *mode) { (void)path; (void)mode; errno = ENOSYS; return 0; }
FILE *fdopen(int descriptor, const char *mode) { (void)descriptor; (void)mode; errno = ENOSYS; return 0; }
int fclose(FILE *file) { (void)file; return EOF; }
size_t fread(void *out, size_t size, size_t count, FILE *file) { (void)out; (void)size; (void)count; (void)file; return 0; }
size_t fwrite(const void *data, size_t size, size_t count, FILE *file) {
    (void)data; (void)size; (void)file;
    return count;
}
char *tempnam(const char *folder, const char *prefix) { (void)folder; (void)prefix; return 0; }

/* ---------------------------------------------------------------- memory */

/* Every block starts with this header, 16 bytes, and is a multiple of 16
 * bytes long: what malloc returns is aligned on 16. `size` is the whole
 * block's, `before` the size of the block just before it in memory (0 for
 * the first), so that a freed block joins both its neighbours. A free
 * block keeps its list's links in its first bytes after the header. */
#define BLOCK_USED 0x55534544u           /* "USED" */
#define BLOCK_FREE 0x46524545u           /* "FREE" */
#define BLOCK_SHIFTED 0x53484654u        /* "SHFT": a header put before an aligned piece. */
#define BINS 32
#define SMALLEST 64u                     /* A rest smaller than this stays with the block. */

struct block {
    uint32_t size, before, mark, spare;
};

struct links {
    struct block *next, *previous;
};

static struct {
    uint8_t *base, *end;
    uint32_t used, most, failures;
    struct block *bins[BINS];
} heap;

static uint32_t bin_of(uint32_t size) {
    uint32_t bin = 0;
    while (bin + 1u < BINS && (size >> (bin + 1u)) > 1u) ++bin;
    return bin;
}

static struct links *links_of(struct block *b) { return (struct links *)(void *)(b + 1); }

static struct block *after(struct block *b) { return (struct block *)(void *)((uint8_t *)b + b->size); }

static void unlink_free(struct block *b) {
    struct links *l = links_of(b);
    if (l->previous) links_of(l->previous)->next = l->next;
    else heap.bins[bin_of(b->size)] = l->next;
    if (l->next) links_of(l->next)->previous = l->previous;
}

static void link_free(struct block *b) {
    uint32_t bin = bin_of(b->size);
    struct links *l = links_of(b);
    b->mark = BLOCK_FREE;
    l->previous = 0;
    l->next = heap.bins[bin];
    if (l->next) links_of(l->next)->previous = b;
    heap.bins[bin] = b;
}

void video_heap(void *base, size_t bytes) {
    uintptr_t start = ((uintptr_t)base + 15u) & ~(uintptr_t)15u;
    uintptr_t end = ((uintptr_t)base + bytes) & ~(uintptr_t)15u;
    for (uint32_t i = 0; i < BINS; ++i) heap.bins[i] = 0;
    heap.base = heap.end = 0;
    heap.used = heap.most = heap.failures = 0;
    if (!base || end <= start || end - start < 2u * SMALLEST || end - start > 0x7ffffff0u) return;
    heap.base = (uint8_t *)start;
    heap.end = (uint8_t *)end;
    struct block *all = (struct block *)(void *)heap.base;
    all->size = (uint32_t)(end - start);
    all->before = 0;
    all->spare = 0;
    link_free(all);
}

uint32_t video_heap_used(void) { return heap.used; }
uint32_t video_heap_most(void) { return heap.most; }
uint32_t video_heap_failures(void) { return heap.failures; }

static int owned(const void *p) {
    return heap.base && (const uint8_t *)p >= heap.base + sizeof(struct block) && (const uint8_t *)p < heap.end;
}

/* V1.23.0: the video player's decoding threads (fils.c) share the heap: one at a time. */
static volatile int verrou_tas;
static void tas_prend(void) {
    while (__atomic_exchange_n(&verrou_tas, 1, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(&verrou_tas, __ATOMIC_RELAXED)) {}
}
static void tas_rend(void) { __atomic_store_n(&verrou_tas, 0, __ATOMIC_RELEASE); }

static void *malloc_seul(size_t bytes) {
    if (!heap.base || bytes > 0x7fff0000u) { ++heap.failures; errno = ENOMEM; return 0; }
    uint32_t need = (uint32_t)((bytes + sizeof(struct block) + 15u) & ~(size_t)15u);
    if (need < 32u) need = 32u;                  /* Room for a free block's links. */
    for (uint32_t bin = bin_of(need); bin < BINS; ++bin) {
        for (struct block *b = heap.bins[bin]; b; b = links_of(b)->next) {
            if (b->size < need) continue;
            unlink_free(b);
            if (b->size - need >= SMALLEST) {     /* The rest becomes a free block of its own. */
                struct block *rest = (struct block *)(void *)((uint8_t *)b + need);
                rest->size = b->size - need;
                rest->before = need;
                rest->spare = 0;
                if ((uint8_t *)after(rest) < heap.end) after(rest)->before = rest->size;
                b->size = need;
                link_free(rest);
            }
            b->mark = BLOCK_USED;
            b->spare = 0;
            heap.used += b->size;
            if (heap.used > heap.most) heap.most = heap.used;
            return b + 1;
        }
    }
    ++heap.failures;
    errno = ENOMEM;
    return 0;
}

/* The block a pointer handed out belongs to, or 0 when it is not one. */
static struct block *block_of(void *p) {
    if (!owned(p) || ((uintptr_t)p & 15u)) return 0;
    struct block *b = (struct block *)p - 1;
    if (b->mark == BLOCK_SHIFTED) {
        uint8_t *real = (uint8_t *)p - b->spare;
        if (!owned(real)) return 0;
        b = (struct block *)(void *)real - 1;
    }
    return b->mark == BLOCK_USED ? b : 0;
}

static void free_seul(void *p) {
    if (!p) return;
    struct block *b = block_of(p);
    if (!b) return;                              /* Not ours, or freed twice: left alone. */
    heap.used -= b->size;
    if ((uint8_t *)after(b) < heap.end && after(b)->mark == BLOCK_FREE) {
        struct block *next = after(b);
        unlink_free(next);
        b->size += next->size;
    }
    if (b->before) {
        struct block *previous = (struct block *)(void *)((uint8_t *)b - b->before);
        if (previous->mark == BLOCK_FREE) {
            unlink_free(previous);
            previous->size += b->size;
            b = previous;
        }
    }
    if ((uint8_t *)after(b) < heap.end) after(b)->before = b->size;
    link_free(b);
}

void *malloc(size_t bytes) {
    tas_prend();
    void *p = malloc_seul(bytes);
    tas_rend();
    return p;
}

void free(void *p) {
    tas_prend();
    free_seul(p);
    tas_rend();
}

void *calloc(size_t count, size_t bytes) {
    if (bytes && count > 0x7fff0000u / bytes) { errno = ENOMEM; return 0; }
    void *p = malloc(count * bytes);
    if (p) memset(p, 0, count * bytes);
    return p;
}

void *realloc(void *old, size_t bytes) {
    if (!old) return malloc(bytes);
    if (!bytes) { free(old); return 0; }
    tas_prend();
    struct block *b = block_of(old);
    void *p = 0;
    if (b) {
        size_t had = b->size - sizeof(struct block) - (size_t)((uint8_t *)old - (uint8_t *)(b + 1));
        if (bytes <= had && (uint8_t *)old == (uint8_t *)(b + 1)) {
            p = old;
        } else if ((p = malloc_seul(bytes)) != 0) {
            memcpy(p, old, had < bytes ? had : bytes);
            free_seul(old);
        }
    }
    tas_rend();
    return p;
}

int posix_memalign(void **out, size_t alignment, size_t bytes) {
    if (!out || alignment < sizeof(void *) || (alignment & (alignment - 1u)) || alignment > 4096u) return EINVAL;
    if (alignment <= 16u) {
        *out = malloc(bytes);
        return *out ? 0 : ENOMEM;
    }
    tas_prend();
    uint8_t *p = malloc_seul(bytes + alignment);
    if (!p) { tas_rend(); return ENOMEM; }
    uint8_t *aligned = (uint8_t *)(((uintptr_t)p + alignment - 1u) & ~(uintptr_t)(alignment - 1u));
    if (aligned != p) {                          /* A header before the aligned piece leads back. */
        struct block *shifted = (struct block *)(void *)aligned - 1;
        shifted->mark = BLOCK_SHIFTED;
        shifted->spare = (uint32_t)(aligned - p);
        shifted->size = shifted->before = 0;
    }
    tas_rend();
    *out = aligned;
    return 0;
}

void *aligned_alloc(size_t alignment, size_t bytes) {
    void *p = 0;
    return posix_memalign(&p, alignment, bytes) ? 0 : p;
}

/* ---------------------------------------------------------------- bytes and texts */

void *memcpy(void *to, const void *from, size_t bytes) {
    uint8_t *t = to;
    const uint8_t *f = from;
    if (!(((uintptr_t)t | (uintptr_t)f) & 3u)) {
        uint32_t *tw = (uint32_t *)(void *)t;
        const uint32_t *fw = (const uint32_t *)(const void *)f;
        for (; bytes >= 16u; bytes -= 16u, tw += 4, fw += 4) {
            uint32_t a = fw[0], b = fw[1], c = fw[2], d = fw[3];
            tw[0] = a; tw[1] = b; tw[2] = c; tw[3] = d;
        }
        for (; bytes >= 4u; bytes -= 4u) *tw++ = *fw++;
        t = (uint8_t *)tw;
        f = (const uint8_t *)fw;
    }
    while (bytes--) *t++ = *f++;
    return to;
}

void *memmove(void *to, const void *from, size_t bytes) {
    uint8_t *t = to;
    const uint8_t *f = from;
    if ((uintptr_t)t <= (uintptr_t)f || (uintptr_t)t >= (uintptr_t)f + bytes) return memcpy(to, from, bytes);
    t += bytes;
    f += bytes;
    while (bytes--) *--t = *--f;
    return to;
}

void *memset(void *to, int value, size_t bytes) {
    uint8_t *t = to, byte = (uint8_t)value;
    if (!((uintptr_t)t & 3u)) {
        uint32_t all = byte * 0x01010101u, *tw = (uint32_t *)(void *)t;
        for (; bytes >= 16u; bytes -= 16u, tw += 4) { tw[0] = all; tw[1] = all; tw[2] = all; tw[3] = all; }
        for (; bytes >= 4u; bytes -= 4u) *tw++ = all;
        t = (uint8_t *)tw;
    }
    while (bytes--) *t++ = byte;
    return to;
}

int memcmp(const void *a, const void *b, size_t bytes) {
    const uint8_t *x = a, *y = b;
    for (; bytes; --bytes, ++x, ++y)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}

void *memchr(const void *from, int c, size_t bytes) {
    const uint8_t *p = from;
    for (; bytes; --bytes, ++p)
        if (*p == (uint8_t)c) return (void *)(uintptr_t)p;
    return 0;
}

size_t strlen(const char *text) {
    size_t n = 0;
    while (text[n]) ++n;
    return n;
}

size_t strnlen(const char *text, size_t most) {
    size_t n = 0;
    while (n < most && text[n]) ++n;
    return n;
}

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

int strncmp(const char *a, const char *b, size_t most) {
    for (; most; --most, ++a, ++b) {
        if (*a != *b) return (int)(uint8_t)*a - (int)(uint8_t)*b;
        if (!*a) return 0;
    }
    return 0;
}

int strcoll(const char *a, const char *b) { return strcmp(a, b); }

char *strcpy(char *to, const char *from) {
    char *t = to;
    while ((*t++ = *from++)) {}
    return to;
}

char *strncpy(char *to, const char *from, size_t most) {
    size_t i = 0;
    for (; i < most && from[i]; ++i) to[i] = from[i];
    for (; i < most; ++i) to[i] = 0;
    return to;
}

char *strcat(char *to, const char *from) {
    strcpy(to + strlen(to), from);
    return to;
}

char *strncat(char *to, const char *from, size_t most) {
    char *t = to + strlen(to);
    while (most-- && *from) *t++ = *from++;
    *t = 0;
    return to;
}

char *strchr(const char *text, int c) {
    for (;; ++text) {
        if (*text == (char)c) return (char *)(uintptr_t)text;
        if (!*text) return 0;
    }
}

char *strrchr(const char *text, int c) {
    const char *found = 0;
    for (;; ++text) {
        if (*text == (char)c) found = text;
        if (!*text) return (char *)(uintptr_t)found;
    }
}

char *strstr(const char *text, const char *part) {
    size_t n = strlen(part);
    if (!n) return (char *)(uintptr_t)text;
    for (; *text; ++text)
        if (*text == *part && !strncmp(text, part, n)) return (char *)(uintptr_t)text;
    return 0;
}

size_t strspn(const char *text, const char *accept) {
    size_t n = 0;
    while (text[n] && strchr(accept, text[n])) ++n;
    return n;
}

size_t strcspn(const char *text, const char *reject) {
    size_t n = 0;
    while (text[n] && !strchr(reject, text[n])) ++n;
    return n;
}

char *strpbrk(const char *text, const char *accept) {
    text += strcspn(text, accept);
    return *text ? (char *)(uintptr_t)text : 0;
}

char *strdup(const char *text) {
    size_t n = strlen(text) + 1u;
    char *copy = malloc(n);
    if (copy) memcpy(copy, text, n);
    return copy;
}

char *strndup(const char *text, size_t most) {
    size_t n = strnlen(text, most);
    char *copy = malloc(n + 1u);
    if (copy) { memcpy(copy, text, n); copy[n] = 0; }
    return copy;
}

char *strtok_r(char *text, const char *separators, char **rest) {
    if (!text) text = *rest;
    if (!text) return 0;
    text += strspn(text, separators);
    if (!*text) { *rest = 0; return 0; }
    char *end = text + strcspn(text, separators);
    if (*end) *end++ = 0;
    *rest = end;
    return text;
}

char *strerror(int number) {
    static char text[24];
    snprintf(text, sizeof(text), "error %d", number);
    return text;
}

int strcasecmp(const char *a, const char *b) {
    while (*a && tolower((uint8_t)*a) == tolower((uint8_t)*b)) { ++a; ++b; }
    return tolower((uint8_t)*a) - tolower((uint8_t)*b);
}

int strncasecmp(const char *a, const char *b, size_t most) {
    for (; most; --most, ++a, ++b) {
        int x = tolower((uint8_t)*a), y = tolower((uint8_t)*b);
        if (x != y) return x - y;
        if (!x) return 0;
    }
    return 0;
}

char *setlocale(int category, const char *locale) {
    static char c_locale[] = "C";
    (void)category;
    return !locale || !*locale || !strcmp(locale, "C") ? c_locale : 0;
}

/* ---------------------------------------------------------------- characters */

int isdigit(int c) { return c >= '0' && c <= '9'; }
int isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int isupper(int c) { return c >= 'A' && c <= 'Z'; }
int islower(int c) { return c >= 'a' && c <= 'z'; }
int isalpha(int c) { return isupper(c) || islower(c); }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
int isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
int isblank(int c) { return c == ' ' || c == '\t'; }
int isprint(int c) { return c >= 0x20 && c < 0x7f; }
int isgraph(int c) { return c > 0x20 && c < 0x7f; }
int ispunct(int c) { return isgraph(c) && !isalnum(c); }
int iscntrl(int c) { return (c >= 0 && c < 0x20) || c == 0x7f; }
int toupper(int c) { return islower(c) ? c - 'a' + 'A' : c; }
int tolower(int c) { return isupper(c) ? c - 'A' + 'a' : c; }

/* ---------------------------------------------------------------- numbers from texts */

static int digit_value(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

/* The common part of the strto*l functions: the value without its sign, its
 * sign, and whether it overflowed `limit`. */
static unsigned long long read_unsigned(const char *text, char **end, int base, int *negative,
                                        unsigned long long limit, int *over) {
    const char *p = text, *digits;
    unsigned long long value = 0;
    *negative = 0;
    *over = 0;
    while (isspace((uint8_t)*p)) ++p;
    if (*p == '+' || *p == '-') *negative = *p++ == '-';
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && digit_value((uint8_t)p[2]) < 16) {
        p += 2;
        base = 16;
    } else if (base == 0) {
        base = *p == '0' ? 8 : 10;
    }
    if (base < 2 || base > 36) { if (end) *end = (char *)(uintptr_t)text; errno = EINVAL; return 0; }
    digits = p;
    for (int d; (d = digit_value((uint8_t)*p)) < base; ++p) {
        if (value > (limit - (unsigned)d) / (unsigned)base) *over = 1;
        else value = value * (unsigned)base + (unsigned)d;
    }
    if (end) *end = (char *)(uintptr_t)(p == digits ? text : p);
    if (*over) errno = ERANGE;
    return value;
}

long long strtoll(const char *text, char **end, int base) {
    int negative, over;
    unsigned long long v = read_unsigned(text, end, base, &negative, (unsigned long long)LLONG_MAX + 1ull, &over);
    if (over || (!negative && v > (unsigned long long)LLONG_MAX)) { errno = ERANGE; return negative ? LLONG_MIN : LLONG_MAX; }
    return negative ? (long long)(0ull - v) : (long long)v;
}

unsigned long long strtoull(const char *text, char **end, int base) {
    int negative, over;
    unsigned long long v = read_unsigned(text, end, base, &negative, ULLONG_MAX, &over);
    if (over) return ULLONG_MAX;
    return negative ? 0ull - v : v;
}

long strtol(const char *text, char **end, int base) {
    long long v = strtoll(text, end, base);
    if (v > LONG_MAX) { errno = ERANGE; return LONG_MAX; }
    if (v < LONG_MIN) { errno = ERANGE; return LONG_MIN; }
    return (long)v;
}

unsigned long strtoul(const char *text, char **end, int base) {
    unsigned long long v = strtoull(text, end, base);
    if (v > ULONG_MAX) { errno = ERANGE; return ULONG_MAX; }
    return (unsigned long)v;
}

intmax_t strtoimax(const char *text, char **end, int base) { return strtoll(text, end, base); }
uintmax_t strtoumax(const char *text, char **end, int base) { return strtoull(text, end, base); }
int atoi(const char *text) { return (int)strtol(text, 0, 10); }
long atol(const char *text) { return strtol(text, 0, 10); }
long long atoll(const char *text) { return strtoll(text, 0, 10); }

static double ten_to(int e) {
    double r = 1.0, p = 10.0;
    unsigned n = (unsigned)(e < 0 ? -e : e);
    for (; n; n >>= 1, p *= p)
        if (n & 1u) r *= p;
    return e < 0 ? 1.0 / r : r;
}

double strtod(const char *text, char **end) {
    const char *p = text;
    int negative = 0, digits = 0, exponent = 0;
    double value = 0.0;
    while (isspace((uint8_t)*p)) ++p;
    if (*p == '+' || *p == '-') negative = *p++ == '-';
    if (!strncasecmp(p, "inf", 3)) {
        p += strncasecmp(p, "infinity", 8) ? 3 : 8;
        if (end) *end = (char *)(uintptr_t)p;
        return negative ? -HUGE_VAL : HUGE_VAL;
    }
    if (!strncasecmp(p, "nan", 3)) {
        if (end) *end = (char *)(uintptr_t)(p + 3);
        return NAN;
    }
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {   /* Hexadecimal, as FFmpeg's options may write them. */
        char *after_number;
        unsigned long long v = strtoull(p, &after_number, 16);
        if (end) *end = after_number;
        return negative ? -(double)v : (double)v;
    }
    for (; isdigit((uint8_t)*p); ++p, ++digits) {
        if (digits < 19) value = value * 10.0 + (*p - '0');
        else ++exponent;
    }
    if (*p == '.') {
        for (++p; isdigit((uint8_t)*p); ++p, ++digits) {
            if (digits < 19) { value = value * 10.0 + (*p - '0'); --exponent; }
        }
    }
    if (!digits) { if (end) *end = (char *)(uintptr_t)text; return 0.0; }
    if (*p == 'e' || *p == 'E') {
        char *after_number;
        long e = strtol(p + 1, &after_number, 10);
        if (after_number != p + 1) {
            p = after_number;
            exponent += e > 400 ? 400 : e < -400 ? -400 : (int)e;
        }
    }
    if (end) *end = (char *)(uintptr_t)p;
    if (exponent < -300) value = value * ten_to(-300) * ten_to(exponent + 300);
    else value *= ten_to(exponent);
    return negative ? -value : value;
}

float strtof(const char *text, char **end) { return (float)strtod(text, end); }
double atof(const char *text) { return strtod(text, 0); }

/* ---------------------------------------------------------------- formatting */

struct sink {
    char *out;
    size_t size, count;
};

static void put_char(struct sink *s, char c) {
    if (s->count + 1u < s->size) s->out[s->count] = c;
    ++s->count;
}

static void put_padding(struct sink *s, char c, int n) {
    while (n-- > 0) put_char(s, c);
}

/* A number already written in `digits` (most significant first), with its
 * sign or prefix, padded to the width as the flags ask. */
static void put_field(struct sink *s, const char *prefix, const char *digits, int length, int width, int left,
                      int zero) {
    int prefix_length = (int)strlen(prefix), pad = width - length - prefix_length;
    if (!left && !zero) put_padding(s, ' ', pad);
    for (const char *p = prefix; *p; ++p) put_char(s, *p);
    if (!left && zero) put_padding(s, '0', pad);
    for (int i = 0; i < length; ++i) put_char(s, digits[i]);
    if (left) put_padding(s, ' ', pad);
}

static int unsigned_digits(char *buffer, unsigned long long v, unsigned base, int upper, int precision) {
    char reversed[66];
    int n = 0, length = 0;
    const char *set = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do { reversed[n++] = set[v % base]; v /= base; } while (v);
    if (precision == 0 && n == 1 && reversed[0] == '0') n = 0;
    for (int pad = precision - n; pad > 0 && length < 64; --pad) buffer[length++] = '0';
    while (n && length < 65) buffer[length++] = reversed[--n];
    return length;
}

/* Fixed notation with `precision` decimals (at most 18 kept significant). */
static int fixed_digits(char *buffer, int capacity, double v, int precision) {
    int length = 0;
    if (precision > 18) precision = 18;
    double scale = ten_to(precision), rounded = floor(v * scale + 0.5);
    double whole = floor(rounded / scale);
    double part = rounded - whole * scale;
    char reversed[40];
    int n = 0;
    if (whole >= 1e18) {                          /* Too large for the digits below: written as it is. */
        int e = 0;
        while (whole >= 1e18 && e < 330) { whole /= 10.0; ++e; }
        unsigned long long w = (unsigned long long)whole;
        do { reversed[n++] = (char)('0' + w % 10u); w /= 10u; } while (w && n < 39);
        while (n && length < capacity) buffer[length++] = reversed[--n];
        while (e-- && length < capacity) buffer[length++] = '0';
    } else {
        unsigned long long w = (unsigned long long)whole;
        do { reversed[n++] = (char)('0' + w % 10u); w /= 10u; } while (w && n < 39);
        while (n && length < capacity) buffer[length++] = reversed[--n];
    }
    if (precision > 0 && length < capacity) {
        buffer[length++] = '.';
        unsigned long long p = (unsigned long long)part;
        char fraction[20];
        for (int i = precision - 1; i >= 0; --i) { fraction[i] = (char)('0' + p % 10u); p /= 10u; }
        for (int i = 0; i < precision && length < capacity; ++i) buffer[length++] = fraction[i];
    }
    return length;
}

static int exponent_digits(char *buffer, int capacity, double v, int precision, int upper) {
    int e = 0, length;
    if (v != 0.0) {
        while (v >= 10.0 && e < 400) { v /= 10.0; ++e; }
        while (v < 1.0 && e > -400) { v *= 10.0; --e; }
        double check = floor(v * ten_to(precision > 18 ? 18 : precision) + 0.5) / ten_to(precision > 18 ? 18 : precision);
        if (check >= 10.0) { v /= 10.0; ++e; }
    }
    length = fixed_digits(buffer, capacity - 6, v, precision);
    buffer[length++] = upper ? 'E' : 'e';
    buffer[length++] = e < 0 ? '-' : '+';
    if (e < 0) e = -e;
    if (e >= 100) buffer[length++] = (char)('0' + e / 100);
    buffer[length++] = (char)('0' + e / 10 % 10);
    buffer[length++] = (char)('0' + e % 10);
    return length;
}

int vsnprintf(char *out, size_t size, const char *format, va_list list) {
    struct sink s = {out, size, 0};
    for (const char *f = format; *f; ++f) {
        if (*f != '%') { put_char(&s, *f); continue; }
        int left = 0, zero = 0, plus = 0, space = 0, alternate = 0, width = 0, precision = -1, size_kind = 0;
        for (++f;; ++f) {
            if (*f == '-') left = 1;
            else if (*f == '0') zero = 1;
            else if (*f == '+') plus = 1;
            else if (*f == ' ') space = 1;
            else if (*f == '#') alternate = 1;
            else break;
        }
        if (*f == '*') { width = va_arg(list, int); if (width < 0) { left = 1; width = -width; } ++f; }
        else while (isdigit((uint8_t)*f)) width = width * 10 + (*f++ - '0');
        if (*f == '.') {
            ++f;
            precision = 0;
            if (*f == '*') { precision = va_arg(list, int); ++f; }
            else while (isdigit((uint8_t)*f)) precision = precision * 10 + (*f++ - '0');
        }
        /* 1 l, 2 ll, 3 z, 4 j, 5 t, 6 h, 7 hh */
        if (*f == 'l') { size_kind = 1; if (*++f == 'l') { size_kind = 2; ++f; } }
        else if (*f == 'z') { size_kind = 3; ++f; }
        else if (*f == 'j') { size_kind = 4; ++f; }
        else if (*f == 't') { size_kind = 5; ++f; }
        else if (*f == 'h') { size_kind = 6; if (*++f == 'h') { size_kind = 7; ++f; } }
        else if (*f == 'L') ++f;
        char buffer[400];
        int length = 0;
        switch (*f) {
        case 'd': case 'i': {
            long long v;
            if (size_kind == 1) v = va_arg(list, long);
            else if (size_kind == 2 || size_kind == 4) v = va_arg(list, long long);
            else if (size_kind == 3 || size_kind == 5) v = va_arg(list, ptrdiff_t);
            else v = va_arg(list, int);
            if (size_kind == 6) v = (short)v;
            if (size_kind == 7) v = (signed char)v;
            unsigned long long magnitude = v < 0 ? 0ull - (unsigned long long)v : (unsigned long long)v;
            length = unsigned_digits(buffer, magnitude, 10, 0, precision);
            put_field(&s, v < 0 ? "-" : plus ? "+" : space ? " " : "", buffer, length, width, left,
                      zero && precision < 0);
            break;
        }
        case 'u': case 'x': case 'X': case 'o': {
            unsigned long long v;
            if (size_kind == 1) v = va_arg(list, unsigned long);
            else if (size_kind == 2 || size_kind == 4) v = va_arg(list, unsigned long long);
            else if (size_kind == 3 || size_kind == 5) v = va_arg(list, size_t);
            else v = va_arg(list, unsigned);
            if (size_kind == 6) v = (unsigned short)v;
            if (size_kind == 7) v = (unsigned char)v;
            unsigned base = *f == 'o' ? 8u : *f == 'u' ? 10u : 16u;
            length = unsigned_digits(buffer, v, base, *f == 'X', precision);
            put_field(&s, alternate && v && base == 16u ? (*f == 'X' ? "0X" : "0x") : alternate && base == 8u ? "0" : "",
                      buffer, length, width, left, zero && precision < 0);
            break;
        }
        case 'p': {
            uintptr_t v = (uintptr_t)va_arg(list, void *);
            length = unsigned_digits(buffer, v, 16u, 0, -1);
            put_field(&s, "0x", buffer, length, width, left, 0);
            break;
        }
        case 'c':
            buffer[0] = (char)va_arg(list, int);
            put_field(&s, "", buffer, 1, width, left, 0);
            break;
        case 's': {
            const char *text = va_arg(list, const char *);
            if (!text) text = "(null)";
            int n = (int)(precision >= 0 ? strnlen(text, (size_t)precision) : strlen(text));
            if (!left) put_padding(&s, ' ', width - n);
            for (int i = 0; i < n; ++i) put_char(&s, text[i]);
            if (left) put_padding(&s, ' ', width - n);
            break;
        }
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
            double v = va_arg(list, double);
            const char *sign = signbit(v) ? "-" : plus ? "+" : space ? " " : "";
            if (signbit(v)) v = -v;
            if (precision < 0) precision = 6;
            if (isnan(v)) { memcpy(buffer, "nan", 3); length = 3; }
            else if (isinf(v)) { memcpy(buffer, "inf", 3); length = 3; }
            else if (*f == 'f' || *f == 'F') length = fixed_digits(buffer, (int)sizeof(buffer), v, precision);
            else if (*f == 'e' || *f == 'E' || *f == 'a' || *f == 'A')
                length = exponent_digits(buffer, (int)sizeof(buffer), v, precision, *f == 'E' || *f == 'A');
            else {                                /* %g: the shorter, without trailing zeros. */
                int p = precision ? precision : 1, e = 0;
                double m = v;
                if (m != 0.0) {
                    while (m >= 10.0 && e < 400) { m /= 10.0; ++e; }
                    while (m < 1.0 && e > -400) { m *= 10.0; --e; }
                }
                if (e < -4 || e >= p) length = exponent_digits(buffer, (int)sizeof(buffer), v, p - 1, *f == 'G');
                else length = fixed_digits(buffer, (int)sizeof(buffer), v, p - 1 - e);
                if (!alternate) {
                    int dot = -1, exp_at = length;
                    for (int i = 0; i < length; ++i) {
                        if (buffer[i] == '.') dot = i;
                        if (buffer[i] == 'e' || buffer[i] == 'E') { exp_at = i; break; }
                    }
                    if (dot >= 0) {
                        int cut = exp_at;
                        while (cut > dot + 1 && buffer[cut - 1] == '0') --cut;
                        if (cut == dot + 1) cut = dot;
                        memmove(buffer + cut, buffer + exp_at, (size_t)(length - exp_at));
                        length -= exp_at - cut;
                    }
                }
            }
            put_field(&s, sign, buffer, length, width, left, zero && !isnan(v) && !isinf(v));
            break;
        }
        case 'n':
            if (size_kind == 2) *va_arg(list, long long *) = (long long)s.count;
            else *va_arg(list, int *) = (int)s.count;
            break;
        case '%':
            put_char(&s, '%');
            break;
        default:                                  /* An unknown conversion is written as it stands. */
            put_char(&s, '%');
            if (*f) put_char(&s, *f);
            else --f;
            break;
        }
    }
    if (s.size) s.out[s.count < s.size ? s.count : s.size - 1u] = 0;
    return s.count > 0x7fffffffu ? 0x7fffffff : (int)s.count;
}

int snprintf(char *out, size_t size, const char *format, ...) {
    va_list list;
    va_start(list, format);
    int n = vsnprintf(out, size, format, list);
    va_end(list);
    return n;
}

int vsprintf(char *out, const char *format, va_list list) { return vsnprintf(out, 0x7fffffff, format, list); }

int sprintf(char *out, const char *format, ...) {
    va_list list;
    va_start(list, format);
    int n = vsnprintf(out, 0x7fffffff, format, list);
    va_end(list);
    return n;
}

/* Nothing is ever written anywhere: the program has no console of its own. */
struct video_file { int unused; };
static struct video_file standard_streams[3];
FILE *stdin = &standard_streams[0], *stdout = &standard_streams[1], *stderr = &standard_streams[2];

int vfprintf(FILE *file, const char *format, va_list list) {
    (void)file;
    return vsnprintf(0, 0, format, list);
}

int fprintf(FILE *file, const char *format, ...) {
    va_list list;
    va_start(list, format);
    int n = vfprintf(file, format, list);
    va_end(list);
    return n;
}

int vprintf(const char *format, va_list list) { return vfprintf(stdout, format, list); }

int printf(const char *format, ...) {
    va_list list;
    va_start(list, format);
    int n = vfprintf(stdout, format, list);
    va_end(list);
    return n;
}

int puts(const char *text) { return (int)strlen(text) + 1; }
int fputs(const char *text, FILE *file) { (void)file; return (int)strlen(text); }
int fputc(int c, FILE *file) { (void)file; return (uint8_t)c; }
int putchar(int c) { return (uint8_t)c; }
int fflush(FILE *file) { (void)file; return 0; }

/* sscanf: the conversions FFmpeg's parsers use (d i u x o, the l and ll
 * sizes, f e g with l, s c and [ with a width, n), and literal characters. */
int sscanf(const char *text, const char *format, ...) {
    va_list list;
    const char *p = text;
    int stored = 0;
    va_start(list, format);
    for (const char *f = format; *f; ++f) {
        if (isspace((uint8_t)*f)) { while (isspace((uint8_t)*p)) ++p; continue; }
        if (*f != '%') {
            if (*p != *f) break;
            ++p;
            continue;
        }
        ++f;
        int skip = 0, width = 0, size_kind = 0;
        if (*f == '*') { skip = 1; ++f; }
        while (isdigit((uint8_t)*f)) width = width * 10 + (*f++ - '0');
        if (*f == 'l') { size_kind = 1; if (*++f == 'l') { size_kind = 2; ++f; } }
        else if (*f == 'h') { size_kind = 3; if (*++f == 'h') { size_kind = 4; ++f; } }
        else if (*f == 'z' || *f == 'j') { size_kind = 2; ++f; }
        if (*f == '%') { while (isspace((uint8_t)*p)) ++p; if (*p != '%') break; ++p; continue; }
        if (*f == 'n') { if (!skip) *va_arg(list, int *) = (int)(p - text); continue; }
        if (*f != 'c' && *f != '[') while (isspace((uint8_t)*p)) ++p;
        if (!*p) break;
        char field[128];
        int n = 0, most = width > 0 && width < (int)sizeof(field) ? width : (int)sizeof(field) - 1;
        if (*f == 'd' || *f == 'i' || *f == 'u' || *f == 'x' || *f == 'X' || *f == 'o') {
            int base = *f == 'x' || *f == 'X' ? 16 : *f == 'o' ? 8 : *f == 'i' ? 0 : 10;
            while (n < most && p[n] && !isspace((uint8_t)p[n])) { field[n] = p[n]; ++n; }
            field[n] = 0;
            char *end;
            long long v = *f == 'u' || base == 16 || base == 8 ? (long long)strtoull(field, &end, base) : strtoll(field, &end, base);
            if (end == field) break;
            p += end - field;
            if (!skip) {
                if (size_kind == 2) *va_arg(list, long long *) = v;
                else if (size_kind == 1) *va_arg(list, long *) = (long)v;
                else if (size_kind == 3) *va_arg(list, short *) = (short)v;
                else if (size_kind == 4) *va_arg(list, signed char *) = (signed char)v;
                else *va_arg(list, int *) = (int)v;
                ++stored;
            }
        } else if (*f == 'f' || *f == 'e' || *f == 'g' || *f == 'E' || *f == 'G') {
            while (n < most && p[n] && !isspace((uint8_t)p[n])) { field[n] = p[n]; ++n; }
            field[n] = 0;
            char *end;
            double v = strtod(field, &end);
            if (end == field) break;
            p += end - field;
            if (!skip) {
                if (size_kind) *va_arg(list, double *) = v;
                else *va_arg(list, float *) = (float)v;
                ++stored;
            }
        } else if (*f == 's') {
            char *to = skip ? 0 : va_arg(list, char *);
            while ((width <= 0 || n < width) && p[n] && !isspace((uint8_t)p[n])) { if (to) to[n] = p[n]; ++n; }
            if (to) { to[n] = 0; ++stored; }
            p += n;
        } else if (*f == 'c') {
            char *to = skip ? 0 : va_arg(list, char *);
            int count = width > 0 ? width : 1;
            for (; n < count && p[n]; ++n) if (to) to[n] = p[n];
            if (n < count) break;
            if (to) ++stored;
            p += n;
        } else if (*f == '[') {
            int negate = 0;
            const char *set = ++f;
            if (*set == '^') { negate = 1; set = ++f; }
            if (*f == ']') ++f;
            while (*f && *f != ']') ++f;
            size_t set_length = (size_t)(f - set);
            if (!*f) break;
            char *to = skip ? 0 : va_arg(list, char *);
            while ((width <= 0 || n < width) && p[n]) {
                int in = memchr(set, p[n], set_length) != 0;
                if (in == negate) break;
                if (to) to[n] = p[n];
                ++n;
            }
            if (!n) break;
            if (to) { to[n] = 0; ++stored; }
            p += n;
        } else {
            break;
        }
    }
    va_end(list);
    return stored;
}

/* ---------------------------------------------------------------- the rest of stdlib */

static void swap_bytes(uint8_t *a, uint8_t *b, size_t size) {
    while (size--) { uint8_t t = *a; *a++ = *b; *b++ = t; }
}

/* Heap sort: no recursion, no extra memory, at worst n log n. */
static void sift(uint8_t *base, size_t root, size_t count, size_t size, int (*compare)(const void *, const void *)) {
    for (;;) {
        size_t child = 2u * root + 1u;
        if (child >= count) return;
        if (child + 1u < count && compare(base + child * size, base + (child + 1u) * size) < 0) ++child;
        if (compare(base + root * size, base + child * size) >= 0) return;
        swap_bytes(base + root * size, base + child * size, size);
        root = child;
    }
}

void qsort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *)) {
    uint8_t *b = base;
    if (count < 2u || !size) return;
    for (size_t i = count / 2u; i-- > 0;) sift(b, i, count, size, compare);
    for (size_t end = count - 1u; end > 0; --end) {
        swap_bytes(b, b + end * size, size);
        sift(b, 0, end, size, compare);
    }
}

void *bsearch(const void *key, const void *base, size_t count, size_t size, int (*compare)(const void *, const void *)) {
    const uint8_t *b = base;
    while (count) {
        size_t middle = count / 2u;
        int c = compare(key, b + middle * size);
        if (!c) return (void *)(uintptr_t)(b + middle * size);
        if (c > 0) { b += (middle + 1u) * size; count -= middle + 1u; }
        else count = middle;
    }
    return 0;
}

int abs(int value) { return value < 0 ? -value : value; }
long labs(long value) { return value < 0 ? -value : value; }
long long llabs(long long value) { return value < 0 ? -value : value; }
div_t div(int a, int b) { div_t d = {a / b, a % b}; return d; }
char *getenv(const char *name) { (void)name; return 0; }

static uint32_t random_state = 1;
int rand(void) {
    random_state = random_state * 1103515245u + 12345u;
    return (int)((random_state >> 1) & RAND_MAX);
}
void srand(unsigned seed) { random_state = seed ? seed : 1u; }
int atexit(void (*function)(void)) { (void)function; return 0; }

_Noreturn void abort(void) {
    video_fatal("abort");
}

_Noreturn void exit(int status) {
    (void)status;
    video_fatal("exit");
}

/* ---------------------------------------------------------------- time */

/* GB.XOA: the time of day for the cartridges' clocks (main.c's video_seconds, from the console's clock). */
time_t time(time_t *out) {
    time_t now = (time_t)video_seconds();
    if (out) *out = now;
    return now;
}

clock_t clock(void) { return (clock_t)video_milliseconds(); }

static int leap(long long year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

struct tm *gmtime_r(const time_t *when, struct tm *out) {
    static const int month_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    long long t = *when, days = t / 86400, seconds = t % 86400, year = 1970;
    if (seconds < 0) { seconds += 86400; --days; }
    out->tm_hour = (int)(seconds / 3600);
    out->tm_min = (int)(seconds / 60 % 60);
    out->tm_sec = (int)(seconds % 60);
    out->tm_wday = (int)(((days % 7) + 11) % 7);          /* 1 January 1970 was a Thursday. */
    while (days < 0) { --year; days += 365 + leap(year); }
    while (days >= 365 + leap(year)) { days -= 365 + leap(year); ++year; }
    out->tm_year = (int)(year - 1900);
    out->tm_yday = (int)days;
    int month = 0;
    for (; month < 11; ++month) {
        int in_month = month_days[month] + (month == 1 && leap(year));
        if (days < in_month) break;
        days -= in_month;
    }
    out->tm_mon = month;
    out->tm_mday = (int)days + 1;
    out->tm_isdst = 0;
    return out;
}

struct tm *localtime_r(const time_t *when, struct tm *out) { return gmtime_r(when, out); }

struct tm *gmtime(const time_t *when) {
    static struct tm shared;
    return gmtime_r(when, &shared);
}

struct tm *localtime(const time_t *when) { return gmtime(when); }

time_t mktime(struct tm *when) {
    static const int before_month[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    long long year = when->tm_year + 1900LL, month = when->tm_mon;
    year += month / 12;
    month %= 12;
    if (month < 0) { month += 12; --year; }
    long long days = 0;
    for (long long y = 1970; y < year; ++y) days += 365 + leap(y);
    for (long long y = year; y < 1970; ++y) days -= 365 + leap(y);
    days += before_month[month] + (month > 1 && leap(year)) + when->tm_mday - 1;
    return days * 86400 + when->tm_hour * 3600LL + when->tm_min * 60LL + when->tm_sec;
}

size_t strftime(char *out, size_t size, const char *format, const struct tm *when) {
    int n = snprintf(out, size, "%04d-%02d-%02d %02d:%02d:%02d", when->tm_year + 1900, when->tm_mon + 1, when->tm_mday,
                     when->tm_hour, when->tm_min, when->tm_sec);
    (void)format;
    return n > 0 && (size_t)n < size ? (size_t)n : 0;
}

/* N64.XOA: what mupen64-360 adds. No file is ever open; memalign as posix_memalign. */
char *fgets(char *out, int size, FILE *file) { (void)out; (void)size; (void)file; return 0; }
int fseek(FILE *file, long offset, int whence) { (void)file; (void)offset; (void)whence; return -1; }
long ftell(FILE *file) { (void)file; return -1; }
void *memalign(size_t alignment, size_t bytes) {
    void *p = 0;
    return posix_memalign(&p, alignment, bytes) ? 0 : p;
}
