# XenonOS

**An independent bare-metal operating system kernel for the Xbox 360,
written from scratch in C and PowerPC assembly: six CPU threads, memory
protection, the graphics chip's 3D, the disc drive, the internal hard disk
(read, and written inside one folder), USB, sound, Ethernet and a working
driver for the console's internal Wi-Fi module.**

No Linux, no Microsoft code, no SDK, no libxenon linked in. XenonOS is loaded
by [XeLL](https://github.com/Free60Project/xell-reloaded) as `xenon.elf` and
then runs alone on the machine.

*Version française : [README.fr.md](README.fr.md). The detailed documentation
in [`docs/`](docs) is in French.*

> **Status: hobby project / technical challenge, milestone M97
> (4 December 2026).** It has run on two consoles (Xbox 360 S boards
> "Trinity" and "Corona"). It is not a replacement for Linux or for the
> original system, and it cannot run Xbox 360 games.

![Graphical launcher (PC simulation)](docs/images/lanceur.png)

*All images on this page are produced by the real kernel code compiled for a
PC and drawn into a simulated framebuffer. They are **not** photographs of a
console.*

## At a glance

| | |
| --- | --- |
| Milestones | 97 (M1 to M97), each one announced, tested on a PC, then tried on the console |
| PC tests | 1 101, against simulated hardware, plus hundreds of deliberate faults that each must be noticed |
| Consoles | Xbox 360 S "Trinity" and "Corona", dashboard 17559, started through XeLL |
| Kernel size | about 730 KB, in a 3 MB window; about 1.8 MB of it stays a watched reserve |
| Sample programs | `BONJOUR`, `COMETE` (a game), `GARDE`, `TACHES`, `CUBE3D`, `CHRONO` |

## What it does

Everything below was **seen working on a console**, unless marked *PC only*.
Milestone by milestone, with what was actually observed: [docs/JALONS.md](docs/JALONS.md)
and [docs/VALIDATION.md](docs/VALIDATION.md).

### Processor, memory and protection

| Area | What works |
| --- | --- |
| Boot | Loaded by XeLL, takes over the Xenon CPU, fatal exception screen with registers ([BOOT.md](docs/BOOT.md), [EXCEPTIONS.md](docs/EXCEPTIONS.md)) |
| Six threads | All six hardware threads enter the kernel; a job dispatcher hands work to threads 1 to 5; floating point and vector units on all six; idle threads rest (lower temperatures measured); on request, thread 0 sleeps between turns of its loop ([COEURS.md](docs/COEURS.md)) |
| Timer | The processor's timer interrupt on thread 0, 100 a second from power-on (1 000 while thread 0 sleeps) |
| Memory | A map of every zone, an allocator, a memory test of 416 MB on the free threads, 64-bit copies checked at every boot ([MEMOIRE.md](docs/MEMOIRE.md)) |
| Address translation | Turned on at every boot with libxenon's own lines, after a trial; devices reached through the table ([PROTECTION.md](docs/PROTECTION.md)) |
| Protected programs | Programs without rights run in problem state on another core, see only their own memory and ask the kernel for every service by system call; a fault ends that program only and the kernel says why |
| Two programs at once | The guide button keeps a program open behind and starts a second one; only the one in front has the screen, the pad and the sound; the one behind keeps its time, files, save and memory |
| Tasks | A program without rights may run up to three tasks on other threads (`TACHES.XOA`) |
| Interrupts | Thread 0 signalling itself, the bridge's sixteen lines read, the clock served by interrupt in a trial, the system controller served by interrupt from power-on, the hard disk served by interrupt with a guard that lets it go if it misbehaves ([EXCEPTIONS.md](docs/EXCEPTIONS.md)) |

### Screen and graphics chip

| Area | What works |
| --- | --- |
| Display | Text console and pixel graphics in the framebuffer left by XeLL, drawn in a hidden image then shown; every page in the launcher's style ([VIDEO.md](docs/VIDEO.md), [LANCEUR.md](docs/LANCEUR.md)) |
| Launcher | A graphical grid of entries with icons, version, Wi-Fi and CPU temperature, and a guide-button panel |
| Graphics chip | Displayed image and vertical blank read (59.9 images a second measured); the chip shows the kernel's hidden image on request ([PUCE-GRAPHIQUE.md](docs/PUCE-GRAPHIQUE.md)) |
| 3D | libxenon's own 3D code carried over verbatim: command processor, embedded memory, a triangle, then the turning cube of its example; programs draw their own triangles through five 3D services (`CUBE3D.XOA`) ([3D.md](docs/3D.md)) |

### Storage and files

| Area | What works |
| --- | --- |
| USB key | USB mass storage, FAT32, sixteen sectors a request; high speed (EHCI) on request, with automatic fallback ([USB.md](docs/USB.md)) |
| File browser | Folders, sizes, a text reader page by page, BMP/PNG/JPEG pictures, WAV sounds, programs ([FICHIERS.md](docs/FICHIERS.md), [IMAGES.md](docs/IMAGES.md)) |
| Saves | Rewrites in place one pre-existing 512-byte `.SAV` file, nothing else on the key ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |
| Disc drive | Read only: data discs (ISO 9660, Joliet names; tried with CDs, data DVDs on the PC only) in the browser; audio CDs played with pause, ten-second jumps, volume and a progress bar. No game discs ([DISQUE.md](docs/DISQUE.md)) |
| Internal hard disk, reading | The FATX data partition found and browsed, files opened like those of the key ([DISQUE-DUR.md](docs/DISQUE-DUR.md)) |
| **Internal hard disk, writing** | **Only inside one folder, `XENONOS`**: the folder itself, `BONJOUR.TXT`, the folders `IMAGES`, `MUSIQUE`, `VIDEOS`, `TEXTES`; copying a file of the key into the folder of its kind (113 extensions known) or into another folder chosen with X, by pieces, B to stop and get everything back, up to 32 sectors a command (467 KB/s measured); moving a file and deleting a file or an empty folder with START. Each write is confirmed on screen first |

### Sound, controllers and system

| Area | What works |
| --- | --- |
| Sound | Notes, WAV files and audio CDs (44.1 kHz converted to 48 kHz) through the console's audio controller ([SON.md](docs/SON.md)) |
| Pads | Xbox 360 wireless controller through the internal receiver, announced again at power-on |
| USB keyboard | Seven layouts, accents in two keys, key repeat (the French layout tried with a real keyboard) |
| System controller | Read only: temperatures, clock, video cable, the power button, the remote control (it drives the menu like the pad) and the tray ([ALIMENTATION.md](docs/ALIMENTATION.md)) |
| Hardware inventory | Processor, board, graphics chip, cable, disks and internal devices identified ([MATERIEL.md](docs/MATERIEL.md)) |
| Programs | Loads and runs `.XOA` programs from the key, with or without rights, through a fixed interface (`include/xo_app.h`) ([PROGRAMMES.md](docs/PROGRAMMES.md)) |

### Network

| Area | What works |
| --- | --- |
| Ethernet | Kernel log to a PC and remote commands over UDP ([RESEAU.md](docs/RESEAU.md)) |
| **Wi-Fi** | **Internal Marvell 88W8786U module: firmware start, passive scan, WPA2-PSK (CCMP) handshake, DHCP, ARP/ping, log and commands over Wi-Fi, remembered networks with reconnection at power-on, several access points tried in turn** ([WIFI.md](docs/WIFI.md)) |
| Remote trials | A PC script plays written trials one button at a time, reading the screen before every press, under rules it enforces itself ([ESSAIS-A-DISTANCE.md](docs/ESSAIS-A-DISTANCE.md)) |

| Wi-Fi networks heard | On-screen keyboard | Connection |
| --- | --- | --- |
| ![Network list](docs/images/reseaux-wifi.png) | ![Keyboard](docs/images/clavier.png) | ![Connection result](docs/images/connexion-wifi.png) |

| Files of the key | Audio CD | Guide-button panel |
| --- | --- | --- |
| ![Files](docs/images/page.png) | ![Audio CD](docs/images/lecteur-cd.png) | ![Panel](docs/images/volet.png) |

## The Wi-Fi driver

As far as the author knows (this was not verified exhaustively), there was no
bare-metal driver for the Xbox 360 S internal Wi-Fi module (USB `045E:0765`).
XenonOS has one, written from:

- the published Linux patch
  [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi),
  which showed that the module boots a firmware stored in its own flash;
- the message formats of the Linux `mwifiex` driver (no code copied).

What it does, each step observed on real hardware:

1. reads the module's USB descriptors (three bulk endpoint pairs);
2. asks the boot ROM for its state, then starts the firmware (`MRVL` message);
3. passive scan of channels 1–13 (the module only listens);
4. association, then the WPA2 four-way handshake done by the kernel
   (`kernel/wpa.c`, with its own SHA-1 / HMAC / PBKDF2 / AES / key wrap in
   `kernel/crypto.c`), keys handed to the firmware;
5. DHCP, ARP and ping; the link is served without blocking the kernel, and a
   module that stops taking packets is given up after five failed sends.

## Writing to the internal hard disk

Writing was added step by step, at the author's request, each step announced,
tested on a PC, then tried on the console (M87 to M97,
[DISQUE-DUR.md](docs/DISQUE-DUR.md)):

- the driver knows three commands only: identify, read and write; never one
  that formats, locks or configures the disk; writing has a gate, closed at
  power-on and opened only around a confirmed operation, and every sector
  must lie in the data partition;
- the writer (`kernel/fatx_write.c`) only works inside the folder `XENONOS`,
  never `XENONOS` itself for a deletion, never anywhere else (`Content`,
  profiles, saves and games are never touched); every sector it writes goes
  through a byte-by-byte fence and is read back;
- it writes in an order that survives a power cut: contents, then the
  table, then the entry; a deletion marks the entry first, then gives the
  clusters back; a move writes the new entry first, then marks the old one;
- the PC tests cut the power at every single write and take each rule out on
  purpose: each must be noticed.

## Requirements

- An Xbox 360 on which **you can already start XeLL** (for example through a
  software exploit chain such as BadUpdate → FreeMyXe → XeLL on dashboard
  17559, or a hardware-modified console). XenonOS contains **no exploit** and
  no system update; getting XeLL to run is outside this project.
- Tried on Xbox 360 S "Trinity" and "Corona" boards. Other models are
  untested; the Wi-Fi driver targets the Slim's internal module.
- A FAT32 USB key and a wireless Xbox 360 controller.
- To build: Windows x64 and Python 3.11+ (the build downloads its own
  compiler; nothing is installed system-wide).

## Build

```powershell
python scripts/bootstrap.py   # once: downloads Zig 0.14.1 (its bundled Clang/LLD is the compiler), checks its SHA-256
python scripts/build.py       # builds build/xenon.elf, the sample programs and assets
python -m unittest discover -s tests -v
```

The build produces:

- `build/xenon.elf`: the kernel;
- `build/*.XOA`: the six sample programs;
- sample pictures and sounds, and blank save files (512 zero bytes);
- `build/xenon-crashtest.elf`: a build that faults on purpose, to test the
  exception screen. Not the normal kernel.

## Install and run

1. Check that XeLL alone starts and shows its screen on your console.
2. Copy to the **root of the FAT32 key**: `xenon.elf`, and optionally the
   `.XOA` programs, the sample files and the blank `.SAV` files. Keep a copy
   of any `xenon.elf` already there.
3. Make sure no flash image (`updflash.bin`, `updxell.bin`) and no
   `$SystemUpdate` folder is on any storage XeLL can see.
4. Unplug the network cable **and** turn Wi-Fi off before starting the
   exploit chain, as its authors advise; plug the cable once XenonOS is on
   screen (XenonOS never talks to Xbox Live).
5. Plug the key in and start your chain up to XeLL. XeLL finds `xenon.elf`
   and starts it.
6. Switch the controller on (guide button). Use the d-pad, **A** and **B**.
7. To leave: "ETEINDRE LA CONSOLE" in the menu, or the power button. After
   writing to the hard disk, wait 30 seconds before switching off.

Step-by-step trial notes for every milestone: [docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

### Connecting to Wi-Fi

1. Menu **RESEAUX WIFI**, **A**, **A**: the kernel starts the module's
   firmware and listens for networks.
2. Put the cursor on your network, **A**: an on-screen keyboard opens.
   **Y** switches between small letters, capitals and signs. **START**
   validates.
3. The result page shows the association, the handshake, the keys and the
   address obtained. **Y** remembers the network for the next power-on.

Only WPA2-Personal networks using AES (CCMP) with a visible name are
supported.

### Using the hard disk

In "FICHIERS DU DISQUE DUR": **Y** at the root creates `XENONOS`; inside it,
**X** creates the four folders. In "FICHIERS DE LA CLE USB", **Y** on a file
copies it (and **X** on the confirmation picks another folder). Inside
`XENONOS`, **START** on a file or an empty folder deletes or moves it. Every
write asks for a confirmation (**A**), **B** cancels.

### Watching and driving the kernel from a PC

The kernel sends its log as UDP datagrams (port 3600) and accepts a few
commands (port 3601): read the text screen, press pad buttons, ask for its
state. Over an Ethernet cable it uses the fixed address `169.254.36.60`; over
Wi-Fi, the address given by your router.

```powershell
python scripts/netlog.py              # listen
python scripts/netlog.py INFO         # version, state, counters
python scripts/netlog.py TEXTE        # the text currently on the screen
python scripts/netlog.py "MANETTE 1000"   # press A
python scripts/essai.py scripts/essais/sante.json --noyau M97   # play a written trial
```

See [docs/RESEAU.md](docs/RESEAU.md) and [docs/ESSAIS-A-DISTANCE.md](docs/ESSAIS-A-DISTANCE.md).

## Safety and privacy by design

- **No NAND, eFuse or firmware write.** The kernel has no code for it.
- **The internal hard disk is written only inside `XENONOS`**, after a
  confirmation on screen, through a gate and a fence (above). Nothing else on
  the disk can change.
- **The disc drive is read only**: five packet commands, never one that
  writes, changes a setting or carries a drive key.
- **One kind of write on the USB key**: the contents of an existing 512-byte
  `.SAV` file. No file is ever created, deleted or resized there; a `.SAV`
  file is never copied to the hard disk.
- **The system controller is only asked read-only questions** (and to power
  off): no fan, voltage, light or clock setting is ever sent.
- **Processor and device registers**: only what libxenon or XeLL themselves
  read or write, with the same values; the few exceptions are listed in
  [AGENTS.md](AGENTS.md).
- **The scan is passive.** The module transmits only to join a network you
  selected, or one you chose to remember.
- **The passphrase is typed on the console and never stored.** Screens
  showing it, or the names of neighbouring networks, are never sent over the
  network.
- **Remembered networks** are kept in `WIFI.SAV` on the key as name + derived
  master key, **unencrypted**: anyone who reads the key can join those
  networks. Use "OUBLIER LES RESEAUX WIFI" before lending the key.
- **No traffic leaves the local network**: no DNS, no TCP. The log never
  names your files.
- The remote commands have no password: any machine on the same network can
  send them. They can do what the controller can do, including powering off.
- The crypto code is **not** hardened against timing attacks. It is meant to
  join your own home network, not to be reused as a library.

## How it is tested

The same C files are compiled for Windows x64 and run against simulators
written in Python: OHCI/EHCI controllers, a FAT32 key, the audio and Ethernet
controllers, the Wi-Fi module, a WPA2 access point implemented independently
of the kernel (`tests/wpa_ap.py`), a disc drive with its ISO 9660 images
(`tests/dvd_sim.py`), a hard disk with its FATX partition
(`tests/hdd_sim.py`), real threads for the multi-thread code, and libxenon's
original 3D code run on the PC for a word-for-word comparison. **1 101
tests.** Many rules are then taken out one at a time (`--faults`, `FAULTS`
lists): each must be noticed, and the writing code is also run with the
power cut at every write.

This proves the logic, not the hardware: PC tests cannot prove PowerPC
execution, and a simulated device only behaves as it was assumed to.
[docs/VALIDATION.md](docs/VALIDATION.md) therefore keeps two separate records
for every milestone: what the PC tests cover, and what was observed on the
console.

## Source layout

| Path | Contents |
| --- | --- |
| `arch/powerpc/` | Entry code, exception vectors, MMIO accessors, address translation, 64-bit helpers, linker script |
| `kernel/` | The kernel: console, launcher, USB, FAT/ISO/FATX, hard disk and its writer, disc drive, programs and protection, memory, interrupts, sound, graphics chip and 3D, network, Wi-Fi, crypto |
| `include/` | Headers; `xo_app.h` is the interface offered to programs |
| `apps/` | Sample programs (`bonjour`, `comete`, `garde`, `taches`, `cube3d`, `chrono`) |
| `scripts/` | Build, asset generation, PC-side log and trial tools, the scripts that carry libxenon's code over |
| `tests/` | Tests and hardware simulators |
| `docs/` | Documentation (French) |

## Known limits

- No game discs, no UDF-only DVDs; no MP3/M4A decoding (such files are
  copied and listed, not played).
- The hard disk is written only inside `XENONOS`; folders there are not
  moved, a folder must be empty to be deleted.
- No TCP/IP beyond ARP, ICMP echo, UDP and DHCP: no Internet access.
- Fan speed and voltages are neither read nor driven: the console's own
  controller keeps managing the fans.
- Two programs at most at once; a program with all rights runs alone.
- Wi-Fi: group-key renewal and DHCP lease renewal are not handled, so a link
  may degrade after some hours.
- USB keyboard: only the French layout tried with a real keyboard. One
  controller at a time.

## Credits and sources

- [libxenon](https://github.com/Free60Project/libxenon) and
  [XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60):
  hardware addresses and register sequences were checked against, or taken
  from, libxenon; its 3D code and its address-translation lines are carried
  over verbatim by scripts, under its BSD licence. See
  [THIRD_PARTY.md](THIRD_PARTY.md).
- [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi):
  the start sequence of the Wi-Fi module.
- The Linux `mwifiex` driver: message formats of the firmware.
- Public specifications: OpenHCI 1.0a, EHCI 1.0, USB mass storage bulk-only,
  FAT, ISO 9660, ATA, IEEE 802.11, FIPS 180/197, RFC 2104, 2131, 3394, 8018.

This project was developed with the help of an AI coding assistant, under the
direction of its author, who decided every step and ran every trial on the
console.

## License

GPL-2.0 — see [LICENSE](LICENSE). Third-party notices: [THIRD_PARTY.md](THIRD_PARTY.md).

Xbox and Xbox 360 are trademarks of Microsoft. This project is not affiliated
with or endorsed by Microsoft.
