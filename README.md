# XenonOS

An operating system for the Xbox 360, written from scratch in C and PowerPC
assembly, started by XeLL. It has its own interface, **Arc**, in 720p or
1080p, in French or in 21 other languages. It reads USB keys, the internal
hard disk, CDs, DVDs and the shared folders of a NAS. It plays music, films,
audio CDs and video DVDs, joins Wi-Fi networks, shows the weather, and sorts
your games by console to start them in its **six emulators** (NES, Super
Nintendo, Master System, Mega Drive, Game Boy and Game Boy Color, PlayStation),
plus the first steps of the GameCube and the Xbox. No Linux, no Microsoft code
or SDK, no libxenon linked in.

*Version française : [README.fr.md](README.fr.md). The interface and the
detailed documentation in [`docs/`](docs) are in French.*

> **Status: hobby project, V1.84.0 (19 December 2026).** It runs on the
> author's Xbox 360 S consoles ("Trinity" and "Corona" boards); other models
> are untested. It does not replace the console's own system, it cannot run
> Xbox 360 games, and it contains no exploit: the console must already be
> able to start XeLL. Ready-made files are on the
> [Releases page](https://github.com/ulrikadam/XenonOS/releases); see
> [INSTALL.md](INSTALL.md).

## Contents

- [The interface](#the-interface)
- [At a glance](#at-a-glance)
- [What works](#what-works)
- [Games and emulators](#games-and-emulators)
- [The programs included](#the-programs-included)
- [Installing](#installing)
- [Laying out the USB key](#laying-out-the-usb-key)
- [Using it](#using-it)
- [Writing programs](#writing-programs)
- [Building](#building)
- [Safety and privacy](#safety-and-privacy)
- [How it is tested](#how-it-is-tested)
- [Known limits](#known-limits)
- [Documentation](#documentation)
- [History](#history)
- [How it is made](#how-it-is-made)
- [Thanks](#thanks)
- [Licence](#licence)

## The interface

**Arc**, the interface since V1.74.0: the sections turn on an arc of light,
and the graphics chip draws the arc's light and discs. These pictures are
drawn on a PC by the kernel's own code. They are not photos, and the names of
games, films and music in them are made up.

![Six sections of the Arc interface](docs/images/arc/arc-sections.png)

| Games, by console | The Guide button's panel | Settings in sub-menus |
| --- | --- | --- |
| ![Games](docs/images/arc/arc-jeux.png) | ![The Guide button's panel](docs/images/arc/arc-guide.png) | ![Settings](docs/images/arc/arc-reglages.png) |

Photos of the author's console running V1.84.0, taken on 22 December 2026
(the interface is in French):

| The loader | Start-up | Home |
| --- | --- | --- |
| ![The loader](docs/images/photos/v1840/photo-chargeur.jpg) | ![The start-up screen](docs/images/photos/v1840/photo-demarrage.jpg) | ![Home](docs/images/photos/v1840/photo-accueil.jpg) |
| **Programs** | **Games** | **Multimedia** |
| ![Programs](docs/images/photos/v1840/photo-programmes.jpg) | ![Games](docs/images/photos/v1840/photo-jeux.jpg) | ![Multimedia](docs/images/photos/v1840/photo-multimedia.jpg) |
| **Files** | **Settings** | **System** |
| ![Files](docs/images/photos/v1840/photo-fichiers.jpg) | ![Settings](docs/images/photos/v1840/photo-reglages.jpg) | ![System](docs/images/photos/v1840/photo-systeme.jpg) |

## At a glance

- **Start-up**: without XeLL's blue screen (its small loader takes its
  place), with an animation. **The menu is up in about 6 seconds**; Wi-Fi
  connects behind it. Switching off is animated, and waits for writes to end.
- **Arc interface**: seven sections (Home, Programs, Games, Multimedia,
  Files, Settings, System), "Resume" for the last games, films and music, a
  Guide button panel, sounds. Fourteen themes, 21 languages besides French,
  the weather and the time. It is driven by the controller, a USB keyboard or
  a mouse.
- **Multimedia**: **Pulsar** for music, **Cinéma** for films (720p at full
  speed) and unprotected video DVDs. Audio CDs get their titles
  (MusicBrainz) and can be copied as WAV to the hard disk.
- **Files**: USB key, internal hard disk, data CDs and DVDs, a NAS's shares
  over Wi-Fi. Copy, move, rename and delete on the key and in one folder of
  the hard disk.
- **Games**: a section that sorts the key's games by console, with
  favourites, saved games and the games' pictures. **Six emulators are
  included**, the PlayStation at full speed among them, and the first steps of
  the GameCube and the Xbox; a burned PlayStation CD starts too.
- **Network**: cable and internal Wi-Fi (WPA2), TCP with selective
  acknowledgements, https, a light browser (**Boussole**).
- **Programs**: six hardware threads, unprivileged programs isolated in
  their memory, and the graphics chip for them. A **developer kit** builds
  them without building XenonOS.
- **Safety**: NAND, eFuses and firmware are never written. 2,812 tests on a
  PC, then every version is tried on the console.

## What works

Unless marked *PC only* or *not yet tried*, every line has been seen working
on the console. What was observed, version by version:
[docs/VALIDATION.md](docs/VALIDATION.md) (in French).

| Area | What works |
| --- | --- |
| Start-up | Started by XeLL as `xenon.elf`, or by its own small loader (`NOYAU.ELF` read from the key), even in place of XeLL's blue screen on a FreeMyXe console ([DEMARRAGE-SANS-XELL.md](docs/DEMARRAGE-SANS-XELL.md)). The loader and the kernel show an animation while starting; **menu at 5.7 s, Wi-Fi back at 7.9 s**, behind the menu (log of 17 December 2026). The screen, HDMI sound and disc controllers are set up as XeLL does. 1080p at start-up, with a way back to 720p by holding LB + RB + B for 3 s. Animated switch-off, which waits for the hard disk's writes to end ([DEMARRAGE-ANIME.md](docs/DEMARRAGE-ANIME.md)) |
| Interface | **Arc**: seven sections on an arc of light drawn by the graphics chip, poster cards, a "Resume" row (games, films and music, with their progress bar), tabbed grids, tabbed sub-menus in Settings, the Guide button's panel (resume, volume, screen off, quit, switch off, temperature and load), the kernel's sounds. Fourteen themes (drawn pictures, frosted glass) in `APP\Themes`. Xbox 360 controllers (up to four; their motors for programs since V1.85.0) and USB pads of other makers (PlayStation and other HID pads, *not yet tried on the console*), USB keyboard (seven layouts), mouse, on-screen keyboard, search with X and pages with LB/RB in long lists ([INTERFACE.md](docs/INTERFACE.md), [THEMES.md](docs/THEMES.md)) |
| Languages | French and 21 other Latin-alphabet languages (English, Spanish, German, Italian, Portuguese, Dutch, Nordic languages…), each one file in `XENONOS\Langues`, chosen in Settings ([LANGUES.md](docs/LANGUES.md)) |
| Weather and time | The time taken from the Internet at start-up; the time zone in Settings. The weather of the place set in Settings › Language and region, beside the clock (Open-Meteo) |
| Files | USB keys (FAT32, high speed, about 13 MB/s reading), internal hard disk (FATX), data discs (ISO 9660, Joliet, HFS; UDF *PC only*). Pictures (BMP, PNG, JPEG) and texts. On the key and in the hard disk's `XENONOS` folder: copy, move, rename, delete (a whole folder too), new folder ([FICHIERS.md](docs/FICHIERS.md)) |
| Audio CDs | A disc put in the drive is announced by a window. Pulsar plays its tracks, with **their titles and the album found on MusicBrainz** (seen on the console on 17 December 2026, 14 tracks). The whole CD can be copied as WAV to the hard disk, **into a folder named after the album, each track named after its title** (*not yet tried on the console*) ([DISQUE.md](docs/DISQUE.md)) |
| Network drive | The shared folders of a NAS or PC, over SMB 2.0.2 / 2.1, read-only (NTLMv2, signed messages). Up to four servers, the list of shares, pages and search, read-ahead. A MP4 film read from the author's NAS over Wi-Fi has been smooth since V1.44.0 ([LECTEUR-RESEAU.md](docs/LECTEUR-RESEAU.md)) |
| Sound | Analog and HDMI at 48 kHz. **Pulsar** plays MP3, AAC, FLAC, Ogg Vorbis, AIFF, WAV and audio CDs, with the cover and the folder's tracks in a row, and keeps playing behind the menu ([LECTEUR.md](docs/LECTEUR.md)) |
| Video | **Cinéma** reads MP4, MKV, WebM, AVI, MOV, MPG and TS through FFmpeg, decoding on several threads and showing the picture through the chip. **720p H.264 plays at full speed.** It resumes a film where it was left. Unprotected video DVDs play, on a disc or copied to a folder (the main film, its parts in a row); a protected DVD (CSS) is recognised and refused, on purpose ([LECTEUR-VIDEO.md](docs/LECTEUR-VIDEO.md)) |
| Web | **Boussole** shows the text, links, pictures and forms of web pages over http and https (BearSSL, certificates checked); no style sheets, no scripts; *PC only* for now ([NAVIGATEUR.md](docs/NAVIGATEUR.md)) |
| Games | The Games section sorts what you put in the key's `Games` folder: consoles, then games in pages, with a search, favourites, the games' pictures on their tiles and a card per game (its console, its details, its summary). It starts the console's emulator, hands it the game (also inside a `.zip`) and keeps the game's state when quitting. Settings › Emulators sets the buttons, size and smoothing of each console's picture (*not yet tried on the console*). **A PlayStation CD** put in the drive is handed to the PlayStation emulator: a burned CD reads and plays; an original is not seen by the console's drive ([JEUX.md](docs/JEUX.md), [EMULATEURS.md](docs/EMULATEURS.md)) |
| Network | Cable and the console's internal Wi-Fi module (WPA2-Personal, remembered networks joined at start-up, at USB high speed). TCP with selective acknowledgements (RFC 2018), to recover quickly from a lost packet. A log and remote commands for a PC on the same network ([RESEAU.md](docs/RESEAU.md), [WIFI.md](docs/WIFI.md)) |
| Robustness | A watchdog on the main thread, which logs where it stopped. Faults of helper threads and errors of high-speed USB are logged. The console can recover by itself from a badly recognised device, a key that stops answering, a stopped USB controller, a lost cable or Wi-Fi link (on the console nothing broke in normal use, but these recoveries have not had to happen yet) |
| Processor and memory | Six hardware threads with a task scheduler, interrupts, address translation. Programs run unprivileged on another thread, see only their own memory, and every request is checked ([COEURS.md](docs/COEURS.md), [PROTECTION.md](docs/PROTECTION.md)) |
| Graphics chip | Shows the interface, films and the emulators' pictures; draws Arc's light and discs, fades, frosted glass; draws 3D with libxenon's own code, taken unchanged. A program can send it its own shaders, checked instruction by instruction ([3D.md](docs/3D.md), [PUCE-PROGRAMMES.md](docs/PUCE-PROGRAMMES.md)) |
| System | Temperatures, power button, remote and tray read from the system controller. An optional backup **reads** the console's keys and NAND to the key ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |

About the Wi-Fi driver: as far as the author knows, there was no
bare-metal driver for the Xbox 360 S internal module (USB `045E:0765`). This
one was written from the published Linux patch
([Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi))
and the message formats of the Linux `mwifiex` driver, with its own WPA2
handshake.

## Games and emulators

**The emulators are in this repository**, folder
[`emulateurs/`](emulateurs/LISEZMOI.md), with their sources, and **in the USB
archive** of each release, in `XENONOS\Emulateurs\<console>\`. They are ordinary
XenonOS programs (`.XOA`). The sources rebuild, byte for byte, the programs
tried on the console. All of them show the picture through the chip, play the
console's sound, read up to four controllers (one for the PlayStation), keep
the console's speed
(50 Hz for a European game) and keep the game's state when quitting. The
GameCube and the Xbox are only taking their first steps.

| Console | Program | Core and licence | Games of the author's collection that play on a PC | On the console |
| --- | --- | --- | --- | --- |
| NES | XNES 1.3 | written for XenonOS, GPL-2.0 | 326 of 365 | works very well, full speed |
| Super Nintendo | XSNES 0.11 | written for XenonOS, GPL-2.0 | 462 of 569 | works (0.10), could be a little better; 0.11, drawn on three threads, *not yet tried* |
| Master System, Game Gear, SG-1000 | SMS.XOA | SMS Plus GX, GPL-2.0 or later and BSD-3 | 256 of 273 | works very well, 300 frames of 300 at 60 Hz |
| Mega Drive | MD.XOA | Mednafen 1.32.1's Mega Drive module, ymfm, CrabEmu; GPL-2.0 or later and BSD-3 | 455 of 561, no crash | works very well, every frame shown at 50 Hz |
| Game Boy, Game Boy Color | GB.XOA | Gambatte, GPL-2.0 | 846 of 963, no crash | works very well, every frame shown |
| PlayStation | PS1.XOA | written for XenonOS, GPL-2.0 | 2 of 2 tried, with sound and films | **a racing game at full speed**, films included (19 December 2026); memory card and saved state; a burned CD in the drive plays |
| GameCube | GC.XOA | written for XenonOS, GPL-2.0 | test programs made here | **first steps**: its demo runs right; no game yet (no 3D drawing, no sound) |
| Xbox | XBOX.XOA | written for XenonOS, GPL-2.0 | test programs made here | **first steps**: its test program runs right; no game yet (no 3D drawing, no sound) |
| Nintendo 64 | N64.XOA | mupen64-360 | partial trial | full speed, but broken shapes; **set aside and not published** (part of its drawing code has no written licence) |
| Game Boy Advance | to come | VBA Next, GPL-2.0 | — | — |

**No game, no ROM and no BIOS are provided.** The PlayStation emulator needs
your own console's BIOS, put beside it. Each one in detail (origin, changes,
controls, limits, licences turned down, pitfalls when writing an emulator):
[docs/EMULATEURS.md](docs/EMULATEURS.md) and the `LISEZMOI.md` in each folder
of [`emulateurs/`](emulateurs/LISEZMOI.md) (in French).

## The programs included

The `APP` folder of the USB archive on the Releases page holds:

| Program | What it does |
| --- | --- |
| **Pulsar** (`PULSAR.XOA`) | Sound player: MP3, AAC, FLAC, Ogg Vorbis, AIFF, WAV, audio CDs; cover, folder in a row, keeps playing behind the menu |
| **Cinéma** (`CINEMA.XOA`) | Video and video DVD player (FFmpeg), resumes where you stopped |
| **Boussole** (`BOUSSOLE.XOA`) | Web browser over http and https: text, links, pictures and forms (*PC only*) |
| **The emulators** (`XENONOS\Emulateurs\…`) | XNES, XSNES, SMS.XOA, MD.XOA, GB.XOA and PS1.XOA, and GC.XOA and XBOX.XOA, still taking their first steps; small original demos beside most of them |
| Comète (`COMETE.XOA`) | A small original game and a drawing-speed measure; keeps the best score |
| Cube 3D (`CUBE3D.XOA`) | A cube drawn by the graphics chip (3D services), turned with the stick |
| Puce (`PUCE.XOA`) | The same cube, but through its own shaders (`chip_*` services) |
| Bonjour (`BONJOUR.XOA`) | The first program: text, controller, time, a file read |
| Tâches (`TACHES.XOA`) | A computation spread over 1 to 4 threads, and what tasks may not do |
| Chrono (`CHRONO.XOA`) | A program that keeps working behind the menu |
| Garde (`GARDE.XOA`) | Tries what an unprivileged program must not be able to do, and shows the kernel refusing it |

With them: the 21 languages (`XENONOS\Langues`), the fourteen themes
(`XENONOS\Themes`), and sample files (a test card in BMP, PNG and JPEG, scales in
WAV, MP3, AAC, FLAC and Ogg, a text and a short film).

## Installing

1. You need an Xbox 360 that can already start XeLL (for instance
   ABadAvatar / BadUpdate → FreeMyXe → XeLL on dashboard 17559, or a
   hardware-modded console).
2. From `XenonOS-v1.88.0-USB.zip` on the Releases page, copy `xenon.elf` and
   the `APP` folder to the root of a FAT32 USB key, with the blank `.SAV`
   files your key does not have yet. Never overwrite a `.SAV` you already
   have. On Windows, `XenonOS-Cle-v1.88.0.exe` from the same page does this
   step for you, and can format the key as FAT32 first, after a warning
   ([INSTALL.md](INSTALL.md#the-easiest-way-the-key-tool-for-windows)).
3. For the PlayStation, put your own console's BIOS in
   `XENONOS\BIOS` (for instance `SCPH5502.BIN`).
4. Unplug the network cable and switch off Wi-Fi before starting the exploit
   chain, as its authors advise.
5. Start XeLL: it starts XenonOS.

Three ways to start it are described in [INSTALL.md](INSTALL.md): XeLL
starts `xenon.elf`; the small loader (`xenon.elf`) starts the kernel
`NOYAU.ELF`; or starting without XeLL's blue screen.

## Laying out the USB key

```
xenon.elf, NOYAU.ELF         the loader and the kernel (see Installing); they stay at the top
BadUpdatePayload\, Content\  the start-up chain (yours); it stays at the top
XENONOS\Programmes\          the programs (.XOA) and their files, shown in the Programs section
XENONOS\Emulateurs\<console>\  the emulators: NES\XNES.XOA, SNES\XSNES.XOA, Mastersystem\SMS.XOA,
                             Megadrive\MD.XOA, gb\GB.XOA, gbc\GB.XOA, PS1\PS1.XOA,
                             Gamecube\GC.XOA, XBOX Original\XBOX.XOA
XENONOS\BIOS\                your PlayStation's BIOS (SCPH5502.BIN…), never provided
XENONOS\Themes\              the themes, one folder each (THEME.TXT and its picture)
XENONOS\Langues\             the interface's languages, one file each (EN.TXT, ES.TXT, DE.TXT…)
XENONOS\Systeme\             INTERFACE.DAT, the "Resume" list
XENONOS\Sauvegardes\         the .SAV: settings, remembered networks, shares, saves: yours, never to be shared
Games\Emulator\<maker>\<console>\    your games (files or .zip), with logo.png and pictures if you have them;
                             the console's folder is named NES, SNES, MASTERSYSTEM, MEGADRIVE, GB, GBC, PS1,
                             GAMECUBE or XBOX ORIGINAL
Games\Emulator\…\Saves\      the saved games, written by XenonOS
Games\HomeBrew\              games written for XenonOS (.XOA)
Games\FAVORIS.TXT            your favourites, written by XenonOS
Audio\, Video\, Pictures\    music, films and pictures, found by Multimedia (on the hard disk too)
```

Since V1.86.0 ("Dossier XENONOS"), the whole system is in `XENONOS`. A key of
before (`APP`, the `.SAV` at the top) still works: the kernel looks in the new
place first, then in the old one. The Windows tool `XenonOS-Cle`, when it
updates a key, tidies it by itself (it moves, reads and deletes nothing, and
never writes over a save). In the console's file browser the system's files
are hidden; Settings › Personalisation › System files shows them.

The kernel also reads the internal hard disk (its `XENONOS` folder for
writing) and a NAS's shares. Details: [docs/JEUX.md](docs/JEUX.md),
[docs/FICHIERS.md](docs/FICHIERS.md).

## Using it

- **Everywhere**: LB / RB change section, the d-pad or stick move, A opens,
  B goes back; X, Y and START do what each page's bottom bar says.
- **Long lists**: LB / RB change page, X searches.
- **Games**: Y makes a game a favourite; a game's card offers to resume
  (A) or start afresh (X).
- **A disc put in the drive**: a window says so. A plays an audio CD, starts
  a PlayStation CD, or opens other discs in Files.
- **Guide button**: its panel (resume, back home, volume, screen off, quit
  the program, switch the console off).
- **USB keyboard and mouse**: they work everywhere, and an on-screen
  keyboard opens when typing is needed.

## Writing programs

A `.XOA` program is plain C that receives a table of services from the
kernel. The services have 20 versions:

| Versions | Services |
| --- | --- |
| 1 to 6 | text, drawing, sound, pictures, save file, memory |
| 7 | 3D |
| 9 | tasks on other threads |
| 10 | other controllers, mouse |
| 11 and 12 | open document, the program's own sound, Guide button orders |
| 13 | vector unit |
| 14 | Internet (TCP) |
| 15 | film frames shown by the chip |
| 16 | saved game states |
| 17 | documents over 4 GB |
| 18 | the graphics chip for programs, `chip_*` |
| 19 | an emulator's picture shown without waiting for the screen (`XO_FILM_NOW`) |
| 20 | saved game states up to 8 MB |
| 21 | the pads' motors (`pad_rumble`) |
| 22 | the update package given to the kernel, which alone checks its signature and installs it (`update_begin`, `update_part`, `update_check`, `update_install`; [MISE-A-JOUR.md](docs/MISE-A-JOUR.md)) |

Details in [docs/PROGRAMMES.md](docs/PROGRAMMES.md) and
[`include/xo_app.h`](include/xo_app.h).

The developer kit (`XenonOS-SDK-v1.88.0.zip` on the Releases page, or
[`sdk/`](sdk/)) builds a program without building XenonOS:
- on Windows, Linux or macOS, with Python 3.8 or later;
- it fetches its compiler (Zig 0.14.1) and checks its SHA-256;
- it holds a small library, libxo (drawing, text, controller, sound,
  pictures, save file);
- templates: a game, a tool, 3D, sound, network;
- a simulator that runs a program on the PC in a window;
- tools for pictures, icons and sounds;
- and the line of code where a program crashed.

The guide: [sdk/README.md](sdk/README.md). The emulators in
[`emulateurs/`](emulateurs/LISEZMOI.md) are good examples of large programs.

## Building

Windows x64 and Python 3.11 or later. The build fetches Zig 0.14.1 and
checks it; nothing is installed in the system.

```powershell
python scripts/bootstrap.py           # once: Zig 0.14.1
python scripts/build.py               # kernel, loader, programs, sample files, in build/
python scripts/tests_paralleles.py    # the PC tests
```

Each emulator builds in its own folder; the commands are in
[emulateurs/LISEZMOI.md](emulateurs/LISEZMOI.md).

## Safety and privacy

- **Never written**: NAND, eFuses, any firmware. The disc drive is
  read-only. The hard disk is written only in its `XENONOS` folder, after a
  confirmation on screen.
- **On the USB key**, file commands never touch the kernel, the loader,
  `FreeMyXe.ini`, `BadUpdatePayload`, `Content`, `System Volume Information`
  or any `.SAV` file. Save files are rewritten in place.
- **The network drive** is only ever opened with the right to read, and only
  at an address of the home network.
- **The Internet** opens at start-up, unless Settings › Network › Internet at
  start-up says no. The kernel itself speaks to three services only:
  - the time server (`pool.ntp.org`);
  - MusicBrainz, when an audio CD is put in: only the disc's identifier and
    its track table (can be switched off in Settings › Sound);
  - Open-Meteo, if a place is set: only that place.

  A program started from the key can reach public addresses: start only
  programs you trust. Nothing waits for connections from outside.
- **Secrets on the key**: `WIFI.SAV` and `NAS.SAV` keep, unencrypted, what is
  needed to join your networks or open your share. After a backup,
  `CLES.SAV` and `NAND.SAV` hold your console's keys. Never share them.
- **Programs** have no privileges: they see only their memory, and every
  request to the kernel is checked. The shaders they send to the chip are
  read instruction by instruction before they get there.
- **Remote commands** are closed at every start-up and only open from the
  controller. The log never names your files, games, albums or the weather's
  place.
- The cryptography is not protected against timing attacks.

## How it is tested

The same C files are built for a PC and run against simulators written in
Python: USB controllers, keys, controllers, the Wi-Fi module and a WPA2
access point, the sound and network controllers, disc and hard disk images,
a CD and DVD drive, a NAS. They are also compared word for word with
libxenon's own code: **2,812 tests**. Rules are removed one by one on
purpose, and each must be noticed.

That checks the logic, not the hardware: every version is then tried on the
console, and [docs/VALIDATION.md](docs/VALIDATION.md) keeps both reports
apart.

The emulators are tested the same way before any copy to the key:
- in the kit's simulator, or with a fake kernel that checks every list sent
  to the chip and draws the pictures as it would;
- then on every game of the author's collection, never writing their names;
- the PlayStation emulator also has its own tests of the processor, the
  geometry engine, the picture chip and the film decoder;
- the GameCube and Xbox emulators check their processor against its manual
  (GameCube) or against the PC's own processor (Xbox), and start programs and
  discs made for the tests.

## Known limits

- **Installing**: the files must be copied to the key by hand, and the
  console must already be able to start XeLL. There is no update from the
  console yet.
- **Hardware**: only Xbox 360 S consoles have been tried, and only on HDMI.
  The first Xbox 360 models (without internal Wi-Fi) and the 360 E have not.
- No Xbox 360 games, no Xbox Live.
- **Files**: the key must be FAT32, so no file over 4 GB on it (a
  high-definition film can be larger; the NAS reads them). Writing to the key
  is slow.
- **Video**: no subtitles, no choice of audio track; 1080p H.264 is too heavy
  to be smooth; VP9, HEVC, AV1 and WMV are refused; Opus and WMA sound is not
  played. Protected DVDs (CSS) are refused, on purpose.
- **Web**: the browser has no style sheets and no scripts, and has not been
  tried on the console yet.
- **Emulators**: the PlayStation has been tried with two games only, without
  a CD's audio tracks or the second memory card; the GameCube and the Xbox run
  no game yet (no 3D drawing, no sound, a processor far too slow); the Super
  Nintendo leaves little margin; the Nintendo 64 is set aside.
- **Languages**: the interface's 21 other languages were written by an AI
  assistant and not yet reviewed by people who speak them; the programs and
  emulators stay in French.
- **Wi-Fi**: WPA2-Personal (AES) networks with a visible name; no WPA3, no
  hidden networks.
- **3D programs**: depth is right only in 720p; in 1080p the chip's internal
  picture memory cannot hold both the picture and depth.
- **Secrets**: `WIFI.SAV` and `NAS.SAV` are not encrypted.

What comes next is in [docs/A-FAIRE.md](docs/A-FAIRE.md) and
[docs/SUITE.md](docs/SUITE.md) (in French).

## Documentation

Everything is in [`docs/`](docs), in French:

| Subject | Documents |
| --- | --- |
| Installing and starting | [INSTALLATION](docs/INSTALLATION.md), [DEMARRAGE](docs/DEMARRAGE.md), [DEMARRAGE-ANIME](docs/DEMARRAGE-ANIME.md), [DEMARRAGE-SANS-XELL](docs/DEMARRAGE-SANS-XELL.md), [BOOT](docs/BOOT.md), [LANCEUR](docs/LANCEUR.md), [LOGO](docs/LOGO.md) |
| Interface | [INTERFACE](docs/INTERFACE.md), [THEMES](docs/THEMES.md), [MENU](docs/MENU.md), [LANGUES](docs/LANGUES.md), [IMAGES](docs/IMAGES.md), [ESSAI-ECRAN](docs/ESSAI-ECRAN.md) |
| Files and discs | [FICHIERS](docs/FICHIERS.md), [DISQUE](docs/DISQUE.md), [DISQUE-DUR](docs/DISQUE-DUR.md), [USB](docs/USB.md) |
| Multimedia | [LECTEUR](docs/LECTEUR.md), [LECTEUR-VIDEO](docs/LECTEUR-VIDEO.md), [VIDEO](docs/VIDEO.md), [SON](docs/SON.md), [LECTEUR-RESEAU](docs/LECTEUR-RESEAU.md), [NAVIGATEUR](docs/NAVIGATEUR.md) |
| Games | [JEUX](docs/JEUX.md), [EMULATEURS](docs/EMULATEURS.md), [emulateurs/](emulateurs/LISEZMOI.md) |
| Network | [RESEAU](docs/RESEAU.md), [WIFI](docs/WIFI.md), [ESSAIS-A-DISTANCE](docs/ESSAIS-A-DISTANCE.md) |
| Processor, memory, programs | [COEURS](docs/COEURS.md), [MEMOIRE](docs/MEMOIRE.md), [PROTECTION](docs/PROTECTION.md), [EXCEPTIONS](docs/EXCEPTIONS.md), [PROGRAMMES](docs/PROGRAMMES.md) |
| Graphics chip | [PUCE-GRAPHIQUE](docs/PUCE-GRAPHIQUE.md), [3D](docs/3D.md), [PUCE-PROGRAMMES](docs/PUCE-PROGRAMMES.md) |
| Hardware and system | [MATERIEL](docs/MATERIEL.md), [FEUILLE-DE-ROUTE-MATERIEL](docs/FEUILLE-DE-ROUTE-MATERIEL.md), [ALIMENTATION](docs/ALIMENTATION.md), [SAUVEGARDE](docs/SAUVEGARDE.md) |
| Follow-up | [VALIDATION](docs/VALIDATION.md), [JALONS](docs/JALONS.md), [A-FAIRE](docs/A-FAIRE.md), [SUITE](docs/SUITE.md), [SOURCES](docs/SOURCES.md) |
| Developer kit | [sdk/README](sdk/README.md) (in English), [sdk/LISEZMOI](sdk/LISEZMOI.md) (in French) |

## History

Milestone by milestone: [docs/JALONS.md](docs/JALONS.md) (in French).

| Versions | What arrived |
| --- | --- |
| Before V1.0.0 (M1 to M124) | The bare kernel, the screen, USB, keys, controllers, the hard disk, discs, sound, cable then internal Wi-Fi networking, the six threads, program protection, 3D through the chip, the NAND backup |
| V1.0.0 to V1.18.0 | The sectioned interface, the small loader, 1080p, the sound player, music behind the menu, the developer kit |
| V1.19.0 to V1.36.0 | Video through FFmpeg and the chip, the web browser, the APP folder and the names Pulsar, Cinéma, Boussole, writing to the key, the Internet and time at start-up, settings in sub-menus, the Games section, the SMB network drive |
| V1.37.0 to V1.41.3 | A larger kit, a better network drive, video DVDs, the Wi-Fi module at USB high speed |
| V1.42.0 to V1.47.0 | Consolidation after a full review of the kernel: TCP (window, selective acknowledgements), Wi-Fi reception, hardened high-speed USB, watchdog, automatic recovery, key and hard disk |
| V1.48.0 to V1.51.1 | The graphics chip for programs; N64, Master System, Mega Drive and Game Boy games handed to their emulators; game cards; 21 languages |
| V1.52.0 to V1.54.1 | Themes (`APP\Themes`): background pictures, relief, Vitrine, Tuiles vivantes |
| V1.55.0 to V1.62.1 | Start-up: animated screen, Wi-Fi behind the menu, screen and access point remembered (menu in 6 s instead of 20); screen and sound consolidated |
| V1.63.0 to V1.71.0 | The interface drawn by the chip: slides, backgrounds, fades, chosen cards and rows, frosted glass; thirteen drawn themes |
| V1.72.0 | Settings › Emulators: buttons, size and smoothing of each console's picture |
| V1.73.0 | The PlayStation in the Games section, handed to PS1.XOA |
| V1.74.0 to V1.78.0 | **The Arc interface**: the arc of light by the chip, poster cards, "Resume", tabbed grids and sub-menus, the Guide button's panel, sounds, the weather |
| V1.79.0 and V1.80.x | Audio CDs through Pulsar, a disc announced by a window, CD titles (MusicBrainz), the games' pictures on their tiles |
| V1.81.0 | The small loader's screen and the switch-off animated |
| V1.82.0 and V1.82.1 | A whole CD copied under its album's and tracks' names; a real PlayStation CD started in PS1.XOA; a program always reads its files from its own key; **the emulators in this repository and in the USB archive** |
| V1.82.2 to V1.84.0 | The drive questioned for PlayStation CDs (a burned CD plays; an original is not seen by the console's drive) and the disc read ahead; **the PlayStation emulator at full speed** (its processor translated into the console's code, the picture shown without waiting for the screen), with its memory card, its saved state and its films; the first steps of the GameCube and the Xbox |
| V1.85.0 to V1.87.1 | Room in the kernel (`INTERFACE.DAT`), the pads' motors and pads of other makers; **real objects** on the cards and the Arc's tiles, Arc as the theme to start with; **the key tidied into one `XENONOS` folder** (the Windows tool tidies an old key) and the system files hidden; **the update through the Internet**, signed (System › Mise à jour, [MISE-A-JOUR.md](docs/MISE-A-JOUR.md)) |
| V1.88.0 | **The radio of the web** (Multimedia › Radio: your list and the free radio-browser.info directory, MP3 and AAC, [RADIO.md](docs/RADIO.md)); B in Pulsar keeps the music playing behind the menu, the guide button pauses, skips and moves 10 s |

## How it is made

XenonOS is developed with an AI programming assistant. The author decides
what is done and in what order, tries every version on the console and reads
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
- [MusicBrainz](https://musicbrainz.org) for CD titles, and
  [Open-Meteo](https://open-meteo.com) (CC BY 4.0) for the weather.
- The emulators in [`emulateurs/`](emulateurs/LISEZMOI.md) build on:
  - [SMS Plus GX](https://github.com/libretro/smsplus-gx);
  - [Mednafen](https://mednafen.github.io)'s Mega Drive module (after
    Charles MacDonald's Genesis Plus), its 68000 and Fuse's Z80;
  - Aaron Giles' [ymfm](https://github.com/aaronsgiles/ymfm);
  - Lawrence Sebald's CrabEmu PSG;
  - Sindre Aamås' [Gambatte](https://github.com/libretro/gambatte-libretro)
    (libretro's version).

  Their licences: [emulateurs/LISEZMOI.md](emulateurs/LISEZMOI.md).
- Public specifications, including USB (OHCI, EHCI, mass storage, HID), FAT,
  ISO 9660, UDF, HFS Plus, ATA, MMC (READ CD), IEEE 802.11, TCP (RFC 2018
  among them), and `MS-SMB2` and `MS-NLMP` published by Microsoft for the
  network drive. For the emulators written here: the
  [psx-spx](https://psx-spx.consoledev.net) description of the PlayStation; for
  the GameCube, IBM's public PowerPC 750CL manual, YAGCD and
  [WiiBrew](https://wiibrew.org); for the Xbox, Intel's manuals and the
  [xboxdevwiki](https://xboxdevwiki.net) pages on its kernel, XBE, XDVDFS and
  EEPROM.

Licences and details: [THIRD_PARTY.md](THIRD_PARTY.md).

## Licence

GPL-2.0, see [LICENSE](LICENSE). The emulators too; files taken from other
projects keep their licence and authors.

Xbox and Xbox 360 are trademarks of Microsoft. Nintendo, NES, Super
Nintendo, Nintendo 64, GameCube, Game Boy, Sega, Master System, Mega Drive, Sony,
PlayStation and the other names and logos that appear belong to their
owners. This project is neither affiliated with nor endorsed by Microsoft or
any of them.
