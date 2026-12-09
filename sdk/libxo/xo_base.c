/* libxo: the start, memory, texts and numbers, random numbers, time, files and the save (xo.h). */
#define XO_APP_LIBRARY 1                       /* One of libxo's own files (xo_app.h). */
#include "xo.h"

const struct xo_api *xo;

void xo_pad_reset(void);                        /* xo_input.c's. */

void xo_begin(const struct xo_api *api) {
    xo = api;
    xo_random_seed(api->uptime_ms() * 2654435761u + 0x9e3779b9u);
    xo_pad_reset();
}

/* ---- Memory: the C library's four, which the compiler may call by itself ---- */
#ifdef __powerpc__                              /* On the PC (the simulator) the PC's own C library has them. */
void *memcpy(void *to, const void *from, xo_size bytes) {
    u8 *t = (u8 *)to;
    const u8 *f = (const u8 *)from;
    if (!(((xo_size)t | (xo_size)f | bytes) & 3u)) {        /* Words, when all three allow it. */
        u32 *tw = (u32 *)to;
        const u32 *fw = (const u32 *)from;
        for (xo_size i = 0; i < bytes / 4u; ++i) tw[i] = fw[i];
        return to;
    }
    for (xo_size i = 0; i < bytes; ++i) t[i] = f[i];
    return to;
}

void *memmove(void *to, const void *from, xo_size bytes) {
    u8 *t = (u8 *)to;
    const u8 *f = (const u8 *)from;
    if (t <= f || t >= f + bytes) return memcpy(to, from, bytes);
    while (bytes--) t[bytes] = f[bytes];        /* Overlapping, the destination after: from the end. */
    return to;
}

void *memset(void *at, int value, xo_size bytes) {
    u8 *p = (u8 *)at;
    u32 v = (u8)value;
    if (!(((xo_size)p | bytes) & 3u)) {
        u32 *w = (u32 *)at, word = v * 0x01010101u;
        for (xo_size i = 0; i < bytes / 4u; ++i) w[i] = word;
        return at;
    }
    for (xo_size i = 0; i < bytes; ++i) p[i] = (u8)v;
    return at;
}

int memcmp(const void *a, const void *b, xo_size bytes) {
    const u8 *x = (const u8 *)a, *y = (const u8 *)b;
    for (xo_size i = 0; i < bytes; ++i)
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}
#endif

void *xo_alloc(u32 bytes) { return bytes ? xo->memory_take(bytes) : 0; }
void xo_free(void *memory) {
    if (memory) xo->memory_give(memory);
}

/* ---- Texts ---- */
u32 xo_strlen(const char *text) {
    u32 n = 0;
    while (text && text[n]) ++n;
    return n;
}

u32 xo_strcopy(char *out, u32 size, const char *text) {
    u32 n = 0;
    if (!out || !size) return 0;
    for (; text && text[n] && n + 1u < size; ++n) out[n] = text[n];
    out[n] = 0;
    return n;
}

u32 xo_strappend(char *out, u32 size, const char *text) {
    u32 n = 0;
    if (!out || !size) return 0;
    while (n + 1u < size && out[n]) ++n;
    return n + xo_strcopy(out + n, size - n, text);
}

int xo_strcmp(const char *a, const char *b) {
    u32 i = 0;
    while (a[i] && a[i] == b[i]) ++i;
    return (int)(u8)a[i] - (int)(u8)b[i];
}

int xo_strequal_nocase(const char *a, const char *b) {
    for (u32 i = 0;; ++i) {
        char x = a[i] >= 'a' && a[i] <= 'z' ? (char)(a[i] - 32) : a[i];
        char y = b[i] >= 'a' && b[i] <= 'z' ? (char)(b[i] - 32) : b[i];
        if (x != y) return 0;
        if (!x) return 1;
    }
}

int xo_atoi(const char *text) {
    u32 i = 0, negative = 0;
    int value = 0;
    while (text[i] == ' ') ++i;
    if (text[i] == '-' || text[i] == '+') negative = text[i++] == '-';
    for (; text[i] >= '0' && text[i] <= '9'; ++i) value = value * 10 + (text[i] - '0');
    return negative ? -value : value;
}

