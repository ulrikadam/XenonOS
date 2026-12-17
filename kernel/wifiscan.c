#include "view.h"
#include "french.h"
#include "wifi.h"
#include "smp.h"
#include "crypto.h"
#include "usb.h"
#include "console.h"
#include "net.h"
#include "wpa.h"
#include "wifistore.h"

/* Wi-Fi study, step 4 (docs/WIFI.md): hearing the networks around.
 * Formats from the Linux mwifiex driver (fw.h, scan.c, sta_cmd.c): after
 * the firmware is started, the driver reads the module's characteristics,
 * turns its receiver on, then sends "legacy" scan commands of a few
 * channels each. The scan asked for here is PASSIVE on every channel: the
 * module listens to the beacons access points send by themselves and
 * transmits nothing.
 *
 * Privacy: the answers hold hardware addresses (the module's own, and those
 * of the neighbours' access points). They are used here to tell networks
 * apart and are wiped before returning: never shown, never logged. Network
 * names are shown on the screen only; the network log gets their length.
 */
#define TYPE_COMMAND 0xf00dfaceu
#define COMMAND_GET_HW_SPEC 0x0003u
#define COMMAND_SCAN 0x0006u
#define COMMAND_MAC_CONTROL 0x0028u
#define COMMAND_ANSWER 0x8000u
#define TLV_CHANNELS 0x0101u
#define TLV_PROBES 0x0102u
#define TLV_RATES 0x0001u
#define BSS_MODE_ANY 3u
#define SCAN_PASSIVE 0x01u
#define SCAN_NO_FILTER 0x02u
#define SCAN_HIDDEN_NAMES 0x10u
#define MAC_FILTER 0x00010013u          /* Receive on, transmit on, Ethernet II, dynamic bandwidth: as Linux. */
#define LISTEN_MS 200u                  /* Per channel: about two beacon periods. */
#define CHANNELS_PER_COMMAND 4u
#define FIRST_CHANNEL 1u
#define LAST_CHANNEL 13u
#define ANSWER_MAX 2052u                /* Type word and the driver's 2048-byte command buffer. */
#define PACKET 64u

/* What is kept about each access point of the list, beside what the page
 * shows: enough to ask for an association. Never shown, never logged. */
struct detail {
    u8 bssid[6];
    u8 timestamp[8], tsf[8];
    u32 capability, beacon_period;
    u32 rate_count;
    u8 rate[14];
    u8 group_cipher[4];
};

static u8 inbox[ANSWER_MAX + PACKET];
static u8 outbox[256];
static u8 frame[XO_USB_WIFI_FRAME + PACKET];
static struct detail heard[XO_WIFI_NETWORKS];   /* Same order as the networks of the scan. */
static struct xo_wifi_scan list;                /* The scan shown on the page. */
static u8 own[6];                               /* The module's hardware address, for the handshake. */
/* The lease of the link kept up (M101): renewed half way through. */
static struct xo_dhcp_client wifi_dhcp;
static u32 wifi_now;
static struct {
    u32 online, address;
    u8 bssid[6];
    u32 received, sent, failed, failure, logged;
    u32 misses;                             /* Sends failed in a row (M93). */
    u32 heard_at, quiet_sends, asked_at;    /* V1.41.1: the last frame, sends since, the module last asked. */
    u32 took, broken;                       /* V1.43.0: the last service took a frame; frames that were not whole. */
} link;
/* What the box's next group key needs (M102): kept while the link is up.
 * Secret: never printed or logged. */
static struct xo_wpa_group group_keys;
static u32 group_renewals, group_said;
static void (*frame_hook)(const u8 *frame, u32 length);         /* M103. */
static u32 link_losses;             /* M107: links lost by themselves (never one left on purpose). */

/* The link is gone: the keys kept for it go with it (M102). */
static void link_down(void) {
    link.online = 0;
    xo_wpa_group_forget(&group_keys);
}
static struct {
    u32 valid, name_bytes;
    u8 name[32], key[32];
} kept;                                         /* For the store, until the pages are left. */                                         /* The connection that stays up, if any. */
static u32 sequence;

static u32 get16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static u32 get32(const u8 *p) { return get16(p) | (get16(p + 2) << 16); }

static void put16(u8 *p, u32 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
}

static void put32(u8 *p, u32 value) {
    put16(p, value);
    put16(p + 2, value >> 16);
}

/* Throws away the rest of a message that cannot be used. */
static void drain(void) {
    u8 rest[PACKET];
    u32 got = PACKET;
    for (u32 i = 0; i < 64u && got == PACKET; ++i)
        if (xo_usb_wifi_receive(rest, PACKET, &got, 100)) break;
}

/* One whole message into `inbox`, packet by packet. A command answer says
 * its own length; anything else ends with a packet that is not full.
 * Returns 0 (with *bytes), 1 when nothing came, 2 when the message is
 * inconsistent or too long, otherwise the transfer's failure code. */
static u32 read_message(u32 limit_ms, u32 *bytes) {
    u32 got = 0, total = 0;
    *bytes = 0;
    u32 code = xo_usb_wifi_receive(inbox, PACKET, &got, limit_ms);
    if (code) return code;
    u32 have = got;
    if (got == PACKET && get32(inbox) == TYPE_COMMAND) {
        total = 4u + get16(inbox + 6);
        if (total < PACKET || total > ANSWER_MAX) {
            drain();
            return 2;
        }
    }
    while (got == PACKET && (!total || have < total)) {
        if (have + PACKET > sizeof(inbox)) {
            drain();
            return 2;
        }
        code = xo_usb_wifi_receive(inbox + have, PACKET, &got, 500);
        if (code == 1u) {
            if (total) return 2;            /* Announced bytes never came. */
            break;
        }
        if (code) return code;
        have += got;
    }
    if (total && have != total) return 2;
    *bytes = have;
    return 0;
}

/* Sends the command whose `body_bytes` are already at outbox + 12, then
 * waits for its answer, skipping the events that may come first. Returns 0
 * with the answer in `inbox`, or 1 with the outcome set. */
static u32 command(struct xo_wifi_scan *out, u32 id, u32 body_bytes, u32 limit_ms, u32 *bytes) {
    sequence = sequence % 255u + 1u;
    put32(outbox, TYPE_COMMAND);
    put16(outbox + 4, id);
    put16(outbox + 6, 8u + body_bytes);
    put16(outbox + 8, sequence);
    put16(outbox + 10, 0);
    u32 code = xo_usb_wifi_send(outbox, 12u + body_bytes, 1000);
    if (code) {
        out->code = code;
        out->outcome = XO_WIFI_SCAN_SEND;
        return 1;
    }
    for (u32 others = 0; others < 8u; ++others) {
        code = read_message(limit_ms, bytes);
        if (code == 1u) break;
        if (code) {
            out->code = code;
            out->outcome = code == 2u ? XO_WIFI_SCAN_MALFORMED : XO_WIFI_SCAN_RECEIVE;
            return 1;
        }
        if (*bytes >= 12u && get32(inbox) == TYPE_COMMAND && get16(inbox + 4) == (id | COMMAND_ANSWER)
            && (get16(inbox + 8) & 0xffu) == sequence)
            return 0;
    }
    out->outcome = XO_WIFI_SCAN_SILENT;
    return 1;
}

/* One access point as the firmware reports it: hardware address (6 bytes),
 * signal (1), time stamp (8), beacon period (2), capabilities (2), then the
 * beacon's information elements. */
static u32 same4(const u8 *a, u32 b0, u32 b1, u32 b2, u32 b3) {
    return a[0] == b0 && a[1] == b1 && a[2] == b2 && a[3] == b3;
}

/* A WPA2 (RSN) element: is CCMP offered for our frames, with a passphrase?
 * Layout: version, group cipher, pairwise count and list, key management
 * count and list. */
static u32 rsn_fits(const u8 *body, u32 length, u8 group[4]) {
    u32 ccmp = 0, psk = 0;
    if (length < 8u || get16(body) != 1u) return 0;
    for (u32 i = 0; i < 4u; ++i) group[i] = body[2 + i];
    u32 count = get16(body + 6), at = 8;
    if (count > 8u || at + count * 4u + 2u > length) return 0;
    for (u32 i = 0; i < count; ++i, at += 4)
        if (same4(body + at, 0x00, 0x0f, 0xac, 0x04)) ccmp = 1;
    count = get16(body + at);
    at += 2;
    if (count > 8u || at + count * 4u > length) return 0;
    for (u32 i = 0; i < count; ++i, at += 4)
        if (same4(body + at, 0x00, 0x0f, 0xac, 0x02)) psk = 1;
    /* The group cipher must be one the firmware handles: CCMP or TKIP. */
    return ccmp && psk && (same4(group, 0x00, 0x0f, 0xac, 0x04) || same4(group, 0x00, 0x0f, 0xac, 0x02));
}

