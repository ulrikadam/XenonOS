#include "net.h"

/* Log lines on their way to the PC, and the few commands the PC may send.
 * Lines are queued here and sent later by the main loop: nothing is ever
 * transmitted from inside a console call.
 */
static struct {
    char line[XO_NETLOG_LINES][XO_NETLOG_WIDTH];
    u32 first, count, sequence, dropped;
    char building[XO_NETLOG_WIDTH];
    u32 built;
} queue;
static struct {
    u32 set, address;
    u8 mac[6];
} listener;

void xo_netlog_reset(void) {
    queue.first = queue.count = queue.sequence = queue.dropped = queue.built = 0;
    listener.set = 0;
}

void xo_netlog_listener(const u8 mac[6], u32 address) {
    if (!mac || (mac[0] & 1u) || !xo_net_is_local(address) || address == XO_NET_ADDRESS) return;
    for (u32 i = 0; i < 6u; ++i) listener.mac[i] = mac[i];
    listener.address = address;
    listener.set = 1;
}

u32 xo_netlog_dropped(void) { return queue.dropped; }

void xo_netlog_line(const char *text) {
    if (!text) return;
    if (queue.count == XO_NETLOG_LINES) {           /* Full: the oldest line gives way. */
        queue.first = (queue.first + 1u) % XO_NETLOG_LINES;
        queue.count--;
        queue.dropped++;
    }
    char *slot = queue.line[(queue.first + queue.count) % XO_NETLOG_LINES];
    u32 n = 0;
    for (; text[n] && n < XO_NETLOG_WIDTH - 1u; ++n)
        slot[n] = (text[n] >= 0x20 && text[n] <= 0x7e) ? text[n] : '?';
    slot[n] = 0;
    queue.count++;
}

void xo_netlog_char(char ch) {
    if (ch == '\r') {                   /* Cursor moved: forget the unfinished line. */
        queue.built = 0;
    } else if (ch == '\n') {
        queue.building[queue.built] = 0;
        if (queue.built) xo_netlog_line(queue.building);    /* Blank lines are not sent. */
        queue.built = 0;
    } else if (queue.built < XO_NETLOG_WIDTH - 1u) {
        queue.building[queue.built++] = ch;
    }
}

/* "XO nnnnn text" for the line at the head of the queue. */
static u32 head_text(char *text) {
    const char *line = queue.line[queue.first];
    u32 number = queue.sequence % 100000u, n = 0;
    text[n++] = 'X';
    text[n++] = 'O';
    text[n++] = ' ';
    for (u32 divisor = 10000u; divisor; divisor /= 10u) text[n++] = (char)('0' + number / divisor % 10u);
    text[n++] = ' ';
    for (u32 i = 0; line[i]; ++i) text[n++] = line[i];
    return n;
}

u32 xo_netlog_direct(u8 *frame, u32 capacity) {
    char text[XO_NETLOG_WIDTH + 12u];
    if (!queue.count || !listener.set) return 0;
    u32 n = head_text(text);
    return xo_net_direct(frame, capacity, listener.mac, listener.address, XO_NET_LOG_PORT,
                         (const u8 *)text, n);
}

u32 xo_netlog_peek(u8 *frame, u32 capacity) {
    char text[XO_NETLOG_WIDTH + 12u];
    if (!queue.count) return 0;
    u32 n = head_text(text);
    return xo_net_broadcast(frame, capacity, XO_NET_LOG_PORT, (const u8 *)text, n);
}

u32 xo_netlog_take(u8 *frame, u32 capacity) {
    char text[XO_NETLOG_WIDTH + 12u];
    if (!queue.count) return 0;
    u32 n = head_text(text);
    u32 length = xo_net_broadcast(frame, capacity, XO_NET_LOG_PORT, (const u8 *)text, n);
    if (!length) return 0;
    queue.first = (queue.first + 1u) % XO_NETLOG_LINES;
    queue.count--;
    queue.sequence++;
    return length;
}

