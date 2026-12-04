# XenonOS: rules for anyone (human or AI agent) changing this code

XenonOS is an independent bare-metal kernel for the Xbox 360, in C and
PowerPC assembly. No Linux, no XDK, no libxenon linked in. It is started by
XeLL as `xenon.elf`. The documentation in `docs/` is in French; start with
`docs/BOOT.md`, `docs/USB.md`, `docs/RESEAU.md`, `docs/WIFI.md` and
`docs/COEURS.md`.

## Safety rules

- Never write NAND, program eFuses, update firmware or format removable
  media. Memory units and NAND stay untouched.
- Internal hard disk (`docs/DISQUE-DUR.md`): read, and written only by the
  writing series, the user's decision, step by step, each announced.
  `kernel/hdd.c` holds three commands as literal constants: IDENTIFY
  DEVICE (EC), READ SECTORS EXT (24) and, since M88, WRITE SECTORS EXT
  (34), behind its gate (`xo_hdd_write_gate`,
  closed at power-on) and the bounds of the data partition. Never add a
  command that formats, locks or configures the disk, and never copy its
  serial number. Saves and remembered networks stay on the USB key. The
  driver reads the state SPINS times before a pause of a millisecond and
  counts its waits (M93): timing only, the same commands. Since M94 (the
  user's decision) READ and WRITE SECTORS EXT carry up to 32 sectors, as
  libxenon's do (`xo_hdd_read_many`, `xo_hdd_write_many`): the whole run
  inside the data partition, a request counted for each sector (M86's
  guard), an error between two sectors seen at once.
  `kernel/fatx_write.c` (M87) writes only inside the folder XENONOS, every
  sector through its fence; `tests/test_fatx_write.py` runs every rule and
  takes each one out (`FAULTS`). Step 2 (M88): its one use in the kernel is
  `xo_disk_make_home` (`kernel/disk.c`), the empty folder XENONOS, after
  the confirmation screen of the hard disk's files (Y, then A); the gate is
  open only around that call. Step 3 (M89): `xo_disk_make_note`, the file
  XENONOS/BONJOUR.TXT (512 bytes at most), from Y inside XENONOS, then A,
  read back through the reader after. Step 4a (M90):
  `xo_disk_make_folders`, XENONOS/IMAGES, MUSIQUE, VIDEOS and TEXTES (those
  not there yet), from X inside XENONOS, then A. Step 4b, first part
  (M91): the writer also writes a file by pieces (`xo_fatxw_begin`,
  `_append`, `_end`, `_abandon`, which gives back every cluster taken
  unless an entry stands in its place). Step 4b, second part (M92): their
  one caller is `xo_disk_copy` (`kernel/disk.c`), a file of the USB key
  into the folder of its kind inside XENONOS, from Y on the key's files,
  then A; B stops it and everything taken is given back; never a `.SAV`
  (WIFI.SAV holds the Wi-Fi's key), never with a program open, and the
  journal never names the file. Step 5, first part (M96, the user's
  decision): the writer also deletes a file or an empty folder
  (`xo_fatxw_delete`: the chain checked first, the entry marked 0xE5
  first, then its clusters given back, unless another entry of XENONOS
  starts at the same cluster) and moves a file to another folder
  (`xo_fatxw_move`: the new entry first, then the old one marked), both
  inside XENONOS only, never XENONOS itself; everything inside XENONOS is
  taken as XenonOS's own. Step 5, second part (M97): their one caller
  is `kernel/disk.c` (`xo_disk_delete`, `xo_disk_move`), from START
  inside XENONOS on the hard disk's files (never at the root, on XENONOS
  itself, elsewhere or on an empty list), then the confirmation and A;
  never with a program open, and the journal never names the file nor the
  folders. The copy's folder may be chosen with X on its confirmation,
  among XENONOS and the folders directly inside it, read from the hard
  disk (`xo_disk_home_folders`, read only). Any other use (other
  files, other folders, copying, deleting) waits for its own announced
  step. `tests/test_hdd_write.py` checks the
  driver's locks (and takes each one out) and the whole flow byte by byte.
  Remote trials never press X, Y or START on the hard disk's or the USB
  key's files and only B on the writing screens: writing is the user's.
- Storage: the ONLY permitted write is the one in `docs/SAUVEGARDE.md`:
  rewriting in place the single 512-byte sector of an existing `*.SAV` file
  that is blank or already a XenonOS save (`kernel/save.c` ->
  `xo_disk_write` -> `xo_usb_storage_write`). Never create, delete, rename
  or resize a file; never write a directory entry, the FAT, the boot sector
  or the partition table. SCSI opcodes are limited to 00, 03, 12, 25, 28,
  2A, 35. Tests compare the whole simulated key before and after a save.
- Disc drive (`kernel/dvd.c`): read only. The only packets are INQUIRY
  (12), REQUEST SENSE (03), READ (28), READ TOC (43) and READ CD (BE). Never send a packet that writes,
  changes a drive setting or carries a drive key; no game discs. Never
  access the internal hard disk's controller (0xea001300): the tests check
  both after every test.
- Wi-Fi module: volatile commands only. Never write its flash or permanent
  settings. Send the firmware start message ("MRVL") only after the boot
  ROM has answered in the same call: sent to a running firmware it blocks
  the command pipe.
- A send on the Wi-Fi link that keeps failing must not hold the kernel:
  a log line waits 200 ms at most, and MISSES_MOST failed sends in a row
  call the link lost (M93; until M92 a deaf module cost up to two seconds a
  log line until the next power-on). Keep both.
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
  A numbered command is carried out once: `remote_seen` keeps the last
  sixteen numbers (M83; with only the last one, M82 carried out late
  copies again, two presses too many). Keep at least that many, and keep
  the PC's copies later and later (`ATTEMPT_WAITS` in scripts/netlog.py).
  `scripts/essai.py` (`docs/ESSAIS-A-DISTANCE.md`) plays the trials of
  `scripts/essais/*.json` with those two commands only: one button of its
  list at a time, never GUIDE; the screen read again and checked before
  every press; never A on the error screen's trial, power off, forgetting
  the Wi-Fi networks, the pad test or a program; only B on their
  confirmation screens; nothing while a program is in front; from the
  main menu only; it stops at the first surprise. Its rules live in the
  script, never in a trial file; `tests/test_essai.py` checks each one.
  Run it only when the user said "prends la main" and is not at the pad.
- System management controller: four messages are sent, power off and
  three read-only questions, temperatures (0x07), video cable (0x0F) and
  clock (0x04). What it says by itself (0x83: power button, remote
  control, tray) is read, kept and shown, never answered. Never send a
  message that sets a fan speed, a light, a voltage, the processor speed,
  the clock or moves the tray without the user's express request
  (`docs/MATERIEL.md`, `docs/ALIMENTATION.md`). A question the reference
  code does not ask is not asked.
- Hardware inventory (`kernel/hardware.c`): description registers are only
  read, and only at the places the reference code itself uses. Do not add
  a place from memory. The memory test destroys 0x02000000-0x1C000000:
  nothing that must survive may live there.
- Programs loaded from the key (`.XOA`) are built without rights unless
  they say `#define XO_APP_ALL_RIGHTS 1`. One with all rights (that, or
  built before M59) runs with full privileges: the kernel's guarantees do
  not extend to it, the docs must say so, and the kernel asks before
  starting it. `*.SAV` files are never reached through the file services,
  and `WIFI.SAV` is never a program's save.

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
- High-speed USB (`kernel/ehci.c`, `docs/USB.md`): on request only, for the
  key only. Follow libxenon's tinyehci for every register sequence (start
  order, port reset timings, one queue linked then unlinked). Any failure
  must end in `xo_ehci_stop`, which gives every plug back to OHCI. A
  controller that carries the pad receiver or the Wi-Fi module is taken
  only when the caller allows it, after detaching them; the Wi-Fi
  connection is closed before and made again after (`fast_key`).
