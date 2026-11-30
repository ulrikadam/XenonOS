# XenonOS

**An independent bare-metal operating system kernel for the Xbox 360, written
from scratch in C and PowerPC assembly — with a working driver for the
console's internal Wi-Fi module.**

No Linux, no Microsoft code, no SDK, no libxenon linked in. XenonOS is loaded
by [XeLL](https://github.com/Free60Project/xell-reloaded) as `xenon.elf` and
then runs alone on the machine.

*Version française : [README.fr.md](README.fr.md). The detailed documentation
in [`docs/`](docs) is in French.*

> **Status: hobby project / technical challenge.** It has been run on two
> consoles (Xbox 360 S "Trinity" and "Corona" boards). It is not a replacement for Linux or
> for the original system, and it cannot run Xbox 360 games.

![Graphical launcher (PC simulation)](docs/images/lanceur.png)

*All images on this page are produced by the real kernel code compiled for a
PC and drawn into a simulated framebuffer. They are **not** photographs of a
console.*

## What it does

| Area | What works on real hardware |
| --- | --- |
| Boot | Loaded by XeLL, takes over the Xenon CPU in real mode, fatal exception screen |
| CPU threads | All six hardware threads enter the kernel; the five secondary ones run test calculations on request (no scheduler yet). Temperatures read from the system management controller |
| Display | Text console and pixel graphics in the framebuffer left by XeLL (no GPU acceleration) |
| USB (OHCI) | Device enumeration, Xbox 360 wireless controller through the internal receiver |
| Storage | USB mass storage, FAT32, read-only file browser |
| Disc drive | Read-only: data CDs (ISO 9660, Joliet names) from the console's own drive, in the file browser. No game discs |
| Programs | Loads and runs small programs (`.XOA`) from the USB key; sample game included |
| Sound | Square-wave notes through the console's audio controller |
| Pictures | BMP viewer |
| Saves | Rewrites one pre-existing 512-byte `.SAV` file, nothing else |
| Ethernet | Kernel log to a PC and remote commands over UDP |
| **Wi-Fi** | **Internal Marvell 88W8786U module: firmware start, passive scan, WPA2-PSK (CCMP) handshake, DHCP, ARP/ping, log and commands over Wi-Fi, remembered networks with reconnection at power-on** |

Milestone by milestone, with what was actually observed on the console:
[docs/JALONS.md](docs/JALONS.md) and [docs/VALIDATION.md](docs/VALIDATION.md).

| Wi-Fi networks heard | On-screen keyboard | Connection |
| --- | --- | --- |
| ![Network list](docs/images/reseaux-wifi.png) | ![Keyboard](docs/images/clavier.png) | ![Connection result](docs/images/connexion-wifi.png) |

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
5. DHCP, ARP and ping; the link stays up and is served without blocking the
   kernel.

Details, sources and limits: [docs/WIFI.md](docs/WIFI.md).

## Requirements

- An Xbox 360 on which **you can already start XeLL** (for example through a
  software exploit chain such as BadUpdate → FreeMyXe → XeLL on dashboard
  17559, or a hardware-modified console). XenonOS contains **no exploit** and
  no system update; getting XeLL to run is outside this project.
- Tested only on an Xbox 360 S "Trinity". Other models are untested; the
  Wi-Fi driver targets the Slim's internal module.
- A FAT32 USB key.
- A wireless Xbox 360 controller.
- To build: Windows x64 and Python 3.11+ (the build downloads its own
  compiler; nothing is installed system-wide).

## Build

```powershell
python scripts/bootstrap.py   # once: downloads Zig 0.14.1 (its bundled Clang/LLD is the compiler), checks its SHA-256
python scripts/build.py       # builds build/xenon.elf, the sample programs and assets
python -m unittest discover -s tests -v
```

The build produces:

- `build/xenon.elf` — the kernel;
- `build/BONJOUR.XOA`, `build/COMETE.XOA` — sample programs;
- `build/*.BMP` — sample pictures; `build/COMETE.SAV`, `build/WIFI.SAV` —
  blank save files (512 zero bytes);
- `build/xenon-crashtest.elf` — a build that faults on purpose, to test the
  exception screen. Not the normal kernel.

## Install and run

1. Check that XeLL alone starts and shows its screen on your console.
2. Copy to the **root of the FAT32 key**: `xenon.elf`, and optionally the
   `.XOA` programs, the `.BMP` pictures and the blank `.SAV` files. Keep a
   copy of any `xenon.elf` already there.
3. Make sure no flash image (`updflash.bin`, `updxell.bin`) and no
   `$SystemUpdate` folder is on any storage XeLL can see.
4. Plug the key in and start your chain up to XeLL. XeLL finds `xenon.elf`
   and starts it: a dark blue screen with `XENONOS` in the top left corner.
5. Switch the controller on (guide button). Use the d-pad and **A**.
6. To leave: "ETEINDRE LA CONSOLE" in the menu, or the power button.

Step-by-step trial notes for every milestone: [docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

### Connecting to Wi-Fi

1. Menu **RESEAUX WIFI**, **A**, **A**: the kernel starts the module's
   firmware and listens for networks.
2. Put the cursor on your network, **A**: an on-screen keyboard opens.
   **Y** switches between small letters, capitals and signs (the built-in
   font has capitals only: small letters are drawn in white, capitals in
   colour). **START** validates.
3. The result page shows the association, the handshake, the keys and the
   address obtained. **Y** remembers the network for the next power-on.

Only WPA2-Personal networks using AES (CCMP) with a visible name are
supported.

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
```

See [docs/RESEAU.md](docs/RESEAU.md).

## Safety and privacy by design

- **No NAND, eFuse or firmware write.** The kernel has no code for it.
- **One kind of storage write only**: the contents of an existing 512-byte
  `.SAV` file. No file is ever created, deleted or resized; the FAT, the
  directory entries and the boot sector cannot be reached.
- **The scan is passive.** The module transmits only to join a network you
  selected, or one you chose to remember.
- **The passphrase is typed on the console and never stored.** Screens
  showing it, or the names of neighbouring networks, are never sent over the
  network.
- **Remembered networks** are kept in `WIFI.SAV` on the key as name + derived
  master key, **unencrypted**: anyone who reads the key can join those
  networks. Use "OUBLIER LES RESEAUX WIFI" before lending the key.
- **No traffic leaves the local network**: no DNS, no TCP.
- The remote commands have no password: any machine on the same network can
  send them. They can do what the controller can do, including powering off.
- The crypto code is **not** hardened against timing attacks. It is meant to
  join your own home network, not to be reused as a library.

## How it is tested

The same C files are compiled for Windows x64 and run against simulators
written in Python: OHCI/EHCI controllers, a FAT32 key, the audio and Ethernet
controllers, the Wi-Fi module, and a WPA2 access point implemented
independently of the kernel (`tests/wpa_ap.py`), and a disc drive with its
ISO 9660 images (`tests/dvd_sim.py`). 406 tests.

This proves the logic, not the hardware: PC tests cannot prove PowerPC
execution, and a simulated device only behaves as it was assumed to.
[docs/VALIDATION.md](docs/VALIDATION.md) therefore keeps two separate records
for every milestone: what the PC tests cover, and what was observed on the
console.

## Source layout

| Path | Contents |
| --- | --- |
| `arch/powerpc/` | Entry code, exception vectors, MMIO accessors, linker script |
| `kernel/` | The kernel: console, USB, FAT, programs, sound, network, Wi-Fi, crypto |
| `include/` | Headers; `xo_app.h` is the interface offered to programs |
| `apps/` | Sample programs (`bonjour`, `comete`) |
| `scripts/` | Build, asset generation, PC-side log tool, documentation images |
| `tests/` | Tests and hardware simulators |
| `docs/` | Documentation (French) |

## Known limits

- The kernel itself runs on one hardware thread; the other five only run a
  test calculation ([docs/COEURS.md](docs/COEURS.md)). No multitasking, no
  memory protection: a loaded program has every right.
- Fan speed and voltages are neither read nor driven: the console's own
  controller keeps managing the fans.
- No GPU acceleration, no TCP/IP beyond ARP, ICMP echo, UDP and DHCP.
- No internal hard disk or keyboard support. The disc drive reads data discs
  only (tested with one CD; no game discs, no UDF-only DVDs).
- Wi-Fi: group-key renewal and DHCP lease renewal are not handled, so a link
  may degrade after some hours; a few log lines are still lost over Wi-Fi.
- One controller, one console model tested.

## Credits and sources

- [libxenon](https://github.com/Free60Project/libxenon) and
  [XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60):
  hardware addresses and register sequences were checked against, or taken
  from, libxenon. See [THIRD_PARTY.md](THIRD_PARTY.md).
- [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi):
  the start sequence of the Wi-Fi module.
- The Linux `mwifiex` driver: message formats of the firmware.
- Public specifications: OpenHCI 1.0a, EHCI 1.0, USB mass storage bulk-only,
  FAT, IEEE 802.11, FIPS 180/197, RFC 2104, 2131, 3394, 8018.

This project was developed with the help of an AI coding assistant, under the
direction of its author, who ran every trial on the console.

## License

GPL-2.0 — see [LICENSE](LICENSE). Third-party notices: [THIRD_PARTY.md](THIRD_PARTY.md).

Xbox and Xbox 360 are trademarks of Microsoft. This project is not affiliated
with or endorsed by Microsoft.