/* ---- xo_format: printf's way ---- */
struct writer {
    char *out;
    u32 size, n;
};

static void put_char(struct writer *w, char c) {
    if (w->n + 1u < w->size) w->out[w->n] = c;
    ++w->n;
}

/* `digits` (the most significant last), padded to `width`. */
static void put_digits(struct writer *w, const char *digits, u32 count, u32 negative, u32 width, u32 left,
                       u32 zeros) {
    u32 length = count + negative;
    if (!left && !zeros)
        for (; length < width; ++length) put_char(w, ' ');
    if (negative) put_char(w, '-');
    if (!left && zeros)
        for (; length < width; ++length) put_char(w, '0');
    while (count) put_char(w, digits[--count]);
    if (left)
        for (; length < width; ++length) put_char(w, ' ');
}

static void put_number(struct writer *w, u32 value, u32 base, u32 capitals, u32 negative, u32 width, u32 left,
                       u32 zeros) {
    char digits[12];
    u32 count = 0;
    do {
        u32 d = value % base;
        digits[count++] = (char)(d < 10u ? '0' + d : (capitals ? 'A' : 'a') + d - 10u);
        value /= base;
    } while (value);
    put_digits(w, digits, count, negative, width, left, zeros);
}

u32 xo_vformat(char *out, u32 size, const char *format, __builtin_va_list args) {
    struct writer w = {out, size, 0};
    for (u32 i = 0; format[i]; ++i) {
        if (format[i] != '%') {
            put_char(&w, format[i]);
            continue;
        }
        u32 left = 0, zeros = 0, width = 0, precision = 0xffffffffu;
        for (++i; format[i] == '-' || format[i] == '0'; ++i) {
            if (format[i] == '-') left = 1;
            else zeros = 1;
        }
        for (; format[i] >= '0' && format[i] <= '9'; ++i) width = width * 10u + (u32)(format[i] - '0');
        if (format[i] == '.') {
            precision = 0;
            for (++i; format[i] >= '0' && format[i] <= '9'; ++i) precision = precision * 10u + (u32)(format[i] - '0');
        }
        char kind = format[i];
        if (!kind) break;
        if (kind == 'd' || kind == 'i') {
            int v = __builtin_va_arg(args, int);
            put_number(&w, v < 0 ? 0u - (u32)v : (u32)v, 10, 0, v < 0, width, left, zeros);
        } else if (kind == 'u') {
            put_number(&w, __builtin_va_arg(args, u32), 10, 0, 0, width, left, zeros);
        } else if (kind == 'x' || kind == 'X') {
            put_number(&w, __builtin_va_arg(args, u32), 16, kind == 'X', 0, width, left, zeros);
        } else if (kind == 'c') {
            char c = (char)__builtin_va_arg(args, int);
            for (u32 k = 1; !left && k < width; ++k) put_char(&w, ' ');
            put_char(&w, c);
            for (u32 k = 1; left && k < width; ++k) put_char(&w, ' ');
        } else if (kind == 's') {
            const char *s = __builtin_va_arg(args, const char *);
            if (!s) s = "(null)";
            u32 length = 0;
            while (s[length] && length < precision) ++length;
            for (u32 k = length; !left && k < width; ++k) put_char(&w, ' ');
            for (u32 k = 0; k < length; ++k) put_char(&w, s[k]);
            for (u32 k = length; left && k < width; ++k) put_char(&w, ' ');
#ifdef XO_APP_FLOAT
        } else if (kind == 'f') {               /* Fixed notation, 6 digits after the point unless said. */
            double v = __builtin_va_arg(args, double);
            u32 places = precision == 0xffffffffu ? 6u : precision > 9u ? 9u : precision, scale = 1;
            for (u32 k = 0; k < places; ++k) scale *= 10u;
            u32 negative = v < 0;
            if (negative) v = -v;
            if (v > 4000000000.0) v = 4000000000.0;
            u32 whole = (u32)v, part = (u32)((v - (double)whole) * scale + 0.5);
            if (part >= scale) {
                part -= scale;
                ++whole;
            }
            char digits[24];
            u32 count = 0;
            for (u32 k = 0; k < places; ++k, part /= 10u) digits[count++] = (char)('0' + part % 10u);
            if (places) digits[count++] = '.';
            do {
                digits[count++] = (char)('0' + whole % 10u);
                whole /= 10u;
            } while (whole);
            put_digits(&w, digits, count, negative, width, left, zeros);
#endif
        } else {
            put_char(&w, kind);                 /* %% and anything not known: the character itself. */
        }
    }
    if (size) out[w.n < size ? w.n : size - 1u] = 0;
    return w.n < size ? w.n : (size ? size - 1u : 0u);
}

