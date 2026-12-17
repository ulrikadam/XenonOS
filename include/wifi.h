#ifndef XENONOS_WIFI_H
#define XENONOS_WIFI_H
#include "xenonos.h"

/* Study of the console's internal Wi-Fi module (docs/WIFI.md). XenonOS has
 * no Wi-Fi. This asks the module which state it is in and, when asked to,
 * starts the firmware the module carries in its own memory. Nothing is ever
 * written to the module's storage: a power cycle undoes everything.
 */
enum { XO_WIFI_UNKNOWN, XO_WIFI_BOOT_ROM, XO_WIFI_FIRMWARE };
enum {
    XO_WIFI_OK,
    XO_WIFI_ABSENT,             /* No module identified. */
    XO_WIFI_NO_PIPE,            /* It does not offer the expected command pipe. */
    XO_WIFI_ACTIVATION,         /* It refused its configuration. */
    XO_WIFI_SEND,               /* A message could not be sent. */
    XO_WIFI_SILENT,             /* The first question got no answer. */
    XO_WIFI_RECEIVE,            /* A read failed otherwise than by silence. */
    XO_WIFI_UNEXPECTED,         /* Answers that neither state explains. */
    XO_WIFI_NOT_STARTED,        /* Start message sent, "started" event never came. */
    XO_WIFI_NO_INIT             /* Started, but no answer to the initialisation. */
};
#define XO_WIFI_MESSAGES 14u
#define XO_WIFI_MESSAGE_BYTES 64u

struct xo_wifi_message {
    u32 sent;                   /* 1: kernel to module; 0: module to kernel. */
    u32 bytes;
    u8 data[XO_WIFI_MESSAGE_BYTES];
};

struct xo_wifi_probe {
    u32 outcome;                /* XO_WIFI_OK ... */
    u32 code;                   /* Failure code of the request or transfer. */
    u32 state;                  /* What answered the first question. */
    u32 controller, port;
    u32 started;                /* 1: this call started the firmware. */
    u32 initialised;            /* 1: the firmware answered the initialisation... */
    u32 init_result;            /* ...with this result (0 = accepted). */
    u32 messages;               /* Everything exchanged, in order. */
    struct xo_wifi_message message[XO_WIFI_MESSAGES];
};

/* With `start` zero: one question, the module is left as it is. Otherwise,
 * if (and only if) its boot program answered, the firmware is started and
 * initialised. Blocks for up to about 25 seconds. Returns out->outcome. */
u32 xo_wifi_probe(struct xo_wifi_probe *out, u32 start);
u32 xo_wifi_restart(void);              /* V1.6.0: xo_wifi_probe(start), nothing shown. */
/* The same, with every message and the conclusion printed on the console. */
u32 xo_wifi_report(u32 start);

/* ---- Hearing the networks around (kernel/wifiscan.c) ----
 * A passive scan: the module listens on channels 1 to 13 and transmits
 * nothing. Hardware addresses never leave kernel/wifiscan.c. */
enum { XO_WIFI_SEC_OPEN, XO_WIFI_SEC_WEP, XO_WIFI_SEC_WPA, XO_WIFI_SEC_WPA2 };
#define XO_WIFI_NETWORKS 32u

struct xo_wifi_network {
    u32 channel;                /* 0 when its beacon did not say. */
    u32 signal;                 /* As a positive number: 54 means -54 dBm. */
    u32 security;               /* XO_WIFI_SEC_... */
    u32 name_bytes;             /* 0: hidden name. */
    u8 name[32];
    u32 joinable;               /* 1: named, WPA2 with CCMP and a shared passphrase. */
};

enum {
    XO_WIFI_SCAN_OK,
    XO_WIFI_SCAN_MODULE,        /* The firmware could not be reached or started. */
    XO_WIFI_SCAN_SEND,          /* A command could not be sent. */
    XO_WIFI_SCAN_SILENT,        /* A command got no answer. */
    XO_WIFI_SCAN_RECEIVE,       /* A read failed. */
    XO_WIFI_SCAN_REFUSED,       /* The firmware refused the scan command. */
    XO_WIFI_SCAN_MALFORMED      /* An answer contradicted its own length. */
};

struct xo_wifi_scan {
    u32 outcome;
    u32 stage;                  /* 0 start, 1 characteristics, 2 receiver on, 3 listening. */
    u32 code;                   /* Probe outcome, transfer code or firmware result. */
    u32 info;                   /* 1: the six fields below were read. */
    u32 hardware, version, region, antennas, release, capabilities;
    u32 filter_result;          /* The firmware's result for "receiver on". */
    u32 commands, answer_bytes; /* Scan commands answered; bytes received for them. */
    u32 seen;                   /* Access points heard, including those beyond the table. */
    u32 count;                  /* Entries in `network`, strongest first. */
    struct xo_wifi_network network[XO_WIFI_NETWORKS];
};

