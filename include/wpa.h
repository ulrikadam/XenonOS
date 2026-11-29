#ifndef XENONOS_WPA_H
#define XENONOS_WPA_H
#include "xenonos.h"

/* The station side of the WPA2-Personal four-message handshake (IEEE
 * 802.11, key descriptor version 2: HMAC-SHA1 and AES key wrap), for the
 * Wi-Fi study (docs/WIFI.md, step 5b). Pure: it is given the EAPOL frames
 * received and writes the ones to send; it touches no hardware.
 *
 * Everything in struct xo_wpa is secret (the keys derive from the Wi-Fi
 * password): never print, log or copy it elsewhere, and call xo_wpa_forget
 * as soon as the keys have been handed to the module.
 */
struct xo_wpa {
    u8 pmk[32];                 /* From the passphrase and the network name. */
    u8 ptk[48];                 /* Confirmation key, encryption key, temporal key. */
    u8 anonce[32], snonce[32];
    u8 access_point[6], station[6];
    u8 replay[8];               /* Counter of the last message accepted. */
    u8 offer[22];               /* Our security offer, as sent when associating. */
    u8 group_key[32];
    u32 group_key_bytes, group_key_index;
    u32 have_ptk, done;
};

enum {
    XO_WPA_IGNORED,             /* Not a handshake message for us, or a stale one. */
    XO_WPA_SECOND,              /* Message 1 accepted: `reply` holds message 2. */
    XO_WPA_FOURTH,              /* Message 3 accepted: `reply` holds message 4; the keys are ready. */
    XO_WPA_BAD_PROOF,           /* Message 3 does not carry a valid proof: not the access point we know. */
    XO_WPA_MALFORMED,           /* Message 3 proved itself but cannot be used. */
};
#define XO_WPA_REPLY_MAX 128u

/* Derives the master key (a fraction of a second: 4096 rounds). `offer` is
 * the 22-byte RSN element sent in the association request; `entropy` is 16
 * bytes as unpredictable as the caller can make them. */
void xo_wpa_start(struct xo_wpa *wpa, const u8 *passphrase, u32 passphrase_bytes, const u8 *name, u32 name_bytes,
                  const u8 access_point[6], const u8 station[6], const u8 offer[22], const u8 entropy[16]);
/* The same from a master key kept from an earlier connection (32 bytes):
 * no passphrase is needed then. */
void xo_wpa_start_key(struct xo_wpa *wpa, const u8 key[32], const u8 access_point[6], const u8 station[6],
                      const u8 offer[22], const u8 entropy[16]);
/* One EAPOL frame from the access point (from its version byte on). Returns
 * XO_WPA_...; for SECOND and FOURTH, `reply` (XO_WPA_REPLY_MAX bytes) holds
 * the EAPOL frame to send back and *reply_bytes its length. */
u32 xo_wpa_input(struct xo_wpa *wpa, const u8 *eapol, u32 bytes, u8 *reply, u32 *reply_bytes);
/* The temporal key for our own frames (16 bytes), valid once FOURTH. */
const u8 *xo_wpa_pairwise_key(const struct xo_wpa *wpa);
void xo_wpa_forget(struct xo_wpa *wpa);

#endif
