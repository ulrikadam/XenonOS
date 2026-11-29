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
#define XO_USB_POOL_BYTES 8192u

/* Platform hooks: assembly on the console, a simulator in the PC tests.
 * Registers are little-endian (libxenon read32/write32 byte-swap them). */
u32 xo_mmio_read32le(u32 bus_address);
void xo_mmio_write32le(u32 bus_address, u32 value);
void xo_delay_ms(u32 milliseconds);
/* Address a device must use to reach kernel memory (physical RAM address). */
u32 xo_bus_address(const void *memory);
/* Writes the CPU cache lines of this range to RAM and forgets them. Called
 * after the kernel wrote memory a controller will read, and before the
 * kernel reads memory a controller may have written. */
void xo_dma_sync(const void *memory, u32 bytes);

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
/* Asks the pad to light its first player LED (wired pad, or the pad linked
 * to the wireless receiver). Does nothing when it cannot be sent right now. */
void xo_usb_pad_led(void);
/* What the kernel learnt about the device on one port when it was plugged. */
enum { XO_USB_NONE, XO_USB_UNKNOWN, XO_USB_PAD, XO_USB_PAD_RECEIVER, XO_USB_KEY };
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

u32 xo_usb_storage_generation(void);
u32 xo_usb_storage_blocks(void);
/* Reads one 512-byte block. Returns 0 on success. */
u32 xo_usb_storage_read(u32 block, u8 *out);
/* Writes one 512-byte block, then asks the key to commit it. Returns 0 on
 * success. Callers must have checked that the block belongs to a save file:
 * see kernel/save.c and xo_disk_write. */
u32 xo_usb_storage_write(u32 block, const u8 *data);
/* Current pad state, or 0 when no pad is attached. */
const struct xo_pad_state *xo_usb_pad(void);

#endif
