#ifndef XENONOS_WIFISTORE_H
#define XENONOS_WIFISTORE_H
#include "xenonos.h"

/* The networks the user asked to remember (2026-11-29: "garder les
 * paramètres pour se reconnecter à des réseaux connus après un
 * redémarrage"), as kept in the save file WIFI.SAV on the key.
 *
 * For each network: its name and its 32-byte master key. The master key is
 * what WPA2 derives from the passphrase and the name; the passphrase itself
 * is never stored and cannot be found back from it. But it is all a device
 * needs to join that network: whoever reads the key can join it. It is NOT
 * encrypted (the kernel has no secret to encrypt it with). Never show, log
 * or send the contents of this store.
 *
 * Pure: these functions only edit a payload of at most XO_WIFISTORE_BYTES
 * bytes; reading and writing the file is the caller's business.
 */
#define XO_WIFISTORE_BYTES 459u         /* Header and seven networks. */
#define XO_WIFISTORE_NETWORKS 7u

/* Number of networks in a payload; 0 when it is empty or not a store. */
u32 xo_wifistore_count(const u8 *payload, u32 length);
/* Copies the master key of a network into `key`. Returns 1 when found. */
u32 xo_wifistore_find(const u8 *payload, u32 length, const u8 *name, u32 name_bytes, u8 key[32]);
/* Adds a network, or replaces its key if it is already there; the oldest
 * one gives way when the store is full. `payload` holds XO_WIFISTORE_BYTES
 * bytes; an unusable payload is started afresh. Returns the new length, or
 * 0 when the name is not acceptable (1 to 32 bytes). */
u32 xo_wifistore_put(u8 *payload, u32 length, const u8 *name, u32 name_bytes, const u8 key[32]);
/* An empty store. Returns its length. */
u32 xo_wifistore_clear(u8 *payload);

#endif