- A plug is handed back to OHCI with its enable bit cleared in the same
  write, asked again until the owner bit reads back (`xo_ehci_release`,
  as libxenon's `ehci_adquire_port`): a plug in service does not change
  hands. At power-on the key switches by itself only when nothing but a
  keyboard shares its controller (`fast_boot`).
- The Wi-Fi pipes stay in the bulk list when the key comes or goes on the
  same controller (`storage_attach`, `storage_detach`).
  Its structures live in the last page of `xo_usb_pool`, one cache line
  each.
- The 8 KiB before that page receive runs of up to sixteen sectors
  of the key (`xo_usb_storage_read_many`): page-aligned and two pages
  long, because one OHCI transfer descriptor cannot span more.
- Everything a USB controller reads or writes lives in `xo_usb_pool`. Keep
  its one-writer-per-cache-line layout and call `xo_dma_sync` around every
  access (`docs/USB.md`). A pending asynchronous read must be withdrawn
  before queueing a transfer on the same line.
- Register sequences taken from libxenon (Ethernet, sound, SMC, EHCI/OHCI
  start) are kept in the same order; do not "improve" them without a test
  on real hardware.
- PNG and JPEG pictures (`kernel/png.c`, `kernel/jpeg.c`) are decoded in
  three fixed areas above 32 MiB (`XO_FILE_BASE`, `XO_WORK_BASE`,
  `XO_PIXELS_BASE` in `kernel/main.c`), by a job on a helper thread. The
  decoders keep their tables in static memory: one decoding at a time,
  and nothing else may call them meanwhile. Sound files are streamed,
  never loaded whole.
- Every value read from the key, the network or the Wi-Fi module is
  untrusted: validate lengths before use. There is a test with damaged
  input for each parser; add one with any new parser.
- Graphics chip (`kernel/gpu.c`, `docs/PUCE-GRAPHIQUE.md`): five registers
  are read, those libxenon's `xe.c` reads (0x6110, 0x6120, 0x6134, 0x6138,
  0x6534). One function writes, `xo_gpu_show`: the first four, as
  `Xe_SetFrameBufferSurface` does; the user decided it. It is called from
  the trial on the chip's page only, never at start. Any other register
  written, and any other use of this one, needs a new express decision.
