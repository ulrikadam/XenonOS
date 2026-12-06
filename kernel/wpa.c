#include "wpa.h"
#include "crypto.h"

/* See include/wpa.h. EAPOL-Key frame, offsets from the version byte:
 *   0 version, 1 type (3 = key), 2 body length (big-endian, like all fields)
 *   4 descriptor (2 = RSN), 5 key information, 7 key length
 *   9 replay counter (8), 17 nonce (32), 49 IV (16), 65 RSC (8), 73 reserved (8)
 *   81 proof ("MIC", 16), 97 key data length, 99 key data
 */
#define INFO_VERSION 0x0007u
#define INFO_PAIRWISE 0x0008u
#define INFO_INSTALL 0x0040u
#define INFO_ACK 0x0080u
#define INFO_MIC 0x0100u
#define INFO_SECURE 0x0200u
#define INFO_ERROR 0x0400u
#define INFO_REQUEST 0x0800u
#define INFO_ENCRYPTED 0x1000u
#define FIXED 99u

static u32 be16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }

static void copy(u8 *to, const u8 *from, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) to[i] = from[i];
}

static void clear(u8 *at, u32 bytes) {
    volatile u8 *p = at;
    for (u32 i = 0; i < bytes; ++i) p[i] = 0;
}

/* -1, 0 or 1 as big-endian numbers. */
static int compare(const u8 *a, const u8 *b, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i)
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}

void xo_wpa_forget(struct xo_wpa *wpa) {
    if (wpa) clear((u8 *)wpa, sizeof(*wpa));
}

const u8 *xo_wpa_pairwise_key(const struct xo_wpa *wpa) { return wpa->ptk + 32; }

void xo_wpa_start(struct xo_wpa *wpa, const u8 *passphrase, u32 passphrase_bytes, const u8 *name, u32 name_bytes,
                  const u8 access_point[6], const u8 station[6], const u8 offer[22], const u8 entropy[16]) {
    u8 key[32];
    xo_pbkdf2_sha1(passphrase, passphrase_bytes, name, name_bytes, 4096, key, 32);
    xo_wpa_start_key(wpa, key, access_point, station, offer, entropy);
    clear(key, sizeof(key));
}

void xo_wpa_start_key(struct xo_wpa *wpa, const u8 key[32], const u8 access_point[6], const u8 station[6],
                      const u8 offer[22], const u8 entropy[16]) {
    u8 seed[16 + 6 + 6], master[32];
    copy(master, key, 32);                  /* `key` may live inside *wpa. */
    xo_wpa_forget(wpa);
    copy(wpa->pmk, master, 32);
    clear(master, sizeof(master));
    copy(wpa->access_point, access_point, 6);
    copy(wpa->station, station, 6);
    copy(wpa->offer, offer, 22);
    /* Our nonce: unpredictable to an outsider as long as either the entropy
     * or the master key is. */
    copy(seed, entropy, 16);
    copy(seed + 16, station, 6);
    copy(seed + 22, access_point, 6);
    xo_wpa_prf(wpa->pmk, 32, "Init Counter", seed, sizeof(seed), wpa->snonce, 32);
    clear(seed, sizeof(seed));
}

/* Starts a reply: an EAPOL-Key frame with `info`, the counter being
 * answered and `data_bytes` of key data, proof left to zero. */
static u32 begin(u8 *reply, u32 info, const u8 *counter, u32 data_bytes) {
    u32 total = FIXED + data_bytes;
    for (u32 i = 0; i < total; ++i) reply[i] = 0;
    reply[0] = 1;                           /* As wpa_supplicant does for WPA2. */
    reply[1] = 3;
    reply[2] = (u8)((total - 4u) >> 8);
    reply[3] = (u8)(total - 4u);
    reply[4] = 2;
    reply[5] = (u8)(info >> 8);
    reply[6] = (u8)info;
    copy(reply + 9, counter, 8);
    reply[97] = (u8)(data_bytes >> 8);
    reply[98] = (u8)data_bytes;
    return total;
}

static void sign(const u8 *kck, u8 *frame, u32 bytes) {
    u8 digest[20];
    xo_hmac_sha1(kck, 16, frame, bytes, 0, 0, 0, 0, digest);
    copy(frame + 81, digest, 16);
    clear(digest, sizeof(digest));
}