/* Blocks for up to about half a minute. Returns out->outcome. */
u32 xo_wifi_scan(struct xo_wifi_scan *out);
/* The same, shown as a full page (names on the screen only) and summed up
 * in the network log without any name or address. The list is kept, with
 * what is needed to join one of its networks, until xo_wifi_forget. */
u32 xo_wifi_scan_page(void);
u32 xo_wifi_listed(void);               /* Rows of the page that can be pointed at. */
void xo_wifi_list_draw(u32 selection);  /* The page again, cursor on that row. */
void xo_wifi_forget(void);              /* Erases the list and its details. */

/* ---- Association test (step 5c): no password involved ----
 * Associates with one listed network, waits for the first security message
 * the access point sends by itself, then leaves. */
enum {
    XO_WIFI_JOIN_OK,            /* Associated, and the first message arrived. */
    XO_WIFI_JOIN_UNFIT,         /* No such row, or not WPA2-CCMP with a passphrase. */
    XO_WIFI_JOIN_SEND, XO_WIFI_JOIN_SILENT, XO_WIFI_JOIN_RECEIVE, XO_WIFI_JOIN_MALFORMED,
    XO_WIFI_JOIN_REFUSED,       /* The association was refused: see `status`. */
    XO_WIFI_JOIN_NO_FRAME       /* Associated, but nothing came on the data pipe. */
};
#define XO_WIFI_JOIN_EVENTS 8u
struct xo_wifi_join {
    u32 outcome, code;
    u32 answered;               /* 1: the association command was answered. */
    u32 status, capability, identifier;
    u32 events, event[XO_WIFI_JOIN_EVENTS];     /* Firmware events seen meanwhile. */
    u32 frames;                 /* Frames received on the data pipe. */
    u32 frame_bytes, ethertype; /* Of the first one. */
    u32 eapol;                  /* 1: it is an EAPOL frame... */
    u32 eapol_type, key_info, key_data_bytes;   /* ...with these public fields. */
    u32 left, left_result;      /* 1: a deauthentication was sent; its result. */
};
u32 xo_wifi_join(u32 row, struct xo_wifi_join *out);
u32 xo_wifi_join_page(u32 row);

/* ---- Connection with the passphrase (step 5b) ----
 * Associates, runs the WPA2 handshake (kernel/wpa.c), hands the two keys to
 * the module, asks the access point for an address (DHCP, by the user's
 * decision of 2026-11-29), answers ARP and ping for twenty seconds, and
 * leaves. The passphrase is used and
 * forgotten; neither it nor any key is shown, logged or kept. */
enum {
    XO_WIFI_LINK_OK,            /* Handshake complete, keys accepted by the module. */
    XO_WIFI_LINK_UNFIT,         /* Row, network or passphrase length not acceptable. */
    XO_WIFI_LINK_ASSOCIATION,   /* See `join`. */
    XO_WIFI_LINK_NO_FIRST,      /* Associated, the access point never started. */
    XO_WIFI_LINK_NO_THIRD,      /* Our proof was not accepted: wrong passphrase, most likely. */
    XO_WIFI_LINK_BAD_PROOF,     /* The access point's own proof was wrong. */
    XO_WIFI_LINK_MALFORMED,     /* Its third message could not be used. */
    XO_WIFI_LINK_SEND,          /* A handshake message could not be sent. */
    XO_WIFI_LINK_KEYS           /* The module refused a key. */
};
struct xo_wifi_link {
    u32 outcome, code;
    struct xo_wifi_join join;   /* The association part. */
    u32 first, second, third, fourth;   /* Handshake messages received (1, 3) and sent (2, 4). */
    u32 keys, pairwise_result, group_result;    /* Keys the module answered for. */
    u32 frames_after;           /* Frames received once the keys are in. */
    u32 dhcp;                   /* 0 nothing, 1 an address was offered, 2 it was granted. */
    u32 address, mask, router, lease_seconds;
    u32 arps, pings;            /* Unused since the link stays up (M24). */
    u32 kept;                   /* 1: the link stays up after this call. */
};
u32 xo_wifi_connect(u32 row, const u8 *passphrase, u32 bytes, struct xo_wifi_link *out);
u32 xo_wifi_connect_page(u32 row, const u8 *passphrase, u32 bytes);
/* Sixteen bytes that differ from one call and one power-on to the next:
 * provided by the kernel proper (kernel/main.c), from its clocks. */
