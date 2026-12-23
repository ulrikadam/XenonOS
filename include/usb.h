#ifndef XENONOS_USB_H
#define XENONOS_USB_H
#include "xenonos.h"
#include "pad.h"

/* Bus addresses of the four USB host controllers, from libxenon usbmain.c and
 * tinyehci.c. They are the low 32 bits; the accessors add the 0x200 prefix. */
#define XO_OHCI0 0xea002000u
#define XO_EHCI0 0xea003000u
#define XO_OHCI1 0xea004000u
#define XO_EHCI1 0xea005000u
#define XO_USB_MAX_PORTS 8u
#ifdef XO_IN_LOADER
#define XO_USB_POOL_BYTES 20480u                /* The small loader's, unchanged. */
#else
#define XO_USB_POOL_BYTES 61440u                /* V1.6.0: the Wi-Fi's frames; V1.40.1: two pages; V1.41.1: seven. */
#endif
#define XO_USB_RUN_SECTORS 16u         /* Sectors one read command can bring: 8 KiB. */

/* Platform hooks: assembly on the console, a simulator in the PC tests.
 * Registers are little-endian (libxenon read32/write32 byte-swap them). */
u32 xo_mmio_read32le(u32 bus_address);
void xo_mmio_write32le(u32 bus_address, u32 value);
void xo_delay_ms(u32 milliseconds);
void xo_delay_eighth(void);             /* V1.62.1: an eighth of a millisecond (kernel/smc.c). The kernel's only. */
/* Address a device must use to reach kernel memory (physical RAM address). */
u32 xo_bus_address(const void *memory);
/* Writes the CPU cache lines of this range to RAM and forgets them. Called
 * after the kernel wrote memory a controller will read, and before the
 * kernel reads memory a controller may have written. */
void xo_dma_sync(const void *memory, u32 bytes);
/* V1.42.1: the first 16 bytes of the memory as four little-endian words, as a controller reads them. Read
 * only, for the state written when the fast controller fails. */
void xo_ram_low(u32 out[4]);

/* The only memory the controllers are ever given addresses of. */
extern u8 xo_usb_pool[XO_USB_POOL_BYTES];

/* Step 1: reads registers only and prints them. Returns the number of
 * controllers that answered like OHCI 1.x. */
u32 xo_usb_probe(void);
/* Step 2: resets the EHCI controllers so every port is routed to OHCI,
 * resets and starts the OHCI controllers and powers the ports. Returns the
 * number of OHCI controllers running. */
u32 xo_usb_start(void);
/* Step 3, about 20 times per second: reports plugged and unplugged devices,
 * identifies new ones and attaches the first game pad found. */
void xo_usb_poll(void);
/* About once per millisecond: collects pad packets. Returns XO_PAD_* flags
 * when the pad state changed. No register access. */
u32 xo_usb_poll_pad(void);
/* A USB keyboard (the simple "boot" kind every keyboard speaks). Call
 * about every millisecond, then take the keys newly pressed one by one:
 * the key's number in the keyboard's report, and the modifier byte of
 * that report. Nothing typed is ever logged. */
void xo_usb_poll_keyboard(void);
u32 xo_usb_key_take(u32 *usage, u32 *modifiers);
u32 xo_usb_keyboard(void);              /* 1 while a keyboard is followed. */
/* The newest key still kept down (0 for none) and the modifiers with it. */
u32 xo_usb_key_held(u32 *modifiers);
/* Asks the pad to light its first player LED (wired pad, or the pad linked
 * to the wireless receiver). Does nothing when it cannot be sent right now. */
void xo_usb_pad_led(void);
/* V1.85.0: player 1 to 4's two motors (libxenon's usbctrl_set_rumble), `big` the left (heavy) one and `small`
 * the right, 0 to 255; both 0 stops them. Sent as soon as the pad can take it. 0 when that player has no pad. */
u32 xo_usb_pad_rumble(u32 player, u32 big, u32 small);
/* The key at high speed (docs/USB.md). Every other device of the key's
 * controller is let go of for an instant when the switch is made, and
 * found again by the ordinary controller as if it had just been plugged
 * in: the pad and the Wi-Fi module, when they are there, stop for a few
 * seconds. With `shared_allowed` zero the switch is refused in that case
 * (XO_FAST_SHARED) and nothing changes. Whatever goes wrong, the key comes
 * back at ordinary speed by itself. */