- 3D (`kernel/xe.c`, `kernel/xe_ucode.c`, `docs/3D.md`): decided by the
  user, step by step. Every register write, value and command packet is
  libxenon's `drivers/xenos/xe.c` (BSD licence), in the same order; the
  name of the function followed stands above each function. Do not
  reorder, simplify or "explain" them. The microcode is copied by a script
  and pinned by its SHA-256 in the tests. The functions between the two
  GENERATED marks of `kernel/xe.c` are libxenon's own, brought over by
  `scripts/xe_from_libxenon.py`: never edit them by hand; the same script
  runs the original functions on a PC and gives the word count and hash
  the tests expect. `kernel/xe_edram.c` carries libxenon's `edram.c`
  unchanged between its two marks (same script, SHA-256 checked by
  `tests/test_xe_edram.py`): change only the layer above the mark, and
  keep `tests/edram_ref_shim.c`, which runs the same code libxenon's way
  for the comparison, independent of that layer. That file is built with
  `-fwrapv`. `kernel/xe_draw.c` (steps 4 and 5) carries libxenon's drawing
  code the same way, between its LIBXENON-BEGIN and LIBXENON-END marks
  (declarations of `xe.h`, `FLOAT`, some sixty functions of `xe.c`), with
  the shaders, the cube and the calls of libxenon's cube example;
  `scripts/xe_draw_from_libxenon.py` writes it, runs libxenon's whole
  original `xe.c` on a PC and keeps what it sends in
  `tests/xe_draw_golden.json`, which the kernel's output must equal word
  for word. Change only what is outside the marks, never add a register
  access to that file, and keep its matrices computed by the example's
  code on the PC. It is the one file built with the processor's floating
  point (thread 0 only, never in an interrupt), with `-fwrapv` and
  `-fno-strict-aliasing`. Step 6 (the turning cube) is the same code with
  the example's twelve triangles and its poses for 600 of its turns (one
  in sixty: its glRotate counts in degrees, a hundredth of a degree a
  turn), all computed on the PC by that script; the original draws every
  one of them there and the hash of each batch is kept. The cube carries
  the kernel's hidden image, not the image shown as in the example, which
  the chip draws into: that is the one wanted difference, one command
  word, and the example's way stays tested. It runs one image for
  each image of the screen and serves nothing else meanwhile; it ends by
  itself. Steps 4 to 6 make the chip write into the image
  shown: nothing is sent unless the chip shows the kernel's own image, the
  image is written to memory first, and the page is drawn again after.
  A step counts for the start of the command processor it was done on
  (`xo_xe_starts`). Step 7 gives the same calls to the programs of the key
  (`xo_xe_scene_*`, services `g3d_*` of `include/xo_app.h`): everything a
  program gives is checked before libxenon's code sees it, its numbers
  cross `kernel/main.c` as bit patterns only, and its triangles carry the
  hidden image. A program that asks for 3D starts the chip itself (steps
  1 to 3): the user's decision, who started that program; a line goes to
  the journal first. A step is started by a button,
  never at power-on, logs before it touches the chip, and never waits
  without end. A new step is announced to the user before it is written.
