# XenonOS: rules for anyone (human or AI agent) changing this code

XenonOS is an independent bare-metal kernel for the Xbox 360, in C and
PowerPC assembly. No Linux, no XDK, no libxenon linked in. It is started by
XeLL as `xenon.elf`. The documentation in `docs/` is in French; start with
`docs/BOOT.md`, `docs/USB.md`, `docs/RESEAU.md`, `docs/WIFI.md` and
`docs/COEURS.md`.

## Safety rules

- Never write NAND, program eFuses, update firmware or format removable
  media. The internal hard disk, memory units and NAND stay untouched.
- Storage: the ONLY permitted write is the one in `docs/SAUVEGARDE.md`:
  rewriting in place the single 512-byte sector of an existing `*.SAV` file
  that is blank or already a XenonOS save (`kernel/save.c` ->
  `xo_disk_write` -> `xo_usb_storage_write`). Never create, delete, rename
  or resize a file; never write a directory entry, the FAT, the boot sector
  or the partition table. SCSI opcodes are limited to 00, 03, 12, 25, 28,
  2A, 35. Tests compare the whole simulated key before and after a save.
- Disc drive (`kernel/dvd.c`): read only. The only packets are INQUIRY
  (12), REQUEST SENSE (03) and READ (28). Never send a packet that writes,
  changes a drive setting or carries a drive key; no game discs. Never
  access the internal hard disk's controller (0xea001300): the tests check
  both after every test.
- Wi-Fi module: volatile commands only. Never write its flash or permanent
  settings. Send the firmware start message ("MRVL") only after the boot
  ROM has answered in the same call: sent to a running firmware it blocks
  the command pipe.
- Scanning is passive (the module listens, transmits nothing). The module
  only transmits to join a network the user picked on the screen, or one
  they chose to remember.
- Secrets: the Wi-Fi passphrase, the master key (PMK), session keys, every
  hardware (MAC) address and the neighbours' network names must never reach
  the network log, a document or a test fixture taken from real life.
  `WIFI.SAV` holds name + PMK of remembered networks, unencrypted: never
  print, log or commit one. Screens showing such data are "private": the
  remote `TEXTE` command refuses to send them (`xo_menu_private`).
- Network: fixed link-local address on the cable, no DHCP there. On Wi-Fi:
  DHCP (private addresses only), ARP, ping, the UDP log and the UDP command
  port. No DNS, no TCP, nothing meant to leave the local network. Remote
  commands can do what the pad can do, plus reading non-private text.
- System management controller: only two messages are sent, power off and
  the temperature query (0x07, read-only). Never send a message that sets
  a fan speed, a light, a voltage or the processor speed.
- Programs loaded from the key (`.XOA`) run with full privileges: the
  kernel's guarantees do not extend to them, and the docs must say so.

## Engineering rules

- Read `docs/BOOT.md` before touching the entry ABI, memory map, CPU state
  or linker script. Preserve the entry+8 argument reservation and the
  entry+0x60 secondary-thread branch. Only thread 0 initialises BSS.
- Threads 1 to 5 (`kernel/smp.c`, `docs/COEURS.md`) run the jobs handed out
  by `xo_smp_run`. A job may touch only its own stack and the memory its
  argument designates: no screen, USB, network or storage, and no kernel
  code that keeps state (AES builds its tables on first use: thread 0 only).
- A program from the key runs on a helper thread and is given `remote_api`
  (`kernel/main.c`): every service is a request carried out by thread 0.
  Never hand a program a function that touches a device from its own
  thread; a new service needs its `remote_` twin and its `serve` case.
  What they wait on before the gate opens must be loaded data, not BSS.
- Everything a USB controller reads or writes lives in `xo_usb_pool`. Keep
  its one-writer-per-cache-line layout and call `xo_dma_sync` around every
  access (`docs/USB.md`). A pending asynchronous read must be withdrawn
  before queueing a transfer on the same line.
- Register sequences taken from libxenon (Ethernet, sound, SMC, EHCI/OHCI
  start) are kept in the same order; do not "improve" them without a test
  on real hardware.
- Every value read from the key, the network or the Wi-Fi module is
  untrusted: validate lengths before use. There is a test with damaged
  input for each parser; add one with any new parser.
- The services given to programs (`include/xo_app.h`) are append-only;
  changing `struct xo_api` means bumping `XO_API_VERSION`.
- Menu actions that cannot be undone need a fresh button press and a
  confirmation screen.
- The kernel has no libc: no `memcpy`/`memset` (avoid structure copies).
- Idle threads rest with hint instructions only (`or 1,1,1`, `or 2,2,2`,
  `or 31,31,31` in `kernel/smp.c`). Never stop a thread or a core (CTRL,
  TSCR, HID1 registers) while the kernel has no interrupt to wake it.
- Programs draw in a hidden image (`XO_BACK_BASE` in `kernel/main.c`),
  copied to the screen by `gfx_present`. Do not write GPU registers to
  flip images without a way to wait for the vertical blank.

## Validation rules

- Build: `python scripts/build.py`, then
  `python -m unittest discover -s tests -v` (Windows x64; the tests compile
  the same C for the PC and run it against simulated hardware).
- Report PC validation and console validation separately
  (`docs/VALIDATION.md`). A PC test never proves PowerPC execution. The
  images in `docs/images/` are PC simulations, not console screenshots.
- A simulated device only proves that the code does what was intended, not
  that the real device behaves as simulated. Say which behaviours of a
  simulator were observed on hardware and which were assumed.
- `xenon-crashtest.elf` is a deliberate-fault build: never present it as
  the normal kernel.
- Documentation in French; code comments and identifiers in English.
