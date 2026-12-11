# XenonOS

A small operating system for the Xbox 360, started by XeLL, written in C
and PowerPC assembly. It has its own interface in 720p or 1080p, in French
or in 21 other languages. It reads
USB keys, the internal hard disk, discs and the shared folders of a NAS. It
plays music, video and video DVDs, joins Wi-Fi networks, sorts your games
by console and hands them to emulators, and runs its own `.XOA` programs.
No Linux, no Microsoft code or SDK, no libxenon linked in.

*Version française : [README.fr.md](README.fr.md). The interface and the
detailed documentation in [`docs/`](docs) are in French.*

> **Status: hobby project, V1.51.1 (11 December 2026).** It runs on the
> author's two Xbox 360 S consoles ("Trinity" and "Corona" boards); other
> models are untested. It does not replace the console's own system, it
> cannot run Xbox 360 games, and it contains no exploit: the console must
> already be able to start XeLL. Ready-made files are on the
> [Releases page](https://github.com/ulrikadam/XenonOS/releases); see
> [INSTALL.md](INSTALL.md).

## Contents

- [On a real console](#on-a-real-console)
- [At a glance](#at-a-glance)
- [What it does](#what-it-does)
- [Games and emulators](#games-and-emulators)
- [The programs it comes with](#the-programs-it-comes-with)
- [Install](#install)
- [Laying out your USB key](#laying-out-your-usb-key)
- [Using it](#using-it)
- [Writing your own programs](#writing-your-own-programs)
- [Building](#building)
- [Safety and privacy](#safety-and-privacy)
- [How it is tested](#how-it-is-tested)
- [Known limits](#known-limits)
- [Documentation](#documentation)
- [History](#history)
- [How it is made](#how-it-is-made)
- [Thanks](#thanks)
- [Licence](#licence)

## On a real console

Photos of the author's console running V1.36.0 (one address on the screen
is hidden):

| Start-up | Home | Programs |
| --- | --- | --- |
| ![Start-up screen, 1080p](docs/images/photos/photo-console-demarrage-1080p.jpg) | ![Home](docs/images/photos/photo-console-accueil.jpg) | ![Programs](docs/images/photos/photo-console-programmes.jpg) |
| **Multimedia** | **Games** | **Start-up, joining Wi-Fi** |
| ![Multimedia](docs/images/photos/photo-console-multimedia.jpg) | ![Games](docs/images/photos/photo-console-jeux.jpg) | ![Joining Wi-Fi](docs/images/photos/photo-console-demarrage-wifi.jpg) |

More pages, drawn on a PC by the kernel's own code (not photos; names and
values in them are made up):

| Sound player | Network drive settings | Hard disk |
| --- | --- | --- |
| ![Sound player](docs/images/lecteur-1080.png) | ![Network drive](docs/images/interface-lecteur-reseau.png) | ![Hard disk](docs/images/interface-fichiers-disque.png) |
| **On-screen keyboard** | **Hardware** | **Settings** |
| ![Keyboard](docs/images/interface-clavier.png) | ![Hardware](docs/images/interface-materiel.png) | ![Settings](docs/images/interface-reglages.png) |

## At a glance

- **Start-up**: a bare-metal kernel started by XeLL, or by its own small
  loader in place of XeLL's blue screen. The menu is up in about twenty
  seconds, Wi-Fi included.
- **Interface**: seven sections in 720p or 1080p, in French or in 21 other
  Latin-alphabet languages. Use a pad, a USB keyboard or a mouse; settings
  are kept on the key.
- **Files**: USB key, internal hard disk, data discs, audio CDs and the
  shares of a NAS (SMB 2, read-only). Copy, move, rename and delete on the
  key and in one folder of the hard disk.
- **Music** (**Pulsar**), **video and video DVDs** (**Cinéma**, with
  FFmpeg), **web** (**Boussole**, http and https).
- **Games**: a section that sorts the games on the key by platform, console
  and page. It keeps favourites and saved games, and starts the emulator
  you put on the key: NES, Super Nintendo, Nintendo 64, Master System,
  Mega Drive, Game Boy and Game Boy Color today. A game's card says which
  console it comes from.
- **Network**: cable and the internal Wi-Fi module (WPA2-Personal, at USB
  high speed). TCP with selective acknowledgements, time taken from the
  Internet, a log and remote commands for a PC on the same network.
- **Programs**: six hardware threads, programs without rights isolated in
  their own memory, and 18 versions of services. 3D goes through the
  graphics chip, and a program can send the chip its own shaders, checked
  before they reach it.
- **Developer kit**: build an `.XOA` program without building XenonOS,
  with a library, templates and a PC simulator.
- **Safety**: NAND, eFuses and firmware are never written. The sensitive
  files on the key are protected. Thousands of tests on a PC, and every
  version is then tried on the console.

## What it does

Unless marked *PC only* or *not yet tried*, every line has been seen
working on the console. What was observed, version by version:
[docs/VALIDATION.md](docs/VALIDATION.md) (French).

| Area | What works |
| --- | --- |
| Start-up | Started by XeLL as `xenon.elf`, or by its own small loader (`NOYAU.ELF` read from the key), even in place of XeLL's blue screen on a FreeMyXe console ([DEMARRAGE-SANS-XELL.md](docs/DEMARRAGE-SANS-XELL.md)). A logo and a progress bar; nothing blocks under the menu. The screen, HDMI sound and disc controllers are set up as XeLL does it; 1080p at start-up, with a way back to 720p by holding LB + RB + B for 3 s |
| Interface | Seven sections (Home, Programs, Games, Multimedia, Files, Settings, System), in 720p or 1080p, drawn by six threads and shown by the graphics chip; animated backgrounds, colour, screen saver. Pad, USB keyboard (seven layouts, accents, key repeat) and mouse. An on-screen keyboard, search with X and pages with LB/RB in long lists. Settings in sub-menus (Network and network drive, Display, Personalisation, Language and region, Pad, keyboard and mouse), kept on the key ([INTERFACE.md](docs/INTERFACE.md)). Since V1.51.0, French and 21 other Latin-alphabet languages (English, Spanish, German, Italian, Portuguese, Dutch, the Nordic languages...), each one a file in `APP\Langues` on the key, chosen in Settings; the fallback text screen and the log stay French (*not yet tried on the console*, [LANGUES.md](docs/LANGUES.md), French) |
| Files | USB keys (FAT32, high speed, about 13 MB/s reading), the internal hard disk (FATX), data discs (ISO 9660, Joliet, HFS; UDF *PC only*), audio CDs; pictures (BMP, PNG, JPEG), text. On the key and in the hard disk's `XENONOS` folder: copy, move, rename, delete (whole folders too), new folder. The clusters of a large deleted file are freed in batches; switching off from the menu waits for the hard disk's writes to finish ([FICHIERS.md](docs/FICHIERS.md)) |
| Network drive | The shared folders of a NAS or a PC, SMB 2.0.2 / 2.1, read-only (NTLMv2, signed messages), in the file browser and for the players. Up to four servers; a server's list of shares when none is given; pages (LB/RB) and search (X) in each folder; read-ahead. An MP4 film was played for 25 minutes from the author's NAS over Wi-Fi, smooth since V1.44.0 ([LECTEUR-RESEAU.md](docs/LECTEUR-RESEAU.md)) |
| Sound | Analogue and HDMI at 48 kHz. **Pulsar** plays MP3, AAC, FLAC, Ogg Vorbis, AIFF and WAV, with the cover art and the rest of the folder, and keeps playing behind the menu ([LECTEUR.md](docs/LECTEUR.md)) |
| Video | **Cinéma** plays MP4, MKV, WebM, AVI, MOV, MPG and TS through FFmpeg, decoding on several threads and showing the picture through the chip. It also plays unprotected video DVDs, on a disc or copied into a folder: the main film is chosen and its parts played in a row (*not yet tried on the console*). A protected (CSS) DVD is recognised and refused, seen on the console. 720p H.264 at 23 to 25 frames a second once the film is running; it offers to resume a film where you left it ([LECTEUR-VIDEO.md](docs/LECTEUR-VIDEO.md)) |
| Web | **Boussole** shows the text, links, images and forms of web pages over http and https (BearSSL, certificates checked); no style sheets, no scripts; *PC only* so far ([NAVIGATEUR.md](docs/NAVIGATEUR.md)) |
| Games | The Games section sorts what you put in the `Games` folder of your key: platforms, consoles, then games by page, with search, favourites, and the key's pictures and logos. It starts the console's emulator from the key, hands it the game (also inside a `.zip`) and keeps the game's state when you quit. The HomeBrew card shows XenonOS games. Since V1.50.0 a game's card shows its console (its logo and name), its details as a table and its summary, and each favourite says its console (*not yet tried on the console*). **XenonOS contains no game, no ROM and no emulator** ([JEUX.md](docs/JEUX.md), [EMULATEURS.md](docs/EMULATEURS.md)) |
| Network | The cable and the console's internal Wi-Fi module (WPA2-Personal, remembered networks joined at start-up). The module runs at USB high speed next to a fast key. TCP with selective acknowledgements (RFC 2018), to recover quickly from a lost packet. Time taken from the Internet; a log and remote commands for a PC on the same network ([RESEAU.md](docs/RESEAU.md), [WIFI.md](docs/WIFI.md)) |
| Robustness | A watchdog on the main thread, which writes to the log where it stopped. Faults on helper threads and errors of fast USB are written down. The console recovers on its own from a badly recognised device, a key that stops answering, a stopped USB controller, a lost cable or Wi-Fi link, without sending any new command to the devices (on the console nothing broke in normal use, but these recoveries have not yet had to happen) |
| Processor and memory | Six hardware threads with a task dispatcher, interrupts, address translation. Programs run without rights on another thread, see only their own memory, and every request is checked ([COEURS.md](docs/COEURS.md), [PROTECTION.md](docs/PROTECTION.md)) |
| Graphics chip | Shows the interface and films; draws 3D with libxenon's own code, taken unchanged. Since V1.49.0 a program sends the chip its own shaders, checked instruction by instruction, and one list of orders per frame. The PUCE example draws its cube 60 times a second, and N64.XOA has Rice Video draw through it ([3D.md](docs/3D.md), [PUCE-PROGRAMMES.md](docs/PUCE-PROGRAMMES.md)) |
| System | Temperatures, power button, remote control and tray read from the system controller. An optional backup **reads** the console's keys and NAND to the key ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |

About the Wi-Fi driver: to the author's knowledge, there was no bare-metal
driver for the Xbox 360 S internal module (USB `045E:0765`). This one was
written from the published Linux patch
([Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi))
and the message formats of the Linux `mwifiex` driver, with its own WPA2
handshake.

## Games and emulators

XenonOS sorts games and starts emulators, but contains none. The emulators
are ordinary XenonOS programs (`.XOA`), written or ported separately and
kept on the key in `APP\Emulator\<console>\`. They all:
- show the picture through the chip, without smoothing;
- play sound at 48 kHz and read up to four pads;
- keep the console's speed (50 Hz for a European game);
- save the game's state when you quit.

| Console | Program | Core and licence | Games of the author's collection that play on a PC | On the console |
| --- | --- | --- | --- | --- |
| NES | XNES 1.3 | C, GPL-2.0, improved for XenonOS | 326 of 365 | full speed |
| Super Nintendo | XSNES 0.10 | C, GPL-2.0, improved for XenonOS | 462 of 569 | works; could be a little better (15 to 17 ms of work out of 20) |
| Nintendo 64 | N64.XOA | mupen64-360 (Mupen64Plus, PowerPC recompiler, Rice Video), GPL-2.0 or later | partial test | full speed and picture; broken shapes in 1080p; set aside |
| Master System, Game Gear, SG-1000 | SMS.XOA | SMS Plus GX, GPL-2.0 or later and BSD-3 | 256 of 273 | works very well, 300 frames of 300 at 60 Hz |
| Mega Drive | MD.XOA | Mednafen 1.32.1's Mega Drive module, ymfm, CrabEmu; GPL-2.0 or later and BSD-3 | 455 of 561, no crash | works very well, every frame shown at 50 Hz |
| Game Boy, Game Boy Color | GB.XOA | Gambatte, GPL-2.0 | 846 of 963 (392 of 477 and 454 of 486), no crash | works very well, every frame shown |
| Game Boy Advance | coming | VBA Next, GPL-2.0 | — | — |
| Game & Watch | coming | gw-libretro, zlib | — | — |

The details of each one: its origin, what was changed, controls, limits,
the licences turned down, and traps for anyone writing an emulator. All in
[docs/EMULATEURS.md](docs/EMULATEURS.md) (French).

**The finished emulators, their sources and an archive to copy onto the
key** are published separately, in the
[XenonOS-Emulateurs](https://github.com/ulrikadam/XenonOS-Emulateurs) repository: NES, Super Nintendo, Master System, Mega
Drive, Game Boy and Game Boy Color.

## The programs it comes with

The `APP` folder of the release file holds ten programs, all written for
XenonOS:

| Program | What it does |
| --- | --- |
| **Pulsar** (`PULSAR.XOA`) | Sound player: MP3, AAC, FLAC, Ogg Vorbis, AIFF, WAV; cover art, the rest of the folder, keeps playing behind the menu |
| **Cinéma** (`CINEMA.XOA`) | Video and video DVD player (FFmpeg), resumes where you stopped |
| **Boussole** (`BOUSSOLE.XOA`) | Web browser over http and https: text, links, images and forms (*PC only*) |
| Comète (`COMETE.XOA`) | A small original game and a measure of drawing speed; keeps the best score |
| Cube 3D (`CUBE3D.XOA`) | A cube drawn by the graphics chip (3D services), turned with the stick |
| Puce (`PUCE.XOA`) | The same cube, drawn with its own shaders (`chip_*` services) |
| Bonjour (`BONJOUR.XOA`) | The first program: text, pad, time, one file read |
| Tâches (`TACHES.XOA`) | A calculation spread over 1 to 4 threads, and what tasks may not do |
| Chrono (`CHRONO.XOA`) | A program that keeps working behind the menu |
| Garde (`GARDE.XOA`) | Tries what a program without rights must not be able to do, and shows the kernel refusing it |

Sample files come with them: a test pattern in BMP, PNG and JPEG, scales in
WAV, MP3, AAC, FLAC and Ogg, a text and a short film.

## Install

1. You need an Xbox 360 that can already start XeLL (for example
   ABadAvatar / BadUpdate → FreeMyXe → XeLL on dashboard 17559, or a
   hardware-modified console).
2. From the release's `XenonOS-v1.51.1-USB.zip`, copy `xenon.elf` and the
   `APP` folder to the root of a FAT32 USB key, with the empty `.SAV` files
   your key does not have yet. Never overwrite a `.SAV` you already have.
3. Unplug the network cable and switch Wi-Fi off before starting the
   exploit chain, as its authors advise.
4. Start XeLL: it starts XenonOS.

Three ways to start it are described in [INSTALL.md](INSTALL.md) and
[docs/INSTALLATION.md](docs/INSTALLATION.md) (French): XeLL starts
`xenon.elf`; the small loader (`xenon.elf`) starts the kernel `NOYAU.ELF`;
or start-up without XeLL's blue screen.

## Laying out your USB key

```
xenon.elf, NOYAU.ELF         the loader and the kernel (see Install)
*.SAV                        settings, remembered networks, shares, backups: yours, never share them
APP\                         programs (.XOA), shown in the Programs section
APP\Langues\                the interface's languages, one file each (EN.TXT, ES.TXT, DE.TXT...)
APP\Emulator\<console>\      emulators: NES\XNES.XOA, SNES\XSNES.XOA, N64\N64.XOA,
                             Mastersystem\SMS.XOA, Megadrive\MD.XOA, gb\GB.XOA, gbc\GB.XOA
Games\Emulator\<brand>\<console>\    your games (files or .zip), with logo.png and pictures if you have them
Games\Emulator\…\Saves\      saved games, written by XenonOS
Games\HomeBrew\              games written for XenonOS (.XOA)
Games\FAVORIS.TXT            your favourites, written by XenonOS
Audio\, Video\, Pictures\    music, films and pictures, found by Multimedia (also on the hard disk)
```

The kernel also reads the internal hard disk (writing only in its
`XENONOS` folder) and the shares of a NAS. Details:
[docs/JEUX.md](docs/JEUX.md), [docs/FICHIERS.md](docs/FICHIERS.md).

## Using it

- **Everywhere**: LB / RB change section, the D-pad or stick moves, A opens,
  B goes back; X, Y and START do what the bottom bar of each page says.
- **Long lists**: LB / RB change page, X searches.
- **Games**: Y makes a game a favourite; a game's card offers to resume the
  saved game (A) or start a new one (X).
- **Guide button**, on a program: opens its panel (keep it behind the menu,
  pause the music, stop it).
- **USB keyboard and mouse**: they work everywhere, and an on-screen
  keyboard opens when typing is needed.

Step-by-step test notes for each version:
[docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

## Writing your own programs

An `.XOA` program is plain C that gets a table of services from the kernel.
The services come in 18 versions:

| Versions | Services |
| --- | --- |
| 1 to 6 | text, drawing, sound, pictures, save, memory |
| 7 | 3D |
| 9 | tasks on other threads |
| 10 | other pads, mouse |
| 11 and 12 | the opened document, the program's own sound, the guide button's orders |
| 13 | the vector unit |
| 14 | the Internet (TCP) |
| 15 | a film picture shown by the chip |
| 16 | saved game states |
| 17 | documents over 4 GB |
| 18 | the graphics chip for programs, `chip_*` |

Details are in [docs/PROGRAMMES.md](docs/PROGRAMMES.md) (French) and
[`include/xo_app.h`](include/xo_app.h).

The developer kit (`XenonOS-SDK-v1.51.1.zip` on the Releases page, or
[`sdk/`](sdk/)) builds a program without building XenonOS:
- on Windows, Linux or macOS, with Python 3.8 or newer;
- it fetches its compiler (Zig 0.14.1) and checks its SHA-256;
- it has a small library, libxo (drawing, text, pad, sound, pictures, save);
- templates: a game, a tool, 3D, sound, network;
- a simulator that runs a program on the PC in a window;
- tools for pictures, icons and sounds;
- and the line of code where a program crashed.

The guide: [sdk/README.md](sdk/README.md) (English),
[sdk/LISEZMOI.md](sdk/LISEZMOI.md) (French).

## Building

Windows x64 and Python 3.11 or newer. The build fetches Zig 0.14.1 and
checks it; nothing is installed system-wide.

```powershell
python scripts/bootstrap.py           # once: Zig 0.14.1
python scripts/build.py               # kernel, loader, programs, sample files, in build/
python scripts/tests_paralleles.py    # the PC tests
```

## Safety and privacy

- **Never written**: the NAND, the eFuses, any firmware. The disc drive is
  read-only. The hard disk is written only in its `XENONOS` folder, after a
  confirmation on screen.
- **On the USB key**, file commands never touch the kernel, the loader,
  `FreeMyXe.ini`, `BadUpdatePayload`, `Content`,
  `System Volume Information` or a `.SAV` file. Saves are rewritten in
  place.
- **The network drive** is only ever opened with the right to read, and
  only at an address of the home network.
- **The Internet** opens at start-up, unless Settings › Network › Internet
  at start-up says no. The kernel itself only looks up two names (the time
  server and gnudb). A program started from the key may then reach public
  addresses: only run programs you trust. Nothing waits for connections
  from outside.
- **Secrets on the key**: `WIFI.SAV` and `NAS.SAV` keep, unencrypted, what
  is needed to join your networks or open your share. After a backup,
  `CLES.SAV` and `NAND.SAV` keep your console's keys. Never share them.
- **Programs** have no rights: they see only their own memory, and every
  request to the kernel is checked. The shaders they send to the chip are
  read instruction by instruction before they reach it: nothing that writes
  memory, nothing that reads beyond what the kernel gives them.
- **Remote commands** are closed at every start-up and can only be opened
  from the pad. The log never names your files or your games.
- The cryptography is not hardened against timing attacks.

## How it is tested

The same C files are built for a PC and run against simulators written in
Python: USB controllers, keys, pads, the Wi-Fi module and a WPA2 access
point, sound and network controllers, disc and hard disk images, a NAS.
They are also compared word for word with libxenon's own code: 2 246 tests.
Rules are removed one at a time on purpose, and each removal must be
caught.

This checks the logic, not the hardware: every version is then tried on the
console, and [docs/VALIDATION.md](docs/VALIDATION.md) keeps the two reports
apart.

The emulators are tested the same way, before any copy to the key:
- in the kit's simulator, or with a fake kernel that checks every list sent
  to the chip with the kernel's own code and draws the frames as the chip
  would;
- then on every game of the author's collection, without ever writing their
  names down.

## Known limits

- No Xbox 360 games, no Xbox Live, no game discs.
- **Languages**: the documentation is in French. The interface's 21 other
  languages were written by an AI assistant and not yet reviewed by people
  who speak them; the programs and emulators stay in French; a sentence
  with a name in its middle stays partly French. Languages outside the
  Western European Latin alphabet (Polish, Russian, Greek, Japanese...) need
  other fonts.
- **Video**: the first seconds of a film may drop frames; very busy
  passages of a high-definition film drop frames. VP9, HEVC, AV1 and WMV are
  refused; Opus and WMA sound is not played. Protected (CSS) DVDs are
  refused, on purpose.
- **Web**: the browser has no style sheets and no scripts, and has not been
  tried on the console yet.
- **Network drive**: the address and share are typed by hand; it only speaks
  SMB 2 and reads files up to 4 GB.
- **Files**: writing to the USB key is slow.
- **Wi-Fi**: WPA2-Personal (AES) networks with a visible name; joining at
  start-up delays the menu by a few seconds.
- **3D programs**: a program that draws 3D with depth keeps the depth right
  only in 720p. In 1080p the chip's internal frame memory cannot hold both
  the picture and the depth (the probable cause of N64.XOA's broken shapes).
- **Emulators**: the Super Nintendo has little room to spare (15 to 17 ms
  of work for 20 ms per frame) and could be a little better; the Nintendo 64
  is set aside ([docs/EMULATEURS.md](docs/EMULATEURS.md)).
- **Hardware**: the console's clock is never set; fans and voltages stay
  with the console's own controller.

What comes next: [docs/A-FAIRE.md](docs/A-FAIRE.md) and
[docs/SUITE.md](docs/SUITE.md) (French).

## Documentation

Everything is in [`docs/`](docs), in French:

| Topic | Documents |
| --- | --- |
| Install and start-up | [INSTALLATION](docs/INSTALLATION.md), [DEMARRAGE](docs/DEMARRAGE.md), [DEMARRAGE-SANS-XELL](docs/DEMARRAGE-SANS-XELL.md), [BOOT](docs/BOOT.md), [LANCEUR](docs/LANCEUR.md), [LOGO](docs/LOGO.md) |
| Interface | [INTERFACE](docs/INTERFACE.md), [MENU](docs/MENU.md), [LANGUES](docs/LANGUES.md), [IMAGES](docs/IMAGES.md), [ESSAI-ECRAN](docs/ESSAI-ECRAN.md) |
| Files and disks | [FICHIERS](docs/FICHIERS.md), [DISQUE](docs/DISQUE.md), [DISQUE-DUR](docs/DISQUE-DUR.md), [USB](docs/USB.md) |
| Multimedia | [LECTEUR](docs/LECTEUR.md), [LECTEUR-VIDEO](docs/LECTEUR-VIDEO.md), [VIDEO](docs/VIDEO.md), [SON](docs/SON.md), [LECTEUR-RESEAU](docs/LECTEUR-RESEAU.md), [NAVIGATEUR](docs/NAVIGATEUR.md) |
| Games | [JEUX](docs/JEUX.md), [EMULATEURS](docs/EMULATEURS.md) |
| Network | [RESEAU](docs/RESEAU.md), [WIFI](docs/WIFI.md), [ESSAIS-A-DISTANCE](docs/ESSAIS-A-DISTANCE.md) |
| Processor, memory, programs | [COEURS](docs/COEURS.md), [MEMOIRE](docs/MEMOIRE.md), [PROTECTION](docs/PROTECTION.md), [EXCEPTIONS](docs/EXCEPTIONS.md), [PROGRAMMES](docs/PROGRAMMES.md) |
| Graphics chip | [PUCE-GRAPHIQUE](docs/PUCE-GRAPHIQUE.md), [3D](docs/3D.md), [PUCE-PROGRAMMES](docs/PUCE-PROGRAMMES.md) |
| Hardware and system | [MATERIEL](docs/MATERIEL.md), [FEUILLE-DE-ROUTE-MATERIEL](docs/FEUILLE-DE-ROUTE-MATERIEL.md), [ALIMENTATION](docs/ALIMENTATION.md), [SAUVEGARDE](docs/SAUVEGARDE.md) |
| Tracking | [VALIDATION](docs/VALIDATION.md), [JALONS](docs/JALONS.md), [A-FAIRE](docs/A-FAIRE.md), [SUITE](docs/SUITE.md), [SOURCES](docs/SOURCES.md) |
| Developer kit | [sdk/README](sdk/README.md) (English), [sdk/LISEZMOI](sdk/LISEZMOI.md) (French) |

## History

Milestone by milestone: [docs/JALONS.md](docs/JALONS.md) (French).

| Versions | What came |
| --- | --- |
| Before V1.0.0 (M1 to M124) | The bare-metal kernel, screen, USB, keys, pads, hard disk, discs, sound, cable networking then the internal Wi-Fi, the six threads, program protection, 3D through the chip, the NAND backup |
| V1.0.0 to V1.18.0 | The sectioned interface, the small loader, 1080p, the sound player, music behind the menu, the developer kit |
| V1.19.0 to V1.36.0 | Video through FFmpeg and the chip, the web browser, the APP folder and the names Pulsar, Cinéma, Boussole, writing to the key, Internet and time at start-up, settings in sub-menus, the Games section (platforms, favourites, saved games, pages, search), the SMB network drive |
| V1.37.0 | The bigger developer kit: libxo, templates, simulator, tools |
| V1.38.0 to V1.40.1 | The better network drive (four servers, share lists, pages and search, read-ahead), video DVDs, the TCP report |
| V1.41.0 to V1.41.3 | The Wi-Fi module at USB high speed |
| V1.42.0 to V1.47.0 | Consolidation after a full review of the kernel: TCP (window, doubled ring, selective acknowledgements), Wi-Fi reception, hardened fast USB, watchdog, automatic recovery, key and hard disk |
| V1.48.0 and V1.48.1 | N64 games handed to N64.XOA |
| V1.49.0 | The graphics chip for programs (`chip_*` services, version 18) |
| V1.49.1 to V1.49.3 | Master System games handed to SMS.XOA, then Mega Drive games to MD.XOA, then Game Boy and Game Boy Color games to GB.XOA |
| V1.50.0 | Game cards and favourites say which console each game comes from (its logo, its name); the card as a table |
| V1.51.0 | The interface in 21 other Latin-alphabet languages (English, Spanish, German, Italian, Portuguese...): one file per language on the key ([docs/LANGUES.md](docs/LANGUES.md), French) |
| V1.51.1 | Languages named in full in Settings; a smooth Games tab (the key is no longer read again at each pass); the cross in 4 directions on the cards |

## How it is made

XenonOS is developed with an AI coding assistant. The author decides what
is done and in which order, tries every version on the console and reads
its log; the assistant writes most of the code, tests and documentation.
Nothing is presented as working on the console without having been seen
there.

## Thanks

- [libxenon](https://github.com/Free60Project/libxenon) and
  [XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60):
  hardware addresses and sequences; the 3D, screen set-up and address
  translation code, taken unchanged.
- [linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi)
  and the Linux `mwifiex` driver: the Wi-Fi module's start-up and messages.
- [Xenia](https://github.com/xenia-project/xenia): the layout of the
  graphics chip's instructions, from which shaders are checked.
- [FFmpeg](https://ffmpeg.org) 9.1 (LGPL-2.1), [BearSSL](https://bearssl.org)
  0.6 (MIT), [minimp3](https://github.com/lieff/minimp3) and
  [minimp4](https://github.com/lieff/minimp4) (CC0),
  [dr_flac](https://github.com/mackron/dr_libs),
  [stb_vorbis](https://github.com/nothings/stb),
  [faad2](https://github.com/knik0/faad2) (GPL-2.0 or later; "Code from FAAD2
  is copyright (c) Nero AG, www.nero.com"), Mozilla's certificate list
  (MPL 2.0), the Aileron font by Sora Sagano (CC0).
- The emulators, published separately in
  [XenonOS-Emulateurs](https://github.com/ulrikadam/XenonOS-Emulateurs), build on:
  - [mupen64-360](https://github.com/gligli/mupen64-360) (Mupen64Plus,
    Wii64, Rice Video);
  - [SMS Plus GX](https://github.com/libretro/smsplus-gx);
  - [Mednafen](https://mednafen.github.io)'s Mega Drive module (after
    Charles MacDonald's Genesis Plus), its 68000 and Fuse's Z80;
  - Aaron Giles' [ymfm](https://github.com/aaronsgiles/ymfm);
  - Lawrence Sebald's CrabEmu PSG;
  - Sindre Aamås' [Gambatte](https://github.com/libretro/gambatte-libretro)
    (libretro's version).

  Their licences: [docs/EMULATEURS.md](docs/EMULATEURS.md).
- Public specifications, including USB (OHCI, EHCI, mass storage, HID), FAT,
  ISO 9660, UDF, HFS Plus, ATA, IEEE 802.11, TCP (RFC 2018 among them), and
  `MS-SMB2` and `MS-NLMP` published by Microsoft for the network drive.

Licences and details: [THIRD_PARTY.md](THIRD_PARTY.md).

## Licence

GPL-2.0, see [LICENSE](LICENSE).

Xbox and Xbox 360 are trademarks of Microsoft. Nintendo, NES, Super
Nintendo, Nintendo 64, Game Boy, Sega, Master System, Mega Drive and the
other names and logos that appear belong to their owners. This project is
neither affiliated with nor endorsed by Microsoft or any of them.
