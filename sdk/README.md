# XenonOS developer kit: writing `.XOA` programs

*En français : [LISEZMOI.md](LISEZMOI.md).*

A `.XOA` file is a program for [XenonOS](https://github.com/ulrikadam/XenonOS),
loaded from the USB key and started from the console's menu. It is written in
C, gets a table of **services** from the kernel (screen, pads, time, files,
drawing, sound, pictures, saves, memory, 3D, threads), and runs **without
rights**: it sees its own memory and nothing else, and the kernel checks
everything it asks for.

This kit holds everything needed to build one **without building XenonOS
itself**: the headers, the link scripts, a small tool (`xoa.py`), a template
and six examples. It builds a program exactly as the XenonOS build does: the
same source gives the same bytes.

- [1. What you need](#1-what-you-need)
- [2. Install the kit](#2-install-the-kit)
- [3. Your first program, step by step](#3-your-first-program-step-by-step)
- [4. How a program is made](#4-how-a-program-is-made)
- [5. The services, family by family](#5-the-services-family-by-family)
- [6. Rules of the road (no C library, memory, numbers)](#6-rules-of-the-road)
- [7. Bigger programs: several files, your own C library, code of others](#7-bigger-programs)
- [8. When something goes wrong](#8-when-something-goes-wrong)
- [9. The examples](#9-the-examples)
- [10. The tool's commands](#10-the-tools-commands)
- [11. Inside the XenonOS sources](#11-inside-the-xenonos-sources)
- [12. Licence](#12-licence)

## 1. What you need

| | |
| --- | --- |
| A PC | Windows (x86-64 or Arm), Linux (x86-64 or Arm64) or macOS (Intel or Apple silicon) |
| Python 3.8 or later | [python.org](https://www.python.org/downloads/); on Windows, tick "Add python.exe to PATH" when installing. Nothing else to install with it |
| The compiler, Zig 0.14.1 | fetched by the kit itself, once (section 2): 45 to 82 MB to download, about 330 MB once unpacked, kept inside the kit's folder |
| An Xbox 360 that starts XenonOS | see the release's `INSTALL.txt`; services version 12 needs XenonOS V1.17.0 or later |
| A USB key | the one XenonOS starts from (FAT32) |

No Xbox SDK, no libxenon, no C library: a program only talks to the kernel.

## 2. Install the kit

1. Unzip `XenonOS-SDK-v1.36.0.zip` anywhere. Open a terminal in the folder
   `XenonOS-SDK-v1.36.0` (on Windows: in the Explorer, *File › Open Windows
   PowerShell*, or type `powershell` in the address bar).
2. Fetch the compiler:

   ```
   python xoa.py zig
   ```

   It downloads the official archive of Zig 0.14.1 from ziglang.org for your
   system, checks its SHA-256 against the one written in `xoa.py`, and only
   then unpacks it into the kit's `zig/` folder. Nothing is installed
   anywhere else: deleting the kit's folder takes it all away.

On Linux and macOS, write `python3` instead of `python`. On Windows, `py`
works too.

Already have Zig 0.14.1, or another system? Give its path with
`--zig /path/to/zig`, or set the environment variable `XENONOS_ZIG`; a `zig`
found on the `PATH` is used too. Another version of Zig will probably work,
but the tool warns you: XenonOS is built with 0.14.1, and only that version
is sure to give the same bytes.

The kit's folder:

| | |
| --- | --- |
| `xoa.py` | the tool: new program, build, blank save, information, address lookup |
| `include/` | `xo_app.h` (the services), `pad.h` (the pad), `xenonos.h` (the basic types) |
| `ld/` | the link scripts: `app_user.ld` (without rights, the usual one) and `app.ld` (all rights) |
| `modele/` | the template that `xoa.py new` copies |
| `exemples/` | six programs of XenonOS, with their sources (section 9) |
| `README.md`, `LISEZMOI.md` | this guide, in English and in French |
| `LICENSE.txt` | the GNU GPL version 2 |
| `SHA256SUMS.txt` | the SHA-256 of every file of the kit |

## 3. Your first program, step by step

**1. Make it.** In the kit's folder:

```
python xoa.py new monjeu
```

This creates the folder `monjeu/` with a `main.c` copied from the template:
a square to bring onto a star with the cross or the left stick, a note when
it is caught, the record kept in a save. The folder's name gives the
program's: **1 to 8 letters, digits, `-` or `_`**, written in capitals on
the key (`MONJEU.XOA`).

**2. Build it.**

```
python xoa.py build monjeu
```

```
Built: build/MONJEU.XOA
  8,524 bytes; without rights (protected)
  services version 12: XenonOS V1.17.0 or later
  memory: 5 KiB of 4032 KiB (the 64 KiB stack besides)
It uses a save: make its blank file once with  python xoa.py save MONJEU
```

The result goes into `build/` (change it with `--out`). If the compiler
finds a mistake, it shows the file, the line and the reason
(`monjeu/main.c:42:5: error: ...`), and nothing is written.

**3. Its save (only for a program that keeps data).**

```
python xoa.py save MONJEU
```

writes `build/MONJEU.SAV`: 512 zero bytes. XenonOS never creates a file on
the key; it only rewrites a save that is already there.

**4. Copy to the key.** Copy `MONJEU.XOA` to the folder `APP` of the USB key
(since XenonOS V1.22.0; the root works too) and, **the first time only**,
`MONJEU.SAV` to the root of the key (a program finds its save beside it, else
at the root). Copying the blank save again later would erase what the
program saved.

**5. Start it on the console.** Plug the key in and start XenonOS. In the
section **Programmes**, choose *Lancer MONJEU.XOA* and press A, then A again
on the question. A program in a folder of the key is started the same way
from *Tous les fichiers*.

**6. Leave it.** In the template, B leaves. XenonOS then shows the number
the program returned (here the score). The guide button opens XenonOS's
panel over any program: *Reprendre le programme* (resume), *Garder ouvert,
revenir au menu* (keep it open behind the menu) or *Arrêter le programme*
(stop it).

**7. Change it.** Edit `monjeu/main.c` with any text editor, then build and
copy again. Section 5 lists everything the program can ask for.

## 4. How a program is made

The smallest program:

```c
#include "xo_app.h"

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    api->clear();
    api->puts("HELLO\n");
    while (!(api->pad(&pad) && (pad.buttons & XO_PAD_B))) api->sleep_ms(20);
    return 0;
}

XO_APP(run);
```

- **`XO_APP(run);`**, once in the program, names the function XenonOS
  calls. It receives `api`, the table of services, and returns a number
  that XenonOS shows when the program ends.
- **Every service is a function of `api`**: `api->puts(...)`,
  `api->gfx_fill(...)`. `api->version` tells which version of the services
  the running kernel has; `api->width` and `api->height` the image's size
  in pixels (1280 × 720, or 1920 × 1080 when the console is kept in
  1080p); `api->columns` and `api->rows` the text screen's.
- **Call `pad` or `sleep_ms` often**, at least every few tens of
  milliseconds. Nothing refreshes the screen, the pads or USB in between:
  a program that computes for a long time without calling them looks
  frozen. A loop with `api->sleep_ms(16)` turns about sixty times a second.
- **The emergency exit**: holding **BACK + START + LB + RB** together stops
  a program that no longer listens, as long as it still calls a service.
- **The guide button** opens XenonOS's panel over the program, which waits
  meanwhile. A program kept behind the menu goes on getting the time, its
  waits, its files, its save and its memory; what shows or sounds waits
  until it comes back in front.
- **Without rights** (the default): the program runs in the processor's
  user mode and sees only its 4 MiB and the memory it was lent. A program
  that writes `#define XO_APP_ALL_RIGHTS 1` before `#include "xo_app.h"`
  runs with the kernel's privileges and no protection at all; XenonOS asks
  the user for a second confirmation before starting it, and nothing in
  this guide needs it.
- **Versions**: the services only ever grow. A program says which version
  it needs with `#define XO_APP_NEEDS 5` (for instance) before the
  `#include`; by default it needs the version of this kit's headers (12).
  `xoa.py build` prints the oldest XenonOS that can run it.

## 5. The services, family by family

Colours are `0x00RRGGBB`. Every address given to the kernel must be inside
the program's own memory: the kernel checks, and refuses (the service
answers 0) or ends the program.

### Text screen (version 1)

| Service | What it does |
| --- | --- |
| `clear()` | Empties the screen, cursor at the top left |
| `locate(row, column)` | Moves the cursor |
| `color(index)` | `XO_COLOR_WHITE`, `XO_COLOR_TITLE`, `XO_COLOR_GREEN`, `XO_COLOR_RED`, `XO_COLOR_AMBER`, `XO_COLOR_GREY` |
| `puts(text)` | Writes a text; `\n` starts a new line. At most 4095 characters at once |
| `put_dec(value)`, `put_hex(value)` | A number, in decimal, or in eight hexadecimal digits |

The letters are XenonOS's own: capitals, small letters, digits, the usual
signs, and the accented letters of ISO 8859-1. A C source is UTF-8, where
`é` takes two bytes: write accented letters as escapes, `"\xe9"` for `é`,
`"\xe0"` for `à`, `"\xe8"` for `è`, `"\xe7"` for `ç`. A digit or a letter
from a to f right after an escape is taken as part of it: write two strings
side by side, `"\xe9" "e"`, rather than `"\xe9e"`.

### The pad (version 1, more in version 10)

```c
struct xo_pad_state pad;
if (api->pad(&pad)) {                    /* 1: a pad is there */
    if (pad.buttons & XO_PAD_A) { ... }
}
```

`pad` gives every pad together (any player's A is A). Its fields:

| Field | |
| --- | --- |
| `buttons` | `XO_PAD_UP`, `_DOWN`, `_LEFT`, `_RIGHT`, `_START`, `_BACK`, `_LS`, `_RS` (sticks pressed), `_LB`, `_RB`, `_GUIDE`, `_A`, `_B`, `_X`, `_Y` |
| `lt`, `rt` | the triggers, 0 to 255 |
| `lx`, `ly`, `rx`, `ry` | the sticks, raw 16-bit two's complement: turn them into -32768 to 32767 with `(int)(raw & 0xffff) - ((raw & 0x8000) ? 0x10000 : 0)`. Up and right are positive. Leave a dead zone (about 8000) |

**A button pressed, not held.** Keep the previous state and look at what is
new: `fresh = now & ~previous`. Start with `previous = 0xffffffff`: the A
that started the program is still held at the start. The template's
`pressed()` does exactly that.

**Version 10:** `player_pad(player, &pad)` gives player 2, 3 or 4's pad
alone (1: the first one alone), and `mouse(&mouse)` a USB mouse:
`buttons` (1 left, 2 right, 4 middle), `x` and `y` its pointer on the
image (it starts in the middle), `wheel` the notches since the last call
(up: positive). Both return 1 when that pad, or a mouse, is there.

### Time (version 1)

| | |
| --- | --- |
| `uptime_ms()` | Milliseconds since the console started |
| `sleep_ms(ms)` | Waits; the screen and USB live meanwhile |

A duration is `api->uptime_ms() - start`, with unsigned numbers: it stays
right even when the counter wraps around.

### Files (version 1)

```c
char text[512];
u32 got = api->file_read("NIVEAU1.TXT", 0, text, sizeof(text));
```

Reads from a file **of the folder the program was started from**, from
`offset`, at most `bytes`; returns how many bytes were read (0: absent, or
past its end). Read a big file piece by piece. Read only: a program never
writes a file, except its save. A `.SAV` file is never read this way.

### Drawing (version 2)

```c
api->gfx_start(0x00101830);                      /* the picture replaces the text screen */
api->gfx_fill(64, 64, 128, 32, 0x00ffd040);      /* a rectangle */
api->gfx_text(64, 128, 3, 0x00ffffff, 0x00101830, "SCORE 12");
api->gfx_present();                              /* nothing shows before this */
...
api->gfx_end();                                  /* back to the text screen */
```

| Service | What it does |
| --- | --- |
| `gfx_start(rgb)` | Leaves the text screen and fills the image with a colour |
| `gfx_fill(x, y, w, h, rgb)` | A filled rectangle |
| `gfx_blit(x, y, w, h, pixels)` | Copies a picture: `w × h` words `0x00RRGGBB`, top row first |
| `gfx_text(x, y, scale, rgb, background, text)` | Text: each letter is 6 × 9 pixels times `scale` (1 to 8), drawn on its background |
| `gfx_present()` | Shows what was drawn since the last call, between two images of the screen |
| `gfx_end()` | Back to the text screen |

Everything is cut at the image's edges. The program draws into a hidden
image that `gfx_present` copies to the screen, band by band of 32 lines:
**draw again only what changes**, erasing an object with the background's
colour before drawing it at its new place (the template does). Rectangles
whose position and size are multiples of 32 are the fastest. The text
functions still work while drawing, but what they write only shows after
`gfx_end`.

### Pictures (version 4)

```c
static u32 pixels[64 * 64];
u32 w, h;
if (api->image_load("HEROS.BMP", pixels, 64 * 64, &w, &h))
    api->gfx_blit(100, 100, w, h, pixels);
```

Reads a BMP picture (8, 24 or 32 bits, not compressed) from the program's
folder, ready for `gfx_blit`. `capacity` counts pixels. Returns 0, writing
nothing, when the file is absent, unsupported or too large. Large pictures
go into memory taken with `memory_take` (below).

### Sound: notes (version 3)

`sound_note(hz, ms, volume)` adds a square-wave note to a queue of 16,
played one after the other: 20 to 12 000 Hz (0 is a silence), up to
5000 ms, volume 0 to 100. `sound_stop()` drops the notes not yet played.
They are played while the program calls `pad`, `sleep_ms` or `uptime_ms`.

### Sound: samples (version 11)

`sound_pcm(samples, frames, rate, channels)` plays sound the program makes:
16-bit samples (`short`), one or two channels (left then right), 4000 to
192 000 frames a second, at most 4096 frames at once. About a third of a
second can wait in the queue: the service returns how many frames it took,
0 when the queue is full (call `sleep_ms`, then give the rest again). With
`frames = 0` the last piece is played, completed with silence. 
`sound_waiting()` gives the milliseconds still to be heard. Do not mix it
with `sound_note`.

### The save (version 5)

```c
struct record { u32 mark, best; } saved;
if (api->save_read(&saved, sizeof(saved)) == sizeof(saved) && saved.mark == 0x4d4f4431u) ...
saved.mark = 0x4d4f4431u; saved.best = 30;
api->save_write(&saved, sizeof(saved));      /* 1: written and read back */
```

Each program has one save, the file with its name and `.SAV` in the same
folder (`MONJEU.XOA` → `MONJEU.SAV`), made blank by `xoa.py save` and
copied once. Up to **496 bytes**. `save_read` returns the bytes copied (0:
no file, or nothing saved yet); `save_write` returns 1 when the data was
written and read back. Without the file the program works, but nothing is
kept. Put a mark of your own and a version number at the start of what you
save: you will recognise it after changing the program.

### Memory on request (version 6)

```c
u32 *big = api->memory_take(1024 * 1024);    /* 1 MiB, filled with zeros */
if (!big) { /* refused: nothing that large is left */ }
...
api->memory_give(big);
```

A program is loaded into 4 MiB, the last 64 KiB of which are its stack.
More is lent by whole blocks of 64 KiB, filled with zeros, from a pool
shared with the kernel (about 200 MiB); at most 64 pieces at once. What a
program still holds when it ends is taken back. `memory_take` is not a
`malloc`: take a few large pieces and share them out yourself.

### Floating point and 3D (version 7)

A program is built **without floating point** unless it writes
`#define XO_APP_FLOAT 1` before `#include "xo_app.h"`: it is then built
with the processor's own floating point (there is still no library: no
`sin`, no `sqrt`; `exemples/cube3d/g3d_math.h` has them, with the 4 × 4
matrices).

The 3D is drawn by the console's graphics chip:

| Service | What it does |
| --- | --- |
| `g3d_start(rgb)` | Takes the image as `gfx_start` does and gives it to the chip; returns 0 when 3D cannot be had (go on in 2D) |
| `g3d_mesh(vertices, count, indices, index_count)` | A mesh: twelve floats per corner (x, y, z; the normal; four unused; u, v), three indices per triangle. At most 8 meshes, 340 corners and 2040 indices each. Returns its number, from 1 |
| `g3d_draw(mesh, pose, light)` | Adds an object to the image: `pose` is 32 floats (the 4 × 4 matrix to the screen, then the one that turns normals), `light` a direction then 0. At most 32 objects an image |
| `g3d_show()` | Shows the image, sixty a second; 0 when the chip stopped answering |
| `g3d_end()` | Back to the 2D image |

The triangles carry the picture the program draws with the `gfx_`
services. `exemples/cube3d` turns a cube with the left stick.

### Threads: tasks (version 9)

A program may ask for up to three tasks, on other threads of the processor:
`#define XO_APP_TASKS 3` before the `#include`. `api->tasks` says how many
were given (maybe fewer, maybe 0: then do the work yourself).

```c
static u32 work(void *argument) { ... return 0; }
u32 task = api->task_start(work, &part);     /* 0: no thread free */
...
u32 result = api->task_wait(task);           /* or task_done(task): 1 once it ended */
```

A task shares the program's memory and has its own 64 KiB stack. **It may
call no service at all.** While a task runs, the program itself may only
call `pad`, `sleep_ms`, `uptime_ms` and the three task services; the others
answer 0. Neither may use what the other writes before `task_done` or
`task_wait` says the task ended. `exemples/taches` shares a computation
between three tasks.

### The document and the guide's orders (versions 11 and 12)

`doc_name`, `doc_read`, `orders` and `doc_next` serve the program XenonOS
gives a file opened in its browser: today `PULSAR.XOA`, the sound
player, and `CINEMA.XOA`, the video player (`LECTEUR.XOA` and `VIDEO.XOA`
before V1.22.0), in the key's folder `APP` or at its root. Other
programs get no document: `doc_name` returns 0.

### The vector unit (version 13)

Since XenonOS V1.20.0 a program may compute with the processor's vector
unit (AltiVec, 16 bytes at a time). It says so before
`#include "xo_app.h"`:

```c
#define XO_APP_VECTOR 1
#include "xo_app.h"
#include <altivec.h>
```

Its files are then built with `-maltivec` and the processor's floating
point, without the compiler vectorizing on its own: only what the code
writes (`vector float`, `vec_madd`, `vec_perm`...) is vector code. It needs
version 13: an older XenonOS refuses it instead of stopping at its first
vector instruction. Its 128 vector registers are empty when it starts; a
service may change v0 to v19, as any function call.

**The Xenon does not have every AltiVec instruction**: it lacks the integer
multiplications (`vec_mladd`, `vec_msum`, `vec_mule`, `vec_mulo`,
`vec_madds`, `vec_mradds`), the sums across (`vec_sums`, `vec_sum4s`,
`vec_sum2s`) and the data streams (`vec_dst`, `vec_dss`). The tool refuses
a program that holds one and says which, where and in which function. To
multiply, go through floating point (`vec_ctf`, `vec_madd`, `vec_cts`).
Files of others are built with `-maltivec` only when their `options` line
says so.

### The Internet (version 14)

Since XenonOS V1.21.0 a program may open TCP connections to the Internet,
**only while the user has opened the Internet from the pad** (Network,
"Ouvrir Internet"; closed at every power-on) and only to public addresses
(never the home network). Nothing waits: the program looks at the state
between two images.

```c
u32 c = api->net_open("example.com", 80);      /* 0: all four in use */
/* then, at each image: */
switch (api->net_state(c)) {
case XO_NET_FINDING: case XO_NET_CONNECTING: break;            /* wait */
case XO_NET_OPEN: api->net_send(c, request, length); break;    /* returns what it took */
case XO_NET_ENDED: break;                                      /* the other side is done */
default: /* XO_NET_CLOSED, _NO_SUCH_NAME, _REFUSED...: over, and why */ break;
}
u32 n = api->net_receive(c, buffer, sizeof(buffer));           /* 0: nothing now */
api->net_close(c);
```

`net_random` gives unpredictable bytes (for keys), `clock_utc` the time
(seconds since 1970, 0 unknown). XenonOS only carries the bytes: what goes
out is what the program gives. For HTTPS, see the browser (`apps/navigue`,
BearSSL).

### Everything at a glance

| Version | Services | XenonOS |
| --- | --- | --- |
| 1 | `clear`, `locate`, `color`, `puts`, `put_dec`, `put_hex`, `pad`, `sleep_ms`, `uptime_ms`, `file_read` | V1.0.0 |
| 2 | `width`, `height`, `gfx_start`, `gfx_fill`, `gfx_blit`, `gfx_text`, `gfx_present`, `gfx_end` | V1.0.0 |
| 3 | `sound_note`, `sound_stop` | V1.0.0 |
| 4 | `image_load` | V1.0.0 |
| 5 | `save_read`, `save_write` | V1.0.0 |
| 6 | `memory_take`, `memory_give` | V1.0.0 |
| 7 | `g3d_start`, `g3d_mesh`, `g3d_draw`, `g3d_show`, `g3d_end` | V1.0.0 |
| 9 | `tasks`, `task_start`, `task_done`, `task_wait` | V1.0.0 |
| 10 | `player_pad`, `mouse` | V1.14.0 |
| 11 | `doc_name`, `doc_read`, `sound_pcm`, `sound_waiting` | V1.15.0 |
| 12 | `orders`, `doc_next` | V1.17.0 |
| 13 | no new service: the vector unit (`XO_APP_VECTOR`) | V1.20.0 |
| 14 | `net_open`, `net_state`, `net_send`, `net_receive`, `net_close`, `net_random`, `clock_utc` | V1.21.0 |

`include/xo_app.h` describes each one in its comments: it is the reference.

## 6. Rules of the road

**No C library.** No `printf`, `malloc`, `strlen`, `<string.h>`, `<math.h>`:
`#include "xo_app.h"` brings `u8` and `u32`, and the program writes the
small helpers it needs (the template's `add_text` and `add_number`). The
compiler itself sometimes calls `memcpy` or `memset` (to copy a structure
with `=`, or to fill a large local array given `= {0}`); the link then
stops on `undefined symbol: memcpy`. Either avoid those (copy field by
field), or add these two functions to the program:

```c
void *memcpy(void *to, const void *from, __SIZE_TYPE__ bytes) {
    unsigned char *t = to;
    const unsigned char *f = from;
    while (bytes--) *t++ = *f++;
    return to;
}

void *memset(void *to, int value, __SIZE_TYPE__ bytes) {
    unsigned char *t = to;
    while (bytes--) *t++ = (unsigned char)value;
    return to;
}
```

**Numbers.** `int` and `u32` are 32 bits. 64-bit numbers (`long long`) can
be added and multiplied, but **dividing them** calls a library function
that is not there (`__udivdi3`): keep divisions on 32 bits. Without
`XO_APP_FLOAT`, `float` and `double` are refused at the link (`__mulsf3`
and the like).

**Warnings are errors.** The program is built with `-Wall -Wextra -Wshadow
-Werror`: an unused variable, a comparison of signed and unsigned numbers,
or a local name that hides another stop the build. Fix them; they are often
real mistakes.

**Memory.** The code, the data and the stack share 4 MiB; the stack is
64 KiB: **no large local arrays**, make them `static` or take memory with
`memory_take`. `xoa.py build` prints how much of the 4 MiB is used.

**The result.** A result of `0xfffffff0` or more becomes `0xffffffef`.

**Names.** The program's name is its folder's: 1 to 8 letters, digits, `-`
or `_`. Its files (`file_read`, `image_load`) are found in the folder it
was started from.

## 7. Bigger programs

**Several C files.** Every `.c` of the program's folder is built, `main.c`
first, with the same options, and linked together. Your own headers go in
the same folder (`#include "monjeu.h"`).

**Your own small C library.** Code written for an ordinary system wants
`<string.h>` or `<stdint.h>`. Put your own headers in a folder `libc/`
inside the program's folder: they are found with `#include <string.h>`, and
you write the functions in a `.c` of the program (`LECTEUR.XOA`, in the
XenonOS sources, does this for its decoders).

**Code of others.** A file `sources.txt` in the program's folder names more
C files to build, with paths from the folder:

```
# Comments start with #.
options -DHAVE_CONFIG=1 -Ithird_party/lib/include
tiers third_party/lib/decoder.c
tiers third_party/lib/tables.c
```

`tiers` (third party) files are built as they are, without their warnings,
with the flags of the last `options` line (an `-I` path is taken from the
program's folder). `noyau` lines name a file built with every warning, as
the program's own. Check the licence of what you bring in.

Two more lines (since V1.19.0) serve large programs:

- `inclure FOLDER`: a folder of headers for **every** file of the program,
  its own too (searched as the system's: their warnings do not count), so
  that `main.c` can include the headers of a library brought by `tiers`
  lines;
- `lien WORDS`: more options for the link, for example `lien --gc-sections`,
  which leaves out whatever nothing calls (with `-ffunction-sections
  -fdata-sections` in the `options` line).

`VIDEO.XOA`, XenonOS's video player, uses them for the some 340 FFmpeg files
it builds (in XenonOS's sources, `apps/video/sources.txt`).

Since V1.22.0, `nom NAME` gives the program's file name (`NAME.XOA`, 1 to 8
letters, digits, `-` or `_`) when it is not its folder's: XenonOS's sound
player, video player and browser are built from `apps/lecteur`, `apps/video`
and `apps/navigue` as `PULSAR.XOA`, `CINEMA.XOA` and `BOUSSOLE.XOA`.

## 8. When something goes wrong

**The build stops.** Read the first message: `file:line:column: error:`
says where. The usual ones:

| Message | Meaning | What to do |
| --- | --- | --- |
| `undefined symbol: memcpy` (or `memset`) | the compiler called them by itself | add the two functions of section 6 |
| `undefined symbol: __udivdi3` (or `__umoddi3`) | a division of 64-bit numbers | divide on 32 bits |
| `undefined symbol: __mulsf3`, `__floatunsisf`, `__adddf3`, ... | floating point without `XO_APP_FLOAT` | write `#define XO_APP_FLOAT 1` before the `#include` |
| `undefined symbol: something` | a function used but written nowhere | write it, or remove the call |
| `program too large for the 4 MiB area` | code and data are too big | move large arrays to `memory_take` |
| `exactly one XO_APP() per program` | `XO_APP` missing, or written twice | one `XO_APP(run);`, in one file |
| `unused variable`, `comparison of integers of different signs`, `declaration shadows` | a warning, and warnings are errors | fix it (section 6) |
| `Zig 0.14.1 was not found` | the compiler is not there yet | `python xoa.py zig` |

The tool adds the most likely reason at the end, in plain words.

**The console says `PROGRAMME PREVU POUR UNE AUTRE VERSION DE XENONOS`.**
The program needs newer services than this XenonOS has: update XenonOS, or
write `#define XO_APP_NEEDS n` with the oldest version whose services you
use (section 5's table).

**The program stops with a fault.** XenonOS ends it and says why, in
French: `IL A VOULU LIRE A L'ADRESSE ...` (it read outside its memory: a
bad pointer, an array overrun), `... ECRIRE ...` (wrote there),
`... EXECUTER DU CODE ...` (jumped outside its code), then
`INSTRUCTION FAUTIVE A L'ADRESSE 30400A40` (where it happened). Ask the
tool which function that is:

```
python xoa.py where MONJEU 30400A40
```

```
30400A40 is in draw_band (monjeu/main.c), 12 bytes after its start.
```

It reads `build/MONJEU.map`, written by each build. Small functions are
often copied into their caller by the compiler: `run` usually shows as
`xo_user_start`.

**Nothing moves on the screen.** The program probably stopped calling `pad`
or `sleep_ms`, or forgot `gfx_present` after drawing.

**Showing values.** There is no debugger: write numbers on the screen with
`put_dec` / `put_hex`, or with `gfx_text` after turning them into text.

## 9. The examples

The six programs of `exemples/` are the ones shipped with XenonOS (the
release's USB zip holds them built, with their data files). Build them as
your own: `python xoa.py build exemples/comete`.

| Example | What it shows |
| --- | --- |
| `bonjour` | The text screen, the pad's buttons, the time, reading `LISEZMOI.TXT` |
| `comete` | A whole game: a grid of 32-pixel cells, only what changes drawn again, BMP pictures (`ETOILE.BMP`, `TETE.BMP`, drawn by itself without them), notes, the best score in `COMETE.SAV` |
| `cube3d` | 3D: a cube turned with the left stick; floating point and `g3d_math.h` |
| `taches` | Three tasks sharing a computation |
| `chrono` | A minute of work that needs no screen, going on behind the menu |
| `garde` | Tries what a program without rights must not do (A, X, Y, RB, START: write or read the kernel's memory, a kernel instruction, a vector instruction, memory read after it was given back): each try must end with XenonOS stopping it and saying why |

## 10. The tool's commands

| Command | In French | What it does |
| --- | --- | --- |
| `python xoa.py zig [--archive FILE]` | | Fetches Zig 0.14.1 into `zig/` (or unpacks an archive already downloaded, after checking it) |
| `python xoa.py new NAME [--into FOLDER]` | `nouveau` | Makes the folder `name/` from the template |
| `python xoa.py build FOLDER... [--out FOLDER] [--zig PATH]` | `compiler` | Builds `NAME.XOA` and `NAME.map` into `build/` |
| `python xoa.py save NAME [--out FOLDER]` | `sauvegarde` | Writes a blank `NAME.SAV`; never over an existing file |
| `python xoa.py info FILE.XOA...` | `infos` | Says what a program is: rights, services version, memory, tasks |
| `python xoa.py where NAME ADDRESS [--out FOLDER]` | `adresse` | Names the function at an address of a fault screen |

The tool speaks French when the system does; `XOA_LANG=en` or `XOA_LANG=fr`
chooses. `XENONOS_ZIG` gives Zig's path.

## 11. Inside the XenonOS sources

In a copy of the XenonOS repository, the same tool is `sdk/xoa.py`: it then
uses the repository's `include/` and `apps/*.ld`. A program placed in
`apps/NAME/` is also built by `scripts/build.py` with the kernel, into
`build/NAME.XOA`; `python sdk/xoa.py build apps/NAME` builds it alone, and
gives the same bytes. `tests/test_sdk.py` checks it for every program of
`apps/`, from the sources and from the kit's zip. More details, in French:
`docs/PROGRAMMES.md`, `docs/PROTECTION.md`, `docs/3D.md`,
`docs/SAUVEGARDE.md`, `docs/MEMOIRE.md`.

## 12. Licence

The kit's files are part of XenonOS, under the GNU General Public License
version 2 (`LICENSE.txt`). Zig, fetched by `xoa.py zig`, is under the MIT
licence, from ziglang.org.
