# XenonOS

A small operating system for the Xbox 360, started by XeLL, written in C
and PowerPC assembly. It has its own interface (720p or 1080p), reads USB
keys, the internal hard disk and discs, plays music and video, joins Wi-Fi
networks and runs its own `.XOA` programs. No Linux, no Microsoft code or
SDK, no libxenon linked in.

*Version française : [README.fr.md](README.fr.md). The interface and the
detailed documentation in [`docs/`](docs) are in French.*

> **Status: hobby project, V1.37.0 (9 December 2026).** It runs on the
> author's two Xbox 360 S consoles ("Trinity" and "Corona" boards); other
> models are untested. It does not replace the console's own system, it
> cannot run Xbox 360 games, and it contains no exploit: the console must
> already be able to start XeLL. Ready-made files are on the
> [Releases page](https://github.com/ulrikadam/XenonOS/releases); see
> [INSTALL.md](INSTALL.md).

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

## What it does

Unless marked *PC only*, each line was seen working on the console. What
was observed, version by version: [docs/VALIDATION.md](docs/VALIDATION.md)
(French).

| Area | What works |
| --- | --- |
| Start-up | Started by XeLL as `xenon.elf`, or by its own small loader in place of XeLL's blue screen on a FreeMyXe console ([DEMARRAGE-SANS-XELL.md](docs/DEMARRAGE-SANS-XELL.md)); a logo and a progress bar; the screen, the HDMI sound and the disk controllers prepared as XeLL does |
| Interface | Seven sections (Accueil, Programmes, Jeux, Multimédia, Fichiers, Réglages, Système), 720p or 1080p, drawn by six threads and shown by the graphics chip; pad, USB keyboard (seven layouts) and mouse; settings kept on the key ([INTERFACE.md](docs/INTERFACE.md)) |
| Files | USB keys (FAT32, high speed, about 13 MB/s read), the internal hard disk (FATX), data discs (ISO 9660, Joliet, HFS; UDF *PC only*), audio CDs; pictures (BMP, PNG, JPEG), texts; on the key and inside one hard disk folder: copy, move, rename, delete, new folder ([FICHIERS.md](docs/FICHIERS.md)) |
| Network drive | *New in V1.36.0, not tried on a real NAS yet*: a shared folder of a NAS or a PC over SMB 2.0.2 / 2.1, read only, in the file browser and for the players ([LECTEUR-RESEAU.md](docs/LECTEUR-RESEAU.md)) |
| Sound | Analogue and HDMI at 48 kHz; **Pulsar** plays MP3, AAC, FLAC, Ogg Vorbis, AIFF and WAV, with album art and the folder's songs in a row, and keeps playing behind the menu ([LECTEUR.md](docs/LECTEUR.md)) |
| Video | **Cinéma** plays MP4, MKV, WebM, AVI, MOV, MPG and TS through FFmpeg; 720p H.264 measured at 23 to 25 pictures a second once a film has started, with a lighter decoding; it offers to resume a film where it was left ([LECTEUR-VIDEO.md](docs/LECTEUR-VIDEO.md)) |
| Web | **Boussole** shows the text, links, pictures and forms of web pages over http and https (BearSSL, certificates checked); no style sheets, no scripts; *PC only* so far ([NAVIGATEUR.md](docs/NAVIGATEUR.md)) |
| Games | The Jeux section lists what you put in your key's `Games` folder and hands a game to an emulator program you also put there. **XenonOS includes no game, no ROM and no emulator** ([JEUX.md](docs/JEUX.md)) |
| Network | Ethernet and the console's internal Wi-Fi module (WPA2-Personal, remembered networks joined at start-up); the time taken from the Internet; a log and remote commands for a PC on the same network ([RESEAU.md](docs/RESEAU.md), [WIFI.md](docs/WIFI.md)) |
| Processor and memory | Six hardware threads with a job dispatcher, interrupts, address translation; programs run without rights on another thread, see only their own memory and are checked on every request ([COEURS.md](docs/COEURS.md), [PROTECTION.md](docs/PROTECTION.md)) |
| Graphics chip | Shows the interface and the films; draws 3D through libxenon's own code, carried over unchanged ([3D.md](docs/3D.md)) |
| System | Temperatures, the power button, the remote control and the tray read from the system controller; an optional backup that **reads** the console's keys and NAND to the key ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |

About the Wi-Fi driver: as far as the author knows, there was no bare-metal
driver for the Xbox 360 S internal module (USB `045E:0765`). This one was
written from the published Linux patch
([Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi))
and the message formats of Linux's `mwifiex`, with its own WPA2 handshake.

## Install

1. You need an Xbox 360 that can already start XeLL (for example
   ABadAvatar / BadUpdate → FreeMyXe → XeLL on dashboard 17559, or a
   hardware-modified console).
2. From the release's `XenonOS-v1.37.0-USB.zip`, copy `xenon.elf` and the
   `APP` folder to the root of a FAT32 USB key, with the blank `.SAV` files
   your key does not have yet. Never overwrite a `.SAV` you already have.
3. Unplug the network cable and turn Wi-Fi off before running the exploit
   chain, as its authors advise.
4. Start XeLL: it starts XenonOS.

Details, the small loader and the start without XeLL's blue screen:
[INSTALL.md](INSTALL.md).

## Using it

LB / RB change section, the D-pad or the stick moves, A opens, B goes back;
X, Y and START do what the bottom bar of each page says. The guide button
over a program opens its panel (keep it open behind the menu, pause the
music, close it). Step-by-step notes for each version (French):
[docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

## Write your own programs

A `.XOA` program is plain C that receives a table of services from the
kernel: text, drawing, pads and mouse, time, files, sound, pictures, a save,
memory, 3D, threads, TCP connections. The developer kit
(`XenonOS-SDK-v1.37.0.zip` in the release, or [`sdk/`](sdk/)) builds one
without building XenonOS, on Windows, Linux or macOS, with Python 3.8 or
later; it fetches its own compiler (Zig 0.14.1) and checks its SHA-256.
Since V1.37.0 it also has a small library (libxo: drawing, text, the pad,
sound, pictures, a save), templates (a game, a tool, 3D, sound, network), a
simulator that runs a program on the PC in a window, tools for pictures,
pictograms and sounds, and the line of the code where a program crashed.
Guide: [sdk/README.md](sdk/README.md).

## Build from source

Windows x64 and Python 3.11 or later. The build fetches Zig 0.14.1 and
checks it; nothing is installed system-wide.

```powershell
python scripts/bootstrap.py           # once: Zig 0.14.1
python scripts/build.py               # kernel, loader, programs, sample files, in build/
python scripts/tests_paralleles.py    # the PC tests
```

## Safety and privacy

- **Never written**: the NAND, the eFuses, any firmware. The disc drive is
  read only. The hard disk is written only inside its folder `XENONOS`,
  after a confirmation on screen.
- **On the USB key**, the file commands never touch the kernel, the loader,
  `FreeMyXe.ini`, `BadUpdatePayload`, `Content` or a `.SAV` file; saves are
  rewritten in place.
- **The network drive** is only ever opened with the right to read, and only
  at an address of the home network.
- **The Internet** opens at start-up unless Réglages › Réseau › Internet au
  démarrage says no. The kernel itself asks for two names only (the time
  server and gnudb); a program started from the key may then reach public
  addresses, so only start programs you trust. Nothing listens for incoming
  connections.
- **Secrets on the key**: `WIFI.SAV` and `NAS.SAV` hold what is needed to
  join your networks or open your share, unencrypted; after a backup,
  `CLES.SAV` and `NAND.SAV` hold your console's keys. Never share them.
- **Remote commands** are closed at every start and opened from the pad
  only. The log never names your files.
- The cryptography is not hardened against timing attacks.

## How it is tested

The same C files are compiled for a PC and run against simulators written in
Python (USB controllers, keys, pads, the Wi-Fi module and a WPA2 access
point, the audio and Ethernet controllers, disc and hard disk images, a NAS)
and against libxenon's own code for word-for-word comparisons: 1 928 tests.
Rules are also taken out one at a time on purpose, and each must be noticed.
This checks the logic, not the hardware: each version is then tried on the
console, and [docs/VALIDATION.md](docs/VALIDATION.md) keeps the two records
apart.

## Known limits

- No Xbox 360 games, no Xbox Live, no game discs.
- The interface and the documentation are in French only.
- Video: the first seconds of a film can drop pictures; VP9, HEVC, AV1 and
  WMV are refused. Opus and WMA sound are not played.
- The web browser has no style sheets and no scripts.
- The network drive needs its address and share typed by hand, speaks
  SMB 2 only and reads files of up to 4 GB.
- Writing to the USB key is slow.
- Wi-Fi: WPA2-Personal (AES) networks with a visible name; joining at
  start-up delays the menu by a few seconds.
- The console's own clock is never set; fans and voltages are left to the
  console's controller.

What comes next is in [docs/A-FAIRE.md](docs/A-FAIRE.md) (French).

## How it is made

XenonOS is developed with an AI coding assistant. The author decides what is
built and in which order, tries each version on the console and reads its
logs; the assistant writes most of the code, the tests and the
documentation. Nothing is described as working on the console unless it was
seen there.

## Credits

- [libxenon](https://github.com/Free60Project/libxenon) and
  [XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60):
  hardware addresses and sequences; the 3D, screen set-up and
  address-translation code carried over unchanged.
- [linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi)
  and Linux's `mwifiex`: the Wi-Fi module's start and messages.
- [FFmpeg](https://ffmpeg.org) 9.1 (LGPL-2.1), [BearSSL](https://bearssl.org)
  0.6 (MIT), [minimp3](https://github.com/lieff/minimp3) and
  [minimp4](https://github.com/lieff/minimp4) (CC0),
  [dr_flac](https://github.com/mackron/dr_libs),
  [stb_vorbis](https://github.com/nothings/stb),
  [faad2](https://github.com/knik0/faad2) (GPL-2.0 or later; "Code from FAAD2
  is copyright (c) Nero AG, www.nero.com"), Mozilla's certificate list
  (MPL 2.0), the Aileron typeface by Sora Sagano (CC0).
- Public specifications, among them USB (OHCI, EHCI, mass storage, HID),
  FAT, ISO 9660, UDF, HFS Plus, ATA, IEEE 802.11, and Microsoft's published
  `MS-SMB2` and `MS-NLMP` for the network drive.

Licences and details: [THIRD_PARTY.md](THIRD_PARTY.md).

## License

GPL-2.0, see [LICENSE](LICENSE).

Xbox and Xbox 360 are trademarks of Microsoft. Other names and logos that
appear belong to their owners. This project is not affiliated with or
endorsed by Microsoft or any of them.