/* The proof is computed over the frame with its proof field zeroed. */
static u32 proved(const u8 *kck, const u8 *eapol, u32 bytes) {
    u8 digest[20], zero[16];
    u32 wrong = 0;
    for (u32 i = 0; i < 16u; ++i) zero[i] = 0;
    xo_hmac_sha1(kck, 16, eapol, 81, zero, 16, eapol + 97, bytes - 97u, digest);
    for (u32 i = 0; i < 16u; ++i) wrong |= (u32)(digest[i] ^ eapol[81 + i]);
    clear(digest, sizeof(digest));
    return !wrong;
}

/* Key data, wrapped with `kek`: elements "id, length, body". The group key
 * is in a vendor element 00-0F-AC type 1: key index, a reserved byte, then
 * the key. Returns its length (16 or 32), or 0. */
static u32 group_key_in(const u8 *kek, const u8 *data, u32 data_bytes, u8 key[32], u32 *index) {
    if (data_bytes < 24u || data_bytes > 256u + 8u || data_bytes % 8u) return 0;
    u8 plain[256];
    u32 plain_bytes = data_bytes - 8u, found = 0;
    if (!xo_aes_unwrap(kek, data, plain_bytes, plain)) return 0;
    for (u32 at = 0; at + 2u <= plain_bytes;) {
        u32 id = plain[at], length = plain[at + 1];
        if (id == 0xddu && !length) break;                  /* Padding. */
        if (length > plain_bytes - at - 2u) break;
        if (id == 0xddu && length >= 6u + 16u && plain[at + 2] == 0x00 && plain[at + 3] == 0x0f
            && plain[at + 4] == 0xac && plain[at + 5] == 0x01) {
            u32 key_bytes = length - 6u;
            if (key_bytes == 16u || key_bytes == 32u) {
                *index = plain[at + 6] & 3u;
                copy(key, plain + at + 8, key_bytes);
                found = key_bytes;
            }
        }
        at += 2u + length;
    }
    clear(plain, sizeof(plain));
    return found;
}

u32 xo_wpa_input(struct xo_wpa *wpa, const u8 *eapol, u32 bytes, u8 *reply, u32 *reply_bytes) {
    if (reply_bytes) *reply_bytes = 0;
    if (!wpa || !eapol || !reply || !reply_bytes || bytes < FIXED || wpa->done) return XO_WPA_IGNORED;
    if (eapol[1] != 3u || eapol[4] != 2u) return XO_WPA_IGNORED;
    u32 body = be16(eapol + 2), info = be16(eapol + 5), data_bytes = be16(eapol + 97);
    if (body + 4u > bytes || body < FIXED - 4u || data_bytes > body + 4u - FIXED) return XO_WPA_IGNORED;
    bytes = body + 4u;                      /* What follows is padding. */
    if ((info & INFO_VERSION) != 2u || !(info & INFO_PAIRWISE) || !(info & INFO_ACK)
        || (info & (INFO_ERROR | INFO_REQUEST)))
        return XO_WPA_IGNORED;

    if (!(info & INFO_MIC)) {
        /* Message 1: the access point's nonce, nothing proved yet. A repeat
         * with a newer counter is answered again; an older one is not. */
        if (wpa->have_ptk && compare(eapol + 9, wpa->replay, 8) <= 0) return XO_WPA_IGNORED;
        u8 material[76];
        const u8 *low = wpa->station, *high = wpa->access_point;
        if (compare(low, high, 6) > 0) {
            low = wpa->access_point;
            high = wpa->station;
        }
        copy(wpa->anonce, eapol + 17, 32);
        copy(wpa->replay, eapol + 9, 8);
        copy(material, low, 6);
        copy(material + 6, high, 6);
        u32 ours_first = compare(wpa->snonce, wpa->anonce, 32) < 0;
        copy(material + 12, ours_first ? wpa->snonce : wpa->anonce, 32);
        copy(material + 44, ours_first ? wpa->anonce : wpa->snonce, 32);
        xo_wpa_prf(wpa->pmk, 32, "Pairwise key expansion", material, sizeof(material), wpa->ptk, 48);
        clear(material, sizeof(material));
        wpa->have_ptk = 1;
        /* Message 2: our nonce, our offer again, and the proof that we know
         * the master key. */
        u32 total = begin(reply, 2u | INFO_PAIRWISE | INFO_MIC, wpa->replay, 22);
        copy(reply + 17, wpa->snonce, 32);
        copy(reply + FIXED, wpa->offer, 22);
        sign(wpa->ptk, reply, total);
        *reply_bytes = total;
        return XO_WPA_SECOND;
    }

    /* Message 3: the access point proves it knows the key too, and sends
     * the group key, wrapped. */
    if (!wpa->have_ptk || !(info & INFO_INSTALL) || !(info & INFO_SECURE) || !(info & INFO_ENCRYPTED))
        return XO_WPA_IGNORED;
    if (compare(eapol + 9, wpa->replay, 8) <= 0) return XO_WPA_IGNORED;
    if (!proved(wpa->ptk, eapol, bytes)) return XO_WPA_BAD_PROOF;
    if (compare(eapol + 17, wpa->anonce, 32) != 0) return XO_WPA_MALFORMED;
    u32 key_bytes = group_key_in(wpa->ptk + 16, eapol + FIXED, data_bytes, wpa->group_key, &wpa->group_key_index);
    if (!key_bytes) return XO_WPA_MALFORMED;
    wpa->group_key_bytes = key_bytes;
    copy(wpa->replay, eapol + 9, 8);
    /* Message 4: acknowledged. */
    u32 total = begin(reply, 2u | INFO_PAIRWISE | INFO_MIC | INFO_SECURE, wpa->replay, 0);
    sign(wpa->ptk, reply, total);
    *reply_bytes = total;
    wpa->done = 1;
    return XO_WPA_FOURTH;
}