- The kernel's window is 0x00100000-0x00400000 (`XO_KERNEL_END`, also in
  `arch/powerpc/kernel.ld` and `scripts/verify_elf.py`; a test compares
  them). The image fills it: what is left is the reserve, cleared by XeLL,
  watched by the kernel, never used for anything else. XeLL's loader
  works above 0x05FE0000 and copies everything from 0 to the image's end:
  read `docs/BOOT.md` before moving either end. No other boot change in
  the same version.
- Memory (`kernel/zones.c`, `docs/MEMOIRE.md`): every part of the memory
  the kernel uses is declared once in `zones_boot` (`kernel/main.c`); a
  new fixed area is added there, never as a bare address elsewhere. The
  distributor (`xo_heap_*`) is for thread 0 only and stays closed when the
  map does not hold together. The memory size is the model's, 512 MiB:
  never probe an address to "measure" it. The memory test skips whatever
  the distributor has handed out.
- A program is built without floating point unless it says
  `#define XO_APP_FLOAT 1` (`scripts/build.py`); it has no library either
  way. Numbers are handed to the kernel through memory, never as
  arguments: the kernel is built without floating point.
- The services given to programs (`include/xo_app.h`) are append-only;
  changing `struct xo_api` means bumping `XO_API_VERSION`.
- Menu actions that cannot be undone need a fresh button press and a
  confirmation screen.
