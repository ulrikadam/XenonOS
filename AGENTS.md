# XenonOS: rules for anyone (human or AI agent) changing this code

XenonOS is an independent bare-metal kernel for the Xbox 360, in C and
PowerPC assembly. No Linux, no XDK, no libxenon linked in. It is started by
XeLL as `xenon.elf`. The documentation in `docs/` is in French; start with
`docs/BOOT.md`, `docs/USB.md`, `docs/RESEAU.md`, `docs/WIFI.md` and
`docs/COEURS.md`.

## Safety rules

- Never write NAND, program eFuses, update firmware or format removable
  media. Memory units and NAND stay untouched. One exception, the user's
  decision of 22 December 2026: the Windows key tool (`scripts/cle_usb`,
  `formateur.c`) formats a USB key as FAT32 when its user ticks the box and
  answers yes to its warnings (a second one when the key holds XenonOS, a
  `.SAV` or a start-up chain). It refuses a disk that is not removable on
  USB, the Windows disk and a disk with several partitions; the kernel
  itself never formats anything.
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
  guard), an error between two sectors seen at once. Since V1.23.5 a file's
  whole sectors are read that way too (`xo_fatx_runs`, `kernel/fatx.c`:
  each run checked against the partition's end first), and the reader
  keeps where the last read of a file stopped in its chain: both writers'
  doors in `kernel/disk.c` (`hard_write`, `hard_write_many`) call
  `xo_fatx_forget` first; any new way to write the disk must too.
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
  folders. Since M109 (the user's decision) the same START also renames a
  file or a folder (`xo_fatxw_rename` <- `xo_disk_rename` <- `hdd_rename`):
  the entry's length and 42 bytes of name in place, one sector, nothing
  else; never XENONOS itself; a name taken in the folder (the case aside)
  refused; the new name typed on the screen's keyboard (`XO_MENU_RENAME`,
  private: never read from the PC) and judged before the confirmation;
  neither name logged. Since M110 (the user's decision) EFFACER on a folder
  that is not empty deletes it with everything in it: `xo_fatxw_survey`
  (read only, the gate closed) checks and counts everything below first
  (names, places, each file's chain, no loop, 8 levels, 256 folders, 16384
  entries), nothing written if anything is wrong; then
  `xo_fatxw_delete_tree` deletes one entry at a time as `xo_fatxw_delete`
  does, the folder last, B between two (`hdd_delete_all`, counts only in
  the journal). The copy's folder may be chosen with X on its confirmation,
  among XENONOS and the folders directly inside it, read from the hard
  disk (`xo_disk_home_folders`, read only). Since M105 (the user's
  decision) the copy also comes from the disc: a file of a data disc, or a
  track of an audio CD as "Piste NN.wav" (a WAV header, then the sound as
  the disc holds it), through the same writer (`copy_core`); the folders'
  list is read aside (`aside`) so that the disc stays mounted. Any other
  use (other files, other folders, deleting) waits for its own announced
  step. `tests/test_hdd_write.py` checks the
  driver's locks (and takes each one out) and the whole flow byte by byte.
  Remote trials never press X, Y, START or (since V1.31.0) BACK on the hard
  disk's or the USB key's files and only B on the writing screens ("ECRIRE
  SUR LE DISQUE DUR ?", "ECRIRE SUR LA CLE USB ?"): writing is the user's.
- The disk's and the drive's controllers prepared by XenonOS (M114, the
  user's decision, `kernel/atainit.c`): libxenon's xenon_ata_init and
  xenon_atapi_init followed step by step, never copied (GRUB's code, GPL
  version 3 or later): the configuration words 0xD0110060/80 and
  0xD0108060/80, the control word's low bits (0xEA001318/1218), IDENTIFY
  DEVICE (EC) to both, INQUIRY to the drive, the port's check and the
  controllers' reset (6 then 2). Nothing else; the identity read is wiped.
  From the hardware page's A and its question, never with a program open
  or from a press sent by the PC; the disk's service stopped first. Since
  M119 (the user's decision) also once at power-on (`ata_prepare` in
  `kernel_main`, before the loop, the disk's service not started yet).
- The keys and the NAND onto the USB key (M130, the user's decision,
  `kernel/backup.c`, `docs/SAUVEGARDE.md`): Réglages › Avancé › Sauvegarde,
  its warning, then A; refused for a press sent by the PC, while the PC's
  commands or the Internet are open, or with a program open. Read only for
  the console, as libxenon: the fuses (`xo_fuse_line`,
  `arch/powerpc/fuses.S`), and the NAND controller (0xEA00C000) with its
  status cleared, an address, commands 02 (logical page: the header and
  the keyvault, since V1.5.1), 03 (raw page) and 00 only, after the same
  refusals for both; never the logical window 0xC8000000 (thread 0's
  translations have no such segment: V1.5.0 stopped there on the console);
  its configuration only through `xo_backup_quiet` (when its interrupt is
  on: libxenon's sfcx_init value, `config & ~0x3CC`) and
  `xo_backup_restore` (its own value back, the status cleared first, read
  again), V1.5.2, the user's decision; never a
  write, erase, DMA or unlock command; an eMMC, another size or a
  controller that interrupts is left alone. Written: only CLES.SAV (512
  bytes) and NAND.SAV (17 301 504 bytes) at the key's root, existing, blank
  or already ours, rewritten in place along their own chains, read back;
  since V1.5.3 NAND.SAV by runs of up to 16 sectors inside one cluster
  (`xo_disk_write_many` <- `xo_usb_storage_write_many`, WRITE (10), kept
  out of the loader), the kernel's turn four times a second meanwhile.
  The secrets never reach the journal, the screen, a document, a test
  fixture taken from a console, or the agent: never read, hash, copy or
  archive those files. The work area is wiped. `tests/test_backup.py`
  takes each rule out (`FAULTS`). Neither file nor `fuses.S` nor
  `backup.c` goes into the loader. While it runs, a red screen hides R0,
  R3, R4 and CTR (`xo_screen_hide_registers`).
- Hard disk, since V1.8.0 (the user's request): a folder the user names
  inside XENONOS (`xo_disk_new_folder` <- `hdd_new_folder`, BACK then the
  keyboard then the confirmation), and copies of several files or a whole
  CD (`xo_disk_copy_many`, a name taken becomes "name (2)", never a
  replacement; a CD goes into a new "CD NN" folder). The keyboard has a
  cursor (LB, RB).
- Storage (the USB key): the permitted writes are these and no others.
  (1) The one in `docs/SAUVEGARDE.md`: rewriting in place the single
  512-byte sector of an existing `*.SAV` file that is blank or already a
  XenonOS save (`kernel/save.c` -> `xo_disk_write` ->
  `xo_usb_storage_write`); a save never creates, deletes, renames or
  resizes a file. (2) Since V1.31.0 (M163, the user's decision of 8
  December 2026, "Oui, continue", after the protections were put to them):
  the file browser's commands on the key, the hard disk's own, through
  `kernel/fat_write.c` only, called from `kernel/disk.c` only (`key_change`,
  `key_copy`, `xo_disk_delete_tree` and `xo_disk_survey` while the key is
  shown), after the confirmation screen and A, never with a program open: a
  new folder, a file or an empty folder deleted, a folder deleted with
  everything in it (read, checked and counted whole first: 8 levels, 256
  folders, 16384 entries; B between two), a file moved (to the key's root
  or a folder at its root), a file or a folder renamed, a file of the hard
  disk copied onto the key (a name taken becomes "name (2)", never a
  replacement). Never touched, whatever is asked (`xo_fatw_protected`, also
  asked by the browser before START is offered, `xo_disk_key_changeable`):
  at the key's root `xenon.elf`, `NOYAU.ELF`, `FreeMyXe.ini`, the folders
  `BadUpdatePayload`, `Content` and `System Volume Information` and
  everything in them; any `*.SAV` anywhere (a folder holding one is neither
  renamed nor deleted); a read-only entry; nothing is created, moved or
  renamed to such a name or into such a folder. The writer never writes the
  partition table, the boot sector, its copy or the reserved sectors, but
  FSInfo's free count and next free cluster (bytes 488 to 495, only when its
  three signatures are there); every sector goes through its fence (read
  just before, refused whole if a byte outside the change differs, read
  back), both tables with their top 4 bits kept, a cluster only when the
  table says it is free (read again just before), mirrored tables and
  FAT32-sized volumes only; two entries the reader shows alike are refused;
  new names are printable ASCII, 63 characters at most. Its doors in
  `kernel/disk.c` (`key_write`, `key_write_many`) call
  `xo_fat_forget(&volume)` first, which also drops the reader's sector of
  the table (outside the loader: the small loader stays `8dbc7e5a`); any new
  way to write the key must too. Since V1.31.1 (the user's "Oui,
  accélère", after 82 MB took 371 s on the console) a copy's clusters are
  taken by batches (`take_many`, `table_batch`: each sector of the table
  written once a piece, an entry read as expected just before, a batch that
  fails set back), its sectors go by runs across clusters, and both the runs
  and the table's sectors of a piece go by `key_write_many` <-
  `xo_usb_storage_write_cached` (the same WRITE (10) without its
  SYNCHRONIZE CACHE, the key's writer's only), committed once by
  `xo_usb_storage_commit` before the entry is written (`flush` in
  `xo_fatw_end`): never write an entry, nor give clusters back, before what
  it points at is committed. The journal never names a file or a folder
  of the key. (3) Since V1.32.0, by the kernel itself through the same
  writer (`xo_disk_key_replace`): the favourites and a game's kept state
  and battery memory, as the rule of the section Jeux says. Never format,
  never write anything else.
  `tests/test_v1310.py` checks it all with a FAT32 checker of its own and
  takes each rule out (`FAULTS`); add a fault for each new rule. SCSI
  opcodes are limited to 00, 03, 12, 25, 28, 2A, 35. Tests compare the
  whole simulated key before and after a save, and after every refusal.
  Since M124 the kernel keeps its own settings the same way, in
  `REGLAGES.SAV` at the key's root (`settings_load`, `settings_save` in
  `kernel/main.c`, `docs/INTERFACE.md`): read once, rewritten only by A on
  "FOND ANIME", "ANIMATIONS DES PAGES" and, since V1.0.0 (M125), "COULEUR
  DE L'INTERFACE" and "VEILLE" (version 2, 9 bytes; version 1 still read);
  the blank file comes with the kit and is copied by the user, never over
  another. `WIFI.SAV` and
  `REGLAGES.SAV` are never a program's save (`xo_user_is_kernel_save`).
- Disc formats: ISO 9660 (`kernel/iso.c`) and, since V1.7.0 (the user's
  request), UDF (`kernel/udf.c`), tried only when no ISO 9660 volume was
  found (`mount_disc` in `kernel/disk.c`); a disc of both stays ISO 9660.
  The UDF reader has no packet of its own: the sectors `disk.c` hands it
  (READ) and the last sector from READ TOC. Every tag is checked (kind,
  checksum, version, place, CRC when it fits), every length, count and
  chain is bounded; `tests/test_udf.py` reads damaged discs and takes
  rules out (`FAULTS`). Since V1.13.0 (the user's request) a Mac's disc
  (`kernel/hfs.c`: HFS, HFS Plus, HFSX, an HFS wrapper, an Apple partition
  map), tried only when neither ISO 9660 nor UDF was found, the same READ
  only; every node, record, key, block and chain checked and bounded, no
  name ever compared (the catalog is searched by ID), nodes of 8 KiB at
  most; `tests/test_v1130.py` reads damaged discs and takes rules out
  (`FAULTS`). The tray stays the console's button: the drive refuses START
  STOP UNIT, and the system controller's 0x8B (Free60's wiki only) was
  declined by the user on 6 December 2026: never send it without a new yes.
- Disc drive (`kernel/dvd.c`): read only. The only packets are INQUIRY
  (12), REQUEST SENSE (03), READ (28), READ TOC (43), READ CD (BE) and,
  since M99, SET CD SPEED (BB); since V1.82.3 (the user's decision, 18
  December 2026), questions that change nothing, asked once after the
  tray moved (`xo_dvd_quiz`, `disc_quiz` in `kernel/main.c`): TEST UNIT
  READY (00), GET EVENT STATUS NOTIFICATION (4A, polled, the media's),
  GET CONFIGURATION (46), MODE SENSE (10) (5A, page 2A, present values),
  READ DISC INFORMATION (51), READ TOC format 2 (43), MECHANISM STATUS
  (BD), their answers to the journal as codes. Since V1.82.4 (the user's
  "les 2", 18 December 2026) the same READ CD of whole sectors may be
  taken without waiting (`xo_dvd_whole_*`), only for the PlayStation
  disc read ahead while its game runs (`xo_disk_ahead_*` in
  `kernel/disk.c`, turned by `ahead_turn` in `attend_program`): one run
  of 16 sectors at a time, its blocks taken as `blocks()` takes them,
  any other command first lets it end (`packet()` settles it, 10 s at
  most), nothing read ahead until two reads came in a row; no new packet,
  no new register. Never send a packet that writes, changes
  any other drive setting or carries a drive key; no game discs. The one
  setting (M99, the user's decision, 4 December 2026): SET CD SPEED with
  the read speed 0xFFFF and the write speed 0xFFFF, no data, volatile,
  sent only by the measure of a data disc between its two passes
  (`xo_dvd_set_speed` <- `xo_disk_disc_speed` <- `disc_measure`); never
  at opening, never for an audio CD. V1.8.0 sent START STOP UNIT (1B)
  from START on the disc's page; this console's drive refused it (sense
  05/81/00) and V1.9.0 took the button and the packet out (the user's
  decision): never send it again without a new yes. Since V1.8.0 a disc
  neither ISO 9660 nor UDF is named from its sectors 32, 0 and 16 (READ
  only; an Xbox game is never read further). Never
  access the internal hard disk's controller (0xea001300): the tests check
  both after every test. Since M98 (the user's decision) a READ carries up
  to 16 sectors (`xo_dvd_read_many`), taken through the data register as
  libxenon's non-DMA path does, each sector waited for and a failure
  between two seen at once; libxenon's DMA path would mean new controller
  writes and needs its own yes. `tests/test_disc.py` takes each rule of a
  run out (`DVD_FAULTS`). Since M105 a READ CD carries up to 16 sectors of
  sound too (`xo_dvd_read_audio_many`), taken in the blocks the drive
  offers (each as long as it says; a block that cannot be meant is taken
  and dropped, never left waiting), for a track's copy only; if the drive
  refuses runs, the copy reads one sector at a time. Remote trials never
  press Y on "CD AUDIO" (it copies to the hard disk). X on a file of a data disc measures the reading
  (`xo_disk_measure`): read only, nothing kept. The driver counts its waits
  (`xo_dvd_waits`: waits, states read, 1 ms pauses), timing only. Since
  M128 it also counts the packets the drive took (`xo_dvd_packets`) and
  reads its state once on request (`xo_dvd_status`, as every wait does):
  no new packet, no new register. Since V1.82.2 (the user's "Essai du
  lecteur") the menu's watch asks again for 60 s after the tray moved
  while the drive says "no disc" or "not ready", and the journal says
  each new answer: `xo_dvd_peek_sense` keeps the REQUEST SENSE that
  already followed a peek, no packet of its own (`disc_heard` in
  `kernel/main.c` calls nothing of the drive's). Remote
  trials never press X on the disc's page. Since M100 the driver calls the
  kernel's hook (`xo_dvd_on_idle` <- `disc_idle` in `kernel/main.c`) about
  every 20 ms while it waits: one `step()` with `loop.working` set, so the
  menu takes no button, never while a program is open, never inside
  itself. B is obeyed between two commands only (a spin-up's rest) or once
  the command under way is over: never leave a command half done. A disc
  changed under a mounted volume (sense key 6, or a tray message of the
  system controller, read only) makes `xo_disk_current` give nothing until
  the browser reads the disc again from its root (`xo_disk_renew`); since
  M106 a fresh mount clears that note too (a tray moved while nothing was
  mounted is no change: seen on the console with M105). The
  copy and the measure set `loop.working` too: only their own B is read.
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
- Group key renewal (M102): while the link is up only the KCK, the KEK and
  the replay counter are kept (`group_keys` in `kernel/wifiscan.c`, struct
  `xo_wpa_group`); `link_down()` is the only place the link goes down and
  forgets them. A new group key is installed with the same volatile key
  command as when connecting, wiped from memory, then acknowledged. Only
  counts are logged. A pairwise rekey by the access point is not handled
  (logged once per link).
- Reconnection (M107): a link lost by itself (`xo_wifi_losses`: cut by the
  access point, a deaf or gone module, no address any more; never one left
  on purpose) is joined again by `wifi_reconnect`, the power-on way, after
  `xo_wifi_retry_wait` (10 s to 30 min, about 69 minutes in all, then it
  gives up), only from the main menu or the network's page, never with a
  program open, during a long operation or on the Wi-Fi's pages. Y on the
  network's page tries at once.
- Secrets: the Wi-Fi passphrase, the master key (PMK), session keys, every
  hardware (MAC) address and the neighbours' network names must never reach
  the network log, a document or a test fixture taken from real life.
  `WIFI.SAV` holds name + PMK of remembered networks, unencrypted: never
  print, log or commit one. Screens showing such data are "private": the
  remote `TEXTE` command refuses to send them (`xo_menu_private`).
- Network: on the cable, since M101, DHCP from the home router (private
  addresses only), the fixed link-local address meanwhile and when no
  router answers; on Wi-Fi: DHCP likewise. One pure client for both
  (`xo_dhcp_step` in `kernel/net.c`): a lease is asked again half way
  (requested address, no server named, every 10 s), given up at its end or
  after four refusals in a row; the Wi-Fi link is left when no address can
  be had, and its log waits while it has none. The name server given is
  used by the way out only. ARP, ping, the UDP log and the UDP command
  port. No TCP. The way out (M103, the user's decision): a switch, closed at
  every power-on, opened only by A on "OUVRIR INTERNET ?" from the real pad
  (refused while a remote press is under way, `loop.remote_until`), closed
  by START or power-off. Since V1.29.0 (M161, the user's decision of 7
  December 2026, "Ouvert, réglable", after being told that no risk can be
  ruled out) also once at power-on, when Réglages › Réseau › Internet au
  démarrage says so (yes at first; REGLAGES.SAV version 6, byte 12;
  `net_time_turn`), once a way out has its lease; that setting changes only
  from the real pad (a press sent by the PC is undone, `net_boot_kept`) and
  remote trials never press A on it. Then the time is asked (`xo_inet_time`):
  the name "pool.ntp.org" of the list, the router's ARP question and one NTP
  question (RFC 5905, client mode, 48 bytes, only its version and an
  unpredictable number the answer must give back: never the console's
  time), to the public address found, port 123, three times at most two
  seconds apart, three rounds at most a minute apart; the answer kept only
  from that address and port, with our number, from a synchronised server.
  The time is kept in memory (`net_time`); the console's clock is never
  written; the interface's date and the programs' `clock_utc` read it
  (`tests/test_v1290.py` takes each rule out). While open, `kernel/inet.c` alone sends beyond the
  home network: an ARP question for the first hop, then one DNS question
  for a name of the list in `kernel/dns.c` ("gnudb.gnudb.org", since V1.29.0 "pool.ntp.org"), to the
  name server of the lease; answers checked (source, ports, number,
  question) and only a public address kept. Then (M104) one TCP
  connection opened by the console only (`kernel/tcp.c`; it never listens:
  a segment opening towards it is ignored), to the address found, port 80,
  through the router, for one page of the list in `kernel/http.c` (only
  "/~cddb/cddb.cgi" without any parameter on "gnudb.gnudb.org"); 8 KB kept
  at most, 10 s at most. Since V1.21.0 (M153, the user's "Oui, après la
  vidéo"), while the switch is on, programs too (services of version
  14, `kernel/sock.c`, pure, `tests/test_v1210.py`): up to four TCP
  connections opened by the console only, to a name looked up through
  the lease's name server (any valid name) or a dotted address, only to
  a public address (`xo_dns_public`: never the home network); every
  connection ends when the switch closes, the way out changes or the
  program ends; one owner per connection; the journal never names
  where. Since V1.23.7 a segment ahead of a missing one is kept in the
  ring past what is missing (`keep_ahead`, four stretches, every place
  counted from what is expected and held under the ring's room: never
  over what the program has not read), and what is expected is said
  once for each (three at most); `tests/test_v1237.py` is the server,
  each rule taken out in a process of its own. What the program sends is its own: the kernel adds nothing
  about the user. `net_random` hashes a pool stirred by frames and
  turns, never the pool itself. Nothing about the user is ever sent by
  the kernel, with one exception he asked for (V1.78.0, "la météo avec une
  option de localisation dans Réglages"): the place he types in Réglages ›
  Langue et région goes to Open-Meteo (its name once, then its coordinates
  to four decimals about twice an hour; nothing without a place, with the
  Internet closed or while a program runs). The journal never says the
  place, the text screen says "CHOISI", `xo_menu_private` covers its
  typing, a press sent by the PC is refused. And (V1.80.0, his "on peut
  ajouter la détection du CD audio ?") an audio CD's identifier and table
  of tracks go to MusicBrainz, once a disc, unless Réglages › Son says no.
  gnudb's CDDB
  commands require an e-mail address in "hello": the user's decision
  (M105), never in the code, the docs or a test. Anything more needs its
  own announced step. Remote trials never press Y, A or START on the "RESEAU"
  page (the console's address would change, a name would be looked up,
  the Internet opened) and only B on "OUVRIR INTERNET ?". Remote
  commands can do what the pad can do, plus reading non-private text, but
  only while the user opened them (M108): closed at every power-on, opened
  by BACK on the "RESEAU" page from the real pad only (never while a remote
  press is under way), closed by BACK or power-off; closed, only PING is
  answered (`xo_command_allowed`, checked before anything else, even before
  the log is addressed to the sender). Remote trials never press BACK on
  the "RESEAU" page, and need the user to open the lock first.
  A numbered command is carried out once: `remote_seen` keeps the last
  sixteen numbers (M83; with only the last one, M82 carried out late
  copies again, two presses too many). Keep at least that many, and keep
  the PC's copies later and later (`ATTEMPT_WAITS` in scripts/netlog.py).
  `scripts/essai.py` (`docs/ESSAIS-A-DISTANCE.md`) plays the trials of
  `scripts/essais/*.json` with those two commands only: one button of its
  list at a time, never GUIDE; the screen read again and checked before
  every press; never A on the error screen's trial, power off, forgetting
  the Wi-Fi networks, the pad test or a program (since M124 also
  "LANCER ..." of the section Programmes), nor on "FOND ANIME",
  "ANIMATIONS DES PAGES", "COULEUR DE L'INTERFACE" and "VEILLE" (each A
  rewrites `REGLAGES.SAV`; since V1.14.0 also the Résolution's rows); only B on their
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
  code does not ask is not asked. Since M129 (the user's request): the
  front's lights, libxenon's 0x99 (`xo_smc_set_led`) and 0x8C
  (`xo_smc_set_power_led`), sent only by `leds_set` from A on a row of
  Réglages › Avancé › Voyants (`led_choice` in `kernel/main.c`), never at
  power-on, never from a press sent by the PC, nothing kept (XeLL gives the
  console its lights back at every power-on). Remote trials never press A
  on those rows. Since M111 (the user's decision, path B
  of `docs/DEMARRAGE-SANS-XELL.md`): message 0x11, the controller's I2C
  bridge to the ANA chip and the HDMI DDC, only while the screen's
  preparation runs (`xo_smc_bridge_gate`) and only with libxenon's
  sub-commands (0x10/0x11 read, 0x20/0x21/0x60 write, 0x03/0x05 the DDC's
  lock). Since M116: 8D 01 01, the sound switch, during the HDMI sound's
  preparation only (`xo_smc_sound_on`, the same gate), after libxenon's
  eleven I2C writes to the HDMI chip when the monitor is HDMI; never the
  general outputs of the analogue sound. Since M117: XeLL's "irqs preinit"
  at every power-on (`smc_preinit`; since M119 right after what the loader
  left is read, before the screen, as XeLL does): 0xEA00106C = 0x01000000,
  0xEA001064 = 0x10, 0xEA00105C = 0x0C000000, in that order, never read
  first. The time bases are never reset by the kernel.
- What XenonOS prepares at power-on (M119, the user's decision,
  `kernel_main`, `docs/DEMARRAGE-SANS-XELL.md`): what XeLL's second stage
  prepares, in its order: what the loader left read first
  (`xo_leftover_read`), then `smc_preinit` (M117), the screen
  (`video_prepare`, M111; since M123 only when the screen found at the
  entry is not already libxenon's, `boot_video_ready`: XeLL's or the
  loader's is kept); since M122, once the screen shows the logo, the
  HDMI sound (`hdmi_prepare`, M116, without the notes) and the disk and the
  drive (`ata_prepare`, M114), all before the loop. Each preparation has one way in, shared with its trial; the trials
  stay. After xenos_init the ten registers the entry reads are read again
  (`video_read_again`, read only); the entry's reading stays the fallback.
  The journal says it all (`boot_log`) once it has begun.
  `tests/test_boot_prepare.py` checks the order and takes each rule out.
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

## The Workshop removed (V1.35.0, M167)

On 9 December 2026 the user asked whether the Workshop's trials were still
needed and chose "Tout l'Atelier": the card Atelier, the sub-menu Son (the
sound's trial, "Son sans XeLL") and the Wi-Fi module's trial (Réseau) are
gone, with every page and trial they opened: the information and hardware
pages (processor, memory, power, chip, 3D steps 1 to 6, translation, wide
copies, bridge), the signal, clock, system controller, bridge, hard disk and
drive interrupt trials (M71 to M82, M128), the screen's and the disks'
preparations by hand (M111, M114), the HDMI sound's (M116), the chip for the
interface (M127) and for the video (V1.24.0), the 1080's trials page
(V1.10.0; the 1080p stays, from Réglages › Affichage › Résolution only),
the cores', the fault screen's, the RAM test, the distributor's trial, the
key at high speed by hand, the threads' rest and sleep switches. What they
tuned stays and runs as before, at every power-on or by normal use: every
rule above about a preparation, a service or a device still holds; where a
rule above names one of those trials, its button or its page, that part is
history. The turning cube of step 6 (its 600 poses, 75 KB) is built for the
PC's tests only (`XO_XE_CUBE`, `kernel/xe_draw.c` and
`scripts/xe_draw_from_libxenon.py`), never in the kernel. The screens and
actions of `include/menu.h` keep their numbers (unused ones stay). The tests
of the removed trials were taken out of `tests/` (kept in
`work/essais-retires-v1350/`). The kernel lost 152 KB; the reserve is
1 374 KiB. A trial needed again is written anew, with its own decision.

## The network drive (V1.36.0, M168)

On 9 December 2026 the user asked for "un module pour lire les lecteurs
réseau, NAS, etc.", chose SMB and "garder sur la clé"
(`docs/LECTEUR-RESEAU.md`). Rules:

- **Read only, always.** `kernel/smb.c` opens folders with
  `0x00100081` and files with `0x00120089`, disposition FILE_OPEN only; it
  has no WRITE, SET_INFO, IOCTL or LOCK command. Never add a right or a
  command that writes, deletes or creates on the drive without the user's
  express decision. Nothing is copied from the drive either (the browser's
  copy and mark keys stay off for `XO_DISK_NAS`).
- **SMB 2.0.2 and 2.1 only**, NTLMv2 inside SPNEGO, no MIC (so no
  mechListMIC), the random session key under RC4 when the drive offers the
  key exchange. Once signed in (not as a guest) every request is signed with
  HMAC-SHA256 and every answer's signature is checked; an unsigned answer
  that says yes is refused. SMB 3 would need AES-CMAC and its own key
  derivation: a decision of its own.
- **The home network only.** The drive has its own `struct xo_socks`
  (`nas_net` in `kernel/main.c`) in the home mode (`xo_socks_home`): dotted
  private addresses only, never a public one, never a name; its "router" is
  the drive itself when on the same network. The programs' set stays
  Internet-only and keeps its switch; the drive's is not behind the
  Internet switch (it never leaves the house).
- **NAS.SAV** holds the address, share, user, domain (empty) and NTOWFv2,
  never the password (turned into NTOWFv2 at once, then wiped). It is
  password-equivalent for that drive: like CLES.SAV, NAND.SAV and WIFI.SAV,
  never read, hashed, copied, archived, shown, logged or sent; written in
  place only (the package ships a blank one; the key copy may create it
  blank when absent, never overwrite it). A new user name wipes NTOWFv2.
- **Privacy.** The journal never names the drive, its address, share, user
  or files; the NAS settings page and its keyboard are private screens
  (`xo_menu_private`); presses sent by the PC change nothing there, and
  `scripts/essai.py` never presses A on those rows.
- Programs read a drive's document through the main thread (their calls are
  relayed there): the drive's waits turn `clock()` and `network()` as the
  Wi-Fi's do. Keep it so: never reach `nas` from another thread.
- `tests/test_v1360.py` runs the three modules against a drive written in
  Python from the specifications; keep it independent of the C.
- V1.38.0 (the user's "fait toutes les améliorations", "si je ne mets pas de
  nom de partage ça ne fonctionne pas", "comment enregistrer plusieurs
  serveurs ?"): up to four servers (`XO_NAS_SERVERS`, the page's row
  "Serveur"); a server without a share shows its shares, asked of IPC$'s
  `srvsvc` pipe (MS-SRVS NetrShareEnum level 1 over MS-RPCE). That pipe is
  the only thing ever opened with write rights (`PIPE_ACCESS`, to write the
  question) and `FSCTL_PIPE_TRANSCEIVE` the only IOCTL: never open anything
  else with a right that writes, never another IOCTL or pipe without the
  user's decision (`tests/test_v1360.py` pins it). NAS.SAV's layout 2 holds
  four servers (456 bytes); layout 1 (V1.36.0) is read as server 1, its
  NTOWFv2 dropped when its user name exceeds 39 bytes or a domain was set.
  Shares and user names are 39 bytes at most; the domain is always empty.
  The journal says a server's number (1 to 4), never its address or names.
- Read ahead: `kernel/nas.c` keeps one 64 KiB block and asks the next one
  (`xo_smb_read_ask`) when a read goes on from where the last stopped; any
  other request lets that answer go (`XO_SMB_DROPPED`), and the reader asks
  again. Keep one READ ahead at most (the socket's ring is 64 KiB).
- At home only (`xo_socks_home`), `kernel/sock.c` acknowledges every other
  in-order segment (a PSH one at once, one owed sent within
  `XO_SOCK_ACK_OWED_MS`, 10 ms since V1.39.0: 2 ms was shorter than the ~3 ms
  between two Wi-Fi frames); the programs' Internet set acknowledges each
  one, as before.
- V1.39.0 (the user's "comme pour les rom de jeux partout dans lecteur
  reseau ajoute lb/rb pour changer de page et X pour recherche"): on the
  network drive only (`nas_here()` in `kernel/files.c`), LB/RB and
  left/right turn pages round and X returns 20, for which `kernel/menu.c`
  asks the words (`XO_TEXT_FILES_SEARCH`, last of its enum: the others keep
  their numbers; not private). The folder is gone through whole for each
  page (`nas_page`, the drive's list is in memory): never do so on a FAT or
  FATX volume. The other volumes keep their buttons (RB/LB mark on the key).
- Cinéma (`apps/video/media.c`): after `avformat_open_input`, the AVIO
  context's `orig_buffer_size` goes back to 64 KiB and its
  `short_seek_threshold` to 32 KiB (FFmpeg's MP4 reader made the first up to
  16 MiB, read at once at each jump: a film of the network drive stood still
  a minute), and the tracks not played are `AVDISCARD_ALL`. FFmpeg's own
  files stay unchanged (their manifest).
- V1.40.0 (the user's "tu vas implémenter la lecture de DVD vidéo"): DVD-Video
  without protection. `kernel/vob.c` is pure (names, a title set's pieces,
  the main film, a read across pieces from a 64-bit offset, a pack's
  scrambling bits). `open_video` gathers a film given as `VTS_nn_k.VOB`
  (k >= 1) before anything of the document changes (`dvd_ready`), and
  refuses one whose first packs are scrambled or unread. The drive gets no
  new command: CSS (REPORT KEY, SEND KEY, cracking keys) is the user's
  decision, not taken. Version 17 of the services (`doc_size_far`,
  `doc_read_far`, last in `struct xo_api` and in the requests: never
  reorder) reads a document past 4 GiB; `doc_name` says 0xffffffff for one
  of 4 GiB or more. Every other document is one file (`document.vob.parts =
  0`). Cinéma's places are 64-bit; FFmpeg's `pcm-dvd.c` joined its files
  (manifest) from the source downloaded on 6 December.
- V1.40.0, the user's "Oui, ajoute-le": `kernel/sock.c` counts per connection
  (out of order, again, sent again, ring full, window shut;
  `xo_socks_take_stats` sums them and starts again from zero) and
  `kernel/nas.c` one read's longest wait and the blocks asked ahead then let
  go; `nas_beat` takes both every 5 s and says them only when there is
  something (`TCP 5S`, `PIRE ATTENTE`), even in 5 s where nothing was read.
  Numbers only, never a name or an address.
- The Wi-Fi's next frame is armed as soon as the last one is copied out
  (`xo_usb_wifi_data_poll`, under `#ifndef XO_IN_LOADER`: the small loader
  stays `8dbc7e5a`).
- V1.40.1, the user's "n'oublie pas ça aussi": a file's read on the network
  drive waits 2 s (`XO_NAS_FILE_WAIT_MS`, `struct xo_smb.wait_ms`, 0 meaning
  `XO_SMB_WAIT_MS`), then signs in again and asks with the whole 8 s; the
  wait goes back to 0 before anything else. `nas_link_hang_up` says the
  connection's state first (`xo_sock_view`; numbers only, each line within
  `XO_NETLOG_WIDTH`). The kernel's data pipe arms five reads at once
  (`wifi_rx_arm`: six TD places fill the IN line, so that `bulk_on`'s pairs,
  `use ^ 1`, still used by the join's packet by packet reads, never leave
  them; each read's buffer by its rank in the batch, `WIFI_RING` the two
  pages after `WIFI_RX`, the pool 32 KiB). The line is written only while
  the ED is idle (head = tail): never append to a live batch, the processor
  would write back the controller's head. A frame the batch already holds
  goes to a packet reader 64 bytes at a time (`wifi_part`). The small
  loader keeps its own copies of the poll and the cancel.
- Protected DVDs (CSS): asked for on 9 December ("comme VLC") and not done;
  do not add an authentication or a decryption of the drive's sectors.
- V1.41.0, the user's "Oui, prépare-le": the Wi-Fi module at USB high speed.
  At the key's switch (`xo_usb_storage_fast`), every other high-speed device
  goes through `fast_other` (kernel only; `FAST_OTHER` is the plain release
  in the small loader): the module (045E:0765) is reset again, named 2, its
  pipes found up to 512 bytes (`find_wifi_pipe_sized`), and kept (`wfast`);
  anything else goes back as before. `kernel/ehci.c` keeps one queue that
  stays (`xo_ehci_stay_*`, kernel only): linked for good after the list's
  head, run()'s working queue linked in front of it (`AFTER_HEAD`), five
  descriptors on lines of their own, the last one inactive; a read is given
  back by blanking the one taken and arming the inactive one in front of
  it. Never write a line the controller writes (the queue head after
  `xo_ehci_stay_open`, an active descriptor). The module's messages and
  frames go whole (`wifi_fast_send`, an empty packet after a message of
  whole packets) and come whole (`xo_ehci_take` for answers, 1 KiB a time;
  the queue for frames), then are handed out 64 bytes at a time with the
  closing empty packet (`wifi_hand`), so that wifi.c and wifiscan.c stay as
  they are. `xo_wifi_probe` gives the module back (`xo_usb_wifi_slow`) and
  asks once more when nothing works at high speed. `fast_drop` keeps the
  controller running for the module and releases only the key's plug. The
  bus buffers are the ordinary way's frames (`WIFI_RX`, `WIFI_RING`,
  `WIFI_TX`) and the fast page from `XO_EHCI_FREE_AT` (`WIFI_STAGE`).
- V1.41.1 then V1.41.2 ("règle-moi ce foutu problème de wifi instable et
  lent"). On the console V1.41.0's queue stopped after three minutes and the
  module hung; V1.41.1 (reads armed on the events endpoint too, GET_STATUS
  asked) lost the whole fast controller at rest. Kept: one queue that stays
  (`xo_ehci_stay_*`, the data: 7 slots of 4 KiB in the pool's last seven
  pages, `AT_WIFI_FAST`); the answers and events read when asked for
  (`xo_ehci_take`, `WIFI_STAGE`). Rules learnt the hard way: arm a read in
  two steps (`stay_arm`: pointers flushed while inactive, then the token
  alone), as Linux's ehci-q.c fills its dummy; never write a queue head
  while it is linked; after a transfer given up wait 2 ms before its
  structures are touched (`run`, `stay_stop`); never send the module a USB
  request or a command it was not seen to answer on the console (no
  GET_STATUS); nothing asked of the module at rest. `xo_ehci_stay_poll`
  starts a stopped queue again (head neither active nor halted, next "none",
  three polls), toggle kept, counted. `xo_wifi_service` asks the module its
  characteristics (`module_answers`, twice) only when a connection waits
  (`QUIET_SENDS` frames of `xo_wifi_send`, `QUIET_MS` without a frame) and
  calls the link lost without an answer; `xo_usb_wifi_tell` writes the fast
  controller's state at a loss. At home a segment is sent again after
  `XO_SOCK_HOME_RTO_MS` (250 ms; `first_rto`).
- V1.41.3: on the console V1.41.2 lost the link on a hard error of a
  transfer with the module, and nothing said which. `wifi_fast_fail(where,
  code)` (the four pipes of `usb.c`'s high-speed way) takes the controller's
  state BEFORE `wifi_close`, writes it with the code, then opens the pipes
  again in place (`wifi_fast_open`: SET_CONFIGURATION, the queue) and the
  link goes on; `WIFI_STRIKES` in a row at most, forgotten after `WIFI_GOOD`
  frames. Always write an error's code where it is met, and read a state
  before closing what it describes. On the cable, with no listener, each
  journal line leaves twice (`xo_netlog_peek`, then `xo_netlog_take`).
- V1.42.0 (M174, lot 1 of the review of the whole kernel of 10 December
  2026: no new feature, nothing new asked of any device; tests in
  `tests/test_v1420.py`). TCP, `kernel/sock.c`: an empty segment that is
  not inside what we take (`seq != rcv` and not within `room_of`) is
  answered (`probes`): it is the other side's probe of a window it believes
  shut; never take that answer out. A window said open again after it was
  shut is said again when no data follows (`XO_SOCK_REOPEN_MS`,
  `XO_SOCK_REOPEN_SAYS`: 2, fewer than the three alike that make the other
  side send a segment again). `XO_SOCK_RING` is twice a window (131072): a
  block of the network drive asked ahead waits whole and the window stays
  open; keep it above `XO_SMB_READ_MOST` and a message's headers.
- V1.42.0, the key's writer, `kernel/fat_write.c`: two entries of one folder
  left on one chain by a rename cut by the power are found by `twins`;
  `delete_found` never gives back clusters another entry of the folder
  starts on (in a tree: `tree.twins`, from the survey). A new entry whose
  writing failed is looked for (`entry_stands`) before its clusters are
  given back; when that cannot be said they are kept (lost at worst, never
  under an entry). A file written whole in place of the one before goes
  through `xo_fatw_replace` and nothing else (the games' saves, the
  favourites): any new way to replace a file must too, and its readers look
  for the name and for the name with ".new". Not covered: a move cut
  between two folders (the two entries are then in different folders).
- V1.42.0, `kernel/smb.c`: a length taken from the drive's answer is checked
  whole before anything is subtracted from it (`tail` in `xo_smb_shares`).
- V1.42.0: the kernel's own stack is 64 KiB (`arch/powerpc/kernel.ld`,
  `scripts/verify_elf.py`), marked at its bottom and watched
  (`kernel/stack.c`; `stack_boot` first thing in `kernel_main`,
  `stack_watch` every turn of `step`). Big buffers stay static all the same.
- V1.42.1 (after V1.42.0 on the console: the fast controller stopped on a
  host system error, its list register holding an address that is no queue
  of ours; the cause is NOT known). `kernel/ehci.c`, the kernel's build only
  (the small loader's code must stay byte for byte: `8dbc7e5a`): two working
  queues with their descriptors, used in turn (`work_turn`, `WORK_AT`,
  `TD_AT`): a queue taken out of the list is never written again before
  another transfer has run on the other one. Never go back to one queue
  rewritten in place: EHCI 1.0 (4.8.2) lets the controller pass once more
  through a queue just taken out, and the key and the Wi-Fi module share
  this controller (`tests/test_v1421.py`, `Ehci.late` in
  `tests/usb_sim.py`). A word the controller may be reading (the head's
  link, an armed read's token) is written by `put32_whole`, one store. A
  stopped controller is seen by `stopped` (its halted bit, or the fatal
  error `xo_ehci_irq_ack` latches). `PATIENCE`: a read of one millisecond
  looks 300 times, not 20 000. At a failure the journal adds `USB RAPIDE :
  PCI`, `USB RAPIDE : TETES`, `TRAVAIL` and `BAS` (`xo_ehci_state`,
  `xo_ram_low`): read only.
- V1.43.0 (M175, lot 3: the Wi-Fi's reception at high speed; V1.42.1 held
  15 minutes of a film on the console, which still came by fits). While
  any transfer of the fast controller waits, `run` calls the hook given by
  `xo_ehci_waiting`: `wifi_fast_keep` (`kernel/usb.c`) takes the module's
  frames with `xo_ehci_stay_poll` and keeps them in order (`WIFI_HELD` of
  its own, then the room `kernel/main.c` lends once with
  `xo_usb_wifi_room`); every reader takes a kept frame first
  (`wifi_fast_frame`). The hook must do nothing but that: it runs inside a
  transfer (`in_run`: the queue that stays is not restarted then), and an
  error is left for the next reader. `network()` takes every frame that
  came, eight at most a turn (`xo_wifi_took`). What is refused is counted,
  never changed: `xo_wifi_broken`, `xo_net_health` (a frame cut short, a
  wrong checksum), the reads all full (`xo_ehci_stay_full`); two lines
  beside `WIFI 5S`, written even when they say zero. That the module takes
  nothing while it waits to be read is deduced from the journal, not
  observed.
- V1.44.0 (M176, selective acknowledgements, RFC 2018; on the console
  V1.43.0 showed no damaged frame: what is missing is lost before the
  kernel). `kernel/sock.c` builds every segment by `xo_net_tcp_with`
  (`kernel/net.c`), with the options `options_of` gives: an opening says
  the largest segment and "SACK permitted"; any other acknowledgement
  names the stretches of `ahead[]`, the last one first (`keep_ahead` puts
  the one that changed last, `join_ahead` keeps the order), only when the
  other side permitted it (`s->sack`, read from its answer by
  `xo_net_tcp_option`, which checks every length) and only while a
  stretch is held. What the other side says it holds of ours is not read.
  `xo_net_tcp` (the older stack of `kernel/tcp.c`) is as it was. The
  journal says `TCP 5S : n ACCUSES SELECTIFS` whenever segments came out
  of order. The sender in `tests/test_v1440.py` is a model of a Linux
  sender, not the user's drive: its timings prove nothing about the
  console. On the console the drive permits it and the film runs smoothly.
- V1.45.0 (M177, lot 2: the console says what happens to it).
  `kernel/watch.c` (pure, `include/watch.h`): thread 1 watches the main
  loop's count of turns (`watch_guard` in `kernel/main.c`, set by
  `xo_smp_guard_set` just before the main loop; it sees nothing while it
  has a job); after a second without a turn thread 0's timer interrupt
  answers where the loop stands (`xo_watch_sample`: the instruction, its
  return, the callers read in the kernel's stack, every address checked,
  memory only); the loop tells the journal when it turns again
  (`watch_tell`: `FIL PRINCIPAL : ARRETE`, `ETAIT EN`); after 30 s the
  guard writes four lines on the screen with `xo_video_cell`, never
  through the text console, and never tells the user to switch off (a long
  write to the key stands the loop still too). Any new code that keeps
  thread 0 away from `step()` for a second will be told: that is the
  point; hold the watch (`xo_watch_hold`) only where the loop cannot turn
  by design (a program on the kernel's own thread). A fault of the kernel
  on a helper thread is no longer drawn by that thread (`xo_crash_main`):
  kept by `xo_watch_fault`, told by the main loop, the thread counted lost
  (`xo_smp_gone`); never write R0, R3, R4 or CTR to the journal (a backup
  may be in them). `xo_ehci_flawed` counts the fast controller's transfers
  whose token carries the mark of a transmission error (read in the EHCI
  specification, not observed); `xo_ehci_cut` and the ordinary
  controllers' enable-change bit tell a plug switched off with its device
  still there: told (and, since V1.46.0, put right). `scripts/ou.py` names
  the functions of the addresses in the journal, from the ELF of the same
  build. On the console the watch works: three stalls were placed at once.
- V1.46.0 (M178, lot 4: the console gets up again by itself). The rule:
  nothing new is sent to any device; a device is found again the way it is
  when it is plugged in (`enumerate`), a fast plug is given back the way it
  already was (`xo_ehci_release`, `xo_ehci_stop`, `fast_drop`). In
  `kernel/usb.c`, kernel only (the small loader keeps its own lines, word
  for word): `port_redo` (a plug switched off, an identification to try
  again, a key that answers no more) makes `xo_usb_poll` treat the device
  as just plugged in, each a few times at most since the plug was empty;
  `enumerated` plans the next try when `failure()` was called meanwhile;
  `scsi_at` only notes two link failures in a row (`key_sick`): never
  reset a key inside a command; `fast_recover` gives the key and the
  module back to the ordinary controller when the fast one is stopped
  (`xo_ehci_stopped`) or one of its plugs is cut; `address_take` gives an
  address no device still there holds (`hub_address` for those behind the
  hub). `kernel/net.c`: a client that gave up asks afresh after
  `XO_DHCP_AGAIN_MS`. `kernel/wifiscan.c`: the plan of the Wi-Fi's tries
  never ends. `kernel/main.c`: `wifi_retry_in_program`, from
  `attend_program`, only for a program that uses the network. That a real
  key or module comes back after its plug is reset again is not known. On
  the console nothing broke in ordinary use; the recoveries were not needed.
- V1.47.0 (M179, lot 5: the hard disk and the key; no new command to any
  device). `kernel/fat_write.c`: `give_back` frees a chain XO_FATW_BATCH
  clusters at a time through `table_batch` (the same fence as taking them),
  then `flush`; the entry is still deleted first (`delete_found`): keep
  that order. `kernel/fatx_write.c`: `scan` gives a deleted entry's place
  before the folder's end, inside XENONOS only (never in cluster 1, the
  partition's own folder); the four writes of a folder's entry accept an
  end or a deleted entry (`vacant`). The hard disk is still given no
  command to empty its cache: `kernel/disk.c` counts its write commands
  (`xo_disk_hard_writes`), `hard_watch` notes when the last one was, and
  `power_off_wait` (`kernel/main.c`) holds the menu's switching off until
  30 seconds have passed since; any new way to switch the console off must
  wait the same way. On the console the wait was seen, 30 s after a copy.
- V1.48.0 (M180): the section Jeux gives the N64's games to N64.XOA
  (`kernel/games.c`), the port of mupen64-360 (GPL-2.0-or-later), work in
  progress kept outside this repository until it works; the kernel's part
  is that one line. V1.48.1: a game given as a plain file has no size
  limit (`game_play`: the kernel never reads it, the emulator does); only
  a game out of its .zip is limited (GAMES_ZIP_MOST, GAMES_ROM_MOST: held
  in the kernel's memory).

## The developers' kit grows (V1.37.0, M169)

On 9 December 2026 the user asked "il faut améliorer considérablement le
SDK" and chose a library, several templates, tools for pictures and
pictograms, a complete guide, a PC simulator and a better understanding of
crashes (not sending a crash over the network, not a program log). Rules:

- **libxo** (`sdk/libxo/`, `xo.h`) uses only the services of
  `include/xo_app.h`: no C library, no 64-bit division (no libgcc for the
  PowerPC), no struct copies. Each of its files begins with
  `#define XO_APP_LIBRARY 1`, so that `xo_app.h` leaves out the request and
  `XO_APP` (they belong to the program's `main.c` only). `sdk/xoa.py` adds
  it only when a source includes `"xo.h"`, with `-ffunction-sections
  -fdata-sections` and `--gc-sections`; a program without it is built as
  before. XenonOS's own programs in `apps/` never include it
  (`tests/test_v1370.py`). `xo_tables.c` is written by
  `scripts/make_libxo_tables.py` from `kernel/video.c`'s letters: run it
  again when they change.
- **Lines.** `xoa.py build` compiles with `-gline-tables-only -gdwarf-4`
  and keeps the unstripped link as `NAME-debogage.elf` for `where`. That
  flag changes a few PowerPC instructions, so `scripts/build.py` never uses
  it: XenonOS's programs keep the bytes tried on the console, and
  `xoa.py build --sans-lignes` gives those very bytes
  (`tests/test_sdk.py`). Never add `-g...` to `scripts/build.py`.
- **The simulator** (`sdk/simulateur/sim.c`, `fenetre.py`): the program
  compiled for the PC by Zig (`xo_app_test_entry`), every service imitated.
  A new service in `xo_app.h` needs its twin there. It writes only into
  `build/simulateur/` (its own `NAME-simulateur.sav`, never a key's
  `.SAV`); programs with `XO_APP_VECTOR` are refused. Its Internet is the
  PC's own.
- **The tools** (`sdk/outils.py`) use Python's standard library only
  (Pillow only in the tests, skipped without it). The pictogram's format
  (`XOIC`) is the kernel's.
- **The templates** (`sdk/modeles/`): their word `NOM` becomes the
  program's name; the tests build each for the console and run it in the
  simulator.
- The kit's version is XenonOS's (`SDK_VERSION` in `sdk/xoa.py`); its zip
  is made by `scripts/make_sdk.py` (which brings `libxo/`, `modeles/`,
  `simulateur/` and `outils.py`).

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
- More USB devices (V1.14.0, the user's decision: "Le hub, la souris,
  plusieurs manettes"), in `kernel/usb.c` under `#ifndef XO_IN_LOADER`
  only (the small loader stays `8dbc7e5a`): five more pipes per controller
  at the end of its block (`AT_PIPES`, two lines each, linked only by their
  own skipped ED, each line written only while its queue is empty); pads
  for players 2 to 4 (the receiver's other places, other wired pads) with
  libxenon's lights (usbctrl.c); a boot mouse (usbhid.c's SET_PROTOCOL);
  one hub on a console's plug (usbhub.c: descriptor, ports powered, reset
  and identified on its interrupt's change). Never a hub behind a hub,
  never a USB key behind a hub. The mouse's clicks become the menu's
  presses one at a time (`pointer_feed` in `kernel/main.c`), never in a
  program or a long operation. Programs see them through version 10
  (`player_pad`, `mouse`), checked in `kernel/user.c`, allowed during tasks
  (written only). `tests/test_v1140.py` with the simulator's `Hub` and
  `Mouse`.
- The sound player (V1.15.0, M146, the user's decision: "lecteur multimedia
  multi format", "tout le format audio", "Un programme LECTEUR.XOA", the
  three decoders downloaded with his yes): `apps/lecteur`, a program without
  rights like the others (`docs/LECTEUR.md`). Its decoders, minimp3 (CC0),
  dr_flac and stb_vorbis (public domain), are copied unchanged into
  `apps/lecteur/third_party/` (SHA-256 pinned by `tests/test_v1150.py`,
  `THIRD_PARTY.md`), each built in a file of its own (`mp3.c`, `flac.c`,
  `ogg.c`): never edit them, never add one whose licence is not free or is
  GPL version 3. Since V1.16.0 (the user's "Oui, avec l'AAC") also faad2
  2.11.4 (GPL version 2 or later, `third_party/faad2/`, its 38 files built
  without their warnings through `apps/lecteur/sources.txt`) and minimp4
  (CC0) for AAC and M4A: unchanged, pinned by `tests/test_v1160.py`, and
  faad2's "Code from FAAD2 is copyright (c) Nero AG, www.nero.com" stays on
  the screen while an AAC plays (its licence's section 2c). Opus needs its
  own download yes. The player's screen (V1.16.0: `dessin.c`, `spectre.c`,
  `police.c` from `scripts/make_lecteur_assets.py`, never edited by hand)
  is drawn in its own memory and given by `gfx_blit`; it builds the
  kernel's `png.c` and `jpeg.c` for the album's pictures, nothing else of
  the kernel.
  Version 11 (`doc_name`, `doc_read`, `sound_pcm`, `sound_waiting`): the
  document is the one file the browser gave (`open_media` in
  `kernel/main.c`, LECTEUR.XOA from the key's root only; since V1.22.0
  PULSAR.XOA, in the key's folder APP, else at its root), read only, for
  that program only, forgotten at its end, never named in the journal;
  since V1.17.1 (`document_volume`) a key's document through the key
  itself whatever the browser shows, while the key's generation is the
  same; a hard disk's through its own mount (`xo_disk_hard_document`,
  M105's `aside`: nothing is written to the hard disk with a program open);
  a disc's only while the browser shows the mount it was opened on
  (`xo_disk_mounts`);
  `sound_pcm` goes through `xo_wav_convert` (the WAV player's conversion),
  bounded; all four checked in `kernel/user.c`; neither tasks nor an
  ordinary program behind get them. Version 12 (V1.17.0, the user's "ok
  pour tout"): `orders` (the guide button's pause, next, previous, a new
  sound opened, each given once; the bit `XO_ORDER_BEHIND` while it waits)
  and `doc_next` (the document becomes the next or previous sound of its
  folder in the browser's order, `xo_files_playable`, the folder read 16
  entries at a time, twice at most, `document.folder` noted at
  `open_media`), both checked in `kernel/user.c`. Since V1.17.0 WAV files
  go to LECTEUR.XOA too (the user's "les fichiers .wav doivent s'ouvrir
  aussi avec lecteur.xoa"); without it on the key the kernel's player plays
  them (`play_file` from `open_media`). A sound opened while the player
  waits behind becomes its document (`XO_ORDER_NEW`) and brings it back.
  `scripts/build.py` builds every C file of a program's folder, `main.c`
  first, with its own `libc/` headers (`-isystem`), then those its
  `sources.txt` names (`app_sources`: "noyau" with every warning, "tiers"
  without, after an "options" line); a program with one file is built as
  before.
- The video player (V1.19.0, M151, the user's decision the night of 6
  December 2026: "crée un lecteur vidéo avec la plupart des formats
  communs", FFmpeg 9.1 chosen and its download approved): `apps/video`, a
  program without rights like the others (`docs/LECTEUR-VIDEO.md`). FFmpeg
  9.1 (LGPL 2.1 or later, configured without `--enable-gpl` and
  `--enable-version3`) is copied unchanged into
  `apps/video/third_party/ffmpeg/`, each file pinned by
  `third_party/FFMPEG-9.1-SHA256.txt` (`tests/test_v1190.py`): never edit
  one, never add one whose licence is not free or is GPL version 3; only
  the decoders, demuxers and parsers of `docs/LECTEUR-VIDEO.md`. Its
  settings (`apps/video/ffconfig/`) come from FFmpeg's configure for the
  console, with the paths of the PC removed, `HAVE_FAST_UNALIGNED` and
  `HAVE_DCBZL` at 0 until the console has shown them safe, and a PC variant
  for the tests only. The program brings its own C library (`libc.c`,
  `libm.c`, `rt.c`) and needs no new service: version 12. Its document is
  given as LECTEUR.XOA's (`open_video` in `kernel/main.c`, VIDEO.XOA from the
  key's root only; since V1.22.0 CINEMA.XOA, in APP else at the root,
  `document.video`), one document at a time: each player
  refuses the other's kind while the other waits behind; `doc_next` goes
  through the folder's films (`xo_files_watchable`). `scripts/build.py`
  also reads "inclure" lines (a folder of headers for every file of a
  program, as `-isystem`) and "lien" lines (more words for its link:
  VIDEO.XOA's `--gc-sections`), and compiles a program's files side by side;
  `sdk/xoa.py` reads them the same way (`tests/test_sdk.py`). The program
  must fit its 4 MiB: make room (fewer decoders, `-Os` for a file) rather
  than move the program area. The light browser (V1.21.0, M153, the
  user's "Oui, après la vidéo", BearSSL's download approved):
  `apps/navigue` (`docs/NAVIGATEUR.md`), a program without rights,
  services version 14. BearSSL 0.6 (MIT) is copied unchanged into
  `apps/navigue/third_party/bearssl/`, each file pinned by
  `third_party/BEARSSL-0.6-SHA256.txt` (`tests/test_navigue.py`): never
  edit one. A certificate is always checked (the name asked, the
  authorities of `CACERT.PEM` beside it, the console's clock, never
  before 7 December 2026): never add a way around it, never a key taken
  on trust. `CACERT.PEM` is never downloaded by the browser itself; curl's
  copy of Mozilla's list (3 December 2026, SHA-256 e356a521...2f12) was
  downloaded with the user's yes on 7 December 2026 and goes in the key's
  zip unchanged (THIRD_PARTY.md, MPL 2.0); a newer one needs a new yes.
  It sends what a browser says and nothing about
  the user (no cookie, no Referer). It shares VIDEO.XOA's small C
  library and drawing through its `sources.txt` ("noyau ../video/...").
  Since V1.22.0 (M154, the user's "oui avec les images"), named
  Boussole: the page's own alignment and hiding written in its tags (no
  style sheet), PNG and JPEG pictures through the kernel's decoders built
  with it (`images.c`; 40 a page, 40 MB), forms sent by GET or POST (only
  what the user typed and what the page put there), places "#...", the
  mouse; every page and picture is untrusted: `tests/test_navigue.py`
  (DamagedTests) lays out damaged pages and reads damaged pictures.
- The programs' names, folder and pictograms (V1.22.0, M154, the user's
  decisions of 7 December 2026): the sound player, the video player and
  the browser are PULSAR.XOA, CINEMA.XOA and BOUSSOLE.XOA (the "nom" line
  of their `sources.txt`; their folders keep their names). The key's
  folder APP holds the programs: the section Programmes lists APP, then
  the root (`programs_scan`, XO_MENU_PROGRAMS_MOST 10), the players are
  looked for there (`xo_app_locate`), a program's save beside it, else
  at the key's root (`save_folder`: never moved, never copied; the
  user's records stay at the root). Each program carries a non-loaded
  section `.xo_icone` (pictogram 96 and 40 in 16 levels, its own name),
  written by `scripts/make_icones.py` into `apps/*/icone.c` (never by
  hand; `tests/test_v1220.py` compares), read by `xo_app_icon`
  (`kernel/app.c`) into 54 KB borrowed once; every place and length
  checked first. The players read the mouse as their buttons; behind
  the menu the kernel answers the player's mouse empty, as its pad
  (`media_behind_may`, `serve_aside`).
  Since V1.20.0 it needs version 13 (the
  vector unit): FFmpeg's AltiVec files the Xenon can run are built with
  `-maltivec` (`HAVE_ALTIVEC 1`); the eight whose files hold
  instructions it lacks are not built, their set-up functions empty in
  `apps/video/ffppc.c` (FFmpeg keeps its C ones): never shim a missing
  instruction without a way to run it before the console does. Y then X
  (or X held at launch) switches them off, kept in `VIDEO.SAV` byte 488.
  Since V1.23.1 (the user's "les vidéos doivent être très fluides") the
  pictures' colours go through `apps/video/couleur.c`: the compiler's
  vectors only (never `altivec.h`, never one processor's instructions),
  no multiplication (shifts and sums; the numbers the compiler must not
  know are read from `couleur_fond`), every address a multiple of 16; the
  same lines run on the PC against `couleur_reference`
  (`tests/test_v1231.py`, whose FAULTS the start's check must each
  notice), and `couleur_prepare` compares both again on the console at
  each start: never use the vectors when `couleur_sure` says no. Add a
  fault for each new rule there. `xo_gfx_blit` (`kernel/gfx.c`) writes
  four points at a time only when `g.fours`, checked on its table, holds.
  Since V1.23.2 `attend_program` answers `CALL_GFX_PRESENT` before it is
  done, once (`early`): only that request, only for the program in front,
  because showing the image reads and writes nothing of the program's.
  Never answer early a request that reads the program's memory or gives
  it anything; `tests/test_v1232.py` and `tests/test_kept.py` take each
  rule out. The player turns its next picture into points meanwhile
  (`prepare_la_suivante`), with no request to the kernel in between.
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
  hands. Since V1.17.0 (the user's "ok pour tout", after "pourquoi la
  souris ne fonctionne qu'après un redémarrage"), while the key is fast,
  the other plugs of its controller are looked at four times a second
  (`fast_watch` in `kernel/usb.c`, `xo_ehci_watch` in `kernel/ehci.c`, both
  under `#ifndef XO_IN_LOADER`): a plug without power is given it (its
  owner unchanged, libxenon's 0x1001), and a device that arrives on a plug
  of the fast controller is handed to OHCI the same way; the key's plug is
  never written. `tests/test_v1170.py` runs it against the simulator's
  EHCI routing (a plug given back returns when its device goes, EHCI 1.0
  4.2.2) and a plug given back without power, both read, not observed. At power-on the key switches by itself only when nothing but a
  keyboard shares its controller (`fast_boot`).
- The Wi-Fi pipes stay in the bulk list when the key comes or goes on the
  same controller (`storage_attach`, `storage_detach`).
  Its structures live in the last page of `xo_usb_pool`, one cache line
  each.
- The 8 KiB before that page receive runs of up to sixteen sectors
  of the key (`xo_usb_storage_read_many`): page-aligned and two pages
  long, because one OHCI transfer descriptor cannot span more.
- The Wi-Fi's data path (V1.6.0, the user's decision): a whole frame per
  IN transfer into the pool's last page (`AT_WIFI_FRAMES`, received at +0,
  sent at +2048), a send as one transfer on the data pipe's OUT line of its
  own (`AT_WIFI3_ED`), never a read withdrawn for it; the kernel drains the
  module between two commands of the key (`xo_usb_storage_on_turn` <-
  `usb_storage_turn`, every 10 ms at most, never inside itself). The key is
  taken fast at power-on even with the Wi-Fi module and the pads' receiver
  as neighbours (`fast_boot`, M43B's way, before the Wi-Fi is joined). A
  module deaf after a loss is started again once (`xo_wifi_restart`, its
  trial's way, nothing on the screen). All of it is out of the small loader
  (`XO_IN_LOADER`, passed to every loader C source): keep it identical.
- The key's EDs head an OHCI controller's bulk list only while the key is
  at ordinary speed (`KEY_ON_LIST`, V1.7.0): at high speed it is the other
  controller's, and the Wi-Fi's pipes then start that list themselves (with
  V1.6.0 they were appended after the key's EDs gone elsewhere, the list
  stayed off, and the module heard nothing: seen on the console).
- Everything a USB controller reads or writes lives in `xo_usb_pool`. Keep
  its one-writer-per-cache-line layout and call `xo_dma_sync` around every
  access (`docs/USB.md`). A pending asynchronous read must be withdrawn
  before queueing a transfer on the same line.
- Register sequences taken from libxenon (Ethernet, sound, SMC, EHCI/OHCI
  start) are kept in the same order; do not "improve" them without a test
  on real hardware.
- PNG and JPEG pictures (`kernel/png.c`, `kernel/jpeg.c`) are decoded in
  three areas borrowed from the distributor for one picture and given back
  on every way out (`picture_memory` in `kernel/main.c`, since M126; until
  then fixed areas above 32 MiB), by a job on a helper thread that is
  given those areas (`decode_job(&shot)`). The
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
  Since V1.9.0 (the user's decision): the screen's blank interrupt,
  `xo_gpu_blank_irq` (0x6540 at 1, or 0, Linux's value) and
  `xo_gpu_blank_ack` (0x10 at 0x6534), the public R5xx registers as
  Linux's radeon driver uses them; only from the devices' table of
  `kernel/main.c`. Never 0xED0 or any other interrupt of the chip.
  Since M111 (the user's decision): the screen's trial (A on that page,
  then A on its question; never with a program open or from a press sent
  by the PC; since M119 also once at power-on, before anything is drawn)
  runs libxenon's `xenos_init`, its text unchanged
  between the marks of `kernel/xenos_init.c` (never edit it by hand:
  `scripts/xenos_from_libxenon.py`, which also writes
  `tests/xenos_golden.json`, what the original does on the PC): its writes
  to the chip, to the general outputs (0xEA001020, 0xEA001034) and its
  ANA/DDC messages, as XeLL does at every power-on. It never reads the
  flash: an SD cable and a board that would need it are refused before
  anything is written. Its waits end after WAIT_MOST reads.
- What the loader left (M113, `kernel/leftover.c`): read once at power-on
  (since M119 first thing, before anything is prepared), logged ("LAISSE AU
  DEPART"), nothing written: only places libxenon reads
  (the processor's speed 0x200_0006_1188, the disk's and the drive's
  configuration words 0xD0110060/80, 0xD0108060/80 and 0xEA001318/1218, the
  general outputs 0xEA001020/34/38); each thread's time base read by
  itself. Since V1.11.0 also, for the sound's lead, the audio controller's
  words libxenon or Linux read (0xEA001600 + 0, 4, 8, 0x14, 0x18) and the
  bridge's line 12 (0xEA000040), read once. Never the system controller's registers (reading some takes what
  they hold), never the network address.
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
- The chip for programs (V1.49.0, the user's "A, par la puce" then "Oui,
  commence"; `docs/PUCE-PROGRAMMES.md`, services `chip_*` of version 18,
  `tests/test_v1490.py`): `kernel/chip_check.c` (pure, built for the PC)
  checks everything before libxenon's code sees it: a shader's libxenon
  file (every offset; the constants Xe_pUploadShaderConstants copies; the
  vertex fetches Xe_ShaderApplyVFetchPatches rewrites, and the format they
  need), then its code AS THE CHIP WILL RUN IT, after those patches: no
  memory export (an alloc of kind 3, an export to 32-37), no loop, call or
  return, jumps only to control words that were read, the last one that
  does something an exec_end, fetches only through texture constants 0 to
  15 and vertex constant 95, exports of its own kind; and each order of a
  list, copied once into the kernel, every address the program's own in one
  piece (xo_user_memory for one without rights), every draw inside its
  vertices. Each list sets the sixteen textures and the vertices first (an
  empty page of the kernel's where the program gave none) and ends with
  the chip done (Xe_Sync). The code that calls libxenon (`xo_xe_chip_*`)
  lives in `scripts/xe_draw_from_libxenon.py`'s model, after the scene's,
  libxenon's functions only; its record is taken out of libxenon's room
  (4 MiB since V1.49.0) when a program starts the chip. Never take a check
  away; a new order, instruction or fetch is announced to the user first.
  Not while the program's tasks run (team.c). program_control and
  context_misc go to the chip as given, as libxenon sends them: a known
  risk, written in the document. On the console (10 December 2026) PUCE
  drew its cube about 60 times a second, nothing refused.
- V1.49.1: the section Jeux gives the Master System's games to SMS.XOA
  (`kernel/games.c`), an emulator written for XenonOS apart from this
  repository; the kernel's part is that one line. A console's emulator is
  named in that table only on the user's word.
- V1.49.2: the same for the Mega Drive's games, to MD.XOA (the port of
  Mednafen's Mega Drive module, written apart, on the user's "Oui,
  ajoute-la" of 11 December 2026).
- V1.49.3: two lines, the Game Boy's (`GB`, `.gb`) and the Game Boy Color's
  (`GBC`, `.gbc` and `.gb`) games to one emulator, GB.XOA (the port of
  Gambatte, libretro's version, written apart, on the user's "Oui, fais-la"
  of 11 December 2026). test_v1260.py's unknown console is "Lynx" now.
- V1.52.0 (M184, the user's "dissocier les thèmes du noyau pour en créer
  autant que l'on veut", then "Oui, commence", 12 December 2026,
  docs/THEMES.md): a theme is a folder APP\Themes\<name>\ on the key,
  THEME.TXT (colours by name) and FOND.JPG/PNG, never code. Classique
  stays built in (kernel/theme.c's table: the colours of before; a test
  checks them one by one) and is the fallback. shell.c's colours come from
  `xo_theme_colour`; never write a colour of the interface as a literal
  again, add a key to theme.c instead. REGLAGES.SAV version 9 (31 bytes)
  keeps the theme's folder at bytes 19 to 30. The journal says a theme's
  number, never its name. V1.53.0 ("écris-les", the drafts A and D):
  the relief keys (halo, grossir, ombre, verre, pastilles, titres,
  fond_anime) are values of theme.c; one `plate` draws the cards and the
  tiles; Classique's values draw exactly as before. V1.54.0 (the drafts B
  and C): `disposition` lays Accueil out (home_vitrine, home_tiles in
  shell.c); the last game played is kept in Games\DERNIER.TXT by
  xo_disk_key_replace (the third writer of main.c), only when it changes;
  the card "Reprendre" exists only with a layout and a last game.
  V1.54.1: a card grows 12 points at most, its halo 9 (halo_of), so
  nothing reaches its neighbours. Look at the themes in 1280x720
  (work/apercu_themes.py): the console's image stays 1280x720 and the
  chip enlarges it in 1080p (hd_boot); APERCU_1080=1 draws a 1920x1080
  canvas the console never uses (corrected 12 December 2026).
- V1.55.0 (M187, the user's "au démarrage on n'exploite pas le plein
  potentiel", then "Oui, étape 1", docs/DEMARRAGE-ANIME.md): a helper
  thread (5, 4, 3 or 2, never 1) draws the start-up screen about thirty
  times a second (kernel/bootanim.c, boot_motion_job); thread 0 only
  gives it the steps and the words, and holds it (boot_motion_hold)
  before anything else writes the image or the screen's settings: the
  1080p, the chip's start, the menu, a fault (xo_crash_main). Any new
  writer of the image under the logo must hold it first. kernel/logo.c
  stays as the loader has it (8dbc7e5a); bootanim.c is the kernel's only.
  V1.56.0 (the user's "Oui, derrière le menu"): the logo no longer waits
  for the Wi-Fi; the power-on's reconnection runs once the menu is there,
  and while the module is waited for at high speed kernel/usb.c calls
  wifi_menu_turn (xo_usb_on_wait): clock, player 1's pad, the menu's moves,
  ui_draw; never the Wi-Fi, the key, the network, step() or publish(); an
  action waits in loop.action. Set only around that one call.
  V1.57.0: the screen's EDID read for the HDMI sound is kept
  (kernel/xenos_init.c, sound_edid, after LIBXENON-END: libxenon's text is
  hashed by a test and never edited) and given again around the power-on's
  1080p only (xo_xenos_edid_again).
  V1.59.0: REGLAGES.SAV version 10 (38 bytes) keeps at bytes 31 to 37 the
  access point that gave an address (flag, then its 6 bytes), written
  quietly (settings_write(1)) only when it changes; xo_wifi_prefer tries it
  first at power-on. Never put it in the journal. V1.60.0: version 11
  (39 bytes), its channel at byte 38, listened to alone first.
  V1.63.0 (the menu by the chip, step 1 of 5, docs/THEMES.md): when the
  section or the page changes, kernel/main.c's `slide` draws the new face
  once at rest (xo_shell_face with motion 0, then xo_shell_settle) on the
  other of two layers (chip_ui.layer / chip_ui.old, swapped), and
  chip_ui_show lays the face's two bands (cut at row 136 or 74 of 720,
  where xo_paint_list_crosses says nothing is drawn) moved by a pose
  (pose[3] = 2 * points / width). Checked at power-on (chip_slide_check);
  no new function of kernel/xe_draw.c. The reckoning between its two marks
  is compiled by tests/test_v1630.py. Theme key "glissement".
  V1.72.0: Réglages › Émulateurs (kernel/games.c `emus`, kernel/menu.c
  XO_MENU_EMUS / EMU / EMU_KEYS, kernel/main.c emu_keys and api_film_show):
  each console's keys and picture, done by the kernel, no emulator built
  again. The table holds each emulator's own way of reading the pad, read in
  its sources: an emulator that changes it changes its lines there. The
  consoles' order is REGLAGES.SAV's (version 12): new ones at the end. A new
  text drawn goes into every file of langues/ (tests/test_v1510.py).
  V1.73.0: the PlayStation's line of `kinds[]` names PS1.XOA (written apart
  from this repository, work/ps1) and the disc images it reads (.bin, .img,
  .iso; never .cue: a program cannot open the files it names). No BIOS and no
  game is ever part of this repository or of anything published: the BIOS is
  the user's own file beside the program. Its keys are not in `emus[]` yet.
  V1.74.0: the interface "Arc" (the user's choice of the draft
  outputs/interface-arc, 16 December 2026), first step: the theme's layout
  "arc" (kernel/shell.c arc_face: every section a disc on an arc that turns,
  drawn by the processor; ARC_APEX and ARC_RADIUS are the edge the theme's
  picture shows) and the theme Arc. kernel/menu.c is not changed. The next
  steps (the row "Reprendre", the world's light in the section's colour,
  the arc by the chip, the launch, the guide's panel, the boot, the weather)
  are each a version of their own, said to the user first.
  V1.75.0: the arc by the chip (kernel/main.c `arc`, arc_turn,
  chip_arc_light_draw, chip_arc_discs_draw; kernel/shell.c xo_shell_arc,
  xo_shell_arc_place, xo_shell_arc_disc, xo_shell_arc_light): the world's
  light a white picture tinted by the chosen section's colour, the discs
  pictures of their own laid and turned by the chip, the faces cross-faded
  ("glissement=fondu", at the page's cut). The sums are the shell's, tried on
  the PC; the chip's part is not. Without the chip the face draws its discs.
  V1.76.0: the home of the draft. The section's name in `xo_font_display`
  (scripts/make_ui_assets.py, `glyphs_thin`: the font's one weight made
  lighter; the three other sizes must stay as they are to the byte). The
  cards are pictures drawn by `kernel/art.c` (twelve motifs in shapes, whole
  numbers of 32 bits only: the kernel has no wider number and no floating
  point; no file, no one's artwork), one row of five that slides
  (`xo_menu_grid` gives one row in this layout). The pictures are kept in
  5 MiB the kernel lends (`xo_shell_art_room`); a face makes one at most
  (`art_of`), the first face of all every one it shows, and one is made
  ahead at an image where nothing moves (`xo_shell_art_ahead`, a free place
  only). A picture laid on the face being drawn is never given away: a
  band's helper may still read it. The games played last: five kept in
  `Games\DERNIER.TXT` (kernel/main.c `recent_games`, `last_played`), a card
  each at the head of the arc's Accueil (`xo_menu_set_recent`); the other
  layouts keep their one card. Never write a game's name in the journal.
  V1.81.0 (the user's "il faut aussi changer l'écran de démarrage du
  chargeur"): the small loader changed on purpose for the first time since
  M141: its screen (kernel/logo.c) is the kernel's animation's beginning,
  the filament as long as the loading is far; whole, the loader writes
  XO_BOOT_MARK_BASE (include/logo.h) and the kernel's animation goes on from
  XO_BOOT_MARK_MS. The loader is now `dce3d08f` (tests/test_v1421.py keeps
  it): change it again only when the user asks for it, and copy it to the
  key apart and last (work/copie_cle_chargeur.py, the old one kept on the
  PC). The power-off's farewell is kernel/bootanim.c
  `xo_boot_anim_farewell`, drawn by kernel/main.c `ui_farewell` after the
  fade, 3 s at most.
  V1.80.0: (1) an audio CD's titles come from MusicBrainz in plain HTTP
  (kernel/cdinfo.c: the disc's identifier as MusicBrainz computes it, the
  request, the answer read, the WAV head with a LIST INFO chunk that Pulsar
  reads; kernel/main.c `cd_turn` as owner 10, one lookup a disc, never a
  wait). What is sent is the disc's identifier and its table of tracks, and
  "XenonOS/<version>": never a contact, never anything of the user; nothing
  when Réglages › Son says no. The journal never names an album or a title.
  The block from the comment "V1.80.0 (the user's \"comme on a le https" to
  the end of the real `track_piece` is compiled as it stands by
  tests/test_v1800.py; keep it whole. (2) The games' tiles: every picture
  decoded by `game_picture_job` also gives its tile (kernel/games.c
  `xo_games_cover`), kept in `gpic` (GAME_TILES) and given by row
  (kernel/menu.c `xo_menu_game_tile`, include/view.h `tile`); the memory is
  given back with the pictures' (`xo_menu_game_tile(0xffffffff, 0)` first).
  (3) arch/powerpc/kernel.ld puts the sound's buffer and table 0x600 into a
  page, their own sections (kernel/sound.c): every kernel heard on the
  console had them there; tests/test_v1620.py and test_v1800.py keep it.
  V1.79.0: (1) a sound track of an audio disc is a program's document:
  `document.source == DOCUMENT_TRACK` (no file's source), the track's
  number in `document.cluster`, read by kernel/disk.c `xo_disk_track_read`
  as the WAV its copy would be; kernel/main.c `open_track`, `document_track`,
  `track_next` live after `recents_forget` on purpose: several tests take
  pieces of kernel/main.c as they stand (api_doc_read, api_doc_next, the
  part around run_program, the weather's turn), and their benches define
  DOCUMENT_TRACK and the two stand-ins they need. (2) A disc put in the
  drive: `disc_watch` asks the drive with kernel/dvd.c `xo_dvd_peek` (READ
  TOC once, never a wait, never while a program is open or the browser is
  on the screen), then kernel/menu.c `xo_menu_disc` (the question, on the
  main menu only) or a note. The journal says the kind of disc, never what
  it is.
  V1.78.0: (1) Réglages' sub-menus have tabs in the layout "arc"
  (kernel/menu.c XO_MENU_GROUP: `xo_view_tab`; LB and RB go round the
  sub-menus in every layout, never from the network drive's page);
  kernel/shell.c `arc_heading`, `tabs_column`, `arc_panel` (the guide's
  panel as a sheet at the right). (2) The interface's sounds are made by
  kernel/chime.c from notes, whole numbers only: no recording, nobody's
  jingle, never a console's sounds; kernel/main.c `chime_turn` feeds the
  sound driver when it has room, `menu_sound` answers what the menu saw
  pressed, never while a program is open. (3) The weather: kernel/weather.c
  is words only (the two requests, the two answers; pure, no network);
  kernel/main.c `weather_turn` leads one lookup at a time through the
  programs' connections as owner 9, never waiting. Its journal lines are
  constants: never the place, never a number. Open-Meteo's data is CC BY
  4.0: the line that says so on the settings' page stays, in every
  language. (4) REGLAGES.SAV is version 13 (SETTINGS_NEW); the status
  given to the interface ends with `bare`, `sky`, `fahrenheit`, `outside`
  (tests/test_interface.py's Status follows). tests/test_v1780.py compiles
  the weather's turn as it stands in kernel/main.c: the block from
  `weather_fail` to the comment before `recents_forget` must stay whole.
  V1.77.0: four more parts of the draft. (1) The start-up's animation is
  XenonOS's own (kernel/bootanim.c: a filament, xenon's lines, the name;
  made apart in memory lent for the start-up and copied tile by tile);
  kernel/logo.c stays the loader's screen, untouched (the loader's hash
  must not change). (2) What was played last is of every kind:
  kernel/games.c `xo_recents_*`, the key's APP\DERNIERS.TXT; a film's or a
  sound's folders come from `xo_files_path` and it is found again by
  `xo_files_open_file`; how far a film was left is read from the film
  player's own save (`xo_film_part`, CINEMA.SAV: read only, never written
  by the kernel). Nothing from a disc is kept. (3) In the layout "arc" a
  console's games are tiles (kernel/menu.c `list_grid`, `game_rows`,
  `tabs_count`; include/view.h `grid`, `tab`; kernel/shell.c `grid_page`):
  twelve a page, the tabs left of the first column. The other layouts keep
  their fourteen rows. (4) The launch (kernel/main.c `launch_show`,
  `chip_launch_draw`, code F8; kernel/shell.c `xo_shell_launch_from`,
  `xo_shell_launching`): only when the chip draws the interface in this
  layout with movement on; `run_program` keeps its name and its body
  (tests take that part of the file as it stands), `launch_show` is its
  first statement and `launch_end()` follows each of its four calls.
  V1.71.0: thirteen themes in themes/, each with a FOND.JPG drawn from
  nothing by work/fonds_themes.py and a THEME.TXT written by
  work/themes_ecrits.py (change the tables there, not the files; Horizon is
  the user's own choice: leave it). No picture taken from anywhere, nothing
  that copies a console's dashboard. tests/test_v1710.py keeps every theme
  read whole, its picture read by the kernel's decoder, and its texts'
  contrast (4.5 at least). A folder's name: eight signs at most.
  V1.70.2: frosted glass without a product for each point (round_frost: three
  sums stepped along a row); the face's bands are given to the helpers before
  the background's (chip_ui_bands); the journal's "FACE : EFFACER ..." lines.
  V1.70.0: kernel/paint.c draws the same words faster (a row of tiles emptied
  in a run, a plate's word made once, a frame as four bars): any change
  there must keep tests/test_v1700.py's point-by-point reckoning true.
  Measure before moving drawing to the chip: work/mesure_textes.py,
  work/mesure_ordres.py (letters are 3 to 7 % of a face).
  V1.70.1: the journal says what a face drawn again costs ("FACE
  REDESSINEE", "FOND SEUL", tenths of a millisecond: redrawn_count,
  redrawn_log); "DESSIN n MS" is the mean of every image and compares nothing.
  Tests: the menu keeps its caller's pointers (logos, pictures, a search's
  room); a module that gives it some takes them back, and faces that open
  every page start from tests/test_v1630.py's bare_menu.
  V1.69.0: frosted glass ("verre_depoli=oui" and a picture): kernel/paint.c
  keeps the picture small and blurred (xo_paint_frost, made on the main
  thread before a face; XO_PAINT_GLASS(tint) in xo_paint_round's colour),
  kernel/shell.c's glass() for the cards, the tiles and a page's panel.
  V1.67.0: a page's chosen row apart the same way (list_rows / row_draw,
  xo_shell_page_rest: the list's sum but for the chosen row, taken again
  only when the menu's sum changed).
  V1.66.0 (step 4): the chosen card apart. kernel/shell.c draws a
  section's face with its chosen card as any other (xo_shell_apart) and
  that card alone on a layer (xo_shell_chosen, card_place); kernel/main.c's
  `focus` lays it (chip_focus_draw) and, when the selection alone changed
  (early in ui_draw: focus.due), draws only that card (focus_draw) while
  the chip shrinks the one before and grows the new one (focus_numbers,
  compiled by tests/test_v1660.py). The face is drawn again only if
  something of it stirs (`stirring`), the status changed or it was asked.
  Never apart during a slide, on a page, with the home in tiles or
  vitrine, or with a breathing halo.
  V1.65.0 (step 3): a second pixel shader, shader_tint_ps in
  kernel/xe_draw.c (the example's with its last instruction changed, three
  words: output = texture point * constant 0, the object's "light"),
  loaded on demand by xo_xe_scene_tint, checked at power-on
  (chip_tint_check). Slides fade with it (slide_weights); theme word
  "glissement=fondu". Its fields are read in tests/test_v1650.py.
  V1.64.0 (step 2): a theme's picture is the chip's own ground
  (chip_ui.scene, made the image's size once by scene_fill; ground_turn
  each image; chip_ground_draw in both compositions: scale and place by
  the pose, the half picture then carries the lights alone, `bare`),
  checked at power-on (chip_scene_check). Its motion between two marks is
  compiled by tests/test_v1640.py. Theme key "fond_mouvement"; theme
  Horizon (its picture made by work/fond_horizon.py). The journal says
  where the worst wait of a slide went (GLISSEMENTS : LE PIRE).
  V1.63.1: the mouse's pointer is the chip's own object (chip_ui.arrow, a
  32-point tile drawn once by xo_shell_pointer, laid by arrow_pose:
  pose[3] right, pose[7] down), checked at power-on (chip_arrow_check);
  the face is then drawn without it (`drawn` in ui_draw). While a slide
  runs the face is drawn again only if the menu's sum changed. The
  journal's lines hold 100 signs (XO_NETLOG_WIDTH): keep new ones short.
  kernel/smc.c's send waits by eighths of a millisecond too.
  PC tests and hooks (found 15 December 2026): several kernel files hold
  ONE hook for the whole process (kernel/fatx.c's reader, the shim's MMIO
  hooks of xo_test_set_hooks). A ctypes callback is freed with the Python
  object that holds it: a test object used after a later, collected one
  made the kernel call freed memory (tests/test_fatx_write.py's Reader:
  now and then an access violation, and the modules after it in its
  process reported "lost"). Keep such hooks for good (a module-level list,
  or one hook that dispatches), and mount again before reading. A suite
  that reports modules lost: read build/test-results.txt for "Windows
  fatal exception" before running it again.
  V1.62.0 (lot 6, screen and sound): kernel/smc.c asked for the controller's
  answer at once, as libxenon; on the console that made the controller
  itself slower (1.56 ms a message instead of under 1 ms). V1.62.1: its
  port is read again every eighth of a millisecond (xo_delay_eighth, the
  time base), never without a pause; the journal says after how many
  eighths the answers came. The screen's EDID for the HDMI sound is read in one
  pass (edid_one_pass, after LIBXENON-END: the messages of libxenon's
  second pass), each byte with a budget (EDID_BYTE_MOST messages; the
  layer's messages_stop), the DDC lock released after a cut. An HDMI cable
  without an EDID is "blind": hdmi_late_turn (main loop, never with a
  program open) probes two bytes now and then and prepares the sound again.
  A power-on's 1080p with incidents goes back to the 720p at once. All of
  it under `#ifndef XO_IN_LOADER`. kernel/sound.c's start is left as
  libxenon's: test_v1620 fails if the sound's table lands where no kernel
  was heard (try the sound on the console first, then widen it).
- V1.51.0 (M183, the user's "Oui, commence" for the interface in other
  languages, 11 December 2026, docs/LANGUES.md): every text DRAWN goes
  through `xo_lang` (kernel/lang.c): view.c's copies (not the keys' words),
  shell.c's keys where drawn, its getters of the menu, its own texts, the
  notes, the Guide panel, the pages read from the text screen
  (`drawn_line`). The text screen and the journal stay French: tests and
  remote trials read them. A new drawn text needs its line in
  `langues/EN.TXT` (test_v1510 lists what the kernel draws, with
  scripts/textes.py). The language files are APP\Langues\*.TXT on the key;
  REGLAGES.SAV version 8 keeps the language by two capitals. The kernel
  never sets `xo_lang_missed` (the tests' only). `SMALL`/`LITTLE` in
  kernel/main.c build rare functions with `minsize`: the reserve's floor is
  1 130 KiB since V1.51.0, and 512 KiB since the user's "Oui, à 512 Ko"
  (11 December 2026, after V1.51.1): an alarm, not a wall (kernel.ld
  refuses the build under 64 KiB left). Say each version's growth in
  docs/VALIDATION.md. Big new things go to programs or to files on the key
  (languages, themes); the kernel's fixed buffers may move to the heap.
  V1.51.2 (the user's "Oui, ajoute-les", 11 December 2026): the French
  texts stay the keys (no "texte1" identifiers: decided with the user);
  English (EN.TXT) is read behind any other language (`xo_lang_set_back`,
  forgotten by each `xo_lang_set`), and a key may hold one `*` anywhere, a
  hole kept as it is (a name), said in the language only when it begins
  with a number ("12 Ko"). A sentence glued around a name gets one such
  line, never two pieces.
- V1.50.0 (M182, the user's "améliore l'affichage des fiches ROM et pour les
  favoris aussi, et affiche de quelle console elles viennent", 11 December
  2026): `xo_menu_game_card_facts` (the card's facts as a view's rows, its
  console: said under the title, its logo and name in a band under the
  picture, `xo_view_badge`) and `xo_menu_game_list_consoles` (the
  favourites' rows say their console). The facts are written in
  `shelf.text` once the summary it held is cut into the card's lines;
  `kernel/shell.c` wraps the summary across the view's lines without a copy
  (`wrap_flow`) and has ONE buffer of wrapped lines (`wrapped`) for its
  three pages: keep it that way, the kernel's reserve is 1 145.9 KiB for a
  floor of 1 140 in test_v1235/test_v1236.
- The chip draws the interface (V1.8.0, step 9 of `docs/3D.md`, the user's
  express decision): `chip_ui_*` in `kernel/main.c`. The one exception to
  "never at power-on": started once from the main loop after the fast key,
  the Wi-Fi, the translation, the controller's service and REGLAGES.SAV,
  from the main menu, no program open; then a check (points drawn into the
  hidden image and read back, without and with half a point's shift) before
  the interface is the chip's. Each image: the background at half size
  (`chip_back_canvas`), the face on a premultiplied layer
  (`xo_canvas_layer`, `xo_paint_blend_layer`) only when it changed, the
  chip laying both (`xo_xe_scene_picture`, `xo_xe_scene_blend_over`, only
  libxenon's calls) straight into the image shown after the blank. Any
  refusal, any other user of the chip (`chip_scene` sets `chip_ui.lost`,
  the 3D page, the screen's and the flip's trials): the processor draws as
  before; taken back from the main menu. The switch in Réglages › Avancé
  is never pressed from the PC; REGLAGES.SAV version 3 (4 since V1.9.0,
  the devices' switch in the eleventh byte; versions 1 to 3 still read).
- The chip for the interface, a trial (M127, step 8 of `docs/3D.md`, the
  user's choice): `chip_ui_trial` in `kernel/main.c`, from the Workshop's
  question only (A; never at power-on, never from a press sent by the PC,
  never with a program open), nothing sent unless the chip shows the
  kernel's image (`chip_shows_ours`). It draws into the hidden image only
  (`xo_xe_scene_show_into`, libxenon's `Xe_ResolveInto`) with libxenon's
  blend settings (`xo_xe_scene_blend`: `Xe_SetSrcBlend`, `Xe_SetDestBlend`,
  `Xe_SetBlendOp`, brought by the script like the rest), reads points back
  and logs them. The interface itself does not use the chip: that needs a
  new decision once the console has said what the chip does.
- The kernel's window is 0x00100000-0x00400000 (`XO_KERNEL_END`, also in
  `arch/powerpc/kernel.ld` and `scripts/verify_elf.py`; a test compares
  them). The image fills it: what is left is the reserve, cleared by XeLL,
  watched by the kernel, never used for anything else. XeLL's loader
  works above 0x05FE0000 and copies everything from 0 to the image's end:
  read `docs/BOOT.md` before moving either end. No other boot change in
  the same version.
- XenonOS's 256 KiB image for FreeMyXe (M120, the user's decision,
  `scripts/xell_image.py`, `tests/test_xell_image.py`): the first 16 KiB of
  FreeMyXe 1.2.1's `xell-2f.bin` byte for byte (XeLL Reloaded's first
  stage, recognised by its SHA-256; its HID1/TSCR writes stay XeLL's own,
  as today), then `build/xenon-loader.elf` gzipped, zeros and XeLL's
  footer. Never edit the first stage, never build it from another
  original. The image goes on the key in place of `xell-2f.bin` only with
  the user's express yes (M121), the original kept; the script itself never
  touches a key. Done on the second key on 4 December 2026 (M121, booted):
  its `xell-2f.bin` is the image, the original saved in
  `outputs/sauvegarde-xell-2026-12-04/`; on that key XenonOS is
  `NOYAU.ELF` and `xenon.elf` is the loader. Never put the image on the
  other key, nor change any other file of `BadUpdatePayload`, without a new
  express yes.
- XenonOS's small loader (M118, the user's decision, `loader/`,
  `arch/powerpc/loader_start.S`, `docs/DEMARRAGE-SANS-XELL.md`): linked at
  0x01000000 and kept under 0x01100000, built apart
  (`build/xenon-loader.elf`) from the kernel's own USB and FAT code. It
  reads only the USB key, and only the file NOYAU.ELF at its root; it
  touches no disk, drive, network, flash or processor register. Since
  M123 (the user's decision) it also prepares the screen when it is not
  already libxenon's: XeLL's three settings of the system controller
  (M117's values), then `xo_xenos_trial` (xenos_init and its gated
  messages, kernel/xenos_init.c and kernel/smc.c built in), then the logo
  with "CHARGEMENT" and a bar of four steps (`screen_start`,
  `screen_step`); a screen already ready is kept; without one nothing is
  drawn. Never the HDMI sound, never any other message (since V1.11.0, the
  1080's survey's ANA reads too, read only, before the screen is set). `loader/elfload.c` checks everything before the
  first byte is written (the kernel's window, the entry 0x00100000, the
  mark "_arg"); `tests/test_loader.py` runs it against the real kernel and
  damaged copies and takes each rule out (`FAULTS`). Before the jump:
  libxenon's `usb_shutdown` writes, in its order; the threads let go as
  libxenon's `elf_run` does (1 to 5 at entry + 0x60 with r3 = PIR, r4 =
  that address, r5 = 0; thread 0 at the entry, 64-bit real mode, r3 =
  XeLL's device tree address, r4 = the entry, r5 = 0). Its loaded bytes
  compressed must fit XeLL's 256 KiB image beside a first stage. Putting
  it in place of `xell-2f.bin` is M119's, with the user's express yes.
- Memory (`kernel/zones.c`, `docs/MEMOIRE.md`): every part of the memory
  the kernel uses is declared once in `zones_boot` (`kernel/main.c`); a
  new fixed area is added there, never as a bare address elsewhere. The
  distributor (`xo_heap_*`) is for thread 0 only and stays closed when the
  map does not hold together. The memory size is the model's, 512 MiB:
  never probe an address to "measure" it. Since M126 the distributor holds
  everything no zone holds (`01E00000` to `1C000000`, 418 MiB); since
  V1.10.0 (the user's decision, "on fait la mémoire") also the 32 MiB just
  below the screen, never seen changed by `top_watch` in any session
  (`01E00000` to `1E000000`, 450 MiB; the memory test goes as far);
  programs borrow above `XO_LEND_BASE` only (`xo_heap_take_above`), the
  part their pages can show (all of it, up to `1E000000`). The 32 MiB from
  the screen up are only read (`top_watch`, a sum of each MiB, the screen
  left out): never write there, nor hand it out, without the user's
  decision. The memory test skips whatever the distributor has handed out.
  The interface's drawing orders (`ui_list`, 64 KiB) are borrowed when it
  starts (V1.10.0, room made in the kernel's window); without a
  distributor the text stays.
- The 1080's trials (V1.10.0, the user's request, `hd_trial` in
  `kernel/main.c`, Réglages › Atelier): read and measure only. No public
  source gives the settings of a 1080-line mode (libxenon stops at 720
  lines, XeLL is libxenon, Linux keeps the mode it finds): never guess the
  ANA's or the display's registers. Since V1.11.0 the source is this
  console's own dashboard (the survey), used by V1.12.0's trial only. The
  television's EDID is the one libxenon read at power-on
  (`xo_xenos_edid`), parsed by `kernel/edid.c` (untrusted, every length
  and sum checked, `tests/test_v1100.py` with damaged ones); nothing that
  names the set (maker, model, serial, name) is ever logged or shown.
- The 1080's survey (V1.11.0, the user's decision, "oui on fait ça"):
  `xo_xenos_survey` (`kernel/xenos_init.c`, outside libxenon's marks) READS
  only: the ANA registers libxenon's `xenos_init_ana_new` writes or reads,
  each through `xenon_smc_ana_read` with the bridge gate open around them,
  and the graphics chip's registers libxenon's `xenos_set_mode` and its two
  phases write; `tests/test_v1110.py` derives both lists from libxenon's
  text. Its one caller is the small loader, only when the screen at the
  entry is not libxenon's, before anything is prepared; the result is left
  at `XO_SURVEY_BASE` (0x010F0000, `arch/powerpc/loader.ld` asserts the
  loader stays below), its mark cleared otherwise, taken by the kernel first
  thing (`xo_survey_take`, sum checked) and its mark wiped. Writing those
  values to set a mode needs its own decision. The small loader is
  `8dbc7e5a` since; the image for FreeMyXe is rebuilt by
  `scripts/xell_image.py` from the same original.
- The 1080p's trial (V1.12.0, the user's decision, "Oui, écris l'essai"):
  `xo_xenos_hd` (`kernel/xenos_init.c`, outside libxenon's marks, not in
  the loader) runs `xenos_init`'s steps with `xenos_set_mode` given a mode
  built from the survey of this console's dashboard (journal of 6 December
  2026): libxenon's HDMI 720p ANA table with the six values of `hd_ana`,
  then the sixteen registers of `hd_gpu` with the dashboard's values; the
  image's address and colours stay the kernel's. Refused before any write
  on another board (not a 0x5841 Trinity), a Corona, another cable or an
  older ANA. Its one caller is `hd_set` (`kernel/main.c`), from the 1080's
  page, A then A on its question; never at power-on, never from a press
  sent by the PC, never with a program open; the screen's interrupt let go
  and the chip's interface dropped first. Kept only by the real pad's A
  within `HD_KEEP_MS` (15 s, `now - since`); B or nothing, and
  `video_prepare` (libxenon's 720p) comes back. Since V1.14.0 (the user's
  decision) Réglages › Résolution may keep it across power-offs:
  `REGLAGES.SAV` version 5 (byte 11), set again once at power-on by
  `hd_boot` (after the settings, before the chip's interface) only when the
  TV's EDID says 1080p at 60 Hz and `xo_xenos_hd` accepts the board; the
  way back is LB + RB + B held 3 s on any real pad (`hd_escape_turn`, done
  by the main loop), never from the PC; the Workshop's trial never writes
  the settings. Without that setting it is never kept across a
  power-off. Since V1.13.0 (seen on the console: the 1080p was silent) the
  HDMI sound is prepared again after each of the two (`hd_sound_again`:
  `hdmi_prepare`, the power-on's way, as libxenon runs xenon_sound_init
  after xenos_init). `tests/test_v1120.py` checks that the 85 surveyed registers
  end as the dashboard had them on the board model. Any other mode, or
  keeping it at power-on, needs its own decision.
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
  Since V1.9.0 (M138, the user's decision, `docs/EXCEPTIONS.md` step 8 of
  the next devices): the devices served by the continuous service
  (`device_kinds` in `kernel/main.c`: the drive 0x24, the USB controllers
  0x2C, 0x30, 0x34, 0x38, the wired network 0x4C, the screen's blank
  0x58) are only counted inside the interrupt (`xo_irq_device_serve`,
  `kernel/irq.c`); everything else happens in thread 0's loop: joined from
  the main loop only (never inside a driver's wait or with a program
  open), a line only if it holds XeLL's value (M74, the waiting bits set
  aside), the device's request cleared first, then the line (Linux's
  value), then the device allowed (OHCI 0x80000012, EHCI 0x33, the
  network's 0x00010054, the screen's 0x6540 bit 0); each turn the devices
  that asked are cleared before the level is let down again; let go
  (forbidden in the device first, the line given back its very value) at
  more than its share a second (200 the screen, 2 000 the drive, 4 000 the
  others), at more than 16 requests a packet plus 20 for the drive, when
  the screen's tenth of a second does not give 3 to 12 blanks, when the
  service stops, by the switch of Réglages › Avancé (never from the PC),
  and the screen before its trial. Nothing is sent to a device. The sound
  has no interrupt (Linux's snd-xenon gets none): never guess one.
  Thread 0 rests until a counted interrupt or a millisecond
  (`xo_smp_rest_main_until`); `tests/test_v190.py` and
  `tests/test_smcserve.py` check all of it. Since V1.9.1 (M139, the
  user's "ok pour tout") the kernel's OHCI transfer descriptors carry
  libxenon's delay-interrupt 1 (`TD_FRESH`; the loader keeps 7, its code
  unchanged): with 7 the ordinary controllers never interrupted (seen on
  the console). Read only, for the journal: 0x6534 whole during the
  screen's tenth of a second, and the second PCI word (command and state)
  of the chip's block (0xD0010004) and of the ordinary controllers'
  (0xD0120004, 0xD0128004); never written.
- A duration is `now - start`, unsigned, with `start` noted as it is:
  never moved (`| 1u`, `+ 1`), not even to keep it from being zero. Keep
  "was it noted" in a separate word. From M29 to M64 a program that was
  asked to stop was given up at once on even milliseconds.
  `tests/test_stop.py` runs the real `attend_program`.
- Text in `kernel/main.c` is built in arrays with `put`, `put_hex`,
  `put_dec` and `log_number`: macros that pass the array's size. Never
  call the `_in` functions with a size that is not the array's, never add
  a helper without one, and keep a journal line under 100 characters
  (what does not fit is cut). Since V1.23.5 the four `_in` functions and
  `relay` carry `ONE_COPY` on the line before their definition (never
  copied into their callers: the compiler had unrolled them into some 700
  calls, 124 KiB of the kernel's window); keep it, and give it to any new
  helper called from many places that is in no hurry. The measures of M64 (`user_stage`,
  `user_registers`, `lost_why`, `xo_irq_user`) must never decide anything.
- Tasks of a program without rights (step 6, `kernel/team.c`,
  `docs/PROTECTION.md`): `xo_team_may` judges every request first. A task
  may only fetch its work and end; while one runs, the program gets
  nothing that reads its memory or changes its pages (a name could change
  between the check and its use: that is how `WIFI.SAV` could leak). A
  new service joins the short list of `xo_team_may` only if the kernel
  reads none of the program's memory for it, or (V1.23.0, the user's "Oui,
  sans les noms") only data it reads once and decides nothing on: sound,
  pictures, 3D objects, document bytes, the guide's orders, console text.
  Never a name (file, save, site), never anything that changes a page. A
  program sent behind the menu lets go of the chip's 3D first
  (`g3d_let_go`). "Read once" means bounded too: V1.23.0 to V1.23.3 checked
  a text (it ends within 4096 bytes), then read it again to its zero, which
  a task could take away meanwhile; since V1.23.4 the check gives the
  length (`xo_user_text_long`) and thread 0 reads no further
  (`xo_console_puts_most`). Anything allowed during tasks must carry its
  length from the check to its use (`tests/test_v1234.py`). The two threads of a core share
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
  time: add one for each new rule there. The one exception (V1.17.0, the
  user's "laisser le lecteur au second plan tout en gardant la lecture
  active"): the program holding the document (`media_program`, the
  player) is also answered behind for `media_behind_may` (its sound, its
  document, its orders, its pad, its drawing), up to eight requests a turn
  (`serve_aside`); its pad is answered empty and its drawing answered
  without touching the image; its `sound_pcm` is refused (0) while another
  program is in front. The guide's panel and the picture shown serve it
  too (`serve_media`), the one in front included while the panel is up.
  While a picture is read and prepared (`load_picture`) the player alone
  is served (`serve_player`, V1.17.1). The kernel's own players (CD, WAV,
  the sound's trial), the copies and the measures do not: it waits. `tests/test_v1170.py` (BehindServiceTests)
  runs that code and takes each of its rules out; add a fault there for a
  new one, and never widen `behind_may` for it. A program's end clears
  `loop.app_stop` (`program_ended`): the panel closes at once while a
  stop is asked, and with M67 the menu's panel did (seen on the console).
  `tests/test_panel.py` runs the real panel.
- Since V1.14.0 the files of `SIZE_FILES` (`scripts/build.py`: the
  browser, the menu, the HFS and UDF readers, the Wi-Fi's scans and joins;
  since V1.17.1 the hard disk's writer, `kernel/fatx_write.c`; since
  V1.31.0 the key's, `kernel/fat_write.c`) are built
  with `-Os`, for the kernel's window: never put a drawing loop or a
  device's timing there.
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
  apart (`wide.S`, `words.c`). Since V1.9.0 (M138, the user's decision)
  `arch/powerpc/vmx.S` copies and fills by 16 bytes with the vector unit
  (v0 to v7 only, the volatile ones; the only file built with
  `-maltivec`, never in the loader; a thread whose MSR[VEC] is off goes
  the 64-bit way): `copies_vector` checks it after the 64-bit way was found
  exact, then keeps it for the copies or the fills only where
  `xo_wide_better` says it wins. The C code stays without vectors, and no
  interrupt may use them.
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
  when its requests outnumber those commands by more than 20. Allowed
  too (M128, the disc drive's trial only, `disc_trial` from the Workshop's
  question, never at power-on, from a press sent by the PC or with a
  program open; the service stopped first and started again after if it
  ran): line 1 (0xEA000014) read and, only if it reads 0x00800489 once
  the waiting bits are set aside, the drive's state read once
  (0xEA001207; 0xff: nothing done), then 0 at 0xEA00106C, line 1 joined
  (0x00800189, Linux's) then given back its very value, thread 0's level
  at 0x14 then 0x7C, 0x74 to end, with one xo_dvd_probe and eight
  xo_dvd_read of sector 16 (and the driver's REQUEST SENSE when refused),
  then 0x01000000 at 0xEA00106C; nothing written to the drive. Any
  other line, target or value, Linux's 0, any other write to the bridge or
  a device's routing needs its own yes. Allowed too (V1.9.0, M138, "Oui,
  fais tout"): lines 1, 4, 5, 6, 7 and 10 joined (0x00800180 | number / 4)
  while the continuous service runs and the devices' switch is on, as
  described under Interrupts, each given back its very value; the USB
  controllers' interrupt registers (OHCI 0x0C, 0x10, 0x14; EHCI USBSTS,
  USBINTR), the network's 0x20 (read) and 0x24, the chip's 0x6540 and
  0x6534, with the values written there.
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
  Vector instructions stay off in problem state for a program that needs
  less than version 13. Since V1.20.0 (M152, the user's "Oui, VMX permis"),
  one that needs 13 or more has them (`programs[].vector`, from
  `xo_app_needs`): `xo_user_call` empties all 128 registers (AltiVec's
  `vxor` for 0 to 31, VMX128's `vxor128` for 32 to 127, the words as
  libxenon's binutils patch writes them, `tests/test_v1200.py` decodes
  each) and sets VSCR to non-Java mode before its first instruction, on
  its thread and each task's; every request comes back with v0 to v7
  emptied when the thread's unit is on (the kernel's copies, `vmx.S`, use
  them). A program that asks (`XO_APP_VECTOR`) is built with `-maltivec`,
  the processor's floating point and no compiler vectorizing for its own
  files, `-maltivec` for another's file only when its `options` line
  says so; `scripts/build.py` and `sdk/xoa.py` refuse it when it holds
  an AltiVec instruction the Xenon lacks (`missing_on_xenon`: the integer
  multiplications, the sums across, the data streams). The kernel's C
  stays without vectors. `xo_interrupt` may redirect its frame to `xo_user_exit`, only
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
- The logo and the start-up screen (M122, `docs/LOGO.md`): the tile's
  shapes come from `scripts/make_logo.py` only (`kernel/logo_data.c` is
  never edited by hand; `tests/test_logo.py` compares it with the script);
  the logo never recalls the Xbox's. From the screen's preparation until
  the launcher takes the image, `boot_screen_*` holds the console
  (`xo_console_hold`: text kept and sent to the journal, not drawn) and
  `xo_boot_screen` draws the logo, a bar of `BOOT_STEPS` and its word
  ("DEMARRAGE"; the loader's "CHARGEMENT" since M123); a failed
  memory self-test shows its text at once, a crash screen starts the
  console again, and without the launcher the text comes back. Since
  V1.23.9 (the user's request) the logo stays in the main loop until the
  fast key, the settings, the 1080p and the Wi-Fi have had their turn
  (`boot_screen_wait`, `boot_screen_turn`; 6 s without a key, 20 s at
  most): `ui_draw` draws nothing while `boot_screen_on`, the menu is
  deaf (`xo_menu_deaf`), and a long step says what it does
  (`boot_screen_say`, 32 characters). Since V1.24.1 the chip's interface
  is started under the logo too (its start empties the image shown: in
  the logo's colour there, and the logo is drawn again,
  `boot_screen_again`).
  Since V1.26.1 the translation, the controller's service and the chip's
  interface follow each other at once under the logo (their floors of 8,
  10 and 12 s hold only once the menu has the screen), and the journal
  gives the longest turn of the loop under the logo.
  Anything new done at power-on that the user would see or wait for goes
  under the logo, not under the menu (`tests/test_v1239.py`).
- The interface (M124, the user's decision, `docs/INTERFACE.md`): once the
  menu is up the text console is never shown raw. `ui_draw`
  (`kernel/main.c`) draws every image: the animated background
  (`kernel/paint.c`), then the face (`kernel/shell.c`: the sections' cards,
  or any other page's text in a panel). `kernel/shell.c` only draws: what
  the buttons do stays in `kernel/menu.c`, and the text screen underneath
  stays up to date, for the PC (`TEXTE`) and the tests. Pages are still
  written as console text; do not draw a kernel page with xo_gfx_* or
  xo_paint_* directly. Since V1.0.0 (M125) a page may also describe itself
  for the drawing (`include/view.h`: `xo_view_begin` and the rest, after
  its console text, in written French); the description holds only while
  the console shows that page (`xo_console_generation`). A page without
  one is read from the console by `kernel/shell.c`, its words written back
  through `kernel/french.c`'s table (kept sorted, each form its word with
  accents: `tests/test_interface.py` checks both); never change a console
  text to please the drawing. Each image (M125): thread 0 keeps the lights
  and the face as drawing orders (`xo_paint_list`), then six bands
  (`ui_band_job`, thread 0 and the helper threads) each draw their rows of
  the background and replay the orders on those rows only: a job calls
  `xo_backdrop_rows` and `xo_paint_replay` for its own band and touches
  nothing else; the list, the letters and the pictograms are only read; one
  late (200 ms) leaves helpers off until the next power-on. What is typed
  leaves the orders once the image is drawn (`xo_paint_list_wipe`). Images
  are timed on the screen's blanks (`present_blank`, `face.period`); the
  rest (Réglages, Veille) only dims the screen and slows the drawing, and a
  press that ends it does nothing else (`xo_menu_hold`). The load shown is
  a measure of time only (`xo_smp_worked`, thread 0's rest and waits). `kernel/ui_assets.c` (letters and pictograms) is made by
  `scripts/make_ui_assets.py` only, never edited by hand (since V1.23.5 each
  drawing of a sign is kept once, `slot_*` says where each sign's is; and
  every canvas shares one table of the tiles, `place` of `struct
  xo_canvas`, made once by thread 0 and only read after; since V1.23.6
  letters and pictograms are kept cut down to their ink: `box` says where
  it lies in the sign's box or the pictogram's square, `offset` where its
  rows start; `tests/test_v1236.py` puts each back and compares)
  (`tests/test_interface.py` compares). The letters come from Aileron
  (public domain, `THIRD_PARTY.md`); never a font whose licence is not
  free. Until V1.34.0 the trials of the past milestones lived in the
  Workshop (Réglages › Atelier); since V1.35.0 (M167, the user's "Tout
  l'Atelier") they are gone (see "The Workshop removed" below). Since V1.18.0 (the user's "il
  faut refaire tout le menu du bouton guide") the guide button's panel is
  the interface's too (`xo_shell_panel` in `kernel/shell.c`, called by
  `panel` in `kernel/main.c` over the image put back as it was before each
  drawing); the launcher of M34 and its skin (`kernel/launcher.c`,
  `kernel/skin.c`) are gone. A program owns the image only
  between `gfx_start` and `gfx_end` (`ui.app`).
- Public builds are numbered from V1.0.0 (M125, the user's decision;
  his "V1.2.5" was an example): a milestone that adds something is the next
  V1.x.0, a correction the next V1.x.y. `include/version.h` (`XO_VERSION`)
  is the only place in the code; the journal's first line, the screen and
  the archives' names follow it; the documents keep the milestones' M names
  and say both.
- A press sent by the PC is `loop.remote_until`, written by
  `XO_COMMAND_PAD` alone; since V1.23.6 a key of the keyboard or of the
  remote control goes by `loop.near_until` (`press_for`): never mix the
  two, every guard against the PC reads `remote_until`
  (`tests/test_v1236.py`).
- The video by the chip (V1.24.0, the user's "Oui commence"; step 1 is
  the Workshop's trial `film_trial`, `kernel/film.c` pure): a film's
  picture goes to the chip only by what the interface already sends at
  every image (`xo_xe_scene_picture`, `xo_xe_scene_draw`,
  `xo_xe_scene_show_into`), is checked in the hidden image before
  anything is shown, and the processor's cache is emptied before the chip
  reads it (`tests/test_v1240.py`; succeeded on the console). Step 2
  (V1.25.0): `film_show`, services of version 15: the chip reads only
  the asking program's own memory (`xo_user_check`: the whole picture in
  one piece of it, on a page of the chip), only where the interface's
  check passed at this power-on (`chip_ui.checked`), never smoothed at
  its own size; let go behind the menu, at 3D, at `gfx_end`
  (`film_let_go`); answered before it is shown, once. Cinéma keeps the
  processor's way for everything else (`tests/test_v1250.py`). Since
  V1.26.1 (XNES on the console, the user's "corrige les 2 points") the
  bit `XO_FILM_SHARP` of the shown width asks for an enlargement without
  smoothing; it is taken off before any check, and nothing else changes
  (still version 15). A new
  service means every program is rebuilt: copy them with the kernel.
- The section Jeux (V1.26.0, the user's decision of 8 December 2026,
  `docs/JEUX.md`): the consoles of `Games\Emulator\<maker>\<console>`,
  their games, the cards of `gamelist.xml` and a game out of its `.zip`
  are read by `kernel/games.c` only (pure, every file untrusted: every
  span, length and offset bounded before use; `tests/test_v1260.py` reads
  damaged cards and archives: add one for any new field or format). A
  game goes to its console's emulator as the document (`document.game`,
  `document.memory`), read by that program only, given back at its end
  or when another document is given (`document_forget`); an emulator is
  never a player (`media_program`). Nothing is written to the key; the
  journal never names a game. Real logos of consoles are trademarks:
  never draw or copy one.
  Since V1.27.0 (the user's "pas de photo du jeux") the chosen game's
  picture: the path its card names, from the console's folder only
  (`xo_cards_image`: never "..", four pieces at most), read a piece a
  turn once the cursor rests, decoded and scaled by a helper
  (`game_picture_job`) that touches only `gpic`'s own memory; one
  decoding at a time (`game_picture_settle` before any other); the
  memory never given back while the helper works (`game_picture_let_go`)
  and given back before a game starts; nothing written to the key, no
  name in the journal (`tests/test_v1270.py`). Since V1.27.1 six pictures
  are kept (`gpic.slot`) and those around the chosen row are made ready
  while it rests; the slot shown is never given to a job
  (`game_picture_room_for`); `GalleryTests` runs this code against a model
  and takes each rule out (`GALLERY_FAULTS`).
  Since V1.32.0 (M164, the user's "d'abord la plateforme puis le modèle de
  console, pareil pour homebrew", "enregistrer l'état du jeu quand on le
  quitte", "mettre des jeux en favoris"): the section shows a card for each
  platform (a maker's folder), whose page lists its consoles, and one for
  `Games\HomeBrew` (its platforms, then their consoles); the emulator is
  looked for in `APP\Emulator\<console>` too, and XSNES.XOA plays the Super
  Nintendo. The kernel writes on the key, through `xo_disk_key_replace`
  only (the key's writer, rule (2) of Storage: a new file ".new", the old
  deleted, the new renamed; nothing protected, checked before anything is
  written), exactly two kinds of files: `Games\FAVORIS.TXT` (Y on a game;
  `xo_favorites_read`/`_write` in `kernel/games.c`, every line checked) and
  a game's `Saves\<name>.sta` / `.srm` beside its console (services of
  version 16, `game_store`/`game_fetch`: only for the emulator holding the
  game the section started, `game_files_here`; names made by the kernel,
  `xo_games_save_name`, never by the program; 1 MiB at most; a state given
  back only when the user chose to take the game up, `document.resume`;
  never during tasks). Stopped from the guide's panel, a game that needs 16
  or more is given `XO_ORDER_QUIT` and 15 s to keep its state and end, then
  it is stopped as before. The journal names no game, no file, no folder
  (`tests/test_v1320.py`).
  Since V1.33.0 (M165, the user's "je préfère des tuiles", "[son jeu] doit
  se trouver dedans", "logo.png doit s'afficher sur la tuile"): a
  platform's page is drawn in tiles (`tiles_face` in `kernel/shell.c`, the
  menu's `xo_menu_page_*`); the XenonOS games of `Games` and of
  `Games\HomeBrew` are inside HomeBrew's card. A `logo.png` of a platform's,
  a console's or HomeBrew's folder is the user's own file: read once a key,
  never written, never drawn or copied by us (`logo_for` in
  `kernel/main.c`, 1 MiB and 1 024 x 1 024 points at most, after
  `game_picture_settle`). `xo_png_transparency` (`kernel/png.c`) is set
  only around that decoding and back to 0 at once: with it a point's top
  byte holds its transparency (255 invisible), which `xo_paint_picture` and
  `xo_games_scale_clear` honour; every other picture keeps that byte 0. A
  favourite's card and picture are read from its own console's
  `gamelist.xml` and folder (`favorite_cards`); the journal still names
  nothing (`tests/test_v1330.py`).
  Since V1.34.0 (M166, the user's "RB/LB pour changer de page", "une touche
  pour ouvrir le clavier et lancer une recherche, on réutilisera ça pour les
  connexions"): LB and RB go from page to page in a list of games; X asks a
  text with the keyboard on the screen through the menu's one general
  question (`XO_MENU_ASK_TEXT`, `XO_TEXT_*`, `ask_text` in `kernel/menu.c`):
  a later use (a server's name, an address) adds its `XO_TEXT_*` there and
  never a keyboard screen of its own; whether the keyboard is shown is said
  in one place (`xo_menu_typing`, read by the drawing and the USB keyboard).
  What is typed is wiped once taken; a search is kept by the menu only,
  never logged, never written; the rows found live in a room borrowed with
  the list (`search_room` in `kernel/main.c`), not in the kernel's window.
  The top bar shows the pads (`xo_usb_pads`), a mouse (`xo_usb_mouse_there`)
  and a keyboard, read only, outside the small loader
  (`tests/test_v1340.py`). The kernel's window was nearly full then (reserve
  1 202 KiB against the tests' 1 200); V1.35.0 made room (1 374 KiB).
- Listing a folder of the key (`xo_fat_list`, `kernel/fat.c`): since
  V1.27.1 it goes on from where the last listing of the same folder
  stopped (the entry not given, its long name as read), when it starts
  there or further; forgotten at the mount and by `xo_fat_forget` (any
  new writer of a folder must call it). Under `#ifndef XO_IN_LOADER`: the
  small loader stays `8dbc7e5a`.
- Stopping a program from the guide's panel asks first since V1.27.0
  (`quit_confirmed`, "Non" chosen first; the user's "souhaitez-vous
  vraiment quitter"); one that ended as it should, or was stopped by the
  user, goes straight back where it was started (`program_ended`: no page
  but for a fault or a program lost). A letter past ASCII in a text of
  `kernel/main.c` is written `\xNN`, never as UTF-8 (`tests/test_v1270.py`).
- The menu since V1.28.0 (the user's "Réglages en sous-menus", "Réseau
  dans Réglages"): seven sections; Réglages' cards open sub-menus
  (`groups` in `kernel/menu.c`, `XO_MENU_GROUP`), a page opened from one
  goes back to it (`home()`). The same pages and settings: a setting's
  rows of AGENTS.md are now inside its sub-menu (Réglages › Affichage ›
  Résolution, Réglages › Personnalisation › Fond animé...). Remote trials
  go there through the sub-menu (`menu_goto` in `tests/native_video.py`).
  Multimédia looks on the hard disk and on the key, read only
  (`xo_files_media_places`, `xo_files_open_media`). Since V1.30.0
  REGLAGES.SAV version 7 (17 bytes) adds the time zone, the keyboard's
  layout, the mouse's speed and its main button (bytes 13 to 16); left and
  right change a setting in a sub-menu; remote trials never press A on
  those rows (`NEVER_A_ON` in `scripts/essai.py`).
- A program's thread is held from its start until its end is read
  (`xo_smp_hold` in `run_program` and `program_ended`): never let a
  thread whose result is still to be read take another job; whoever
  picks a thread by itself asks `xo_smp_busy` first
  (`tests/test_v1238.py`, `tests/test_kept.py`).
- A helper of the interface left after 200 ms is noted (`face.late`);
  no image is drawn while it is at work (`bands_late`, asked in
  `ui_draw` before the orders, the background or a band's place are
  written again), 5 s at most (`tests/test_v1237.py`).
- What is typed on a USB keyboard is never logged; the last report is
  wiped after reading.
- Programs draw in a hidden image (`XO_BACK_BASE` in `kernel/main.c`),
  copied to the screen by `gfx_present`. Do not write GPU registers to
  flip images without a way to wait for the vertical blank.

## Validation rules

- Build: `python scripts/build.py`, then
  `python -m unittest discover -s tests -v` (Windows x64; the tests compile
  the same C for the PC and run it against simulated hardware). Since
  V1.9.0 `python scripts/tests_paralleles.py` runs the same suite on
  several processes, each in its own copy of the project outside it (the
  tests write into build/host-tests): same verdict, about a third of the
  time. Since V1.21.1 (the user's "on doit absolument trouver une solution
  pour accélérer") every compile of `scripts/build.py` and of the tests
  goes through `scripts/cache_compilation.py` (outside the project,
  `XENONOS_CACHE=0` to go without): an object is given back only for the
  same command, compiler, source and headers, byte for byte the
  compiler's own; a failed compile is never kept. Keep the builds the
  same bytes with and without it. The parallel runner shares out parts of
  long modules by the last run's times (the first part takes every test
  the others do not name); a long loop over FAULTS is cut with
  `tests/parties.py`, every rule still taken out once.
- Report PC validation and console validation separately
  (`docs/VALIDATION.md`). A PC test never proves PowerPC execution. The
  images in `docs/images/` are PC simulations, not console screenshots.
- A simulated device only proves that the code does what was intended, not
  that the real device behaves as simulated. Say which behaviours of a
  simulator were observed on hardware and which were assumed.
- `xenon-crashtest.elf` is a deliberate-fault build: never present it as
  the normal kernel.
- Documentation in French; code comments and identifiers in English.