void xo_wifi_entropy(u8 out[16]);
/* Called again and again while the Wi-Fi link is held: lets the kernel
 * proper (kernel/main.c) keep its clock and its wired log going, so that
 * the PC learns the address while it can still be pinged. */
void xo_wifi_tick(void);
/* V1.56.1: the reconnection's steps told as they end (xo_wifi_auto): the list of networks (its count), then each
 * try to join one (its outcome); 0: nobody told. */
enum { XO_WIFI_MARK_SCAN = 1, XO_WIFI_MARK_JOIN = 2, XO_WIFI_MARK_JOIN_KEPT = 3,   /* 3: V1.59.0, the one kept. */
       XO_WIFI_MARK_SCAN_ONE = 4 };                                                 /* V1.60.0: its channel alone. */
void xo_wifi_on_mark(void (*hook)(u32 step, u32 value));
/* V1.59.0: the access point (its hardware address) that gave an address last time, tried first by xo_wifi_auto
 * when it is heard (0: none); V1.60.0: with its channel (1 to 11; 0: not known), listened to alone first. The
 * one that gave it in the last xo_wifi_auto (1, its channel), or none (0). */
void xo_wifi_prefer(const u8 bssid[6], u32 channel);
u32 xo_wifi_auto_point(u8 bssid[6], u32 *channel);

/* ---- A link that stays up (M24) ----
 * After a connection that obtained an address, the kernel stays on the
 * network: xo_wifi_service is called on every turn of the main loop and
 * does not wait; it answers ARP and ping for the leased address and hands
 * back a command datagram, if one came. xo_wifi_log sends the next waiting
 * log line over the link. */
struct xo_net_command;
u32 xo_wifi_online(void);
void xo_wifi_service(struct xo_net_command *command);
/* V1.43.0: 1 when the last xo_wifi_service took a frame (then 0 until the next one does): the caller serves
 * again, so that every frame that came is taken in one turn. And the frames that were not whole (shorter than
 * their own header says) since the link came up: refused as before, counted now. */
u32 xo_wifi_took(void);
u32 xo_wifi_broken(void);
void xo_wifi_log(void);
void xo_wifi_watch(void);
/* Since the link came up: frames received, frames sent, sends that failed,
 * the last failure code, log lines sent over the link. */
void xo_wifi_counters(u32 out[5]);               /* About once a second: has the access point cut the link? */
void xo_wifi_disconnect(void);          /* Tells the access point, and forgets the link. */
/* M101: the lease of the link kept up, asked again half way through (and
 * afresh when refused or run out). Called on every turn of the main loop
 * with its clock; xo_wifi_renew asks again now. */
struct xo_dhcp_client;
void xo_wifi_lease(u32 now_ms);
void xo_wifi_renew(void);
const struct xo_dhcp_client *xo_wifi_dhcp(void);
/* M102: how many times the box's new group key was installed on this link. */
u32 xo_wifi_group_renewals(void);
/* M103: each frame the link receives, once served, also goes to `hook`
 * (the way out, kernel/inet.c, through kernel/main.c); xo_wifi_send sends
 * one frame (0: sent); xo_wifi_mac is the module's address, for those
 * frames only (never shown or logged). */
void xo_wifi_on_frame(void (*hook)(const u8 *frame, u32 length));
u32 xo_wifi_send(const u8 *frame, u32 bytes);
const u8 *xo_wifi_mac(void);
/* M107: how many times the link was lost by itself (the access point cut
 * it, the module stopped taking frames or was gone, the router gave no
 * address any more), never when it was left on purpose; and the wait
 * before try `attempt` (from 0) to join a remembered network again, 0 when
 * there is to be no more. */
u32 xo_wifi_losses(void);
u32 xo_wifi_retry_wait(u32 attempt);

/* Which processor thread calculated the master key of the last connection
 * by passphrase (0: this one), and how long it took. */
u32 xo_wifi_key_thread(void);
u32 xo_wifi_key_ms(void);

/* ---- Known networks (M26, at the user's request) ----
 * After a connection that stays up, the network's name and master key are
 * held until the result page is left, for the user to have them written to
 * the key's WIFI.SAV (kernel/wifistore.c). SECRET: for the store only. */
u32 xo_wifi_kept(u8 name[32], u32 *name_bytes, u8 key[32]);
/* Connects one listed network with a master key instead of a passphrase. */
u32 xo_wifi_connect_key(u32 row, const u8 key[32], struct xo_wifi_link *out);
/* Listens, then connects to the strongest network heard that the store
 * knows. Returns 0 when none is in range (or the store is empty), 1 when
 * connected, 2 when the attempt failed (see *out). */
u32 xo_wifi_auto(const u8 *store, u32 length, struct xo_wifi_link *out);

#endif
