# XenonOS developer kit: writing `.XOA` programs

*En français : [LISEZMOI.md](LISEZMOI.md).*

A `.XOA` file is a program for [XenonOS](https://github.com/ulrikadam/XenonOS),
loaded from the USB key and started from the console's menu. It is written in
C, gets a table of **services** from the kernel (screen, pads, time, files,
drawing, sound, pictures, saves, memory, 3D, threads), and runs **without
rights**: it sees its own memory and nothing else, and the kernel checks
everything it asks for.

This kit holds everything needed to build one **without building XenonOS
itself**: the headers, the link scripts, a small tool (`xoa.py`), templates
and six examples, and, since V1.37.0, **libxo** (a library: texts, drawing,
the pad, sound, pictures, the save), a **simulator** that runs a program on
the PC in a window, **tools** for pictures, pictograms and sounds, and the
**line** of the code where a program crashed. With `--sans-lignes`, it
builds a program exactly as the XenonOS build does: the same source gives the
same bytes (by default it also keeps the table of the program's lines, for
section 13, which changes a few of its instructions).

- [1. What you need](#1-what-you-need)
- [2. Install the kit](#2-install-the-kit)
- [3. Your first program, step by step](#3-your-first-program-step-by-step)
- [4. Try it on the PC: the simulator](#4-try-it-on-the-pc-the-simulator)
- [5. Start from a template](#5-start-from-a-template)
- [6. libxo, the library](#6-libxo-the-library)
- [7. A game step by step with libxo](#7-a-game-step-by-step-with-libxo)
- [8. How a program is made](#8-how-a-program-is-made)
- [9. The services, family by family](#9-the-services-family-by-family)
- [10. Rules of the road (no C library, memory, numbers)](#10-rules-of-the-road)
- [11. Bigger programs: several files, your own C library, code of others](#11-bigger-programs)
- [12. Pictures, pictograms and sounds: the tools](#12-pictures-pictograms-and-sounds-the-tools)
- [13. When something goes wrong](#13-when-something-goes-wrong)
- [14. The examples](#14-the-examples)
- [15. The tool's commands](#15-the-tools-commands)
- [16. Inside the XenonOS sources](#16-inside-the-xenonos-sources)
- [17. Licence](#17-licence)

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

1. Unzip `XenonOS-SDK-v1.84.0.zip` anywhere. Open a terminal in the folder
   `XenonOS-SDK-v1.84.0` (on Windows: in the Explorer, *File › Open Windows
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
| `modeles/` | the templates of `xoa.py new --modele` (section 5) |
| `libxo/` | the library (section 6) |
| `simulateur/` | the PC simulator (section 4) |
| `outils.py` | the tools for pictures, pictograms, sounds and lines (section 12) |
| `exemples/` | six programs of XenonOS, with their sources (section 14) |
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

**7. Change it.** Edit `monjeu/main.c` with any text editor, try it on the PC
(`python xoa.py run monjeu`, section 4), then build and copy again. Section 9 lists everything the program can ask for.

## 4. Try it on the PC: the simulator

Before copying anything to the key, run the program on your PC:

```
python xoa.py run monjeu
```

The kit builds it for the PC, with a stand-in for every service of
`xo_app.h`, and opens it in a window of 1280 × 720 points, the console's
screen in 720p. The keyboard is the pad:

| Key | Pad |
| --- | --- |
| arrows | the cross |
| `I` `J` `K` `L` | the left stick |
| Space | A |
| Escape, Backspace | B |
| `X`, `Y` | X, Y |
| Enter | START |
| Tab | BACK |
| `1`, `2` | LB, RB |
| `3`, `4` | LT, RT |

The mouse is the mouse. On Windows, an Xbox controller plugged into the PC is
player 1, as on the console.

When the program ends (or when you close the window), the tool says how:
its result (`RESULTAT 12`), and what went wrong on the way (`fichier absent :
FOND.BMP`: a file missing from the program's folder). It also keeps, in
`build/simulateur/`:

| File | What it holds |
| --- | --- |
| `NAME-son.wav` | every sound the program made (notes and samples), to listen to |
| `NAME-ecran.txt` | every text it wrote on the text screen: handy to show values |
| `NAME-simulateur.sav` | its save (the key's `.SAV` is never touched) |

Options: `--petit` (a window half as large), `--document FILE` (the file
given to the program as its document), and, without a window, for tests and
pictures: `--sans-fenetre --duree 3000 --touches "A@500,B@2500" --capture
picture.png` (the presses, button@milliseconds, then the last screen as a
PNG picture).

When the program **crashes** in the simulator, the tool says why and where:

```
Le programme a planté : il a lu ou écrit une mémoire qui n'est pas la sienne
  où : ligne 36 de monjeu/main.c
       35 |     struct star *s = 0;
  >    36 |     s->y += 2;
  appelée depuis la ligne 91 de monjeu/main.c
```

**What differs from the console.** The simulator is the fast way to try, not
the console:

- the PC's processor runs the program: pointers are 64 bits (never keep a
  pointer in a `u32`), bytes are in the other order (a number read straight
  out of a file's bytes comes out differently), and everything is faster:
  something smooth on the PC may be slow on the console;
- the 3D is drawn by the PC's processor, close to the chip's picture but not
  the same; the sound is written to a file, not heard;
- the Internet is the PC's own connection;
- not simulated: the vector unit (programs with `XO_APP_VECTOR` are refused),
  the guide button's panel and orders, players 2 to 4, `doc_next`.

Always try the program on the console before sharing it. The window needs
tkinter, which comes with Python on Windows and macOS (on Linux: the package
`python3-tk`).

## 5. Start from a template

`python xoa.py new NAME --modele KIND` makes a program that already works:

| Kind | What it is |
| --- | --- |
| `simple` (the default) | the first template: the text screen, the pad, drawing, a note, a save, without libxo |
| `jeu` (`game`) | a small game on a 320 × 180 canvas enlarged to the screen: stars to catch, the score, the record kept |
| `outil` (`tool`) | pages of text chosen in a list: the console, the time, the pad, a file of the program's folder |
| `3d` | a cube turned by the left stick, drawn by the graphics chip (floating point) |
| `son` (`sound`) | a tune of notes, a chord made sample by sample, and a WAV file of the folder |
| `reseau` (`network`) | a web page read from the Internet (plain http) |

Each says at its top what it shows. Its word `NOM` becomes your program's
name. Try it at once: `python xoa.py run NAME`.

## 6. libxo, the library

libxo is a small library made for XenonOS programs. To use it, include
`xo.h` instead of `xo_app.h`, and call `xo_begin(api)` first:

```c
#include "xo.h"

static u32 run(const struct xo_api *api) {
    xo_begin(api);
    if (!xo_canvas_open(320, 180, 1)) return 0;     /* 320 x 180 points, enlarged, sharp */
    for (;;) {
        xo_frame(60);                               /* 60 times a second; reads the pad */
        if (xo_pressed(XO_PAD_B)) break;
        xo_clear(XO_RGB(16, 24, 48));
        xo_textf(10, 10, 2, XO_WHITE, "Hello! %d", 42);
        xo_show();
    }
    xo_canvas_close();
    return 0;
}

XO_APP(run);
```

`python xoa.py build` sees the `#include "xo.h"` and adds libxo by itself.
Only the functions the program uses go into its `.XOA`, and a program that
does not include it is built exactly as before. libxo only uses the
services of `xo_app.h`: it works with or without rights, on the console and
in the simulator. The services remain at hand through `xo` (`xo->puts`,
`xo->width`...). `libxo/xo.h` describes each function; here they are,
family by family.

**Texts and numbers.**

| Function | What it does |
| --- | --- |
| `xo_format(out, size, "...", ...)` | printf's way into `out`: `%d %i %u %x %X %c %s %%`, `-`, `0`, a width, `%.5s`; `%f` and `%.2f` in `XO_APP_FLOAT` programs. Always ends with a zero; returns the length |
| `xo_printf("...", ...)` | the same, on the text screen |
| `xo_strlen`, `xo_strcopy(out, size, text)`, `xo_strappend(out, size, text)` | length, copy and add, never past `size` |
| `xo_strcmp`, `xo_strequal_nocase`, `xo_atoi` | compare; equal, capitals aside; `" -12"` → -12 |
| `memcpy`, `memmove`, `memset`, `memcmp` | the C library's, so that the compiler's own copies work too |
| `xo_alloc(bytes)`, `xo_free(p)` | memory beyond the program's 4 MiB (`memory_take`) |

**Numbers.** `xo_random()`, `xo_random_below(n)`, `xo_random_between(a, b)`
(started from the time by `xo_begin`; `xo_random_seed` for a fixed one);
`xo_abs`, `xo_min`, `xo_max`, `xo_clamp`, `xo_sign`, `xo_isqrt`. Angles
without floating point: a turn is 4096 (`XO_TURN`), `xo_sin(a)` and
`xo_cos(a)` give 65536ths (`XO_ONE`), `xo_atan2(y, x)` an angle, and
`xo_fixed_mul(a, b)` multiplies two 16.16 numbers. With `XO_APP_FLOAT`:
`xo_sinf`, `xo_cosf`, `xo_sqrtf`, `xo_atan2f` and `XO_PI`.

**Time.** `xo_frame(60)` is a game's beat: it waits until it is time for the
next image, then reads the pad and the mouse and feeds the sound being
played. `xo_frame_ms()` is the time between the last two; `xo_now()` the
milliseconds since the console started.

**The pad and the mouse.**

| Function | What it says |
| --- | --- |
| `xo_held(XO_PAD_A)` | the button is down (several may be given: `XO_PAD_A \| XO_PAD_START`) |
| `xo_pressed(b)`, `xo_released(b)` | it went down, or up, this turn |
| `xo_repeat(b)` | pressed, then again every 80 ms after 400 ms held: for lists |
| `xo_stick_x()`, `xo_stick_y()` | the left stick, -100 (left, up) to 100 (right, down), 0 near the middle; `xo_stick2_x/y` the right one |
| `xo_direction()` | the cross and the left stick together, as `XO_PAD_UP`, `DOWN`, `LEFT`, `RIGHT` |
| `xo_trigger_left()`, `xo_trigger_right()` | 0 to 255 |
| `xo_mouse_x()`, `xo_mouse_y()`, `xo_mouse_held(1)`, `xo_mouse_pressed(1)`, `xo_mouse_wheel()` | the mouse, in the canvas's points (1 left, 2 right, 4 middle) |

**The canvas.** `xo_canvas_open(width, height, sharp)` opens a picture in
memory (0, 0: the screen's size). Smaller than the screen, it is enlarged to
fill it, keeping its shape, by the graphics chip (`film_show`, XenonOS
V1.25.0 or later); `sharp` 1 repeats each point (pixel art), 0 smooths. Draw
on it, then `xo_show()` puts it on the screen at once. `xo_canvas_close()`
gives it back.

| Function | Draws |
| --- | --- |
| `xo_clear(c)` | everything in one colour |
| `xo_pixel(x, y, c)`, `xo_get_pixel(x, y)` | a point; what is there |
| `xo_line`, `xo_rect`, `xo_fill_rect` | a line, a rectangle's outline, a full one |
| `xo_circle`, `xo_fill_circle`, `xo_fill_triangle` | circles and triangles |
| `xo_text(x, y, scale, c, "...")`, `xo_textf(...)` | the kernel's letters (6 × 9 points, accents of Latin-1), `scale` times bigger, transparent around; `xo_text_width` |
| `xo_blend(a, b, amount)` | a colour between two (0 to 255) |

Colours are `0x00RRGGBB`; `XO_RGB(r, g, b)` makes one; `XO_BLACK`,
`XO_WHITE`, `XO_RED`, `XO_GREEN`, `XO_BLUE`, `XO_YELLOW`, `XO_ORANGE`,
`XO_PURPLE`, `XO_GREY` are ready. Points outside the canvas are simply not
drawn.

**Pictures.** `xo_image_load(&image, "SHIP.BMP")` reads a BMP of the
program's folder (`python xoa.py image` makes one from a PNG, section 12);
`xo_draw_image`, `xo_draw_image_part` (a frame of a sprite sheet, a colour
left transparent, `XO_NONE` for none), `xo_draw_image_scaled`;
`xo_image_free`.

**Sound.** `xo_beep(hz, ms)` queues a note. `xo_sound_load(&sound,
"BOOM.WAV")` reads a WAV of 16-bit samples (`python xoa.py sound` makes one),
`xo_sound_play(&sound)` starts it (`xo_frame` feeds it to the kernel),
`xo_sound_stop`, `xo_sound_playing`, `xo_sound_free`.

**Files and the save.** `xo_file_load("LEVEL1.TXT", &bytes)` reads a whole
file of the program's folder (a zero byte follows its end: a text is a C
string as it is; `xo_free` gives it back). `xo_save_store(&data,
sizeof(data), MARK)` keeps up to 488 bytes in the save with a number of your
choice; `xo_save_load(&data, sizeof(data), MARK)` gives them back only when
that number and that size are found: a save from another version of your
program is never taken for yours.

## 7. A game step by step with libxo

Here is the shortest road to a game of your own. Start from the game's
template and change it one step at a time, trying each step with
`python xoa.py run`:

```
python xoa.py new attrape --modele jeu
python xoa.py run attrape
```

**1. The beat and the screen.** Everything happens in `run`: open a canvas,
then, 60 times a second, read the pad (`xo_frame`), move things, draw them,
show them. Make the canvas larger or smaller in `WIDTH` and `HEIGHT`: 320 ×
180 makes big pixels, 640 × 360 finer ones.

**2. The player.** `play` moves the paddle with `xo_direction()`. Make it
faster by changing the `4`, or follow the left stick finely:
`paddle += xo_stick_x() / 20;`.

**3. What falls.** Each star has a place and a speed (`struct star`).
`new_star` puts it back above the top at random. Add a second kind of star
with a field `kind` and draw it in another colour.

**4. The score.** `xo_textf(4, 3, 1, XO_WHITE, "SCORE %d", score)` writes it.
Use scale 2 or 3 for bigger letters; `xo_text_width` centres a title.

**5. Sounds.** `xo_beep(880, 40)` when a star is caught. For a real sound:
`python xoa.py sound boom.wav --out attrape`, then
`xo_sound_load(&boom, "BOOM.WAV")` once, and `xo_sound_play(&boom)`.

**6. A picture.** Draw a ship in any paint program, save it as a PNG, then
`python xoa.py image ship.png --largeur 24 --out attrape`, load it once with
`xo_image_load` and draw it in place of the paddle with
`xo_draw_image_part(&ship, 0, 0, 24, 16, paddle - 12, HEIGHT - 20, 0xFF00FF)`:
its transparent parts were made magenta, and magenta is not drawn.

**7. Its card in the menu.** `python xoa.py icon attrape ship.png --label
"Attrape !"` makes its pictogram.

**8. On the console.** `python xoa.py build attrape`, then copy
`build/ATTRAPE.XOA`, the `.BMP` and `.WAV` files to the folder `APP` of the
key, and the save once (`python xoa.py save ATTRAPE`).

## 8. How a program is made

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

## 9. The services, family by family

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
**only while the Internet is open on the console** (since V1.29.0 it opens
at power-on, unless Réglages › Réseau › Internet au démarrage says no) and
only to public addresses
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

### A picture shown by the graphics chip (version 15)

Since XenonOS V1.25.0, `film_show(picture, width, height, pitch, shown_width,
shown_height)` puts a picture of the program on the screen through the
graphics chip, enlarged or reduced to the size asked, centred, black around
(`shown_width | XO_FILM_SHARP`, V1.26.1: each point repeated, not smoothed).
The processor copies nothing: the picture must be in memory from
`memory_take`, in the chip's own layout (tiles of 32 × 32 points, described
in `xo_app.h`), and must stay as it is until the next `film_show` has
returned: use two, each in its turn. It returns 0 when the chip cannot be
used: draw with `gfx_blit` then. libxo's canvas (section 6) does all this by
itself.

### A game's state (version 16)

Since XenonOS V1.32.0, for an emulator started by the section Jeux (and no
other program): `game_store(XO_GAME_STATE or XO_GAME_BATTERY, data, bytes)`
keeps the whole machine's state, or the cartridge's battery memory (1 MiB at
most; 8 MiB since version 20), on the key beside the game; `game_fetch(kind, out, room)` gives it
back (0: nothing, or the user asked for a new game). When the user stops the
game from the guide button, `orders()` gives `XO_ORDER_QUIT`: keep the state,
then end within 15 s.

### A document past 4 GiB (version 17)

Since XenonOS V1.40.0 a document may be bigger than 4 GiB (a DVD's film, its
pieces one after the other): `doc_size_far(&high)` returns its size's low
word and writes the high one; `doc_read_far(low, high, out, bytes)` reads
from that offset as `doc_read` does. `doc_name` then says 0xffffffff, and
`doc_read` reads the first 4 GiB.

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
| 15 | `film_show` | V1.25.0 |
| 16 | `game_store`, `game_fetch` | V1.32.0 |
| 17 | `doc_size_far`, `doc_read_far` | V1.40.0 |
| 18 | `chip_start`, `chip_shader`, `chip_run`, `chip_end` | V1.49.0 |
| 19 | no new service: `XO_FILM_NOW` for `film_show` | V1.82.7 |
| 20 | no new service: a state of 8 MiB at most for `game_store` | V1.83.0 |
| 21 | `pad_rumble` (the pads' motors; the simulator answers 0) | V1.85.0 |
| 22 | `update_begin`, `update_part`, `update_check`, `update_install` (the update package given to the kernel, which alone checks its signature and installs it; the simulator refuses it) | V1.87.0 |

`include/xo_app.h` describes each one in its comments: it is the reference.

## 10. Rules of the road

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

## 11. Bigger programs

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

## 12. Pictures, pictograms and sounds: the tools

Three commands prepare a program's files, with Python alone (nothing else to
install):

```
python xoa.py image ship.png --largeur 48 --out monjeu
```

turns a PNG (or a BMP) into `monjeu/SHIP.BMP`, 24 bits, the kind
`xo_image_load` and `image_load` read; `--largeur` and/or `--hauteur` resize
it (the shape is kept when only one is given). Transparent parts become
magenta (`0xFF00FF`): draw it with that colour left out.

```
python xoa.py icon monjeu ship.png --label "My game"
```

writes `monjeu/icone.c`: the program's pictogram on its card in the section
Programmes, and the name under it. The picture's opaque parts are drawn
(without transparency: its light parts), in the menu's colour like XenonOS's
own pictograms. Build the program again: the `.XOA` carries it.

```
python xoa.py sound boom.wav --frequence 22050 --mono --out monjeu
```

turns a WAV (integers of 8, 16, 24 or 32 bits, or floats) into a WAV of
16-bit samples, the kind `xo_sound_load` reads, at the rate asked (4000 to
192000 frames a second), in mono if asked.

## 13. When something goes wrong

**The build stops.** Read the first message: `file:line:column: error:`
says where. The usual ones:

| Message | Meaning | What to do |
| --- | --- | --- |
| `undefined symbol: memcpy` (or `memset`) | the compiler called them by itself | include `xo.h` (libxo brings them), or add the two functions of section 10 |
| `undefined symbol: __udivdi3` (or `__umoddi3`) | a division of 64-bit numbers | divide on 32 bits |
| `undefined symbol: __mulsf3`, `__floatunsisf`, `__adddf3`, ... | floating point without `XO_APP_FLOAT` | write `#define XO_APP_FLOAT 1` before the `#include` |
| `undefined symbol: something` | a function used but written nowhere | write it, or remove the call |
| `program too large for the 4 MiB area` | code and data are too big | move large arrays to `memory_take` |
| `exactly one XO_APP() per program` | `XO_APP` missing, or written twice | one `XO_APP(run);`, in one file |
| `unused variable`, `comparison of integers of different signs`, `declaration shadows` | a warning, and warnings are errors | fix it (section 10) |
| `Zig 0.14.1 was not found` | the compiler is not there yet | `python xoa.py zig` |

The tool adds the most likely reason at the end, in plain words.

**The console says `PROGRAMME PREVU POUR UNE AUTRE VERSION DE XENONOS`.**
The program needs newer services than this XenonOS has: update XenonOS, or
write `#define XO_APP_NEEDS n` with the oldest version whose services you
use (section 9's table).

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
  line 57 of monjeu/main.c:
       55 | static void draw_band(u32 score) {
       56 |     char text[40];
  >    57 |     api->gfx_fill(0, 0, api->width, BAR, BAND);
       58 |     ...
```

The screen's whole line may be pasted as it is. It reads `build/MONJEU.map`
and `build/MONJEU-debogage.elf` (the same program with the table of its
lines), written by each build. In the simulator, a crash is named the same
way, by itself (section 4). Small functions are
often copied into their caller by the compiler: `run` usually shows as
`xo_user_start`.

**Nothing moves on the screen.** The program probably stopped calling `pad`
or `sleep_ms`, or forgot `gfx_present` after drawing.

**Showing values.** There is no debugger: write numbers on the screen with
`xo_printf` (libxo), `put_dec` / `put_hex`, or with `gfx_text` after turning
them into text (`xo_format`). In the simulator, everything written on the text
screen is also kept in `build/simulateur/NAME-ecran.txt`.

## 14. The examples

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

## 15. The tool's commands

| Command | In French | What it does |
| --- | --- | --- |
| `python xoa.py zig [--archive FILE]` | | Fetches Zig 0.14.1 into `zig/` (or unpacks an archive already downloaded, after checking it) |
| `python xoa.py new NAME [--modele KIND] [--into FOLDER]` | `nouveau` | Makes the folder `name/` from a template (section 5) |
| `python xoa.py run FOLDER [--petit] [--document FILE] [--sans-fenetre ...]` | `lancer` | Runs the program on the PC, in a window (section 4) |
| `python xoa.py build FOLDER... [--out FOLDER] [--zig PATH] [--sans-lignes]` | `compiler` | Builds `NAME.XOA`, `NAME.map` and `NAME-debogage.elf` (its lines) into `build/`; `--sans-lignes`: without the lines, the bytes of XenonOS's own build |
| `python xoa.py save NAME [--out FOLDER]` | `sauvegarde` | Writes a blank `NAME.SAV`; never over an existing file |
| `python xoa.py info FILE.XOA...` | `infos` | Says what a program is: rights, services version, memory, tasks |
| `python xoa.py where NAME ADDRESS... [--out FOLDER]` | `adresse` | Names the function and the line of the code at an address of a fault screen (or the screen's line, pasted) |
| `python xoa.py image PICTURE [--largeur W] [--hauteur H] [--out FOLDER]` | | A PNG or BMP as the BMP a program reads (section 12) |
| `python xoa.py icon FOLDER PICTURE [--label NAME]` | `icone` | The program's pictogram in the menu (section 12) |
| `python xoa.py sound SOUND [--frequence HZ] [--mono] [--out FOLDER]` | `son` | A WAV as the 16-bit WAV a program reads (section 12) |

The tool speaks French when the system does; `XOA_LANG=en` or `XOA_LANG=fr`
chooses. `XENONOS_ZIG` gives Zig's path.

## 16. Inside the XenonOS sources

In a copy of the XenonOS repository, the same tool is `sdk/xoa.py`: it then
uses the repository's `include/` and `apps/*.ld`. A program placed in
`apps/NAME/` is also built by `scripts/build.py` with the kernel, into
`build/NAME.XOA`; `python sdk/xoa.py build apps/NAME --sans-lignes` builds
it alone, and gives the same bytes. `tests/test_sdk.py` checks it for every program of
`apps/`, from the sources and from the kit's zip. More details, in French:
`docs/PROGRAMMES.md`, `docs/PROTECTION.md`, `docs/3D.md`,
`docs/SAUVEGARDE.md`, `docs/MEMOIRE.md`.

## 17. Licence

The kit's files are part of XenonOS, under the GNU General Public License
version 2 (`LICENSE.txt`). Zig, fetched by `xoa.py zig`, is under the MIT
licence, from ziglang.org.
