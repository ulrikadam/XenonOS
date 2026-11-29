#include "wifistore.h"

/* See include/wifistore.h. Layout: "XOWF", then one record of 65 bytes per
 * network: name length, name padded to 32 bytes, master key. */
#define HEADER 4u
#define RECORD 65u

static u32 valid(const u8 *p, u32 length) {
    if (!p || length < HEADER || p[0] != 'X' || p[1] != 'O' || p[2] != 'W' || p[3] != 'F') return 0;
    if ((length - HEADER) % RECORD || (length - HEADER) / RECORD > XO_WIFISTORE_NETWORKS) return 0;
    for (u32 at = HEADER; at < length; at += RECORD)
        if (!p[at] || p[at] > 32u) return 0;
    return 1;
}

u32 xo_wifistore_clear(u8 *payload) {
    if (!payload) return 0;
    for (u32 i = 0; i < XO_WIFISTORE_BYTES; ++i) payload[i] = 0;
    payload[0] = 'X';
    payload[1] = 'O';
    payload[2] = 'W';
    payload[3] = 'F';
    return HEADER;
}

u32 xo_wifistore_count(const u8 *payload, u32 length) {
    return valid(payload, length) ? (length - HEADER) / RECORD : 0;
}

/* Offset of the record of a network, or 0. */
static u32 locate(const u8 *p, u32 length, const u8 *name, u32 name_bytes) {
    if (!valid(p, length) || !name || !name_bytes || name_bytes > 32u) return 0;
    for (u32 at = HEADER; at < length; at += RECORD) {
        u32 same = p[at] == name_bytes;
        for (u32 i = 0; same && i < name_bytes; ++i)
            if (p[at + 1u + i] != name[i]) same = 0;
        if (same) return at;
    }
    return 0;
}

u32 xo_wifistore_find(const u8 *payload, u32 length, const u8 *name, u32 name_bytes, u8 key[32]) {
    u32 at = locate(payload, length, name, name_bytes);
    if (!at || !key) return 0;
    for (u32 i = 0; i < 32u; ++i) key[i] = payload[at + 33u + i];
    return 1;
}

u32 xo_wifistore_put(u8 *payload, u32 length, const u8 *name, u32 name_bytes, const u8 key[32]) {
    if (!payload || !name || !key || !name_bytes || name_bytes > 32u) return 0;
    if (!valid(payload, length)) length = xo_wifistore_clear(payload);
    u32 at = locate(payload, length, name, name_bytes);
    if (!at) {
        if ((length - HEADER) / RECORD == XO_WIFISTORE_NETWORKS) {      /* Full: the oldest leaves. */
            for (u32 i = HEADER; i + RECORD < length; ++i) payload[i] = payload[i + RECORD];
            length -= RECORD;
        }
        at = length;
        length += RECORD;
    }
    payload[at] = (u8)name_bytes;
    for (u32 i = 0; i < 32u; ++i) {
        payload[at + 1u + i] = i < name_bytes ? name[i] : 0;
        payload[at + 33u + i] = key[i];
    }
    return length;
}