#define XO_SHARES_PAD 1u
#define XO_SHARES_WIFI 2u
#define XO_SHARES_OTHER 4u
#define XO_SHARES_KEYBOARD 8u
/* What else is on the key's controller: XO_SHARES_* bits; 0 without a key. */
u32 xo_usb_storage_shares(void);
enum {
    XO_FAST_OK, XO_FAST_ALREADY, XO_FAST_NO_KEY, XO_FAST_SHARED, XO_FAST_START, XO_FAST_NO_DEVICE,
    XO_FAST_NOT_A_KEY, XO_FAST_REFUSED
};
struct xo_usb_fast {
    u32 controller;                     /* 0 or 1. */
    u32 stage_code;                     /* What the step that failed returned. */
    u32 plugs, fast_plugs;              /* Plugs of the controller; plugs with a high-speed device. */
    u32 packet;                         /* Bytes of a packet of the key at high speed. */
    u32 shares;                         /* XO_SHARES_* of the key's controller before the switch. */
};
u32 xo_usb_storage_fast(struct xo_usb_fast *report, u32 shared_allowed);
u32 xo_usb_storage_is_fast(void);

/* What the kernel learnt about the device on one port when it was plugged. */
enum { XO_USB_NONE, XO_USB_UNKNOWN, XO_USB_PAD, XO_USB_PAD_RECEIVER, XO_USB_KEY, XO_USB_KEYBOARD };
struct xo_usb_identity {
    u32 kind;                           /* XO_USB_*; XO_USB_NONE: nothing identified. */
    u32 vendor, product, device_class;
};
#define XO_USB_CONFIG_KEPT 192u         /* Bytes of the configuration descriptor kept. */
u32 xo_usb_controllers(void);           /* Always 2. */
u32 xo_usb_ports(u32 controller);       /* 0 when the controller is not running. */
/* Returns 1 and fills *out when a device was identified on that port. */
u32 xo_usb_identity(u32 controller, u32 port, struct xo_usb_identity *out);
/* The raw descriptors the device returned when it was identified: 18 bytes
 * of device descriptor and up to XO_USB_CONFIG_KEPT bytes of configuration
 * (interfaces and endpoints). Returns 1 when available. Read-only data. */
u32 xo_usb_descriptors(u32 controller, u32 port, const u8 **device, const u8 **config,
                       u32 *config_bytes);

/* USB storage. Reading is unrestricted; the only write is one whole block
 * at a time through xo_usb_storage_write, used solely for save files.
 * Generation is 0 while no usable key is attached; it changes whenever a
 * key is attached, so a mounted volume can tell that the key was replaced. */
/* ---- Command pipe of the internal Wi-Fi module (study, docs/WIFI.md) ----
 * Only transport: what is said on the pipe is decided in kernel/wifi.c. */
enum { XO_USB_WIFI_OPEN, XO_USB_WIFI_ABSENT, XO_USB_WIFI_NO_PIPE, XO_USB_WIFI_REFUSED };
/* Finds the module (045E:0765 with bulk endpoint 1 both ways in a vendor
 * interface), selects its configuration and opens the pipe if it is not open
 * yet. `code` receives the request's failure code for XO_USB_WIFI_REFUSED. */
u32 xo_usb_wifi_open(u32 *controller, u32 *port, u32 *code);
/* Return values of both: 0 = done, 1 = nothing happened within `limit_ms`
 * (the pipe stays usable), 3 = pipe not open or bad arguments, other =
 * transfer error (the pipe is closed; the next xo_usb_wifi_open opens it
 * again).
 * Send: one whole message of at most XO_USB_WIFI_MESSAGE bytes, cut into
 * packets; it ends with a packet that is not full, an empty one when its
 * length is a multiple of the packet size (as the Linux driver does).
 * Receive: ONE packet of at most 64 bytes; a message longer than that is
 * read packet by packet by the caller. */
#define XO_USB_WIFI_MESSAGE 1024u
u32 xo_usb_wifi_send(const u8 *data, u32 bytes, u32 limit_ms);
u32 xo_usb_wifi_receive(u8 *out, u32 capacity, u32 *bytes, u32 limit_ms);
/* The same on the module's DATA pipe (bulk endpoint 2), where network
 * frames travel. It is opened together with the command pipe when the
 * module offers it; otherwise both return 3. */
#define XO_USB_WIFI_FRAME 1600u
u32 xo_usb_wifi_data_send(const u8 *data, u32 bytes, u32 limit_ms);
u32 xo_usb_wifi_data_receive(u8 *out, u32 capacity, u32 *bytes, u32 limit_ms);
/* The same without waiting, for a link that stays up: the first call leaves
 * a read pending in the controller, later calls look whether a packet has
 * come. Returns 0 with one packet, 1 when none has come yet. `capacity`
 * must be at least 64. A waiting read cancels the pending one first. */
u32 xo_usb_wifi_data_poll(u8 *out, u32 capacity, u32 *bytes);
#ifndef XO_IN_LOADER
/* V1.41.0: 1 while the module is at high speed, beside the fast key. */
u32 xo_usb_wifi_is_fast(void);
/* V1.41.1, V1.41.2: what the module at high speed did since the last call
 * (then counted again from zero): frames taken, frames too big (dropped),
 * times its queue of reads was started again. */