/* ---- The group key renewed (M102) ---- */

void xo_wpa_group_forget(struct xo_wpa_group *group) {
    if (group) clear((u8 *)group, sizeof(*group));
}

void xo_wpa_group_keep(struct xo_wpa_group *group, const struct xo_wpa *wpa) {
    xo_wpa_group_forget(group);
    if (!group || !wpa || !wpa->done) return;
    copy(group->kck, wpa->ptk, 16);
    copy(group->kek, wpa->ptk + 16, 16);
    copy(group->replay, wpa->replay, 8);
    group->armed = 1;
}

u32 xo_wpa_group_input(struct xo_wpa_group *group, const u8 *eapol, u32 bytes, u8 *reply, u32 *reply_bytes) {
    if (reply_bytes) *reply_bytes = 0;
    if (!group || !eapol || !reply || !reply_bytes || !group->armed || bytes < FIXED) return XO_WPA_GROUP_IGNORED;
    if (eapol[1] != 3u || eapol[4] != 2u) return XO_WPA_GROUP_IGNORED;
    u32 body = be16(eapol + 2), info = be16(eapol + 5), data_bytes = be16(eapol + 97);
    if (body + 4u > bytes || body < FIXED - 4u || data_bytes > body + 4u - FIXED) return XO_WPA_GROUP_IGNORED;
    bytes = body + 4u;                      /* What follows is padding. */
    if ((info & INFO_VERSION) != 2u || !(info & INFO_ACK) || (info & (INFO_ERROR | INFO_REQUEST)))
        return XO_WPA_GROUP_IGNORED;
    if (info & INFO_PAIRWISE)               /* The four messages again: only their first is told. */
        return (info & INFO_MIC) ? XO_WPA_GROUP_IGNORED : XO_WPA_GROUP_PAIRWISE;
    /* Message 1 of the group's two: proved, secure, the key wrapped. */
    if (!(info & INFO_MIC) || !(info & INFO_SECURE) || !(info & INFO_ENCRYPTED) || (info & INFO_INSTALL))
        return XO_WPA_GROUP_IGNORED;
    if (compare(eapol + 9, group->replay, 8) <= 0) return XO_WPA_GROUP_IGNORED;
    if (!proved(group->kck, eapol, bytes)) return XO_WPA_GROUP_BAD_PROOF;
    u8 key[32];
    u32 index = 0, key_bytes = group_key_in(group->kek, eapol + FIXED, data_bytes, key, &index);
    if (key_bytes == 16u) copy(group->key, key, 16);
    clear(key, sizeof(key));
    if (key_bytes != 16u) return XO_WPA_GROUP_MALFORMED;  /* Only CCMP's, as when connecting. */
    group->key_index = index;
    copy(group->replay, eapol + 9, 8);
    /* Message 2: acknowledged, with the counter of message 1. */
    u32 total = begin(reply, 2u | INFO_MIC | INFO_SECURE, group->replay, 0);
    sign(group->kck, reply, total);
    *reply_bytes = total;
    return XO_WPA_GROUP_NEW;
}