static void access_point(struct xo_wifi_scan *out, const u8 *b, u32 bytes, const u8 *tsf) {
    static const u8 ours[12] = {0x02, 0x04, 0x0b, 0x0c, 0x12, 0x16, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6c};
    if (bytes < 19u) return;
    u32 signal = b[6], capability = get16(b + 17);
    u32 channel = 0, rsn = 0, wpa = 0, named = 0, name_bytes = 0, fits = 0, rate_count = 0;
    u8 group[4] = {0, 0, 0, 0}, rate[14];
    const u8 *name = 0, *element = b + 19;
    for (u32 left = bytes - 19u; left >= 2u;) {
        u32 id = element[0], length = element[1];
        if (length > left - 2u) break;
        if (id == 0u && !named && length <= 32u) {
            named = 1;
            name = element + 2;
            name_bytes = length;
        } else if (id == 3u && length >= 1u) {
            channel = element[2];
        } else if (id == 48u) {
            rsn = 1;
            fits = rsn_fits(element + 2, length, group);
        } else if (id == 1u || id == 50u) {
            /* Rates the access point supports and the module has (the top
             * bit marks a "basic" rate and is kept, as Linux does). */
            for (u32 i = 0; i < length; ++i)
                for (u32 k = 0; k < sizeof(ours); ++k)
                    if ((element[2 + i] & 0x7fu) == ours[k] && rate_count < sizeof(rate))
                        rate[rate_count++] = element[2 + i];
        } else if (id == 221u && length >= 4u && element[2] == 0x00 && element[3] == 0x50
                   && element[4] == 0xf2 && element[5] == 0x01) {
            wpa = 1;
        }
        element += 2u + length;
        left -= 2u + length;
    }
    u32 blank = 1;                          /* A hidden name is empty or all zeros. */
    for (u32 i = 0; i < name_bytes; ++i)
        if (name[i]) blank = 0;
    if (blank) name_bytes = 0;

    u32 at = 0;
    for (; at < out->count; ++at) {
        u32 same = 1;
        for (u32 i = 0; i < 6u; ++i)
            if (heard[at].bssid[i] != b[i]) same = 0;
        if (same) break;
    }
    if (at == out->count) {
        out->seen++;
        if (out->count == XO_WIFI_NETWORKS) return;
        for (u32 i = 0; i < 6u; ++i) heard[at].bssid[i] = b[i];
        out->count++;
    } else if (signal >= out->network[at].signal) {
        return;                             /* Already known, and not heard better. */
    }
    struct xo_wifi_network *n = &out->network[at];
    n->channel = channel;
    n->signal = signal;
    n->security = rsn ? XO_WIFI_SEC_WPA2 : wpa ? XO_WIFI_SEC_WPA
                : (capability & 0x10u) ? XO_WIFI_SEC_WEP : XO_WIFI_SEC_OPEN;
    n->name_bytes = name_bytes;
    for (u32 i = 0; i < 32u; ++i) n->name[i] = i < name_bytes ? name[i] : 0;
    n->joinable = fits && name_bytes && channel && rate_count;
    struct detail *d = &heard[at];
    for (u32 i = 0; i < 8u; ++i) {
        d->timestamp[i] = b[7 + i];
        d->tsf[i] = tsf ? tsf[i] : 0;
    }
    d->capability = capability;
    d->beacon_period = get16(b + 15);
    d->rate_count = rate_count;
    for (u32 i = 0; i < sizeof(d->rate); ++i) d->rate[i] = i < rate_count ? rate[i] : 0;
    for (u32 i = 0; i < 4u; ++i) d->group_cipher[i] = group[i];
}

/* The answer to a scan command: a count of access points, their total size,
 * then each one preceded by its own size. Every length is checked against
 * what was actually received. */
static void scan_answer(struct xo_wifi_scan *out, u32 bytes) {
    if (bytes < 15u) return;
    u32 left = get16(inbox + 12), sets = inbox[14];
    const u8 *p = inbox + 15;
    if (left > bytes - 15u) left = bytes - 15u;
    /* After the access points: optional records, among them one 8-byte
     * firmware time stamp per access point (type 0113), wanted back by the
     * association command. */
    const u8 *stamps = 0;
    u32 stamp_bytes = 0;
    for (u32 at = 15u + left; at + 4u <= bytes;) {
        u32 kind = get16(inbox + at), size = get16(inbox + at + 2);
        if (size > bytes - at - 4u) break;
        if (kind == 0x0113u) {
            stamps = inbox + at + 4;
            stamp_bytes = size;
        }
        at += 4u + size;
    }
    for (u32 i = 0; i < sets && left >= 2u; ++i) {
        u32 size = get16(p);
        p += 2;
        left -= 2u;
        if (!size || size > left) break;
        access_point(out, p, size, (i + 1u) * 8u <= stamp_bytes ? stamps + i * 8u : 0);
        p += size;
        left -= size;
    }
}

static void wipe(void) {
    for (u32 i = 0; i < sizeof(inbox); ++i) inbox[i] = 0;
    for (u32 i = 0; i < sizeof(frame); ++i) frame[i] = 0;
}

void xo_wifi_forget(void) {
    wipe();
    xo_view_drop();                             /* M125: the names drawn go too. */
    for (u32 i = 0; i < sizeof(heard); ++i) ((u8 *)heard)[i] = 0;
    for (u32 i = 0; i < sizeof(list); ++i) ((u8 *)&list)[i] = 0;
    if (!link.online)                           /* The link still needs our address. */
        for (u32 i = 0; i < sizeof(own); ++i) own[i] = 0;
    {
        volatile u8 *p = (volatile u8 *)&kept;
        for (u32 i = 0; i < sizeof(kept); ++i) p[i] = 0;
    }
}

u32 xo_wifi_kept(u8 name[32], u32 *name_bytes, u8 key[32]) {
    if (!kept.valid || !name || !name_bytes || !key) return 0;
    for (u32 i = 0; i < 32u; ++i) {
        name[i] = kept.name[i];
        key[i] = kept.key[i];
    }
    *name_bytes = kept.name_bytes;
    return 1;
}

static u32 finish(struct xo_wifi_scan *out) {
    wipe();
    return out->outcome;
}

static u32 only_channel;                        /* V1.60.0: 0, every channel. */

u32 xo_wifi_scan(struct xo_wifi_scan *out) {
    static struct xo_wifi_probe probe;
    u32 bytes = 0;
    if (!out) return XO_WIFI_SCAN_MODULE;
    for (u32 i = 0; i < sizeof(*out); ++i) ((u8 *)out)[i] = 0;
    xo_wifi_disconnect();                       /* Listening on other channels would break the link. */
    wipe();
    for (u32 i = 0; i < sizeof(heard); ++i) ((u8 *)heard)[i] = 0;

    /* Stage 0: the firmware must run (started here if the boot program answers). */
    u32 module = xo_wifi_probe(&probe, 1);
    if (module != XO_WIFI_OK) {
        out->code = module;
        out->outcome = XO_WIFI_SCAN_MODULE;
        return finish(out);
    }

    /* Stage 1: characteristics. Linux sends this first; the answer also
     * holds the module's hardware address, erased at once. */
    out->stage = 1;
    for (u32 i = 0; i < 63u; ++i) outbox[12 + i] = 0;
    for (u32 i = 0; i < 6u; ++i) outbox[12 + 8 + i] = 0xff;
    if (command(out, COMMAND_GET_HW_SPEC, 63, 2000, &bytes)) return finish(out);
    for (u32 i = 20; i < 26u && i < bytes; ++i) {
        own[i - 20u] = inbox[i];                /* Kept here only, until xo_wifi_forget. */
        inbox[i] = 0;
    }
    if (bytes >= 50u && !get16(inbox + 10)) {
        out->info = 1;
        out->hardware = get16(inbox + 12);
        out->version = get16(inbox + 14);
        out->region = get16(inbox + 26);
        out->antennas = get16(inbox + 28);
        out->release = get32(inbox + 30);
        out->capabilities = get32(inbox + 46);
    }

    /* Stage 2: receiver on, with the value Linux uses. */
    out->stage = 2;
    put32(outbox + 12, MAC_FILTER);
    if (command(out, COMMAND_MAC_CONTROL, 4, 2000, &bytes)) return finish(out);
    out->filter_result = get16(inbox + 10);

    /* Stage 3: listen, a few channels per command. */
    out->stage = 3;
    /* V1.60.0: one channel only when asked (xo_wifi_auto, the access point kept: its channel first). */
    u32 lowest = only_channel ? only_channel : FIRST_CHANNEL, highest = only_channel ? only_channel : LAST_CHANNEL;
    for (u32 first = lowest; first <= highest; first += CHANNELS_PER_COMMAND) {
        u32 count = highest + 1u - first;
        if (count > CHANNELS_PER_COMMAND) count = CHANNELS_PER_COMMAND;
        u8 *p = outbox + 12;
        *p++ = BSS_MODE_ANY;
        for (u32 i = 0; i < 6u; ++i) *p++ = 0;              /* No particular access point. */
        put16(p, TLV_PROBES);
        put16(p + 2, 2);
        put16(p + 4, 1);
        p += 6;
        put16(p, TLV_CHANNELS);
        put16(p + 2, 7u * count);
        p += 4;
        for (u32 i = 0; i < count; ++i) {
            p[0] = 0;                                       /* 2.4 GHz. */
            p[1] = (u8)(first + i);
            p[2] = SCAN_PASSIVE | SCAN_NO_FILTER | SCAN_HIDDEN_NAMES;
            put16(p + 3, 0);
            put16(p + 5, LISTEN_MS);
            p += 7;
        }
        static const u8 rates[12] = {0x02, 0x04, 0x0b, 0x0c, 0x12, 0x16, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6c};
        put16(p, TLV_RATES);
        put16(p + 2, sizeof(rates));
        for (u32 i = 0; i < sizeof(rates); ++i) p[4 + i] = rates[i];
        p += 4u + sizeof(rates);
        if (command(out, COMMAND_SCAN, (u32)(p - (outbox + 12)), count * LISTEN_MS + 3000u, &bytes))
            return finish(out);
        if (get16(inbox + 10)) {
            out->code = get16(inbox + 10);
            out->outcome = XO_WIFI_SCAN_REFUSED;
            return finish(out);
        }
        out->commands++;
        out->answer_bytes += bytes;
        scan_answer(out, bytes);
    }

    /* Strongest first (a smaller number is a stronger signal). */
    for (u32 i = 1; i < out->count; ++i)
        for (u32 k = i; k && out->network[k].signal < out->network[k - 1].signal; --k) {
            /* Byte by byte: the kernel has no memcpy for a structure copy. */
            u8 *a = (u8 *)&out->network[k], *b = (u8 *)&out->network[k - 1];
            for (u32 n = 0; n < sizeof(struct xo_wifi_network); ++n) {
                u8 swap = a[n];
                a[n] = b[n];
                b[n] = swap;
            }
            a = (u8 *)&heard[k];                /* Its details follow it. */
            b = (u8 *)&heard[k - 1];
            for (u32 n = 0; n < sizeof(struct detail); ++n) {
                u8 swap = a[n];
                a[n] = b[n];
                b[n] = swap;
            }
        }
    out->outcome = XO_WIFI_SCAN_OK;
    return finish(out);
}

/* ---- on the screen and in the log ---- */

struct text {
    char s[XO_NETLOG_WIDTH];
    u32 n;
};

static void add(struct text *t, const char *text) {
    while (*text && t->n < sizeof(t->s) - 1u) t->s[t->n++] = *text++;
    t->s[t->n] = 0;
}

