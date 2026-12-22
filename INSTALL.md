# Installing XenonOS

*Version française : [docs/INSTALLATION.md](docs/INSTALLATION.md).*

This guide installs the ready-made files of a release
(`XenonOS-vX.Y.Z-USB.zip`, on the
[Releases page](https://github.com/ulrikadam/XenonOS/releases)). Nothing
needs to be compiled. To build the files yourself instead, see
[Building](README.md#building).

> XenonOS is a hobby project. It writes nothing to the console's flash
> (NAND), eFuses or firmware, and it cannot run Xbox 360 games. You use it
> at your own risk.

## What you need

- **An Xbox 360 that can already start XeLL**, for example through a
  software exploit chain such as ABadAvatar / BadUpdate → FreeMyXe → XeLL
  on dashboard 17559, or a hardware-modified console. **XenonOS contains no
  exploit**: getting XeLL to start is outside this project.
- Tried on Xbox 360 S consoles ("Trinity" and "Corona" boards). Other models
  are untested; the Wi-Fi driver is for the Slim's internal module.
- A **USB key formatted in FAT32** (the one your exploit chain already uses
  is fine).
- A **wireless Xbox 360 controller** (wired ones and a USB keyboard or mouse
  work too).

## The easiest way: the key tool for Windows

Since V1.84.0 each release also has `XenonOS-Cle-vX.Y.Z.exe`, a small
Windows program with all of that release's files inside. Plug in the key,
start the program, pick the key and press **Prepare the key**
(« Préparer la clé »). It:

- copies the kernel (way 1 below, or way 2 with the small loader), the
  `APP` folder and, if you want, the sample files;
- adds the empty `.SAV` files **only where you have none**: your settings,
  networks and saves are never replaced;
- creates empty `Games\Emulator\<maker>\<console>`, `Audio`, `Video` and
  `Pictures` folders if you tick it;
- keeps a `xenon.elf` that is not XenonOS's under the name
  `xenon-ancien.elf` instead of overwriting it;
- reads every written file back and checks it against its SHA-256;
- **updates** a key that already has an older XenonOS: only changed files
  are rewritten, and it picks the small loader by itself when the key has
  `NOYAU.ELF`;
- ends with a list of what it cannot bring and is still missing: the
  start-up chain, the PlayStation BIOS, your games.

Without the box below it **never deletes** anything: it does not touch
`BadUpdatePayload`, `FreeMyXe.ini`, `Content` or your games.

**Formatting.** XenonOS only reads FAT32. A key that is not FAT32 gets the
box **Format the key first** ticked (you can also tick it yourself, for a
new key). Formatting **erases everything on the key**, the start-up chain
included: the tool says so and asks for a yes, a second time when the key
already holds XenonOS, `.SAV` files or a start-up chain. Windows then asks
for administrator permission, for this step only. The tool makes one FAT32
partition named XENONOS, of any size up to 2 TB (Windows itself stops at
32 GB), then copies XenonOS. It refuses a disk that is not a removable USB
key, the Windows disk, and a key with several partitions. It **brings no
exploit**: the start-up chain (for example
ABadAvatar / BadUpdate / FreeMyXe) is yours to add, and the tool tells you
whether it found one on the key. Way 3 (without XeLL's blue screen) stays
manual, as described below.

The program is not signed, so Windows SmartScreen may warn about it the
first time ("Windows protected your PC" → "More info" → "Run anyway").
Check its SHA-256 against the one in the release notes before running it.
Its source is in `scripts/cle_usb/`; `python scripts/cle_usb/construire.py
<the USB zip>` builds it again with Zig.

## What is in the zip

| File | What it is | Where it goes |
| --- | --- | --- |
| `xenon.elf` | XenonOS itself (the kernel) | root of the key (way 1), or renamed `NOYAU.ELF` (ways 2 and 3) |
| `xenon-loader.elf` | XenonOS's small loader: it reads `NOYAU.ELF` from the key and starts it | renamed `xenon.elf` (ways 2 and 3) |
| The `APP` folder | Since V1.22.0, every program, with the files each reads beside it; the **Programmes** tab finds them by itself, with their pictograms | copy the whole folder to the root of the key |
| `APP/PULSAR.XOA` | **Pulsar**, the sound player (MP3, AAC/M4A, FLAC, Ogg Vorbis, AIFF, WAV); `LECTEUR.XOA` before V1.22.0 | in `APP` |
| `APP/CINEMA.XOA` | **Cinéma**, the video player (MP4, MKV, WebM, AVI, MOV, MPG, TS); `VIDEO.XOA` before V1.22.0 | in `APP` |
| `DEMO.MP4` | A short sample film (a test pattern and a tone, made with FFmpeg) | anywhere on the key |
| The `APP/Emulator` folder | Since V1.82.1, the six emulators, each in the folder where the kernel looks for it: `NES/XNES.XOA`, `SNES/XSNES.XOA`, `Mastersystem/SMS.XOA`, `Megadrive/MD.XOA`, `gb/GB.XOA`, `gbc/GB.XOA`, `PS1/PS1.XOA`; since V1.84.0, the first steps of the GameCube and Xbox emulators, `Gamecube/GC.XOA` and `XBOX Original/XBOX.XOA` (they run no game yet); small original demos beside most of them, and `LISEZMOI.txt`; their sources are in the repository's `emulateurs/` folder | in `APP` (already there) |
| The `APP/Langues` and `APP/Themes` folders | The interface's 21 languages (one file each) and the fourteen themes (one folder each) | in `APP` (already there) |
| `APP/BOUSSOLE.XOA` | **Boussole**, the light web browser (text, PNG and JPEG pictures, forms, no scripts); `NAVIGUE.XOA` before V1.22.0; for https sites it wants `CACERT.PEM` beside it (docs/NAVIGATEUR.md) | in `APP` |
| `APP/CACERT.PEM` | The certificate authorities the browser trusts: Mozilla's list as curl publishes it (3 December 2026, 113 authorities, MPL 2.0) | in `APP`, beside `BOUSSOLE.XOA` |
| `APP/BONJOUR.XOA`, `COMETE.XOA`, `CUBE3D.XOA`, `GARDE.XOA`, `TACHES.XOA`, `CHRONO.XOA` | Sample programs (`COMETE` is a small game, `CUBE3D` turns a 3D cube), with what they read: `LISEZMOI.TXT` (Bonjour), `ETOILE.BMP` and `TETE.BMP` (Comète), `LIVRE.TXT` (Chrono) | in `APP` |
| `GAMME.*`, `MIRE.*`, `LIVRE.TXT` | Sample sounds, pictures and a text | anywhere on the key |
| `COMETE.SAV`, `REGLAGES.SAV`, `WIFI.SAV`, `CINEMA.SAV`, `NAS.SAV` | Blank save files (512 zero bytes): the game's record, the interface's settings, the remembered Wi-Fi networks, where each film was left, the network drive (V1.36.0) | root of the key, **only if the key has none yet** |
| `CLES.SAV`, `NAND.SAV` | Blank files for the optional backup of the console's keys and NAND | root of the key, only if you want that backup |
| `xenon-crashtest.elf` | A build that faults on purpose, to test the error screen | **not** for normal use |
| `INSTALL.txt`, `INSTALLATION.txt`, `GUIDE.txt`, `THIRD_PARTY.txt`, `LICENSE.txt`, `SHA256SUMS.txt` | This guide, the trial notes, the licences, the files' checksums | not needed on the key |

Since V1.31.0 XenonOS can write to the key: copy, move, rename, delete,
and keep games' saved states. But it does not create its own settings
files: it only rewrites a `.SAV` file that already exists. That is why the
blank files are provided. **Never overwrite a `.SAV` file you already
have** (your record, your settings, your remembered networks).

## Three ways to start it

### Way 1: XeLL starts XenonOS (the simplest)

1. Copy `xenon.elf` to the **root** of the key. Keep a copy of any
   `xenon.elf` that was already there.
2. Copy the `APP` folder (the programs) and the sample files you want. Keep your `.SAV` files at the
   root: since V1.22.0 a program of `APP` looks for its save beside it, then at the root of the key.
3. Start your chain up to XeLL. XeLL shows its blue screen, finds
   `xenon.elf` and starts XenonOS.

XeLL's blue screen shows the console's keys and serial numbers: never
photograph it for others, never publish it.

### Way 2: XenonOS's small loader (same blue screen)

1. Rename the kit's `xenon.elf` to **`NOYAU.ELF`** and copy it to the root.
2. Rename `xenon-loader.elf` to **`xenon.elf`** and copy it to the root.
3. Start your chain. XeLL starts the loader, which shows the XenonOS logo
   with "CHARGEMENT", reads `NOYAU.ELF` and starts it. XeLL does not know
   the name `NOYAU.ELF`: if the XenonOS menu appears, the loader did its
   job.

This way only prepares way 3.

### Way 3: without XeLL's blue screen (FreeMyXe 1.2.1 only)

FreeMyXe starts a 256 KiB image, `BadUpdatePayload/xell-2f.bin`: XeLL's
first stage, then XeLL's blue screen. XenonOS can make a copy of that image
where the blue screen is replaced by its small loader; the first 16 KiB of
your original are kept byte for byte.

1. Get the source code of the same release (Source code zip on the release
   page) and Python 3.11 or later on a Windows PC.
2. Put the kit's `xenon-loader.elf` into a folder `build/` of the source
   tree, or build it yourself with `python scripts/build.py`.
3. Copy **your own** `xell-2f.bin` from the key to the PC and **keep this
   original safe**: it is your way back.
4. Run `python scripts/xell_image.py path\to\xell-2f.bin`. It checks the
   original (it must be FreeMyXe 1.2.1's) and writes
   `build/xell-xenonos.bin`; nothing is written if a check fails.
5. Put `build/xell-xenonos.bin` on the key as
   `BadUpdatePayload/xell-2f.bin`, with `NOYAU.ELF` and `xenon.elf` as in
   way 2. Change nothing else in `BadUpdatePayload`.
6. Start your chain: the dashboard's picture freezes a moment, black, then
   the XenonOS logo and its menu. No blue screen.

To go back to XeLL: copy your original `xell-2f.bin` back.

## Before every start

- **Unplug the network cable and turn the console's Wi-Fi off before
  starting the exploit chain**, as its authors advise (the exploit runs on
  the dashboard). Plug the cable again once XenonOS is on screen: XenonOS
  never talks to Xbox Live.
- No flash image (`updflash.bin`, `updxell.bin`) and no `$SystemUpdate`
  folder may be on any storage XeLL can see.

## First steps

| Button | In the menu |
| --- | --- |
| LB / RB | previous / next section (Home, Programs, Games, Multimedia, Files, Settings, System) |
| D-pad or left stick | previous / next card |
| A | open |
| B | back (one press brings you back to the section) |
| Guide | its panel: resume, back home, volume, screen off, quit the program, switch the console off |

The interface is in French until you choose another language in Settings ›
Language and region (21 others, in `APP\Langues`). A few places to start:

- **Programs**: the `.XOA` programs of the key's `APP` folder (then those at
  its root), each with its icon and name.
- **Games**: put your games in `Games\Emulator\<maker>\<console>\`, the
  console's folder named `NES`, `SNES`, `MASTERSYSTEM`, `MEGADRIVE`, `GB`,
  `GBC`, `PS1`, `GAMECUBE` or `XBOX ORIGINAL`; A on a game starts it in its
  emulator. For the
  PlayStation, put your own console's BIOS beside
  `APP\Emulator\PS1\PS1.XOA` (for instance `SCPH5502.BIN`): it is not
  provided.
- **Files › USB key**: your files; **A** on a picture shows it, on a
  sound opens the sound player, on a text reads it.
- **Settings › Network › Wi-Fi networks** (or the Home section's Wi-Fi card): join your WPA2 network with the on-screen
  keyboard (**Y** remembers it for the next start, in `WIFI.SAV`).
- **Settings**: language, time zone and the weather's place, theme, sound,
  emulators, resolution (720p or 1080p, kept for the next start; way back:
  hold **LB + RB + B** for three seconds).
- **System › Switch off**, or the Guide button's panel: switch the console
  off.

More details: [README.md](README.md) and the French documentation in
[`docs/`](docs).

## Good to know

- `NAS.SAV` (V1.36.0) keeps the network drives' addresses, shares, users and
  password-equivalent hashes (NTOWFv2, not the passwords; four drives since
  V1.38.0) **unencrypted**: anyone who reads the key can open those shares
  as those users. Prefer a read-only
  account on the NAS for the console.
- `WIFI.SAV` keeps your networks' derived keys **unencrypted**: anyone who
  reads the key can join them. Settings › Network › "Forget the Wi-Fi networks" clears it.
- After the optional backup (Réglages › Avancé › Sauvegarde), `CLES.SAV`
  and `NAND.SAV` hold your console's secrets: **never share or publish
  them**.
- After writing to the internal hard disk, wait 30 seconds before switching
  the console off.
- Removing XenonOS: delete `xenon.elf`, `NOYAU.ELF` and the `APP` folder
  (and put your original `xell-2f.bin` back if you used way 3).