struct xo_usb_wifi_stats {
    u32 fast, frames, too_big, restarts;
    u32 recovered;                      /* V1.41.3: times its pipes were taken up again after a hard error. */
    u32 kept, full;                     /* V1.43.0: frames taken while a transfer waited; times every armed read
                                         * was found done at once (the module had nowhere left to put a frame). */
};
void xo_usb_wifi_take_stats(struct xo_usb_wifi_stats *out);
/* V1.43.0: a room for the module's frames kept while a transfer of the fast controller waits, lent for good
 * (0: back to the driver's own twelve). Taken while none is kept: 1 when it was, 0 to be asked again. */
u32 xo_usb_wifi_room(u8 *memory, u32 bytes);
/* V1.41.2: the fast controller's state on the console (and so in the
 * journal), when the module is or was at high speed: for a link that is
 * lost. Registers read only. */
void xo_usb_wifi_tell(void);
/* V1.41.0: the module given back to the ordinary controller (nothing to be
 * done with it at high speed), found there again by the next xo_usb_poll.
 * Returns 1 when it was at high speed, 0 otherwise (nothing done). */
u32 xo_usb_wifi_slow(void);
#endif
/* V1.6.0: called after each command of the key (kernel only), so that the
 * kernel's loop can drain the Wi-Fi meanwhile. 0: none. */
void xo_usb_storage_on_turn(void (*hook)(void));
/* V1.56.0 (the user's "Oui, derrière le menu", docs/DEMARRAGE-ANIME.md): while the Wi-Fi waits for its module
 * at high speed (its answers, its frames), `hook` is called every turn of the wait, never inside itself; it may
 * read the pads (the slow controller) and draw, never the Wi-Fi or the key. 0: none. The kernel's only. */
void xo_usb_on_wait(void (*hook)(void));

u32 xo_usb_storage_generation(void);
u32 xo_usb_storage_blocks(void);
/* Reads one 512-byte block. Returns 0 on success. */
u32 xo_usb_storage_read(u32 block, u8 *out);
/* `count` sectors in a row, 1 to XO_USB_RUN_SECTORS, with one command. */
u32 xo_usb_storage_read_many(u32 number, u32 count, u8 *out);
/* Writes one 512-byte block, then asks the key to commit it. Returns 0 on
 * success. Callers must have checked that the block belongs to a save file:
 * see kernel/save.c and xo_disk_write. */
u32 xo_usb_storage_write(u32 block, const u8 *data);
/* V1.5.3: 1 to XO_USB_RUN_SECTORS sectors by one WRITE (10), for the
 * backup's files only (xo_disk_write_many). Not in the loader. */
u32 xo_usb_storage_write_many(u32 block, u32 count, const u8 *data);
/* V1.31.1: the same WRITE (10) without its SYNCHRONIZE CACHE, left to
 * xo_usb_storage_commit; the key's writer only (kernel/disk.c, `key_write_many`):
 * it commits once a piece and before anything points at what it wrote. */
u32 xo_usb_storage_write_cached(u32 block, u32 count, const u8 *data);
u32 xo_usb_storage_commit(void);
/* Current pad state, or 0 when no pad is attached. */
const struct xo_pad_state *xo_usb_pad(void);

#ifndef XO_IN_LOADER
/* V1.14.0 (M144): more pads (players 2 to 4: another wired pad, the
 * receiver's other places), a boot mouse and one hub on a console's plug,
 * read about every millisecond like the first pad. Returns the XO_PAD_*
 * flags of the other pads that changed. */
u32 xo_usb_poll_more(void);
/* The pad that has player `player`'s light (1: the first pad, as
 * xo_usb_pad gives it), or 0 when none is linked. */
const struct xo_pad_state *xo_usb_player(u32 player);
/* The mouse: its buttons (1 left, 2 right, 4 middle) and its moves since the
 * last call (x right, y down, the wheel up). 0 when no mouse is followed. */
struct xo_usb_mouse {
    u32 buttons, changed;
    int dx, dy, wheel;
};
u32 xo_usb_mouse_take(struct xo_usb_mouse *out);
u32 xo_usb_hub_ports(void);             /* The hub's ports, 0 without a hub. */
u32 xo_usb_mouse_there(void);           /* V1.34.0: 1 while a mouse is followed. */
u32 xo_usb_pads(void);                  /* V1.34.0: the pads that have a player's light (0 to 4). */
/* V1.9.0: an ordinary controller's interrupts allowed (the OHCI standard's)
 * or not; what it asked for, cleared; whether it runs. */
void xo_usb_irq(u32 index, u32 on);
u32 xo_usb_irq_ack(u32 index);
u32 xo_usb_running(u32 index);
#endif

#endif