/* 1 when `text` starts with `word` followed by the end or a space. */
static u32 starts(const u8 *text, u32 length, const char *word, u32 *after) {
    u32 n = 0;
    while (word[n]) {
        if (n >= length || text[n] != (u8)word[n]) return 0;
        ++n;
    }
    if (n < length && text[n] != ' ') return 0;
    *after = n;
    return 1;
}

u32 xo_command_allowed(u32 kind, u32 open) {
    if (kind == XO_COMMAND_NONE) return 0;
    return kind == XO_COMMAND_PING || open;     /* Closed: is it alive, nothing more. */
}

u32 xo_command_parse(const u8 *text, u32 length, struct xo_command *out) {
    u32 at = 0;
    if (!out) return XO_COMMAND_NONE;
    out->kind = XO_COMMAND_NONE;
    out->buttons = 0;
    out->milliseconds = 150;
    out->id = 0;
    if (!text || !length || length > XO_NET_COMMAND_MAX) return XO_COMMAND_NONE;
    if (text[0] == '#') {                           /* "#n " before the command. */
        u32 id = 0, digits = 0, i = 1;
        for (; i < length && text[i] >= '0' && text[i] <= '9' && digits < 8u; ++i, ++digits)
            id = id * 10u + (text[i] - '0');
        if (!digits || !id || i >= length || text[i] != ' ') return XO_COMMAND_NONE;
        out->id = id;
        text += i + 1u;
        length -= i + 1u;
        if (!length) return XO_COMMAND_NONE;
    }
    while (length && (text[length - 1u] == '\n' || text[length - 1u] == '\r' || text[length - 1u] == ' '))
        --length;                                   /* Trailing line end or spaces. */
    if (starts(text, length, "PING", &at) && at == length) out->kind = XO_COMMAND_PING;
    else if (starts(text, length, "TEXTE", &at) && at == length) out->kind = XO_COMMAND_TEXT;
    else if (starts(text, length, "INFO", &at) && at == length) out->kind = XO_COMMAND_INFO;
    else if (starts(text, length, "SON", &at) && at == length) out->kind = XO_COMMAND_SOUND;
    else if (starts(text, length, "USB", &at) && at == length) out->kind = XO_COMMAND_USB;
    else if (starts(text, length, "MANETTE", &at) && at < length) {
        /* One to four hexadecimal digits, then an optional duration in ms. */
        u32 digits = 0, value = 0;
        for (++at; at < length && text[at] != ' '; ++at, ++digits) {
            u8 ch = text[at];
            u32 digit = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10u
                        : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10u : 16u;
            if (digit > 15u || digits >= 4u) return XO_COMMAND_NONE;
            value = value * 16u + digit;
        }
        if (!digits) return XO_COMMAND_NONE;
        if (at < length) {
            u32 ms = 0, seen = 0;
            for (++at; at < length; ++at, ++seen) {
                if (text[at] < '0' || text[at] > '9' || seen >= 5u) return XO_COMMAND_NONE;
                ms = ms * 10u + (text[at] - '0');
            }
            if (!seen || !ms) return XO_COMMAND_NONE;
            out->milliseconds = ms > 5000u ? 5000u : ms;
        }
        out->buttons = value;
        out->kind = XO_COMMAND_PAD;
    }
    return out->kind;
}

u32 xo_netlog_usb_line(char *line, u32 controller, u32 port_number, u32 in_config, u32 offset,
                       const u8 *data, u32 count) {
    static const char digits[] = "0123456789ABCDEF";
    u32 n = 0;
    if (count > 32u) count = 32u;
    line[n++] = 'U';
    line[n++] = ' ';
    line[n++] = digits[controller % 10u];
    line[n++] = ' ';
    line[n++] = digits[port_number % 10u];
    line[n++] = ' ';
    line[n++] = in_config ? 'C' : 'D';
    if (in_config) {
        line[n++] = ' ';
        line[n++] = digits[offset / 100u % 10u];
        line[n++] = digits[offset / 10u % 10u];
        line[n++] = digits[offset % 10u];
    }
    line[n++] = ' ';
    for (u32 i = 0; i < count; ++i) {
        line[n++] = digits[data[i] >> 4];
        line[n++] = digits[data[i] & 15u];
    }
    line[n] = 0;
    return n;
}