- The kernel has no libc: no `memcpy`/`memset` (avoid structure copies).
- Interrupts (`docs/EXCEPTIONS.md`): one, the processor's timer, on thread
  0, off at boot. Code run inside an interrupt (`xo_interrupt` and what it
  calls) may touch counters and processor registers only: no screen, no
  device, no network, no floating point or vectors. Any new code that
  loads SRR0/SRR1 and executes `rfid` must run with interrupts masked. The
  entry in `arch/powerpc/cpu.S` saves every register on 64 bits: keep it
  so, the device-register helpers can be interrupted in 64-bit mode. A
  device interrupt cannot be served yet: it masks the thread and is
  reported. The one exception (row 1 of the processor's table, step 1,
  M71, the user's decision write by write): while `signal_trial` has
  armed thread 0 (`xo_irq_signal_armed`), its interrupt reads +0x50 and
  writes 0x74 at +0x68 of its own block of the controller, as XeLL does
  (since M73: with 0 the clock that waits came in, M72 on the console), and
  nothing else; `tests/test_signal.py` runs it, and takes each rule out.
- A duration is `now - start`, unsigned, with `start` noted as it is:
  never moved (`| 1u`, `+ 1`), not even to keep it from being zero. Keep
  "was it noted" in a separate word. From M29 to M64 a program that was
  asked to stop was given up at once on even milliseconds.
  `tests/test_stop.py` runs the real `attend_program`.
- Text in `kernel/main.c` is built in arrays with `put`, `put_hex`,
  `put_dec` and `log_number`: macros that pass the array's size. Never
  call the `_in` functions with a size that is not the array's, never add
  a helper without one, and keep a journal line under 100 characters
  (what does not fit is cut). The measures of M64 (`user_stage`,
  `user_registers`, `lost_why`, `xo_irq_user`) must never decide anything.
- Tasks of a program without rights (step 6, `kernel/team.c`,
  `docs/PROTECTION.md`): `xo_team_may` judges every request first. A task
  may only fetch its work and end; while one runs, the program gets
  nothing that reads its memory or changes its pages (a name could change
  between the check and its use: that is how `WIFI.SAV` could leak). A
  new service joins the short list of `xo_team_may` only if the kernel
  reads none of the program's memory for it. The two threads of a core share
  LPCR and HID6 (seen on the console with M64). Members are made ready one at
  a time before the program's first instruction, its own thread last;
  nothing is put back before every task has stopped, then in reverse
  order. Every task starts with `xo_vm_drop`. A thread that does not come
  back keeps the program's memory. `tests/test_team_threads.py` runs this
  part of `main.c` on real threads: keep it true.
- Two programs (step 7, `docs/PROTECTION.md`; M66 is its first part, and
  opens only one): everything kept of a program is kept for each of
  `XO_PROGRAMS` (pages, loans, request, team, `programs[]`). Every such
  function takes the program first and refuses one that does not exist;
  run its tests for both. Never put two programs on one core: what a core
  remembers of translations does not say which program it is of. A thread
  is claimed (`xo_team_claim`) before it is given a program's table, and
  only let go by `xo_team_reset` (or `xo_team_remove`, for a member that
  never got its job). `xo_vm_user_map` refuses memory another program
  has. The program of a request comes from the thread that asks
  (`program_of`), never from the request. `serving` (thread 0) says for
  whom memory is taken and given back; only `run_program` gives back all
  of a program's, and never while it is lost. Vectors 0x300, 0x400 and
  0xC00 are written only while no program is open (`programs_open`). A
  program with all rights only goes in the first place, and runs alone.
  The one line of the reload code that finds the program's table is made
  by `scripts/vm_from_libxenon.py`. `python tests/test_team_threads.py
  --faults` takes protections out one at a time: run it after any change
  there, and add a fault for each new rule. A fault that does not compile,
  or a test that already fails, proves nothing.
- Programs in front and behind (step 7, parts 2 and 3, M67 and M69): the
  program in front is answered by `attend_program`; the one behind only by
  `serve_behind`, once a turn of thread 0 at most, as itself (`serving`),
  and only for the time, a wait, its files, its save and its memory
  (`behind_may`). Its wait never holds thread 0, is answered once its time
  has come, and a wait begun behind ends at `bring_back`. Everything else
  (text, drawing, pad, sound, 3D, a picture to decode) waits until
  `bring_back`. A new service joins `behind_may` only if it touches no
  screen, pad or sound and holds thread 0 for a short time; add a fault
  for it. Its screen (console text and, if it drew,
  the image) goes into a piece of the distributor's (`XO_OWNER_KERNEL`)
  and comes back whole; its sound stops. Only a program without rights,
  on its own thread, without the chip's 3D, may go behind (`keepable`); one
  with all rights runs alone (`XO_APP_NOT_ALONE`). Its files are read only
  where it was started (`files_here`), its save only on the key it came
  from (`save_of`). One stopped from the menu's panel is told before
  anything it asked is looked at. `tests/test_kept.py` runs this part of
  `main.c` against a model; `--faults` takes protections out one at a
  time: add one for each new rule there. A program's end clears
  `loop.app_stop` (`program_ended`): the panel closes at once while a
  stop is asked, and with M67 the menu's panel did (seen on the console).
  `tests/test_panel.py` runs the real panel.
- The build refuses a name that hides another one (`-Wshadow`): while M66
  was written, a local counter hid the global it was meant to set, and a
  program that never stopped asking would have starved the kernel.
- 64-bit values may live only in the volatile registers of leaf assembly
  routines (`arch/powerpc/wide.S`): the C code keeps the low halves. Any
  exception entry that returns to the interrupted code must keep every
  register it touches on 64 bits. The wide copies come on at power-on
  only after `copies_start` found every word right (the user's choice,
  M62), once the report screen, the menu and the distributor are ready.
  Only that check and the page's trial may call `xo_spread_wide` with
  something else than 0 to keep them on, and a wrong word found by the
  trial must keep them off until a trial that could run finds none. Ordinary memory only, never
  a device. `foo.S` and `foo.c` would share one object file: name them
  apart (`wide.S`, `words.c`).
- Processor and controller registers: read or write only what libxenon or
  XeLL (in `work/`) read or write themselves, with the same values where
  it is a write. Nothing from memory. Allowed by the user beyond that, for
  the trial of the signal only (M71): thread 0's threshold (+0x08) at 0x74
  then back at 0x7C, and the signal 0x00010078 (0x78 to thread 0 alone) at
  +0x10. Allowed too (M74, reads only): the bridge's sixteen lines,
  0xEA000010 to 0xEA00004C, read by `bridge_page` (RB on the processor
  page). Allowed too (M75, the clock's trial only): thread 0's level at
  0x70 then 0x7C, and 0 at 0xEA00106C (Linux's acknowledgement of the
  clock) written by thread 0's loop, never inside the interrupt, then
  0x01000000 there (XeLL's value). Allowed too (M76, the system
  controller's trial only): thread 0's level at 0 (Linux's) then 0x7C, 0
  at 0xEA00106C before the level drops (the clock stopped) and 0x01000000
  at the end; the controller's messages read only with libxenon's reads,
  outside the interrupt, nothing ever sent. Allowed too (M77, the same
  trial only): its state read at 0xEA001050 and the bit 0x10000000 kept
  from it (or 0) written back at 0xEA001058, as Linux 2.6.24's driver
  does, by thread 0's loop, never inside the interrupt; never its "logo"
  message. Allowed too (M78, while the switch Y of the power page is on;
  since M79 also switched on once per power-on by `smcserve_boot`, from
  the main menu after `vm_boot`, never with a program open; once stopped it
  stays off until Y): the same as M76 and M77 for as long as it is on
  (level 0, the clock stopped, the acknowledgement by the loop of step()),
  plus a second read of 0xEA001050 right after the acknowledgement; off,
  and before every trial, as XeLL left it. Allowed too (M80, the bridge's
  trial only, Y on its page, the continuous service stopped first): the
  hard disk's line (2, 0xEA000018) written 0x00800188 (Linux's "connect to
  CPU #0"), read back, then given back the very value read before, with
  no disk command meanwhile. Allowed too (M81, the hard disk looked at, LB
  on the bridge page, the service stopped first): the same two writes of
  line 2, the hard disk's control register only READ at 0xEA00130A
  (Linux's place) and 0xEA001320 (libxenon's), and one xo_hdd_probe; never
  a write to the disk or its control register. Allowed too (M82, the hard
  disk's trial only, RB on the bridge page, the service stopped first):
  0 at 0xEA00106C then 0x01000000, line 2 joined (0x00800188) then given
  back, thread 0's level at 0x14 (the disk in, the system controller
  held) then 0x7C, 0x74 to end, with one xo_hdd_probe and eight
  xo_hdd_read of XO_FATX_DATA_SECTOR; nothing written to the disk.
  Allowed too (M84, LB on the power page, only while the continuous
  service runs; since M85 also once at power-on, right after the service,
  and only if line 2 reads 0x00800488 once the waiting bits 0x01400000
  are set aside, for LB too): line 2 joined (0x00800188) for as long
  as it is on, then given back its very value (LB again, or whenever the
  service stops); the disk's requests counted (xo_irq_hdd_serve), not with
  the system controller's by the second; nothing written to the disk.
  Since M86: the disk's state register (0xEA001307, as the driver reads
  it at each command) read once just before joining, nothing sent (0xff:
  not joined); the driver counts its commands; the disk let go at once
  when its requests outnumber those commands by more than 20. Any
  other line, target or value, Linux's 0, any other write to the bridge or
  a device's routing needs its own yes.
- Address translation (`arch/powerpc/vm_entry.S`, `kernel/vm.c`,
  `docs/PROTECTION.md`): decided by the user, step by step. What sets the
  processor up and what loads a translation are libxenon's own lines,
  carried into `arch/powerpc/vm_libxenon.inc` by
  `scripts/vm_from_libxenon.py`: never edit that file by hand, and keep
  `kernel/vm.c` saying the same arithmetic (the tests compare both with
  libxenon's text run through the script's interpreter). Step 1 is a
  trial started by a button, on thread 0 with the timer masked, that
  puts back every register it changed. Step 2 leaves translation on for
  thread 0, by a button too, once the trial succeeded. Since M70 (the
  user's decision: row 4 of the processor's table) both also run once at
  power-on (`vm_boot`): from the main menu, after the timer, the fast key
  and the Wi-Fi, never with a program open or thread 0 set to sleep, and
  step 2 only if step 1 went well; the same registers and values as the
  buttons, nothing else; the table's words for the devices are libxenon's, and
  `arch/powerpc/mmio.S` reaches a device as libxenon does when
  translation is on (keep both paths). Thread 0 does not sleep while it
  translates. The other threads run without translation: the table must
  keep memory where it is. Step 3: a program built "protected" runs in
  problem state on a thread of another core than thread 0 (the two
  threads of a core share the processor's translations), with a table
  that holds libxenon's user pages and nothing else. Its requests come
  through the system call (`xo_user_syscall`, `xo_user_service`): every
  address it hands over goes through `xo_user_memory` or `xo_user_text`
  before the kernel uses it, and a new service for such programs needs
  that check written and tested. Never give such a thread the kernel's
  table, a device, or memory outside what the program was given. Step 4:
  in `xo_exception_entry`, only what a program's own instructions can
  cause (0x300 to 0x800 but 0x500), from problem state, on a thread that
  runs one, ends that program; everything else is the report. `rfid`
  always allows interrupts when it enters problem state: the kernel's
  side of a request must stay masked, and the timer's entry be in place.
  Every request is checked in `kernel/user.c` (bounds before any
  multiplication, every page, alignment) and tested in
  `tests/test_user.py`, each address replaced by bad ones: a new service
  needs both. Memory taken back from a program is unmapped, then
  forgotten by the processor (`xo_vm_drop`), and only then given back.
  Vector instructions stay off in problem state (their registers are not
  cleared). `xo_interrupt` may redirect its frame to `xo_user_exit`, only
  when it interrupted problem state on a thread that runs a program. A
  thread's table (`xo_vm_kernel_table`, `xo_vm_user_table`) is set before
  it translates.
  A new step is announced to the user before it is written.
- Idle threads rest with hint instructions (`or 1,1,1`, `or 2,2,2`,
  `or 31,31,31` in `kernel/smp.c`). Threads 1 to 5 may also be stopped
  (`xo_cpu_pause`, `docs/COEURS.md`): only by themselves, only with their
  own decrementer loaded to wake them, only once vector 0x100 leads to
  `xo_interrupt_entry`. Thread 0 stops only in `main_pause`: interrupts
  masked, its timer running and still well above zero, thread 1 guarding.
  Never touch HID1, never clear the wake-up bits of TSCR. A woken thread must not rely on any register:
  everything it needs comes back from its sleep frame.
- Once the menu is up the text console is never shown raw: `kernel/skin.c`
  redraws its characters in the launcher's look (`ui_draw` in
  `kernel/main.c`). Pages are still written as console text; do not draw a
  kernel page with xo_gfx_* directly. A program owns the image only between
  `gfx_start` and `gfx_end` (`ui.app`).
- What is typed on a USB keyboard is never logged; the last report is
  wiped after reading.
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