static void add_dec(struct text *t, u32 value, u32 digits) {
    char buffer[10];
    u32 n = 0;
    do {
        buffer[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && n < sizeof(buffer));
    while (n < digits && n < sizeof(buffer)) buffer[n++] = '0';
    while (n && t->n < sizeof(t->s) - 1u) t->s[t->n++] = buffer[--n];
    t->s[t->n] = 0;
}

static void add_hex(struct text *t, u32 value, u32 digits) {
    for (u32 shift = digits * 4u; shift && t->n < sizeof(t->s) - 1u;) {
        shift -= 4;
        t->s[t->n++] = "0123456789ABCDEF"[(value >> shift) & 15u];
    }
    t->s[t->n] = 0;
}

static const char *security_name(u32 security) {
    return security == XO_WIFI_SEC_WPA2 ? "WPA2" : security == XO_WIFI_SEC_WPA ? "WPA"
         : security == XO_WIFI_SEC_WEP ? "WEP" : "OUVERT";
}

/* What happened, for the network log: no name, no address. */
static void log_scan(const struct xo_wifi_scan *scan) {
    struct text t;
    if (scan->info) {
        t.n = 0;
        add(&t, "WIFI : MICROLOGICIEL ");
        add_dec(&t, (scan->release >> 16) & 0xffu, 1);
        add(&t, ".");
        add_dec(&t, (scan->release >> 8) & 0xffu, 1);
        add(&t, ".");
        add_dec(&t, scan->release & 0xffu, 1);
        add(&t, ".P");
        add_dec(&t, scan->release >> 24, 1);
        add(&t, " CAPACITES ");
        add_hex(&t, scan->capabilities, 8);
        add(&t, " REGION ");
        add_hex(&t, scan->region, 4);
        add(&t, " ANTENNES ");
        add_dec(&t, scan->antennas, 1);
        xo_netlog_line(t.s);
    }
    if (scan->stage >= 3u || (scan->stage == 2u && !scan->outcome)) {
        t.n = 0;
        add(&t, "WIFI : RECEPTION, RESULTAT ");
        add_hex(&t, scan->filter_result, 4);
        xo_netlog_line(t.s);
    }
    t.n = 0;
    if (scan->outcome) {
        add(&t, "WIFI : ECHEC ");
        add_dec(&t, scan->outcome, 1);
        add(&t, " A L'ETAPE ");
        add_dec(&t, scan->stage, 1);
        add(&t, ", CODE ");
        add_hex(&t, scan->code, 8);
        add(&t, ", APRES ");
        add_dec(&t, scan->commands, 1);
        add(&t, " COMMANDES");
        xo_netlog_line(t.s);
        return;
    }
    add(&t, "WIFI : ECOUTE, ");
    add_dec(&t, scan->commands, 1);
    add(&t, " COMMANDES, ");
    add_dec(&t, scan->answer_bytes, 1);
    add(&t, " OCTETS, ");
    add_dec(&t, scan->seen, 1);
    add(&t, " RESEAUX");
    xo_netlog_line(t.s);
    for (u32 i = 0; i < scan->count; ++i) {
        const struct xo_wifi_network *n = &scan->network[i];
        t.n = 0;
        add(&t, "WIFI : CANAL ");
        add_dec(&t, n->channel, 2);
        add(&t, "  -");
        add_dec(&t, n->signal, 2);
        add(&t, " DBM  ");
        add(&t, security_name(n->security));
        add(&t, n->name_bytes ? "  NOM DE " : "  NOM CACHE");
        if (n->name_bytes) {
            add_dec(&t, n->name_bytes, 1);
            add(&t, " OCTETS");
        }
        xo_netlog_line(t.s);
    }
}

/* The page must not scroll: nine lines around the list, one for the cursor. */
static u32 rows_shown(void) {
    u32 rows = xo_console_rows();
    return rows < 11u ? 1u : rows - 10u > 14u ? 14u : rows - 10u;
}

u32 xo_wifi_listed(void) {
    u32 shown = rows_shown();
    return list.outcome ? 0 : list.count < shown ? list.count : shown;
}

void xo_wifi_list_draw(u32 selection) {
    u32 shown = rows_shown();
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("RESEAUX WIFI\n\n");
    if (list.outcome) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LA RECHERCHE N'A PAS ABOUTI.\n");
        xo_console_puts("ECHEC ");
        xo_console_dec(list.outcome);
        xo_console_puts(" A L'ETAPE ");
        xo_console_dec(list.stage);
        xo_console_puts(", CODE ");
        xo_console_hex(list.code);
        xo_console_putc('\n');
    } else if (!list.count) {
        xo_console_color(XO_AMBER);
        xo_console_puts("AUCUN RESEAU ENTENDU.\n");
    } else {
        xo_console_color(XO_GREY);
        xo_console_puts("  NOM                               CANAL  SIGNAL    SECURITE\n");
        for (u32 i = 0; i < list.count && i < shown; ++i) {
            const struct xo_wifi_network *n = &list.network[i];
            xo_console_color(XO_TITLE);
            xo_console_puts(i == selection ? "> " : "  ");
            xo_console_color(XO_WHITE);
            if (n->name_bytes) {
                for (u32 k = 0; k < 32u; ++k) xo_console_putc(k < n->name_bytes ? (char)n->name[k] : ' ');
            } else {
                xo_console_color(XO_GREY);
                xo_console_puts("(NOM CACHE)                     ");
                xo_console_color(XO_WHITE);
            }
            xo_console_puts("   ");
            if (n->channel < 10u) xo_console_putc('0');
            xo_console_dec(n->channel);
            xo_console_puts("    -");
            xo_console_dec(n->signal);
            xo_console_puts(n->signal < 100u ? " DBM   " : " DBM  ");
            xo_console_puts(security_name(n->security));
            xo_console_putc('\n');
        }
        if (list.seen > shown) {
            xo_console_color(XO_GREY);
            xo_console_puts("ET ");
            xo_console_dec(list.seen - shown);
            xo_console_puts(" AUTRES\n");
        }
    }
    xo_console_color(XO_GREY);
    xo_console_puts("\nECOUTE SEULE : LE MODULE N'A RIEN EMIS.\n");
    xo_console_puts(xo_wifi_listed() ? "CROIX : CHOISIR   A : SE CONNECTER   X : ESSAI SANS MOT DE PASSE\n"
                    : "\n");
    xo_console_puts("\nB : RETOUR AU MENU\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    /* M125: the page's description; the names as they are (wiped with the list). */
    xo_view_begin(XO_VIEW_LIST, XO_ICON_WIFI, "R\xe9seaux Wi-Fi");
    xo_view_place("\xc9" "coute seule : le module n'a rien \xe9mis.");
    xo_view_empty(list.outcome ? "La recherche n'a pas abouti" : "Aucun r\xe9seau entendu");
    for (u32 i = 0; !list.outcome && i < list.count && i < shown && i < XO_VIEW_ROWS; ++i) {
        const struct xo_wifi_network *n = &list.network[i];
        char name[33], detail[32], security[16];
        u32 k = 0;
        for (; k < n->name_bytes && k < 32u; ++k) name[k] = n->name[k] >= 0x20u && n->name[k] != 0x7fu ? (char)n->name[k] : '?';
        name[k] = 0;
        if (!n->name_bytes) {
            const char *hidden = "(nom cach\xe9)";
            for (k = 0; hidden[k]; ++k) name[k] = hidden[k];
            name[k] = 0;
        }
        xo_french_line(security_name(n->security), security, sizeof(security), 1);
        u32 d = 0;
        detail[d++] = 'C';
        detail[d++] = 'a';
        detail[d++] = 'n';
        detail[d++] = 'a';
        detail[d++] = 'l';
        detail[d++] = ' ';
        if (n->channel >= 10u) detail[d++] = (char)('0' + n->channel / 10u % 10u);
        detail[d++] = (char)('0' + n->channel % 10u);
        detail[d++] = ' ';
        detail[d++] = (char)0xb7;
        detail[d++] = ' ';
        detail[d++] = '-';
        if (n->signal >= 100u) detail[d++] = (char)('0' + n->signal / 100u % 10u);
        if (n->signal >= 10u) detail[d++] = (char)('0' + n->signal / 10u % 10u);
        detail[d++] = (char)('0' + n->signal % 10u);
        detail[d++] = ' ';
        detail[d++] = 'd';
        detail[d++] = 'B';
        detail[d++] = 'm';
        detail[d++] = ' ';
        detail[d++] = (char)0xb7;
        detail[d++] = ' ';
        for (k = 0; security[k] && d + 1u < sizeof(detail); ++k) detail[d++] = security[k];
        detail[d] = 0;
        xo_view_row(security_name(n->security)[0] != 'O' ? XO_ICON_LOCK : XO_ICON_WIFI, name, detail, i == selection ? XO_VIEW_CHOSEN : 0u);
        for (k = 0; k < sizeof(name); ++k) ((volatile char *)name)[k] = 0;
    }
    if (xo_wifi_listed()) {
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Se connecter");
        xo_view_key(XO_BUTTON_X, "Essai sans mot de passe");
    }
    xo_view_key(XO_BUTTON_B, "Retour au menu");
}

u32 xo_wifi_scan_page(void) {
    u32 outcome = xo_wifi_scan(&list);
    log_scan(&list);
    xo_wifi_list_draw(0);
    return outcome;
}

/* ---- Association test ---- */

#define COMMAND_ASSOCIATE 0x0012u
#define COMMAND_DEAUTHENTICATE 0x0024u
#define TLV_AUTH_TYPE 0x011fu
#define TLV_TIME_STAMPS 0x0113u
#define TYPE_EVENT 0xbeeffaceu

/* One whole frame from the data pipe into `frame`. It starts with the
 * firmware's receive header, which says where the frame is and how long.
 * Returns 0 with the offset and length of the frame, 1 when nothing came,
 * 2 when the header lies, otherwise the transfer's failure code. */
static u32 frame_rest(u32 got, u32 *offset, u32 *length);

static u32 read_frame(u32 limit_ms, u32 *offset, u32 *length) {
    u32 got = 0;
    u32 code = xo_usb_wifi_data_receive(frame, PACKET, &got, limit_ms);
    if (code) return code;
    return frame_rest(got, offset, length);
}

/* The first packet of a frame is in `frame` (`got` bytes): reads the rest. */
static u32 frame_rest(u32 got, u32 *offset, u32 *length) {
    u32 code;
    u32 have = got;
    if (have < 8u) return 2;
    *length = get16(frame + 2);
    *offset = get16(frame + 4);
    u32 total = *offset + *length;
    if (*offset < 8u || total > XO_USB_WIFI_FRAME) {
        for (u32 i = 0; i < 64u && got == PACKET; ++i)
            if (xo_usb_wifi_data_receive(frame, PACKET, &got, 100)) break;
        return 2;
    }
    while (got == PACKET && have < total) {
        code = xo_usb_wifi_data_receive(frame + have, PACKET, &got, 500);
        if (code == 1u) return 2;
        if (code) return code;
        have += got;
    }
    return have < total ? 2u : 0u;
}

static void take_command_failure(struct xo_wifi_join *out, const struct xo_wifi_scan *from) {
    out->code = from->code;
    out->outcome = from->outcome == XO_WIFI_SCAN_SEND ? XO_WIFI_JOIN_SEND
                 : from->outcome == XO_WIFI_SCAN_RECEIVE ? XO_WIFI_JOIN_RECEIVE
                 : from->outcome == XO_WIFI_SCAN_MALFORMED ? XO_WIFI_JOIN_MALFORMED : XO_WIFI_JOIN_SILENT;
}

static struct xo_wifi_scan failure;             /* Only its outcome and code are used. */

/* The first part of both tests: asks for the association. Returns 0 when
 * the access point accepted, otherwise the outcome it has set. */
static u32 associate(u32 row, struct xo_wifi_join *out) {
    u32 bytes = 0;
    for (u32 i = 0; i < sizeof(*out); ++i) ((u8 *)out)[i] = 0;
    if (row >= xo_wifi_listed() || !list.network[row].joinable) return out->outcome = XO_WIFI_JOIN_UNFIT;
    const struct xo_wifi_network *n = &list.network[row];
    const struct detail *d = &heard[row];

    /* The association command, as the Linux driver builds it for a network
     * without 802.11n: fixed part, then records. */
    u8 *p = outbox + 12;
    for (u32 i = 0; i < 6u; ++i) *p++ = d->bssid[i];
    put16(p, d->capability & 0x25ffu);          /* The bits Linux keeps. */
    put16(p + 2, 10);                           /* Listen interval. */
    put16(p + 4, d->beacon_period);
    p[6] = 0;
    p += 7;
    put16(p, 0);                                /* Network name. */
    put16(p + 2, n->name_bytes);
    for (u32 i = 0; i < n->name_bytes; ++i) p[4 + i] = n->name[i];
    p += 4u + n->name_bytes;
    put16(p, 3);                                /* Channel. */
    put16(p + 2, 1);
    p[4] = (u8)n->channel;
    p += 5;
    put16(p, 4);                                /* Contention-free parameters: none. */
    put16(p + 2, 6);
    for (u32 i = 0; i < 6u; ++i) p[4 + i] = 0;
    p += 10;
    put16(p, TLV_RATES);
    put16(p + 2, d->rate_count);
    for (u32 i = 0; i < d->rate_count; ++i) p[4 + i] = d->rate[i];
    p += 4u + d->rate_count;
    put16(p, TLV_AUTH_TYPE);                    /* Open system authentication. */
    put16(p + 2, 2);
    put16(p + 4, 0);
    p += 6;
    put16(p, TLV_CHANNELS);
    put16(p + 2, 7);
    p[4] = 0;                                   /* 2.4 GHz. */
    p[5] = (u8)n->channel;
    for (u32 i = 6; i < 11u; ++i) p[i] = 0;
    p += 11;
    /* Our security offer: WPA2, the access point's group cipher, CCMP for
     * our own frames, a shared passphrase. The same bytes must be repeated
     * later in the second message of the handshake. */
    static const u8 offer_tail[14] = {0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x02,
                                      0x00, 0x00};
    put16(p, 48);
    put16(p + 2, 20);
    put16(p + 4, 1);
    for (u32 i = 0; i < 4u; ++i) p[6 + i] = d->group_cipher[i];
    for (u32 i = 0; i < sizeof(offer_tail); ++i) p[10 + i] = offer_tail[i];
    p += 24;
    put16(p, TLV_TIME_STAMPS);
    put16(p + 2, 16);
    for (u32 i = 0; i < 8u; ++i) {
        p[4 + i] = d->tsf[i];
        p[12 + i] = d->timestamp[i];
    }
    p += 20;
    failure.outcome = failure.code = 0;
    if (command(&failure, COMMAND_ASSOCIATE, (u32)(p - (outbox + 12)), 10000, &bytes)) {
        take_command_failure(out, &failure);
        wipe();
        return out->outcome;
    }
    out->answered = 1;
    if (bytes >= 18u) {
        out->capability = get16(inbox + 12);
        out->status = get16(inbox + 14);
        out->identifier = get16(inbox + 16) & 0x3fffu;
    } else {
        out->status = 0xffffu;
    }
    if (out->status) {
        out->outcome = XO_WIFI_JOIN_REFUSED;
        wipe();
        return out->outcome;
    }
    return 0;
}

/* What a received frame carries: its type and where its contents start.
 * The firmware delivers the 802.3 form (length, then an LLC/SNAP header)
 * or plain Ethernet II. */
static const u8 *contents(const u8 *f, u32 *length, u32 *ethertype) {
    if (*length >= 22u && f[14] == 0xaa && f[15] == 0xaa && f[16] == 0x03 && !f[17] && !f[18] && !f[19]) {
        *ethertype = ((u32)f[20] << 8) | f[21];
        *length -= 22u;
        return f + 22;
    }
    if (*length >= 14u) {
        *ethertype = ((u32)f[12] << 8) | f[13];
        *length -= 14u;
        return f + 14;
    }
    *ethertype = 0;
    return 0;
}

/* Tells an access point we leave. */
static void farewell(const u8 *bssid, struct xo_wifi_join *out) {
    u32 bytes = 0;
    for (u32 i = 0; i < 6u; ++i) outbox[12 + i] = bssid[i];
    put16(outbox + 18, 3);                      /* Reason: leaving. */
    failure.outcome = failure.code = 0;
    if (!command(&failure, COMMAND_DEAUTHENTICATE, 8, 3000, &bytes)) {
        out->left = 1;
        out->left_result = get16(inbox + 10);
    }
}

static void leave(u32 row, struct xo_wifi_join *out) { farewell(heard[row].bssid, out); }

u32 xo_wifi_online(void) { return link.online; }

void xo_wifi_disconnect(void) {
    static struct xo_wifi_join left;
    if (!link.online) return;
    link_down();
    farewell(link.bssid, &left);
    xo_netlog_line(left.left && !left.left_result ? "WIFI : DECONNECTE" : "WIFI : DECONNEXION NON CONFIRMEE");
    for (u32 i = 0; i < sizeof(link); ++i) ((u8 *)&link)[i] = 0;
    xo_dhcp_stop(&wifi_dhcp);
    wipe();
}

u32 xo_wifi_join(u32 row, struct xo_wifi_join *out) {
    u32 bytes = 0;
    if (!out) return XO_WIFI_JOIN_UNFIT;
    if (associate(row, out)) return out->outcome;

    /* Associated. The access point now starts the key exchange on its own:
     * its first message needs no secret to be received. Five seconds. */
    for (u32 turn = 0; turn < 50u && !out->frames; ++turn) {
        u32 offset = 0, length = 0;
        u32 code = read_frame(50, &offset, &length);
        if (code > 2u) {
            out->code = code;
            out->outcome = XO_WIFI_JOIN_RECEIVE;
            break;
        }
        if (!code) {
            out->frames++;
            out->frame_bytes = length;
            const u8 *payload = contents(frame + offset, &length, &out->ethertype);
            if (payload && out->ethertype == 0x888eu && length >= 4u) {
                out->eapol = 1;
                out->eapol_type = payload[1];
                if (payload[1] == 3u && length >= 99u) {        /* A key message. */
                    out->key_info = ((u32)payload[5] << 8) | payload[6];
                    out->key_data_bytes = ((u32)payload[97] << 8) | payload[98];
                }
            }
        }
        if (!read_message(50, &bytes) && bytes >= 8u && get32(inbox) == TYPE_EVENT
            && out->events < XO_WIFI_JOIN_EVENTS)
            out->event[out->events++] = get32(inbox + 4) & 0xffffu;
    }
    if (!out->outcome) out->outcome = out->frames ? XO_WIFI_JOIN_OK : XO_WIFI_JOIN_NO_FRAME;

    /* Leave properly: the access point is told, whatever happened above. */
    leave(row, out);
    wipe();
    return out->outcome;
}

static void log_left(const struct xo_wifi_join *join) {
    struct text t;
    t.n = 0;
    add(&t, join->left ? "WIFI : DECONNEXION, RESULTAT " : "WIFI : DECONNEXION SANS REPONSE");
    if (join->left) add_hex(&t, join->left_result, 4);
    xo_netlog_line(t.s);
}

/* `brief`: only how the association went. */
static void log_join(const struct xo_wifi_join *join, u32 brief) {
    struct text t;
    t.n = 0;
    if (join->answered) {
        add(&t, "WIFI : ASSOCIATION, RESULTAT ");
        add_hex(&t, join->status, 4);
        add(&t, ", CAPACITES ");
        add_hex(&t, join->capability, 4);
        add(&t, ", IDENTIFIANT ");
        add_dec(&t, join->identifier, 1);
    } else {
        add(&t, "WIFI : ASSOCIATION, ECHEC ");
        add_dec(&t, join->outcome, 1);
        add(&t, ", CODE ");
        add_hex(&t, join->code, 8);
    }
    xo_netlog_line(t.s);
    if (brief || !join->answered || join->status) return;
    t.n = 0;
    add(&t, "WIFI : EVENEMENTS");
    for (u32 i = 0; i < join->events; ++i) {
        add(&t, " ");
        add_hex(&t, join->event[i], 4);
    }
    if (!join->events) add(&t, " AUCUN");
    xo_netlog_line(t.s);
    t.n = 0;
    if (join->frames) {
        add(&t, "WIFI : TRAME DE ");
        add_dec(&t, join->frame_bytes, 1);
        add(&t, " OCTETS, TYPE ");
        add_hex(&t, join->ethertype, 4);
        if (join->eapol) {
            add(&t, ", EAPOL ");
            add_dec(&t, join->eapol_type, 1);
            add(&t, ", INFO ");
            add_hex(&t, join->key_info, 4);
            add(&t, ", DONNEES ");
            add_dec(&t, join->key_data_bytes, 1);
        }
    } else {
        add(&t, "WIFI : AUCUNE TRAME RECUE, CODE ");
        add_hex(&t, join->code, 8);
    }
    xo_netlog_line(t.s);
    log_left(join);
}

u32 xo_wifi_join_page(u32 row) {
    static struct xo_wifi_join join;
    u32 outcome = xo_wifi_join(row, &join);
    log_join(&join, 0);
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("ESSAI D'ASSOCIATION\n\n");
    xo_console_color(XO_WHITE);
    if (row < list.count)
        for (u32 k = 0; k < list.network[row].name_bytes; ++k) xo_console_putc((char)list.network[row].name[k]);
    xo_console_puts("\n\n");
    if (outcome == XO_WIFI_JOIN_UNFIT) {
        xo_console_color(XO_AMBER);
        xo_console_puts("CE RESEAU NE PEUT PAS ETRE ESSAYE : IL FAUT UN NOM VISIBLE\n");
        xo_console_puts("ET UNE SECURITE WPA2 A MOT DE PASSE.\n");
    } else if (!join.answered) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LE MODULE N'A PAS REPONDU A LA DEMANDE (ECHEC ");
        xo_console_dec(outcome);
        xo_console_puts(").\n");
    } else if (join.status) {
        xo_console_color(XO_AMBER);
        xo_console_puts("ASSOCIATION REFUSEE, CODE ");
        xo_console_hex(join.status);
        xo_console_putc('\n');
    } else {
        xo_console_color(XO_GREEN);
        xo_console_puts("ASSOCIATION ACCEPTEE PAR LA BOX.\n");
        xo_console_color(join.frames ? XO_GREEN : XO_AMBER);
        xo_console_puts(join.eapol ? "PREMIER MESSAGE DE SECURITE RECU.\n"
                        : join.frames ? "UNE TRAME RECUE, MAIS PAS LE MESSAGE DE SECURITE.\n"
                        : "AUCUN MESSAGE DE SECURITE RECU.\n");
        xo_console_color(join.left && !join.left_result ? XO_GREEN : XO_AMBER);
        xo_console_puts(join.left && !join.left_result ? "DECONNEXION FAITE.\n" : "DECONNEXION NON CONFIRMEE.\n");
    }
    xo_console_color(XO_GREY);
    xo_console_puts("\nESSAI SANS MOT DE PASSE : IL S'ARRETE AVANT LA CONNEXION.\n");
    xo_console_puts("\nB : RETOUR AU MENU\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    for (u32 i = 0; i < sizeof(join); ++i) ((u8 *)&join)[i] = 0;
    return outcome;
}

/* ---- Connection with the passphrase ---- */

#define COMMAND_KEY_MATERIAL 0x005eu

static struct xo_wpa wpa;
static u8 sending[20 + 14 + XO_WPA_REPLY_MAX];

/* One EAPOL frame to the access point: the firmware's transmit header (20
 * bytes: lengths and offset, the rest zero), an Ethernet II header, the
 * frame. */
static u32 send_eapol(const u8 *bssid, const u8 *eapol, u32 bytes) {
    for (u32 i = 0; i < sizeof(sending); ++i) sending[i] = 0;
    put16(sending + 2, 14u + bytes);
    put16(sending + 4, 20);
    for (u32 i = 0; i < 6u; ++i) {
        sending[20 + i] = bssid[i];
        sending[26 + i] = own[i];
    }
    sending[32] = 0x88;
    sending[33] = 0x8e;
    for (u32 i = 0; i < bytes; ++i) sending[34 + i] = eapol[i];
    u32 code = xo_usb_wifi_data_send(sending, 34u + bytes, 1000);
    for (u32 i = 0; i < sizeof(sending); ++i) sending[i] = 0;
    return code;
}

/* Hands one 16-byte AES key to the firmware, the way Linux does for this
 * generation of firmware: `info` 6 = ours, 5 = the group's. Returns the
 * firmware's result, or 0xffff when it did not answer. */
static u32 install_key(u32 info, const u8 *key) {
    u32 bytes = 0;
    u8 *p = outbox + 12;
    put16(p, 1);                                /* Set. */
    put16(p + 2, 0x0100);                       /* Key record. */
    put16(p + 4, 22);
    put16(p + 6, 2);                            /* AES. */
    put16(p + 8, info);
    put16(p + 10, 16);
    for (u32 i = 0; i < 16u; ++i) p[12 + i] = key[i];
    failure.outcome = failure.code = 0;
    u32 failed = command(&failure, COMMAND_KEY_MATERIAL, 28, 3000, &bytes);
    for (u32 i = 0; i < sizeof(outbox); ++i) outbox[i] = 0;     /* The key does not stay here. */
    u32 result = failed ? 0xffffu : get16(inbox + 10);
    wipe();
    return result;
}

/* ---- Using the link: an address, then ARP and ping ---- */

static u8 wire[20 + XO_NET_FRAME_MAX];
static u8 packet[XO_NET_FRAME_MAX], reply_packet[XO_NET_FRAME_MAX];

/* One Ethernet II frame to the network, behind the firmware's header. */
/* M93: a log line may be lost, so it is not waited for long; and after
 * MISSES_MOST sends failed in a row the link is called lost. Until M92 a
 * module that stopped taking packets (seen on the console: the key at the
 * front, on its controller, copied to the hard disk) cost up to a second a
 * send, twice a log line, until the next power-on. */
#define LOG_SEND_MS 200u
#define MISSES_MOST 5u

/* V1.41.3: a line of the journal that ends with a code, eight hexadecimal digits. */
static void say_code(const char *label, u32 code) {
    char line[XO_NETLOG_WIDTH];
    u32 n = 0;
    for (; label[n] && n < XO_NETLOG_WIDTH - 9u; ++n) line[n] = label[n];
    for (u32 shift = 32; shift;) {
        shift -= 4;
        line[n++] = "0123456789ABCDEF"[(code >> shift) & 15u];
    }
    line[n] = 0;
    xo_netlog_line(line);
}
#define QUIET_SENDS 4u                      /* V1.41.1: a connection's frames sent with nothing back (V1.41.2:
                                             * the journal's lines no longer count: never asked at rest)... */
#define QUIET_MS 3000u                      /* ...for so long: the module is asked whether it is still there, */
#define QUIET_ASK_MS 5000u                  /* V1.41.2: every so often at most. */

static u32 send_packet_within(const u8 *eth, u32 bytes, u32 limit_ms) {
    if (bytes > XO_NET_FRAME_MAX) return 3;
    for (u32 i = 0; i < 20u; ++i) wire[i] = 0;
    put16(wire + 2, bytes);
    put16(wire + 4, 20);
    for (u32 i = 0; i < bytes; ++i) wire[20 + i] = eth[i];
    u32 code = xo_usb_wifi_data_send(wire, 20u + bytes, limit_ms);
    if (code) {
        link.failed++;
        link.failure = code;
        if (link.online && ++link.misses >= MISSES_MOST) {
            link_down();
            ++link_losses;
            xo_netlog_line("WIFI : LIAISON PERDUE (ENVOIS SANS REPONSE)");
            say_code("WIFI : DERNIER ENVOI, CODE ", code);      /* V1.41.3. */
            xo_usb_wifi_tell();                 /* V1.41.2. */
        }
    } else {
        link.sent++;
        link.misses = 0;
    }
    return code;
}

static u32 send_packet(const u8 *eth, u32 bytes) { return send_packet_within(eth, bytes, 1000); }

/* One frame from the network into `packet`, as Ethernet II whatever form
 * the firmware delivered. Returns its length, or 0. */
static u32 receive_packet(u32 limit_ms) {
    u32 offset = 0, length = 0, ethertype = 0;
    if (read_frame(limit_ms, &offset, &length)) return 0;
    const u8 *f = frame + offset;
    u32 rest = length;
    const u8 *payload = contents(f, &rest, &ethertype);
    if (!payload || 14u + rest > sizeof(packet)) return 0;
    for (u32 i = 0; i < 12u; ++i) packet[i] = f[i];
    packet[12] = (u8)(ethertype >> 8);
    packet[13] = (u8)ethertype;
    for (u32 i = 0; i < rest; ++i) packet[14 + i] = payload[i];
    return 14u + rest;
}

/* Asks for an address the way any device does, then holds the link twenty
 * seconds answering ARP and ping for that address. Only a private address
 * is accepted. */
/* V1.61.0 (the journal of 13 December 2026: an access point that gave no address held the reconnection 8 s,
 * four DISCOVERs of two seconds; the next one gave its address in 1.3 s): during the power-on's reconnection
 * (xo_wifi_auto), two DISCOVERs without an offer and the next access point is tried. Once an offer came, as
 * before; a connection asked by hand, as before. */
static u32 dhcp_quick;

static void lease_and_serve(u32 row, struct xo_wifi_link *out) {
    struct xo_dhcp_lease lease, offer;
    u8 entropy[16];
    u32 events = 0;
    xo_wifi_entropy(entropy);
    u32 xid = get32(entropy) ^ get32(entropy + 8);
    offer.address = offer.server = 0;
    for (u32 sends = 0; sends < 4u && out->dhcp < 2u && !(dhcp_quick && sends >= 2u && !out->dhcp); ++sends) {
        u32 size = xo_dhcp_build(reply_packet, sizeof(reply_packet), own, xid,
                                 out->dhcp ? XO_DHCP_REQUEST : XO_DHCP_DISCOVER, offer.address, offer.server);
        if (!size || send_packet(reply_packet, size)) break;
        for (u32 turn = 0; turn < 20u; ++turn) {            /* Two seconds per message. */
            u32 length = receive_packet(50);
            read_message(50, &events);
            if (!length) continue;
            out->frames_after++;
            u32 kind = xo_dhcp_parse(packet, length, own, xid, &lease);
            if (!out->dhcp && kind == XO_DHCP_OFFER && lease.server && xo_net_is_local(lease.address)) {
                offer.address = lease.address;
                offer.server = lease.server;
                out->dhcp = 1;
                break;
            }
            if (out->dhcp == 1u && kind == XO_DHCP_ACK && lease.address == offer.address) {
                out->dhcp = 2;
                break;
            }
            if (out->dhcp == 1u && kind == XO_DHCP_NAK) {
                out->dhcp = 0;                              /* Start over. */
                break;
            }
        }
    }
    if (out->dhcp < 2u) return;
    out->address = lease.address;
    out->mask = lease.mask;
    out->router = lease.router;
    out->lease_seconds = lease.seconds;
    /* The link stays up from here on: see xo_wifi_service. */
    for (u32 i = 0; i < 6u; ++i) link.bssid[i] = heard[row].bssid[i];
    link.address = lease.address;
    link.received = link.sent = link.failed = link.failure = link.logged = link.misses = 0;
    link.took = link.broken = 0;
    link.online = 1;
    out->kept = 1;
    xo_dhcp_bound(&wifi_dhcp, xid, &lease);         /* Its time starts at the next turn (M101). */
}

/* The box's key messages once connected (M102): a new group key is proved,
 * installed in the module (the same volatile command as when connecting),
 * then acknowledged, as wpa_supplicant does. It leaves memory once
 * installed; only counts are logged, and each oddity once per link. */
static u8 group_reply[XO_WPA_REPLY_MAX];

static void group_said_once(u32 bit, const char *line) {
    if (group_said & bit) return;
    group_said |= bit;
    xo_netlog_line(line);
}

static void group_message(const u8 *eapol, u32 bytes) {
    struct text t;
    u32 reply_bytes = 0;
    u32 step = xo_wpa_group_input(&group_keys, eapol, bytes, group_reply, &reply_bytes);
    t.n = 0;
    t.s[0] = 0;
    if (step == XO_WPA_GROUP_NEW) {
        u32 result = install_key(5, group_keys.key);
        for (u32 i = 0; i < sizeof(group_keys.key); ++i) group_keys.key[i] = 0;     /* In the module now. */
        if (result) {
            add(&t, "WIFI : NOUVELLE CLE DE GROUPE REFUSEE PAR LE MODULE, CODE ");
            add_hex(&t, result, 4);
        } else if (send_eapol(link.bssid, group_reply, reply_bytes)) {
            add(&t, "WIFI : NOUVELLE CLE DE GROUPE INSTALLEE, REPONSE NON ENVOYEE");
        } else {
            ++group_renewals;
            add(&t, "WIFI : CLE DE GROUPE RENOUVELEE (");
            add_dec(&t, group_renewals, 1);
            add(&t, ")");
        }
        xo_netlog_line(t.s);
    } else if (step == XO_WPA_GROUP_BAD_PROOF) {
        group_said_once(1u, "WIFI : MESSAGE DE CLE MAL SIGNE, IGNORE");
    } else if (step == XO_WPA_GROUP_MALFORMED) {
        group_said_once(2u, "WIFI : MESSAGE DE CLE INUTILISABLE, IGNORE");
    } else if (step == XO_WPA_GROUP_PAIRWISE) {
        group_said_once(4u, "WIFI : LA BOX REDEMANDE LA CLE DE LIAISON (NON GERE)");
    }
    for (u32 i = 0; i < sizeof(group_reply); ++i) group_reply[i] = 0;
}

u32 xo_wifi_group_renewals(void) { return group_renewals; }

/* V1.41.2: does the module still answer? Its characteristics asked as the scan asks them, half a second
 * waited; the answer holds its hardware address, erased at once. */
static u32 module_answers(void) {
    static struct xo_wifi_scan asked;
    u32 bytes = 0;
    for (u32 i = 0; i < 63u; ++i) outbox[12 + i] = 0;
    for (u32 i = 0; i < 6u; ++i) outbox[12 + 8 + i] = 0xff;
    u32 failed = command(&asked, COMMAND_GET_HW_SPEC, 63, 500, &bytes);
    for (u32 i = 0; i < sizeof(inbox); ++i) inbox[i] = 0;
    return !failed;
}

/* One turn of the link, without waiting: at most one frame is taken, ARP
 * and ping are answered, a command datagram is handed back. */
void xo_wifi_service(struct xo_net_command *command) {
    u32 got = 0, offset = 0, length = 0, ethertype = 0;
    if (command) command->length = 0;
    if (!link.online) return;
    u32 code = xo_usb_wifi_data_poll(frame, sizeof(frame), &got);   /* V1.6.0: a whole frame at once. */
    if (code > 1u) {
        link_down();
        ++link_losses;
        xo_netlog_line("WIFI : LIAISON PERDUE (VOIE DE DONNEES)");
        say_code("WIFI : VOIE DE DONNEES, CODE ", code);       /* V1.41.3: which, at last. */
        xo_usb_wifi_tell();                     /* V1.41.2. */
        return;
    }
    if (!code) {
        link.heard_at = wifi_now;
        link.quiet_sends = 0;
        link.took = 1;                          /* V1.43.0. */
    } else if (link.quiet_sends >= QUIET_SENDS && wifi_now - link.heard_at >= QUIET_MS
               && wifi_now - link.asked_at >= QUIET_ASK_MS) {
        /* V1.41.1: nothing back for a while although frames went: is the module still there? On 9 December
         * it stopped in a film, and the console waited 22 minutes on reads that could not come. V1.41.2: asked
         * what it always answers, its characteristics (the scan's first command), twice at most; V1.41.1's
         * status request on its control pipe had never been heard by this module before. */
        link.asked_at = wifi_now;
        if (!module_answers() && !module_answers()) {
            link_down();
            ++link_losses;
            xo_netlog_line("WIFI : LIAISON PERDUE (LE MODULE NE REPOND PLUS)");
            xo_usb_wifi_tell();
            return;
        }
    }
    if (code) return;
    link.received++;
    if (frame_rest(got, &offset, &length)) {
        link.broken++;                          /* V1.43.0: shorter than its own header says, or no frame at all. */
        return;
    }
    const u8 *f = frame + offset;
    const u8 *payload = contents(f, &length, &ethertype);
    if (!payload || 14u + length > sizeof(packet)) return;
    for (u32 i = 0; i < 12u; ++i) packet[i] = f[i];
    packet[12] = (u8)(ethertype >> 8);
    packet[13] = (u8)ethertype;
    for (u32 i = 0; i < length; ++i) packet[14 + i] = payload[i];
    if (ethertype == 0x888eu) {                     /* The box's key messages (M102). */
        group_message(packet + 14, length);
        return;
    }
    /* The lease's answers (M101): a step may send at once. */
    u32 size = xo_dhcp_step(&wifi_dhcp, own, wifi_now, packet, 14u + length, reply_packet, sizeof(reply_packet));
    if (size) send_packet(reply_packet, size);
    if (!link.address) return;                      /* Asking afresh: nothing to answer for. */
    size = xo_net_input_as(own, link.address, packet, 14u + length, reply_packet, sizeof(reply_packet), command);
    if (size) send_packet(reply_packet, size);
    if (frame_hook && link.online) frame_hook(packet, 14u + length);     /* The way out's (M103). */
}

void xo_wifi_on_frame(void (*hook)(const u8 *frame, u32 length)) { frame_hook = hook; }

/* V1.43.0: 1 when the last xo_wifi_service took a frame (asked once: back to 0); the frames that were not
 * whole, since the link came up. */
u32 xo_wifi_took(void) {
    u32 took = link.took;
    link.took = 0;
    return took;
}

u32 xo_wifi_broken(void) { return link.broken; }

u32 xo_wifi_send(const u8 *eth, u32 bytes) {
    if (!eth || !link.online || !link.address) return 1;
    u32 code = send_packet(eth, bytes);
    if (!code) link.quiet_sends++;              /* V1.41.2: a connection's frame: something should come back. */
    return code;
}

const u8 *xo_wifi_mac(void) { return own; }

u32 xo_wifi_losses(void) { return link_losses; }

/* M107: the waits before each new try, then none (about 69 minutes in all). */
u32 xo_wifi_retry_wait(u32 attempt) {
    static const u32 waits[] = {10000u, 30000u, 60000u, 120000u, 300000u, 600000u, 1200000u, 1800000u};
    /* V1.46.0 (lot 4): after the eighth try, every half hour for as long as it takes (it gave up for good). */
    return waits[attempt < sizeof(waits) / sizeof(waits[0]) ? attempt : sizeof(waits) / sizeof(waits[0]) - 1u];
}

void xo_wifi_lease(u32 now_ms) {
    wifi_now = now_ms;
    if (!link.online) return;
    u32 size = xo_dhcp_step(&wifi_dhcp, own, now_ms, 0, 0, reply_packet, sizeof(reply_packet));
    if (size) send_packet(reply_packet, size);
    if (wifi_dhcp.changed) {
        wifi_dhcp.changed = 0;
        link.address = wifi_dhcp.address;
        xo_netlog_line(link.address ? "WIFI : ADRESSE DONNEE A NOUVEAU PAR LA BOX" : "WIFI : ADRESSE PERDUE, DEMANDEE A NOUVEAU");
    }
    if (wifi_dhcp.state == XO_DHCP_GAVE_UP) {       /* Without an address the link is not kept. */
        xo_netlog_line("WIFI : LA BOX NE DONNE PLUS D'ADRESSE");
        ++link_losses;
        xo_wifi_disconnect();
    }
}

void xo_wifi_renew(void) {
    if (link.online) xo_dhcp_renew(&wifi_dhcp);
}

const struct xo_dhcp_client *xo_wifi_dhcp(void) { return &wifi_dhcp; }

/* Asks the firmware for one event, if it has any: this is where a link the
 * access point has cut is noticed. Takes a few milliseconds: to be called
 * about once a second, not on every turn. */
void xo_wifi_watch(void) {
    u32 got = 0;
    if (!link.online) return;
    if (!read_message(1, &got) && got >= 8u && get32(inbox) == TYPE_EVENT) {
        u32 event = get32(inbox + 4) & 0xffffu;
        if (event == 3u || event == 8u || event == 9u) {        /* Link lost, deauthenticated, disassociated. */
            link_down();
            ++link_losses;
            xo_netlog_line("WIFI : LIAISON PERDUE (LA BOX A COUPE)");
        }
    }
}

/* The next waiting log line, over the link: straight to the machine that
 * commands when there is one, as a broadcast otherwise. */
void xo_wifi_log(void) {
    if (!link.online || !link.address) return;      /* Asking afresh (M101): the lines wait. */
    /* Both forms, as on the cable: one of them may not get through. */
    xo_net_identity(own, link.address);
    u32 size = xo_netlog_direct(reply_packet, sizeof(reply_packet));
    xo_net_identity(0, 0);
    if (size) send_packet_within(reply_packet, size, LOG_SEND_MS);
    if (!link.online) return;               /* Lost on the way (M93). */
    xo_net_identity(own, link.address);
    size = xo_netlog_peek(reply_packet, sizeof(reply_packet));
    xo_net_identity(0, 0);
    if (size && !send_packet_within(reply_packet, size, LOG_SEND_MS)) link.logged++;
}

void xo_wifi_counters(u32 out[5]) {
    out[0] = link.received;
    out[1] = link.sent;
    out[2] = link.failed;
    out[3] = link.failure;
    out[4] = link.logged;
}

/* The master key from the passphrase: four thousand rounds of hashing, the
 * one long calculation of a connection. It is handed to another processor
 * thread while this one talks to the access point (docs/COEURS.md). The
 * job reads the passphrase and the name, writes `key`, and touches nothing
 * else. */
static struct {
    const u8 *passphrase, *name;
    u32 bytes, name_bytes;
    u8 key[32];
} key_work;
static u32 key_thread, key_ms;              /* Who calculated the last key, and how long. */

static u32 key_job(void *argument) {
    (void)argument;
    xo_pbkdf2_sha1(key_work.passphrase, key_work.bytes, key_work.name, key_work.name_bytes, 4096,
                   key_work.key, 32);
    return 1;
}

static void key_work_erase(void) {
    for (u32 i = 0; i < sizeof(key_work); ++i) ((volatile u8 *)&key_work)[i] = 0;
}

u32 xo_wifi_key_thread(void) { return key_thread; }
u32 xo_wifi_key_ms(void) { return key_ms; }

/* With `key`, the passphrase is not needed. */
static u32 connect(u32 row, const u8 *passphrase, u32 bytes, const u8 *key, struct xo_wifi_link *out) {
    u8 reply[XO_WPA_REPLY_MAX], offer[22], entropy[16];
    u32 answer_bytes = 0;
    if (!out) return XO_WIFI_LINK_UNFIT;
    for (u32 i = 0; i < sizeof(*out); ++i) ((u8 *)out)[i] = 0;
    /* Only CCMP for the group too: the one case tested end to end. */
    xo_wifi_disconnect();
    kept.valid = 0;
    if ((!key && (!passphrase || bytes < 8u || bytes > 63u)) || row >= xo_wifi_listed()
        || !list.network[row].joinable
        || !same4(heard[row].group_cipher, 0x00, 0x0f, 0xac, 0x04))
        return out->outcome = XO_WIFI_LINK_UNFIT;

    /* The master key first: it takes a moment, and the access point does
     * not wait long once we are associated. */
    static const u8 offer_tail[14] = {0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x02,
                                      0x00, 0x00};
    offer[0] = 48;
    offer[1] = 20;
    offer[2] = 1;
    offer[3] = 0;
    for (u32 i = 0; i < 4u; ++i) offer[4 + i] = heard[row].group_cipher[i];
    for (u32 i = 0; i < sizeof(offer_tail); ++i) offer[8 + i] = offer_tail[i];
    xo_wifi_entropy(entropy);
    u32 helper = 0, unused = 0;
    key_thread = key_ms = 0;
    if (!key) {
        key_work.passphrase = passphrase;
        key_work.bytes = bytes;
        key_work.name = list.network[row].name;
        key_work.name_bytes = list.network[row].name_bytes;
        helper = xo_smp_run(key_job, 0);
    }
    if (key) xo_wpa_start_key(&wpa, key, heard[row].bssid, own, offer, entropy);
    else if (!helper) xo_wpa_start(&wpa, passphrase, bytes, list.network[row].name, list.network[row].name_bytes,
                                   heard[row].bssid, own, offer, entropy);

    u32 refused = associate(row, &out->join);
    if (helper) {
        /* The key is being calculated meanwhile; it is needed now. If the
         * helper never answers, its memory is left alone and this thread
         * does the calculation itself. */
        if (xo_smp_wait(helper, &unused, 10000)) {
            xo_wpa_start_key(&wpa, key_work.key, heard[row].bssid, own, offer, entropy);
            key_thread = helper;
            key_ms = xo_smp_last_ms(helper);
            key_work_erase();
        } else {
            xo_wpa_start(&wpa, passphrase, bytes, list.network[row].name, list.network[row].name_bytes,
                         heard[row].bssid, own, offer, entropy);
        }
    }
    for (u32 i = 0; i < 32u; ++i) {             /* Dropped below unless the link is kept. */
        kept.key[i] = wpa.pmk[i];
        kept.name[i] = list.network[row].name[i];
    }
    kept.name_bytes = list.network[row].name_bytes;
    for (u32 i = 0; i < sizeof(entropy); ++i) entropy[i] = 0;

    if (refused) {
        xo_wpa_forget(&wpa);
        return out->outcome = XO_WIFI_LINK_ASSOCIATION;
    }

    /* The four messages: ten seconds at most. */
    for (u32 turn = 0; turn < 100u && !out->fourth && !out->outcome; ++turn) {
        u32 offset = 0, length = 0, ethertype = 0, reply_bytes = 0;
        u32 code = read_frame(50, &offset, &length);
        if (!code) {
            const u8 *payload = contents(frame + offset, &length, &ethertype);
            if (payload && ethertype == 0x888eu) {
                u32 step = xo_wpa_input(&wpa, payload, length, reply, &reply_bytes);
                if (step == XO_WPA_SECOND || step == XO_WPA_FOURTH) {
                    if (step == XO_WPA_SECOND) out->first++;
                    else out->third++;
                    code = send_eapol(heard[row].bssid, reply, reply_bytes);
                    if (code) {
                        out->code = code;
                        out->outcome = XO_WIFI_LINK_SEND;
                    } else if (step == XO_WPA_SECOND) {
                        out->second++;
                    } else {
                        out->fourth++;
                    }
                } else if (step == XO_WPA_BAD_PROOF) {
                    out->outcome = XO_WIFI_LINK_BAD_PROOF;
                } else if (step == XO_WPA_MALFORMED) {
                    out->outcome = XO_WIFI_LINK_MALFORMED;
                }
            }
        }
        read_message(50, &answer_bytes);        /* Events are read and dropped. */
    }
    for (u32 i = 0; i < sizeof(reply); ++i) reply[i] = 0;
    if (!out->outcome && !out->fourth)
        out->outcome = out->first ? XO_WIFI_LINK_NO_THIRD : XO_WIFI_LINK_NO_FIRST;

    if (!out->outcome) {
        /* Both sides now hold the keys: give ours, then the group's, to the
         * module, which does the encryption from here on. */
        out->pairwise_result = install_key(6, xo_wpa_pairwise_key(&wpa));
        out->keys = 1;
        if (!out->pairwise_result) {
            out->group_result = install_key(5, wpa.group_key);
            out->keys = 2;
        }
        if (out->pairwise_result || out->group_result) {
            out->code = out->pairwise_result ? out->pairwise_result : out->group_result;
            out->outcome = XO_WIFI_LINK_KEYS;
        }
    }
    if (!out->outcome) xo_wpa_group_keep(&group_keys, &wpa);     /* For the box's next group key (M102). */
    group_renewals = group_said = 0;
    xo_wpa_forget(&wpa);

    if (!out->outcome) lease_and_serve(row, out);
    if (out->kept) {                            /* Connected for good: nothing to leave. */
        kept.valid = 1;
        wipe();
        return out->outcome;
    }
    u32 reached = out->outcome;
    xo_wpa_group_forget(&group_keys);           /* Not kept: nothing to renew. */
    leave(row, &out->join);
    out->outcome = reached;
    wipe();
    return out->outcome;
}

u32 xo_wifi_connect_page(u32 row, const u8 *passphrase, u32 bytes) {
    static struct xo_wifi_link joined;
    struct text t;
    u32 outcome = xo_wifi_connect(row, passphrase, bytes, &joined);

    if (outcome != XO_WIFI_LINK_UNFIT) log_join(&joined.join, 1);
    if (key_thread) {
        t.n = 0;
        add(&t, "WIFI : CLE CALCULEE PAR LE FIL ");
        add_dec(&t, key_thread, 1);
        add(&t, " EN ");
        add_dec(&t, key_ms, 1);
        add(&t, " MS");
        xo_netlog_line(t.s);
    }
    t.n = 0;
    add(&t, "WIFI : POIGNEE DE MAIN, RECUS ");
    add_dec(&t, joined.first, 1);
    add(&t, " ET ");
    add_dec(&t, joined.third, 1);
    add(&t, ", ENVOYES ");
    add_dec(&t, joined.second, 1);
    add(&t, " ET ");
    add_dec(&t, joined.fourth, 1);
    xo_netlog_line(t.s);
    t.n = 0;
    add(&t, "WIFI : CLES ");
    add_dec(&t, joined.keys, 1);
    add(&t, ", RESULTATS ");
    add_hex(&t, joined.pairwise_result, 4);
    add(&t, " ");
    add_hex(&t, joined.group_result, 4);
    add(&t, ", TRAMES ENSUITE ");
    add_dec(&t, joined.frames_after, 1);
    xo_netlog_line(t.s);
    t.n = 0;
    if (!outcome) {
        add(&t, joined.dhcp == 2u ? "WIFI : ADRESSE " : "WIFI : PAS D'ADRESSE, DHCP ");
        if (joined.dhcp == 2u) {
            for (u32 shift = 32; shift;) {
                shift -= 8;
                add_dec(&t, (joined.address >> shift) & 0xffu, 1);
                add(&t, shift ? "." : "");
            }
            add(&t, ", BAIL ");
            add_dec(&t, joined.lease_seconds, 1);
            add(&t, " S, LIAISON GARDEE");
        } else {
            add_dec(&t, joined.dhcp, 1);
        }
        xo_netlog_line(t.s);
        t.n = 0;
    }
    add(&t, "WIFI : CONNEXION, ISSUE ");
    add_dec(&t, outcome, 1);
    add(&t, ", CODE ");
    add_hex(&t, joined.code, 8);
    xo_netlog_line(t.s);
    if (joined.join.answered && !joined.join.status && !joined.kept) log_left(&joined.join);

    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("CONNEXION AU RESEAU WIFI\n\n");
    xo_console_color(XO_WHITE);
    if (row < list.count)
        for (u32 k = 0; k < list.network[row].name_bytes; ++k) xo_console_putc((char)list.network[row].name[k]);
    xo_console_puts("\n\n");
    xo_console_color(XO_AMBER);
    if (outcome == XO_WIFI_LINK_UNFIT) {
        xo_console_puts("CONNEXION IMPOSSIBLE A CE RESEAU : IL FAUT UN NOM VISIBLE, UNE\n");
        xo_console_puts("SECURITE WPA2 (AES) ET UN MOT DE PASSE DE 8 A 63 CARACTERES.\n");
    } else if (outcome == XO_WIFI_LINK_ASSOCIATION) {
        xo_console_puts(joined.join.answered ? "ASSOCIATION REFUSEE PAR LA BOX, CODE "
                        : "LE MODULE N'A PAS REPONDU A LA DEMANDE, ECHEC ");
        xo_console_hex(joined.join.answered ? joined.join.status : joined.join.outcome);
        xo_console_putc('\n');
    } else {
        xo_console_color(XO_GREEN);
        xo_console_puts("ASSOCIATION ACCEPTEE PAR LA BOX.\n");
        if (joined.fourth) {
            xo_console_puts("MOT DE PASSE ACCEPTE : POIGNEE DE MAIN TERMINEE.\n");
        } else {
            xo_console_color(XO_AMBER);
            xo_console_puts(outcome == XO_WIFI_LINK_NO_THIRD
                            ? "LA BOX N'A PAS ACCEPTE NOTRE PREUVE :\nLE MOT DE PASSE EST PROBABLEMENT FAUX.\n"
                            : outcome == XO_WIFI_LINK_NO_FIRST ? "LA BOX N'A PAS ENGAGE LA POIGNEE DE MAIN.\n"
                            : "LA POIGNEE DE MAIN A ECHOUE, ISSUE ");
            if (outcome != XO_WIFI_LINK_NO_THIRD && outcome != XO_WIFI_LINK_NO_FIRST) {
                xo_console_dec(outcome);
                xo_console_putc('\n');
            }
        }
        if (joined.fourth) {
            xo_console_color(outcome == XO_WIFI_LINK_KEYS ? XO_AMBER : XO_GREEN);
            xo_console_puts(outcome == XO_WIFI_LINK_KEYS ? "LE MODULE A REFUSE LES CLES.\n"
                            : "CLES INSTALLEES DANS LE MODULE : LIAISON CHIFFREE ETABLIE.\n");
        }
        if (!outcome && joined.dhcp == 2u) {
            xo_console_color(XO_GREEN);
            xo_console_puts("ADRESSE DONNEE PAR LA BOX : ");
            for (u32 shift = 32; shift;) {
                shift -= 8;
                xo_console_dec((joined.address >> shift) & 0xffu);
                if (shift) xo_console_putc('.');
            }
            xo_console_putc('\n');
            xo_console_puts("XENONOS RESTE CONNECTE AU RESEAU.\n");
        } else if (!outcome) {
            xo_console_color(XO_AMBER);
            xo_console_puts("LA BOX N'A PAS DONNE D'ADRESSE.\n");
        }
        if (!joined.kept) {
            xo_console_color(joined.join.left && !joined.join.left_result ? XO_GREEN : XO_AMBER);
            xo_console_puts(joined.join.left && !joined.join.left_result ? "DECONNEXION FAITE.\n"
                            : "DECONNEXION NON CONFIRMEE.\n");
        }
    }
    xo_console_color(XO_GREY);
    xo_console_puts(joined.kept ? "\nPOUR DECONNECTER : MENU \"RESEAUX WIFI\", OU ETEINDRE.\n"
                    : "\nLA LIAISON N'A PAS ETE GARDEE.\n");
    if (joined.kept) xo_console_puts("Y : RETENIR CE RESEAU POUR LES PROCHAINS DEMARRAGES\n");
    xo_console_puts(joined.kept ? "LE MOT DE PASSE EST EFFACE.\n" : "LE MOT DE PASSE ET LES CLES SONT EFFACES.\n");
    xo_console_puts("\nB : RETOUR AU MENU\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    for (u32 i = 0; i < sizeof(joined); ++i) ((u8 *)&joined)[i] = 0;
    return outcome;
}

static void drop_kept(void) {
    volatile u8 *p = (volatile u8 *)&kept;
    for (u32 i = 0; i < sizeof(kept); ++i) p[i] = 0;
}

u32 xo_wifi_connect(u32 row, const u8 *passphrase, u32 bytes, struct xo_wifi_link *out) {
    u32 outcome = connect(row, passphrase, bytes, 0, out);
    if (!kept.valid) drop_kept();
    return outcome;
}

u32 xo_wifi_connect_key(u32 row, const u8 key[32], struct xo_wifi_link *out) {
    if (!key) return out ? (out->outcome = XO_WIFI_LINK_UNFIT) : XO_WIFI_LINK_UNFIT;
    u32 outcome = connect(row, 0, 0, key, out);
    drop_kept();                                /* Already in the store: nothing to remember. */
    return outcome;
}

/* V1.56.1: who is told the reconnection's steps (xo_wifi_on_mark). */
static void (*mark_hook)(u32 step, u32 value);
void xo_wifi_on_mark(void (*hook)(u32 step, u32 value)) { mark_hook = hook; }

/* V1.59.0 (the journal of 12 December 2026: the strongest access point first, a repeater that gave no address,
 * 10 s lost before the next one): the one that gave an address last time, tried first when it is heard
 * (xo_wifi_prefer); the one that gave it this time (xo_wifi_auto_point). */
static u8 preferred[6], joined_point[6];
static u32 preferred_set, joined_set, preferred_channel, joined_channel;
void xo_wifi_prefer(const u8 bssid[6], u32 channel) {
    preferred_set = bssid != 0;
    preferred_channel = bssid && channel >= FIRST_CHANNEL && channel <= LAST_CHANNEL ? channel : 0u;
    for (u32 i = 0; i < 6u; ++i) preferred[i] = bssid ? bssid[i] : 0u;
}
u32 xo_wifi_auto_point(u8 bssid[6], u32 *channel) {
    for (u32 i = 0; i < 6u; ++i) bssid[i] = joined_set ? joined_point[i] : 0u;
    if (channel) *channel = joined_set ? joined_channel : 0u;
    return joined_set;
}

static u32 is_preferred(u32 row) {
    if (!preferred_set) return 0;
    for (u32 i = 0; i < 6u; ++i)
        if (heard[row].bssid[i] != preferred[i]) return 0;
    return 1;
}

u32 xo_wifi_auto(const u8 *store, u32 length, struct xo_wifi_link *out) {
    u8 key[32];
    u32 result = 0;
    if (!out) return 0;
    for (u32 i = 0; i < sizeof(*out); ++i) ((u8 *)out)[i] = 0;
    joined_set = 0;
    if (!xo_wifistore_count(store, length)) return 0;
    /* V1.60.0: the access point kept heard on its own channel first (a fraction of a second instead of every
     * channel); joined there, done; else every channel, as before. */
    if (preferred_set && preferred_channel) {
        dhcp_quick = 1;                         /* V1.61.0. */
        only_channel = preferred_channel;
        u32 quick = xo_wifi_scan(&list);
        only_channel = 0;
        if (mark_hook) mark_hook(XO_WIFI_MARK_SCAN_ONE, quick == XO_WIFI_SCAN_OK ? xo_wifi_listed() : 0u);
        for (u32 row = 0; quick == XO_WIFI_SCAN_OK && row < xo_wifi_listed(); ++row) {
            const struct xo_wifi_network *n = &list.network[row];
            if (!is_preferred(row) || !n->joinable || !same4(heard[row].group_cipher, 0x00, 0x0f, 0xac, 0x04)
                || !xo_wifistore_find(store, length, n->name, n->name_bytes, key))
                continue;
            xo_wifi_connect_key(row, key, out);
            if (mark_hook) mark_hook(XO_WIFI_MARK_JOIN_KEPT, out->outcome);
            if (out->kept) {
                for (u32 i = 0; i < 6u; ++i) joined_point[i] = heard[row].bssid[i];
                joined_channel = n->channel;
                joined_set = 1;
                for (u32 i = 0; i < sizeof(key); ++i) key[i] = 0;
                xo_wifi_forget();
                dhcp_quick = 0;
                return 1;
            }
            break;
        }
    }
    u32 scanned = xo_wifi_scan(&list);
    if (mark_hook) mark_hook(XO_WIFI_MARK_SCAN, scanned == XO_WIFI_SCAN_OK ? xo_wifi_listed() : 0u);
    if (scanned == XO_WIFI_SCAN_OK) {
        /* Strongest first. A home may have several access points under one
         * name (a box and its repeaters), and not all of them hand out an
         * address: up to three known ones are tried before giving up
         * (observed on a Corona: handshake accepted, no address, on the
         * first one; a connection by hand through another one worked). */
        /* V1.59.0: the one that gave an address last time first (pass 0), then the others, strongest first. */
        dhcp_quick = 1;                         /* V1.61.0. */
        for (u32 pass = 0, tries = 0; pass < 2u && result != 1u; ++pass)
        for (u32 row = 0; row < xo_wifi_listed() && result != 1u && tries < 3u; ++row) {
            const struct xo_wifi_network *n = &list.network[row];
            if ((pass == 0u) != (is_preferred(row) != 0u)) continue;
            if (!n->joinable || !same4(heard[row].group_cipher, 0x00, 0x0f, 0xac, 0x04)
                || !xo_wifistore_find(store, length, n->name, n->name_bytes, key))
                continue;
            xo_wifi_connect_key(row, key, out);
            result = out->kept ? 1u : 2u;
            tries++;
            if (mark_hook) mark_hook(pass ? XO_WIFI_MARK_JOIN : XO_WIFI_MARK_JOIN_KEPT, out->outcome);
            if (result == 1u) {
                for (u32 i = 0; i < 6u; ++i) joined_point[i] = heard[row].bssid[i];
                joined_channel = n->channel;
                joined_set = 1;
            }
        }
    }
    dhcp_quick = 0;
    for (u32 i = 0; i < sizeof(key); ++i) key[i] = 0;
    xo_wifi_forget();                           /* The list was never shown: nothing of it stays. */
    return result;
}