u32 xo_format(char *out, u32 size, const char *format, ...) {
    __builtin_va_list args;
    __builtin_va_start(args, format);
    u32 n = xo_vformat(out, size, format, args);
    __builtin_va_end(args);
    return n;
}

void xo_printf(const char *format, ...) {
    char text[512];
    __builtin_va_list args;
    __builtin_va_start(args, format);
    xo_vformat(text, sizeof(text), format, args);
    __builtin_va_end(args);
    xo->puts(text);
}

/* ---- Random numbers: xorshift32 ---- */
static u32 random_state = 0x2545f491u;

void xo_random_seed(u32 seed) { random_state = seed ? seed : 0x2545f491u; }

u32 xo_random(void) {
    u32 x = random_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return random_state = x;
}

u32 xo_random_below(u32 limit) { return limit ? xo_random() % limit : 0u; }

int xo_random_between(int low, int high) {
    if (high <= low) return low;
    return low + (int)xo_random_below((u32)(high - low) + 1u);
}

/* ---- Time ---- */
u32 xo_now(void) { return xo->uptime_ms(); }

static u32 frame_next, frame_last, frame_gap;

void xo_frame(u32 per_second) {
    u32 step = per_second ? 1000u / per_second : 0u, now = xo->uptime_ms();
    if (frame_next && step && (int)(frame_next - now) > 0) {
        xo->sleep_ms(frame_next - now);
        now = xo->uptime_ms();
    }
    /* Late by more than a frame: starts again from now instead of hurrying. */
    frame_next = (frame_next && step && (int)(now - frame_next) < (int)step) ? frame_next + step : now + step;
    frame_gap = frame_last ? now - frame_last : 0u;
    frame_last = now;
    xo_pad_update();
    xo_sound_update();
}

u32 xo_frame_ms(void) { return frame_gap; }

/* ---- Files ---- */
void *xo_file_load(const char *name, u32 *bytes) {
    u32 room = 65536u, size = 0;
    u8 *data = (u8 *)xo_alloc(room);
    if (bytes) *bytes = 0;
    while (data) {
        u32 got = xo->file_read(name, size, data + size, room - size);
        size += got;
        if (size < room) break;                 /* All of it. */
        u8 *bigger = (u8 *)xo_alloc(room * 2u);
        if (bigger) memcpy(bigger, data, size);
        xo_free(data);
        data = bigger;
        room *= 2u;
    }
    if (data && !size) {
        xo_free(data);
        return 0;
    }
    if (bytes) *bytes = size;
    return data;
}

/* ---- The save: a mark and the size first, then the data ---- */
u32 xo_save_load(void *data, u32 bytes, u32 mark) {
    u8 held[8 + XO_SAVE_MOST];
    if (bytes > XO_SAVE_MOST) return 0;
    u32 n = xo->save_read(held, sizeof(held));
    u32 their_mark = (u32)held[0] << 24 | (u32)held[1] << 16 | (u32)held[2] << 8 | held[3];
    u32 their_size = (u32)held[4] << 24 | (u32)held[5] << 16 | (u32)held[6] << 8 | held[7];
    if (n < 8u + bytes || their_mark != mark || their_size != bytes) return 0;
    memcpy(data, held + 8, bytes);
    return 1;
}

u32 xo_save_store(const void *data, u32 bytes, u32 mark) {
    u8 held[8 + XO_SAVE_MOST];
    if (bytes > XO_SAVE_MOST) return 0;
    for (u32 i = 0; i < 4u; ++i) {
        held[i] = (u8)(mark >> (24u - 8u * i));
        held[4u + i] = (u8)(bytes >> (24u - 8u * i));
    }
    memcpy(held + 8, data, bytes);
    return xo->save_write(held, 8u + bytes);
}
