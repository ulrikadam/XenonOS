# XenonOS

**An independent bare-metal operating system for the Xbox 360, written from
scratch in C and PowerPC assembly.** Its own interface in 720p or 1080p, a
sound player (MP3, AAC, FLAC, Ogg Vorbis, WAV) that keeps playing behind the
menu, the internal hard disk, the disc drive, USB keys, pads, keyboards and
mice, Ethernet and a working driver for the console's internal Wi-Fi
module, six CPU threads, memory protection for programs, and the graphics
chip's 3D.

No Linux, no Microsoft code or SDK, no libxenon linked in. XenonOS is
started by [XeLL](https://github.com/Free60Project/xell-reloaded), or, on a
FreeMyXe console, by its own small loader in place of XeLL's blue screen,
and then runs alone on the machine.

*Version française : [README.fr.md](README.fr.md). The detailed
documentation in [`docs/`](docs) is in French; the interface itself is in
French.*

> **Status: hobby project / technical challenge. Version V1.18.0
> (milestone M150, 6 December 2026).** It runs on two consoles (Xbox 360 S
> boards "Trinity" and "Corona"). It is not a replacement for Linux or for
> the original system, and it cannot run Xbox 360 games.
>
> **Ready-made files:** [Releases](https://github.com/ulrikadam/XenonOS/releases):
> copy them to a USB key, nothing to compile. See [INSTALL.md](INSTALL.md).

![The main menu of V1.18.0 (PC simulation)](docs/images/interface-accueil.png)

*Every image on this page is produced by the kernel's real code compiled
for a PC and drawn into a simulated framebuffer. They are **not**
photographs of a console; names, sizes and temperatures in them are made
up.*

## Contents

- [Screenshots](#screenshots)
- [At a glance](#at-a-glance)
- [What it does](#what-it-does)
- [The sound player](#the-sound-player)
- [The Wi-Fi driver](#the-wi-fi-driver)
- [Writing to the internal hard disk](#writing-to-the-internal-hard-disk)
- [Install and run](#install-and-run)
- [Using it](#using-it)
- [Watching and driving it from a PC](#watching-and-driving-it-from-a-pc)
- [Write your own programs](#write-your-own-programs)
- [Build from source](#build-from-source)
- [Safety and privacy by design](#safety-and-privacy-by-design)
- [How it is tested](#how-it-is-tested)
- [Source layout](#source-layout)
- [Known limits](#known-limits)
- [What comes next](#what-comes-next)
- [Credits and sources](#credits-and-sources)
- [License](#license)

## Screenshots

| Multimédia | Files of the hard disk | The sound player |
| --- | --- | --- |
| ![Multimédia](docs/images/interface-multimedia.png) | ![Hard disk](docs/images/interface-fichiers-disque.png) | ![Sound player](docs/images/lecteur.png) |

| The guide button over the player | A program waiting behind the menu | Wi-Fi networks heard |
| --- | --- | --- |
| ![Guide panel](docs/images/panneau-guide.png) | ![Waiting program](docs/images/panneau-attente.png) | ![Wi-Fi](docs/images/interface-wifi.png) |

| Settings | System | Hardware and temperatures |
| --- | --- | --- |
| ![Settings](docs/images/interface-reglages.png) | ![System](docs/images/interface-systeme.png) | ![Hardware](docs/images/interface-materiel.png) |

| On-screen keyboard | Reading a text | Starting a program |
| --- | --- | --- |
| ![Keyboard](docs/images/interface-clavier.png) | ![Text](docs/images/interface-texte.png) | ![Start a program](docs/images/interface-lancer.png) |

| Switching off | The green colour | At rest |
| --- | --- | --- |
| ![Switch off](docs/images/interface-eteindre.png) | ![Green](docs/images/interface-vert.png) | ![Rest](docs/images/interface-veille.png) |

| About | The Workshop (past trials) | `COMETE.XOA`, a sample game |
| --- | --- | --- |
| ![About](docs/images/interface-a-propos.png) | ![Workshop](docs/images/interface-atelier.png) | ![Comete](docs/images/jeu-comete.png) |

## At a glance

| | |
| --- | --- |
| Version | V1.18.0, 150 milestones (M1 to M150), each one announced, tested on a PC, then tried on the console |
| PC tests | 1 633, against simulated hardware, plus hundreds of rules taken out on purpose that must each be noticed |
| Consoles | Xbox 360 S "Trinity" and "Corona", dashboard 17559 |
| Kernel | a file of about 1.6 MB; in its 3 MB window, 878 KB stay a watched reserve |
| Sample programs | `LECTEUR` (the sound player), `COMETE` (a game), `CUBE3D` (3D), `BONJOUR`, `GARDE`, `TACHES`, `CHRONO` |
| Language | The interface and the documentation are in French; the code and its comments in English |

## What it does

Everything below was **seen working on a console**, unless marked
*PC only*. Milestone by milestone, with what was actually observed:
[docs/JALONS.md](docs/JALONS.md) and [docs/VALIDATION.md](docs/VALIDATION.md).

### Starting up

| Area | What works |
| --- | --- |
| Boot | Started by XeLL as `xenon.elf`, takes over the Xenon CPU; a fatal exception screen with the registers ([BOOT.md](docs/BOOT.md), [EXCEPTIONS.md](docs/EXCEPTIONS.md)) |
| Its own loader | A small loader (`xenon-loader.elf`) reads `NOYAU.ELF` from the key, checks it before writing the first byte and starts it as XeLL would. Put in a copy of FreeMyXe's XeLL image in place of the blue screen, **XenonOS starts without XeLL's blue screen** (which shows the console's keys), and faster ([DEMARRAGE-SANS-XELL.md](docs/DEMARRAGE-SANS-XELL.md)) |
| Everything prepared by itself | The screen (libxenon's `xenos_init`, its text unchanged), the HDMI sound, the hard disk and disc drive controllers, the system controller's settings, in XeLL's order, at every start |
| Logo | The XenonOS logo and a progress bar from the loader to the menu ([LOGO.md](docs/LOGO.md)) |
| 1080p | Réglages › Résolution: 1080p (the dashboard's own timings read from this console, the image enlarged by the chip) or 720p, kept for the next start; way back: LB + RB + B held 3 s |

### Interface

| Area | What works |
| --- | --- |
| Menu | Seven sections (Accueil, Programmes, Multimédia, Fichiers, Réseau, Réglages, Système) with LB / RB, cards with drawn pictograms, an animated background (waves, lights, aurora), smooth letters (Aileron), a status bar with the time, Wi-Fi, temperature, processor load and memory ([INTERFACE.md](docs/INTERFACE.md)) |
| Pages | Every page in its own window and in written French: lists, texts, questions, the buttons drawn in their colours; one B brings you back to the section |
| Drawing | Drawn by six threads in bands, then laid by the graphics chip itself, timed on the screen's blanks (a few percent of the processor at rest) |
| Settings | Animated background, animations, colour (violet, blue, green, orange, pink), rest (the screen dims, the clock alone), resolution, pads, keyboard; kept on the key in `REGLAGES.SAV` |
| Guide button | Over a program, or from the menu when one waits behind: a panel in the interface's style (what is open, one row a choice with its pictogram) ([LANCEUR.md](docs/LANCEUR.md)) *V1.18.0: PC only so far* |
| Mouse | A pointer, a left click goes where it points, right click is B ([INTERFACE.md](docs/INTERFACE.md)) |
| Workshop | Réglages › Atelier keeps every past trial (screen, chip, memory, interrupts, sound, 3D...) |

### Processor, memory and protection

| Area | What works |
| --- | --- |
| Six threads | All six hardware threads in the kernel; a job dispatcher hands work to threads 1 to 5; floating point and vector units on all six; the vector unit used for copies and fills where it is faster; idle threads rest ([COEURS.md](docs/COEURS.md)) |
| Interrupts | The processor's timer from power-on; the disc drive, the four USB controllers, the wired network, the system controller and the hard disk served by interrupt, each with a guard that lets it go if it misbehaves (the screen's blank does not reach the processor: it stays read) ([EXCEPTIONS.md](docs/EXCEPTIONS.md)) |
| Memory | A map of every zone, checked at start; an allocator of 450 MB; a memory test; 64-bit and vector copies checked at every start ([MEMOIRE.md](docs/MEMOIRE.md)) |
| Address translation | On at every start, with libxenon's own lines, after a trial ([PROTECTION.md](docs/PROTECTION.md)) |
| Protected programs | Programs without rights run in problem state on another core, see only their own memory and ask the kernel for every service by system call; every address they give is checked; a fault ends that program only |
| Two programs at once | The guide button keeps a program open behind the menu and starts a second one; the one behind keeps its time, files, save and memory (the sound player its music too) |
| Tasks | A program without rights may run up to three tasks on other threads (`TACHES.XOA`) |

### Graphics chip and 3D

| Area | What works |
| --- | --- |
| Display | The image drawn hidden, then shown on the screen's blank; the chip shows the kernel's image; 59.9 images a second measured ([PUCE-GRAPHIQUE.md](docs/PUCE-GRAPHIQUE.md), [VIDEO.md](docs/VIDEO.md)) |
| 3D | libxenon's own 3D code carried over verbatim by scripts: command processor, embedded memory, triangles, the turning cube of its example; programs draw their own triangles through five services (`CUBE3D.XOA`) ([3D.md](docs/3D.md)) |
| Screen information | The television's EDID read and checked (what it prefers: 1080p at 60 Hz on the console tried) |

### Storage and files

| Area | What works |
| --- | --- |
| USB keys | FAT32, sixteen sectors a request; **high speed (EHCI), 13 MB/s measured**, with automatic fallback; a hub ([USB.md](docs/USB.md)) |
| File browser | The key, the hard disk and discs: folders, sizes, a text reader page by page, pictures (BMP, PNG, JPEG), sounds, programs ([FICHIERS.md](docs/FICHIERS.md), [IMAGES.md](docs/IMAGES.md)) |
| Disc drive | Read only: data discs in ISO 9660 / Joliet, UDF (*PC only*) and a Mac's HFS / HFS Plus; audio CDs played (pause, jumps, volume) and **copied to the hard disk as WAV**. No game discs ([DISQUE.md](docs/DISQUE.md)) |
| Internal hard disk | The FATX partition browsed and read; **written only inside one folder, `XENONOS`** (below) ([DISQUE-DUR.md](docs/DISQUE-DUR.md)) |
| Saves | A program's save, the settings, the remembered networks: each rewritten in place in an existing 512-byte `.SAV` file, nothing else on the key ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |
| Backup of the console | Réglages › Avancé › Sauvegarde: the console's keys and its whole NAND **read** (never written) and copied into `CLES.SAV` and `NAND.SAV` on the key, after a warning ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |

### Sound

| Area | What works |
| --- | --- |
| Sound output | The console's audio controller, analogue and HDMI (prepared by XenonOS), 48 kHz ([SON.md](docs/SON.md)) |
| Sounds | Notes, WAV files, audio CDs (44.1 kHz converted to 48 kHz) |
| The sound player | `LECTEUR.XOA`: MP3, MP2, MP1, AAC / M4A, FLAC, Ogg Vorbis, AIFF, WAV, with album art, sound bars and the folder's songs one after the other; it keeps playing behind the menu (below) |

### Controllers and system

| Area | What works |
| --- | --- |
| Pads | Xbox 360 wireless controllers through the internal receiver, up to four (players 2 to 4 with their lights), wired controllers |
| Keyboard | USB keyboards in seven layouts, accents in two keys, key repeat |
| Mouse | A USB boot mouse, directly or behind a hub, also plugged in after power-on (since V1.17.0) |
| System controller | Read only: temperatures, clock, video cable, the power button, the remote control (it drives the menu like the pad) and the tray; the front lights on request (*PC only*) ([ALIMENTATION.md](docs/ALIMENTATION.md)) |
| Hardware | Processor, board, graphics chip, cable, disks and internal devices identified ([MATERIEL.md](docs/MATERIEL.md)) |
| Programs | `.XOA` programs from the key, through a fixed interface (`include/xo_app.h`, version 12): text, drawing, pads, sound, pictures, saves, memory, 3D, tasks, a document given by the file browser ([PROGRAMMES.md](docs/PROGRAMMES.md)) |

### Network

| Area | What works |
| --- | --- |
| Ethernet | An address from your router (DHCP), or a fixed link-local one; the kernel's log and commands over UDP ([RESEAU.md](docs/RESEAU.md)) |
| **Wi-Fi** | **The internal Marvell 88W8786U module: firmware start, passive scan, WPA2-PSK (CCMP), DHCP, remembered networks joined again at start**; the group key renewed and a lost link joined again by itself (*PC only*) ([WIFI.md](docs/WIFI.md)) |
| Internet | A switch, closed at every start and opened only from the pad: then one name looked up and one page read from one site (gnudb, for CD titles: not used yet). Nothing else leaves your home network |
| Remote commands | Closed at every start; opened from the pad only; then a PC can read the screen and press buttons ([ESSAIS-A-DISTANCE.md](docs/ESSAIS-A-DISTANCE.md)) |

## The sound player

![The sound player in 1080p (PC simulation)](docs/images/lecteur-1080.png)

`LECTEUR.XOA` ([LECTEUR.md](docs/LECTEUR.md)) opens when you choose a sound
in the file browser, on the key, the hard disk or a disc:

- **Formats**: MP3, MP2, MP1 (minimp3), AAC in `.M4A` and `.AAC` (faad2,
  minimp4), FLAC (dr_flac), Ogg Vorbis (stb_vorbis), AIFF and WAV.
- **Its screen**: the album art when the file has one, the title, artist
  and album, 36 sound bars of what you hear, the time, the volume.
- **The folder**: at the end of a song the next one starts with no
  silence between; left and right for the previous and next; "3 / 12" at
  the top.
- **Buttons**: A pause, LB / RB ten seconds, LT / RT a minute, up / down the
  volume, B back to the files.
- **Behind the menu**: the guide button, "Keep open", and the music goes on
  while you browse the menus, the files or the pictures; the guide button
  from the menu then offers pause, next, previous and stop.

*V1.15.0 tried on the console; V1.16.0 to V1.18.0 (AAC, the new screen, the
folder, playing behind the menu) partly tried: playing behind the menu was
seen working.*

## The Wi-Fi driver

As far as the author knows (this was not verified exhaustively), there was
no bare-metal driver for the Xbox 360 S internal Wi-Fi module (USB
`045E:0765`). XenonOS has one, written from:

- the published Linux patch
  [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi),
  which showed that the module boots a firmware stored in its own flash;
- the message formats of the Linux `mwifiex` driver (no code copied).

What it does, each step observed on real hardware:

1. reads the module's USB descriptors (three bulk endpoint pairs);
2. asks the boot ROM for its state, then starts the firmware (`MRVL`
   message);
3. passive scan of channels 1–13 (the module only listens);
4. association, then the WPA2 four-way handshake done by the kernel
   (`kernel/wpa.c`, with its own SHA-1 / HMAC / PBKDF2 / AES / key wrap in
   `kernel/crypto.c`), keys handed to the firmware;
5. DHCP, ARP and ping; whole frames by USB transfer.

On the PC only so far: the group key renewed when the router changes it,
and a lost link joined again by itself, less and less often.

## Writing to the internal hard disk

Writing was added step by step, at the author's request, each step
announced, tested on a PC, then tried on the console
([DISQUE-DUR.md](docs/DISQUE-DUR.md)):

- the driver knows three commands only: identify, read and write; never one
  that formats, locks or configures the disk; writing has a gate, closed at
  power-on and opened only around a confirmed operation, and every sector
  must lie in the data partition;
- the writer (`kernel/fatx_write.c`) works only inside the folder
  `XENONOS`, never on `XENONOS` itself, never anywhere else (`Content`,
  profiles, saves and games are never touched); every sector it writes goes
  through a byte-by-byte fence and is read back;
- what it does: create `XENONOS` and its folders `IMAGES`, `MUSIQUE`,
  `VIDEOS`, `TEXTES`; copy files of the key or of a disc (several at once,
  or a whole audio CD as WAV files), into the folder of their kind or one
  you choose; create a folder, rename, move, delete a file or a whole
  folder; every operation is confirmed on screen first, B stops a copy and
  gives everything back;
- it writes in an order that survives a power cut; the PC tests cut the
  power at every single write and take each rule out on purpose: each must
  be noticed.

## Install and run

**The short way**: download `XenonOS-v1.18.0-USB.zip` from the
[Releases page](https://github.com/ulrikadam/XenonOS/releases) and follow
[INSTALL.md](INSTALL.md). In short:

1. You need an Xbox 360 that **can already start XeLL** (for example
   ABadAvatar / BadUpdate → FreeMyXe → XeLL on dashboard 17559, or a
   hardware-modified console). **XenonOS contains no exploit**.
2. Copy `xenon.elf`, `LECTEUR.XOA` and the programs to the root of a FAT32
   USB key, with the blank `.SAV` files the key does not have yet.
3. Unplug the network cable and turn Wi-Fi off before starting the exploit
   chain, as its authors advise; plug the cable once XenonOS is on screen.
4. Start your chain up to XeLL: it starts XenonOS.

[INSTALL.md](INSTALL.md) also explains XenonOS's own loader and how to start
**without XeLL's blue screen** on a FreeMyXe console.

## Using it

| Button | What it does |
| --- | --- |
| LB / RB | previous / next section |
| D-pad, left stick | previous / next card, up and down in lists |
| A | open, confirm |
| B | back, cancel |
| X, Y, START | what the page's bottom bar says (copy, new folder, delete...) |
| Guide | while a program runs, or one waits behind the menu: its panel |

- **Joining Wi-Fi**: Réseau › Réseaux Wi-Fi, A: the module starts and
  listens; A on your network opens the keyboard (Y switches small letters,
  capitals and signs, START validates). Y on the result remembers the
  network. Only WPA2-Personal (AES/CCMP) networks with a visible name.
- **The hard disk**: Fichiers › Disque dur: Y at the root creates `XENONOS`,
  X inside it its four folders; Y on a file of the key copies it there.
- **Music**: choose a sound in Fichiers (or Multimédia › Musique for
  `XENONOS/MUSIQUE`); the guide button keeps the player behind the menu.
- **Switching off**: Système › Éteindre, or the power button. After writing
  to the hard disk, wait 30 seconds before switching off.

Step-by-step trial notes for every milestone (French):
[docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

## Watching and driving it from a PC

The kernel sends its log as UDP datagrams (port 3600) and accepts a few
commands (port 3601). The commands are **closed at every start** (only
PING is answered): BACK on the "Réseau" page, from the pad, opens them; BACK
again or switching off closes them.

```powershell
python scripts/netlog.py              # listen to the log
python scripts/netlog.py INFO         # version, state, counters
python scripts/netlog.py TEXTE        # the text of the current page
python scripts/netlog.py "MANETTE 1000"   # press A
python scripts/essai.py scripts/essais/sante.json   # play a written trial
```

Over an Ethernet cable without a router the console uses the fixed address
`169.254.36.60`; otherwise the address your router gives. See
[docs/RESEAU.md](docs/RESEAU.md) and
[docs/ESSAIS-A-DISTANCE.md](docs/ESSAIS-A-DISTANCE.md).

## Write your own programs

A `.XOA` program is plain C that receives a table of services from the
kernel: text, drawing, pads and mouse, time, files, notes and sampled
sound, BMP pictures, a save, memory on request, 3D through the graphics
chip, up to three threads. It runs without rights, and the kernel checks
everything it asks for.

The **developer kit**, `XenonOS-SDK-v1.18.0.zip` in the release (or
[`sdk/`](sdk/) here), builds one **without building XenonOS**, on Windows,
Linux or macOS. It needs Python 3.8 or later; the compiler (Zig 0.14.1) is
fetched by the kit itself, its SHA-256 checked, and kept in the kit's
folder.

```
python xoa.py zig              # once: the compiler
python xoa.py new mygame       # a folder with main.c, from the template
python xoa.py build mygame     # build/MYGAME.XOA, to copy to the key's root
```

The template is a small game that shows the text screen, the pad, drawing,
a note and a save. The kit also holds six sample programs with their
sources, and `xoa.py where` names the function at the address a fault
screen gives. It builds exactly the bytes `scripts/build.py` builds
(`tests/test_sdk.py` checks every program of `apps/`, from the sources and
from the zip). The guide, step by step and service by service:
[sdk/README.md](sdk/README.md) (English), [sdk/LISEZMOI.md](sdk/LISEZMOI.md)
(French).

## Build from source

Requirements: Windows x64 and Python 3.11 or later. The build downloads its
own compiler (Zig 0.14.1, whose Clang and LLD are used) and checks its
SHA-256; nothing is installed system-wide. Pillow and NumPy are needed only
to regenerate the letters, pictograms and pictures.

```powershell
python scripts/bootstrap.py           # once: downloads Zig 0.14.1, checks its SHA-256
python scripts/build.py               # the kernel, the loader, the programs and the sample files, in build/
python scripts/tests_paralleles.py    # the 1 633 PC tests, on several processes (or: python -m unittest discover -s tests)
```

The build produces:

| File | What it is |
| --- | --- |
| `build/xenon.elf` | the kernel |
| `build/xenon-loader.elf` | the small loader (reads `NOYAU.ELF`) |
| `build/*.XOA` | the seven sample programs |
| sample pictures, sounds and blank `.SAV` files | for the key |
| `build/xenon-crashtest.elf` | a build that faults on purpose, to test the exception screen; not the normal kernel |

`python scripts/xell_image.py ORIGINAL` then makes the image for FreeMyXe
from your own `xell-2f.bin` (see [INSTALL.md](INSTALL.md)), and
`python scripts/make_sdk.py` the developer kit, `build/XenonOS-SDK-v1.18.0.zip`.

## Safety and privacy by design

- **No NAND, eFuse or firmware write.** The kernel has no code for it. The
  optional backup only **reads** the NAND and the keys.
- **The internal hard disk is written only inside `XENONOS`**, after a
  confirmation on screen, through a gate and a fence. Nothing else on the
  disk can change.
- **The disc drive is read only**: no packet that writes, changes a setting
  or carries a drive key; no game discs.
- **One kind of write on the USB key**: the contents of an existing
  `.SAV` file (and the backup files `CLES.SAV` and `NAND.SAV`, rewritten in
  place). No file is ever created, deleted or resized there.
- **The system controller is only asked read-only questions** (and to power
  off, and the front lights on request): no fan, voltage or clock setting
  is ever sent.
- **Processor and device registers**: only what libxenon or XeLL themselves
  read or write, with the same values; the few exceptions, each decided by
  the author, are listed in [AGENTS.md](AGENTS.md).
- **The Wi-Fi scan is passive.** The module transmits only to join a network
  you selected, or one you chose to remember. The passphrase is typed on
  the console and never stored; screens showing it, or your neighbours'
  network names, are never sent over the network.
- **Remembered networks** are kept in `WIFI.SAV` as name + derived key,
  **unencrypted**: anyone who reads the key can join those networks.
  "Oublier" clears them.
- **After a backup, `CLES.SAV` and `NAND.SAV` hold your console's secrets**:
  never share them.
- **The Internet is closed** unless you open it from the pad, and then only
  one name and one page of one site may be asked for. The log never names
  your files.
- **The remote commands are closed at every start** and opened from the pad
  only; once open they have no password.
- The crypto code is **not** hardened against timing attacks. It is meant to
  join your own home network, not to be reused as a library.

## How it is tested

The same C files are compiled for Windows x64 and run against simulators
written in Python: the OHCI and EHCI USB controllers (with keys, pads, a
hub, a mouse and the Wi-Fi module), the audio and Ethernet controllers, a
WPA2 access point written independently of the kernel, a disc drive with
its ISO 9660 / UDF / HFS images, a hard disk with its FATX partition, real
threads for the multi-thread code, and libxenon's original 3D and screen
code run on the PC for a word-for-word comparison. The sound player is
compiled for the PC and its sound compared to the source sample by sample.
**1 633 tests.** Many rules are then taken out one at a time (`--faults`,
`FAULTS` lists): each must be noticed, and the writing code is also run
with the power cut at every write.

This proves the logic, not the hardware: PC tests cannot prove PowerPC
execution, and a simulated device only behaves as it was assumed to.
[docs/VALIDATION.md](docs/VALIDATION.md) therefore keeps two separate records
for every milestone: what the PC tests cover, and what was observed on the
console.

## Source layout

| Path | Contents |
| --- | --- |
| `arch/powerpc/` | Entry code, exception vectors, device access, address translation, 64-bit and vector helpers, linker scripts |
| `kernel/` | The kernel: interface (`shell.c`, `paint.c`, `menu.c`), USB and EHCI, FAT / ISO / UDF / HFS / FATX, hard disk and its writer, disc drive, programs and protection, memory, interrupts, sound, screen, graphics chip and 3D, network, Wi-Fi, crypto |
| `loader/` | The small loader that reads `NOYAU.ELF` |
| `include/` | Headers; `xo_app.h` is the interface offered to programs |
| `apps/` | Sample programs: `lecteur` (the sound player, with its decoders in `third_party/`), `comete`, `cube3d`, `bonjour`, `garde`, `taches`, `chrono` |
| `sdk/` | The developer kit: `xoa.py`, the template `modele/`, the guide in English and French |
| `scripts/` | Build, generated assets, PC-side log and trial tools, the scripts that carry libxenon's code over, the FreeMyXe image |
| `tests/` | Tests and hardware simulators |
| `docs/` | Documentation (French) |

## Known limits

- **No video** yet: the Vidéos folder opens, but no video format is read.
- **No web**: the network has no encrypted connections (HTTPS), so almost no
  site can be reached; the Internet switch only serves one test page.
- **The USB key is read only** apart from the `.SAV` files: nothing can be
  copied to the key.
- **The console's clock** is read, never set: after the console was
  unplugged it may show a date of 2001.
- The hard disk is written only inside `XENONOS`.
- Two programs at most at once; a program with all rights runs alone.
- Opus and WMA are not played; UDF discs not tried on a console yet.
- The music behind the menu pauses while a disc is copied or measured and
  while the kernel plays a sound itself (a CD, a WAV without the player).
- Wi-Fi: WPA2-Personal with AES only, visible networks only.
- Fan speeds and voltages are neither read nor driven: the console's own
  controller keeps managing the fans.

## What comes next

The author's own list, with what each needs, is
[docs/A-FAIRE.md](docs/A-FAIRE.md) (French). The next steps considered: the
time taken from the network, reading the files of a PC over the network,
video in standard definition.

## Credits and sources

- [libxenon](https://github.com/Free60Project/libxenon) and
  [XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60):
  hardware addresses and register sequences were checked against, or taken
  from, libxenon; its 3D code, its screen set-up and its address-translation
  lines are carried over verbatim by scripts, under their licences.
- [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi):
  the start sequence of the Wi-Fi module; the Linux `mwifiex` driver: the
  firmware's message formats.
- The sound player's decoders, copied unchanged:
  [minimp3](https://github.com/lieff/minimp3) (CC0),
  [dr_flac](https://github.com/mackron/dr_libs) (public domain / MIT-0),
  [stb_vorbis](https://github.com/nothings/stb) (public domain / MIT),
  [faad2](https://github.com/knik0/faad2) (GPL-2.0 or later; "Code from
  FAAD2 is copyright (c) Nero AG, www.nero.com"),
  [minimp4](https://github.com/lieff/minimp4) (CC0).
- The interface's letters: Aileron by Sora Sagano (CC0).
- Public specifications: OpenHCI 1.0a, EHCI 1.0, USB mass storage
  bulk-only, USB HID and hub, FAT, ISO 9660, UDF (ECMA-167), HFS / HFS Plus
  (Apple TN1150), ATA, IEEE 802.11, FIPS 180/197, RFC 2104, 2131, 3394,
  8018, MPEG-4 (ISO base media file format).

All details and licence texts: [THIRD_PARTY.md](THIRD_PARTY.md).

This project was developed with the help of an AI coding assistant, under
the direction of its author, who decided every step and ran every trial on
the console.

## License

GPL-2.0 — see [LICENSE](LICENSE). Third-party notices:
[THIRD_PARTY.md](THIRD_PARTY.md).

Xbox and Xbox 360 are trademarks of Microsoft. This project is not affiliated
with or endorsed by Microsoft.
