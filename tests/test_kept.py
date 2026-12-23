"""Two programs, one in front and one that waits (docs/PROTECTION.md, step 7,
part 2): what thread 0 does when a program goes behind, comes back, gives
its place to the other one, ends, is stopped or is given up.

The functions of kernel/main.c, from the panel's choices to the launch,
are taken as they stand and run on the PC against a model of everything
else: the programs, a user who presses buttons at random, the image, the
console's text, the sound, the files, the threads and the memory. At every
call the model checks what step 7 says must hold:

- only the program in front is answered, and it finds the screen exactly as
  it left it, its text and its picture;
- its sound stops when it goes behind; a program with the chip's 3D, or with
  all rights, never goes behind; one with all rights never runs beside
  another one;
- its files are only reached where it was started, its save only on the key
  it came from;
- the one behind is answered, once a turn at most, for the time, a wait, its
  files, its save and its memory, as itself, and for nothing else; its wait
  is answered once its time has come, never sooner, and ends when it is
  brought back;
- nothing of a program is given back while one of its threads may still
  run, and everything is in the end: no piece of memory is left over.

It says nothing of the real screen, pad or threads. FAULTS are protections
taken out one at a time: each must be noticed (`--faults` tries them all).
"""
import os
import re
import subprocess
import sys
import unittest
import vob_shim  # noqa: E402
from pathlib import Path

from native_video import find_zig

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)

SOURCE = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xenonos.h"
#include "xo_app.h"
#include "fat.h"
#include "app.h"
#include "files.h"
#include "disk.h"
#include "zones.h"
#include "console.h"
#include "smp.h"
#include "pad.h"
#include "user.h"
#include "vm.h"
#include "team.h"
#include "shell.h"                      /* V1.18.0: the guide's panel (struct xo_shell_panel). */
#define XO_NETLOG_WIDTH 100u
static u32 turn;
#define FAIL(...) do { printf("BROKEN RULE line %d, turn %u: ", __LINE__, turn); printf(__VA_ARGS__); printf("\n"); fflush(stdout); exit(3); } while (0)
#define MUST(x) do { if (!(x)) FAIL("%s", #x); } while (0)
static u32 seed = 1;
static u32 rnd(u32 n) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return n ? seed % n : 0; }

@HELPERS@

@CALLS@

/* ---- what the kernel's other parts hold */
static struct { u32 app_running, app_remote, app_stop, app_lost, uptime_ms; } loop;
static struct { u32 on, app, face; } ui = {1, 0, 0};
static struct { u32 on, stale, chip; } g3d;     /* V1.49.0: chip. */
static struct { u32 on, pending; } film;            /* V1.25.0: no film by the chip here (tests/test_v1250.py). */
static void film_let_go(void) {}
static u32 behind_asked;                        /* V1.88.0: B (behind_now is taken from kernel/main.c). */
static u32 name_is(const char *a, const char *b) { (void)a; (void)b; return 0; }   /* V1.88.0: no RADIO.XOA here. */
static void film_pending_show(void) {}             /* V1.82.8: a picture kept for the blank: not here. */
static u32 film_pending_due(void) { return 1; }    /* V1.83.1: nor its blank. */
static struct { u32 width, height, bytes; } video = {64, 32, 64 * 32 * 4};
static u32 display = 1;
volatile struct xo_mailbox xenonos_mailbox;
static struct { u32 columns, rows, width, height; } api, remote_api;
static struct { volatile u32 stop; u32 running; } programs[XO_PROGRAMS];
enum { LOST_PROGRAM, LOST_TASK, LOST_MEMBER };
static u32 lost_why;
u32 xo_user_frames[XO_VM_THREADS][32];
static u32 back[64 * 32];                           /* The hidden image. */
#define XO_BACK_BASE ((u32)back)
static u32 hidden_image(void) { return 1; }
u32 xo_usb_storage_generation(void);

@RECORDS@

/* ---- the model */
static struct model {
    u32 open, protected, tasks, thread, wide;
    u32 alive, result, asking, stuck;               /* stuck: a task of it that does not come back yet. */
    u32 stop_wanted, told, ends_at, stubborn;
    u32 drawing, image, text, wrote;
    u32 source, generation, save;
    u32 team, ended, given;
    u32 call, sleep_ms, asked_at, behind_ask, served;   /* Its request; its wait begun behind; served, not yet answered. */
    u32 early;                                      /* V1.23.2: the image, answered and not shown yet. */
    char name[16];
} m[XO_PROGRAMS];
static u32 versions, console_owner, console_version, sound_owner, g3d_owner;
static u32 source = XO_DISK_KEY, generation = 1, directory = 7;
static u32 asked_stop[XO_PROGRAMS];
static void *pieces[8];
static u32 piece_count, piece_fails;
static u32 guide_now, launching = XO_PROGRAMS, place_expected;
static struct { u32 protected, tasks, save, stubborn, load_fails, cancel, thread0; char name[16]; } wanted;
static const char *resumed_name;
static u32 resumed_code, resumed_failed, resumed, menu_files;
static u32 sent_behind, served[XO_PROGRAMS], kept_count, switches, ends, losses, comebacks, notalone, refusals, starts_failed;
static u32 served_behind, waits_behind, waits_ended_in_front, last_behind_turn[XO_PROGRAMS];
#define KERNEL_TEXT 0x100u
static u32 sig(u32 p, u32 version) { return 0x55000000u | p << 20 | (version & 0xfffffu); }

/* It still has something: a thread, memory, its place. Once the kernel has freed all of it, it is gone. */
static u32 holds(u32 q) { return m[q].open && !(opened[q].state == OPEN_NONE && m[q].given && (!m[q].team || m[q].ended)); }
static u32 of_thread(u32 thread) {                 /* The open program on that thread, or XO_PROGRAMS. */
    for (u32 p = 0; p < XO_PROGRAMS; ++p) if (m[p].open && thread && m[p].thread == thread) return p;
    return XO_PROGRAMS;
}
static u32 core_taken(u32 core, u32 except) {
    for (u32 q = 0; q < XO_PROGRAMS; ++q)
        if (q != except && holds(q) && m[q].thread && (m[q].thread / 2u == core || m[q].wide)) return 1;
    return 0;
}

/* What the one behind may be served for (docs/PROTECTION.md, step 7, part 3); its wait is apart. */
static u32 behind_ok(u32 call) {
    return call == CALL_UPTIME || call == CALL_FILE_READ || call == CALL_SAVE_READ || call == CALL_SAVE_WRITE
        || call == CALL_MEMORY_TAKE || call == CALL_MEMORY_GIVE;
}
static void new_request(u32 p) {
    struct model *x = &m[p];
    x->asking = 1;
    /* Behind, mostly what a program that works there asks for; in front, any of them. */
    static const u32 quiet[] = {CALL_UPTIME, CALL_SLEEP, CALL_FILE_READ, CALL_SAVE_READ, CALL_SAVE_WRITE,
                                CALL_MEMORY_TAKE, CALL_MEMORY_GIVE};
    x->call = opened[p].state == OPEN_KEPT && rnd(4) ? quiet[rnd(7)] : !rnd(4) ? CALL_SLEEP : 1u + rnd(CALL_G3D_END);
    x->sleep_ms = rnd(300);
    x->asked_at = loop.uptime_ms;
    x->behind_ask = x->served = x->early = 0;
}

/* ---- time, and what the programs and the user do meanwhile */
static void step(void) {
    ++turn;
    ++loop.uptime_ms;
    for (u32 p = 0; p < XO_PROGRAMS; ++p) {
        struct model *x = &m[p];
        if (!x->open) continue;
        if (x->stuck && !rnd(3000)) x->stuck = 0;
        if (!x->alive) continue;
        /* One with all rights never looks at `stop`: only the requests stop it. */
        if ((asked_stop[p] || (x->protected && programs[p].stop)) && !x->told) {
            MUST(x->stop_wanted);                   /* Nobody stops a program the user did not stop. */
            x->told = 1;
            x->ends_at = loop.uptime_ms + (rnd(8) ? rnd(400) : 2500u + rnd(2000));
        }
        if (x->told) {
            if (x->stubborn && !rnd(20000)) x->stubborn = 0;
            if (!x->stubborn && loop.uptime_ms >= x->ends_at) {
                x->alive = 0;
                x->result = 0xffffffffu;
                x->stuck = x->tasks && !rnd(6);
            }
            continue;
        }
        if (!x->asking && !rnd(4)) new_request(p);
        else if (!x->asking && !rnd(3000)) {
            x->alive = 0;                           /* It ends by itself, on its own thread. */
            x->result = 100u + p;
            x->stuck = x->tasks && !rnd(6);
        }
    }
    u32 front = XO_PROGRAMS;
    for (u32 p = 0; p < XO_PROGRAMS; ++p) if (opened[p].state == OPEN_FRONT) front = p;
    if (front < XO_PROGRAMS && loop.app_remote) {
        if (!rnd(700)) guide_now = 1;
        if (!rnd(6000) && !loop.app_stop) {
            loop.app_stop = 1;                      /* The four buttons. */
            m[front].stop_wanted = 1;
        }
    }
}
static u32 pad_buttons(void) {
    if (!guide_now) return 0;
    guide_now = 0;
    return XO_PAD_GUIDE;
}

/* ---- the threads */
u32 xo_smp_busy(void) {
    u32 mask = 0;
    for (u32 p = 0; p < XO_PROGRAMS; ++p) {
        if (!m[p].open || !m[p].thread) continue;
        if (m[p].alive) mask |= 1u << m[p].thread;
        if (m[p].stuck) mask |= 1u << (m[p].thread ^ 1u);
    }
    return mask;
}
/* V1.23.8: a program's thread is held from its start until its end is read: free, it was given to another
 * job, whose result took the place of the program's. */
static u32 held_threads;
void xo_smp_hold(u32 thread, u32 on) {
    if (!thread) return;                            /* On the kernel's own thread: nothing to hold. */
    MUST(thread < 6u);
    if (on) MUST(!(held_threads >> thread & 1u));   /* Never two programs' at once. */
    held_threads = on ? held_threads | (1u << thread) : held_threads & ~(1u << thread);
}
u32 xo_smp_done(u32 helper, u32 *result) {
    u32 p = of_thread(helper);
    MUST(p < XO_PROGRAMS);
    if (!(held_threads >> helper & 1u)) FAIL("the end of program %u is read on a thread anybody could have taken", p);
    if (m[p].alive) return 0;
    *result = m[p].result;
    return 1;
}
u32 xo_smp_asked(u32 p, u32 *call, u32 *values) {
    MUST(p < XO_PROGRAMS && (opened[p].state == OPEN_FRONT || opened[p].state == OPEN_KEPT));
    if (!m[p].alive || !m[p].asking || asked_stop[p] || m[p].early) return 0;
    *call = m[p].call;                              /* The same until it is answered. */
    if (opened[p].state == OPEN_KEPT && m[p].call == CALL_SLEEP) m[p].behind_ask = 1;     /* Its wait has begun behind. */
    for (u32 i = 0; i < XO_SMP_ASK_VALUES; ++i) values[i] = i ? 0 : m[p].sleep_ms;
    return 1;
}
void xo_smp_answer(u32 p, u32 answer) {
    struct model *x = &m[p];
    (void)answer;
    MUST(p < XO_PROGRAMS && x->asking && x->alive && !asked_stop[p]);
    u32 behind = opened[p].state == OPEN_KEPT;
    if (behind) {
        if (last_behind_turn[p] == turn + 1u) FAIL("program %u answered twice in one turn behind", p);
        last_behind_turn[p] = turn + 1u;
    }
    if (!x->served && x->call == CALL_GFX_PRESENT && !behind) {
        /* V1.23.2: the one in front is answered before its image is shown, once; the image comes next. */
        if (x->early) FAIL("program %u's image answered twice", p);
        MUST(opened[p].state == OPEN_FRONT && p == serving);
        x->early = 1;
        return;
    }
    if (!x->served) {                               /* A wait that ends: nothing to serve. */
        if (x->call != CALL_SLEEP) FAIL("program %u answered for request %u without being served", p, x->call);
        if (behind) {
            if (loop.uptime_ms - x->asked_at < x->sleep_ms)
                FAIL("program %u's wait behind answered after %u ms, not %u", p, loop.uptime_ms - x->asked_at, x->sleep_ms);
            ++waits_behind;
        } else {
            MUST(opened[p].state == OPEN_FRONT && x->behind_ask);  /* Brought back: its wait ends there. */
            ++waits_ended_in_front;
        }
    } else if (!behind) {
        MUST(opened[p].state == OPEN_FRONT && p == serving);
    }
    x->served = x->asking = 0;
    if (behind && !rnd(2)) new_request(p);          /* It asks again at once. */
}
void xo_smp_ask_stop(u32 p, u32 stop) {
    MUST(p < XO_PROGRAMS);
    if (stop) MUST(m[p].stop_wanted);
    else MUST(p == launching);
    asked_stop[p] = stop;
}
static u32 program_job(void *entry) { (void)entry; return 0; }
u32 xo_smp_run(xo_smp_job job, void *argument) {
    (void)argument;
    MUST(job == program_job && launching < XO_PROGRAMS && !wanted.protected);
    for (u32 q = 0; q < XO_PROGRAMS; ++q) if (q != launching) MUST(!holds(q));     /* One with all rights is alone. */
    m[launching].open = 1;
    if (wanted.thread0) return 0;
    m[launching].thread = 2;
    m[launching].alive = 1;
    return 2;
}
static void wifi_retry_in_program(void) {}     /* V1.46.0: the Wi-Fi joined again for a program: not here. */
static u32 watch_held;                  /* V1.45.0: the main loop's watch is held while a program runs here. */
static void xo_watch_hold(u32 on) { watch_held = on; }
static u32 xo_app_call(u32 entry, const void *table, u32 top) {
    (void)entry; (void)table; (void)top;
    MUST(watch_held);
    for (u32 q = 0; q < XO_PROGRAMS; ++q) if (q != launching) MUST(!holds(q));
    return 77;
}
static u32 user_start(u32 p, u32 entry, u32 tasks) {
    MUST(p == launching && wanted.protected && entry >= XO_APP_USER_SHIFT && tasks == wanted.tasks);
    programs[p].running = 1;
    programs[p].stop = 0;
    m[p].team = m[p].open = 1;
    for (u32 core = 1; core <= 2; ++core) {
        if (core_taken(core, p)) continue;
        m[p].thread = 2u * core;
        m[p].wide = tasks >= 2 && !core_taken(3u - core, p) && rnd(2);
        m[p].alive = 1;
        return m[p].thread;
    }
    ++starts_failed;
    return 0;
}
static u32 team_close(u32 p) {
    MUST(m[p].team && !m[p].ended && !m[p].alive);  /* Its own thread is done. */
    programs[p].stop = 1;
    lost_why = LOST_TASK;
    return m[p].stuck ? m[p].thread ^ 1u : 0;
}
static void user_end(u32 p) {
    MUST(m[p].team && !m[p].ended && !m[p].alive && !m[p].stuck);
    m[p].ended = 1;
    programs[p].running = 0;
}
static void user_measures(u32 p) { MUST(m[p].open); }
static void rumble_stop_all(void) {}            /* V1.85.0: the pads' motors stopped. */
static void launch_text_mark(void) {}           /* V1.86.0: the launch face ends at the first text. */
static void xo_update_forget(void) {}           /* V1.87.0: an update package not installed. */
static void user_lost_measures(u32 p) { MUST(m[p].open); }
u32 xo_team_fault(u32 p, u32 *code) { (void)p; (void)code; return 0; }
u32 xo_team_size(u32 p) { return m[p].tasks; }

/* ---- memory */
void *xo_heap_take(u32 bytes, u32 owner) {
    MUST(owner == XO_OWNER_KERNEL && bytes >= sizeof(struct xo_console_kept));
    sent_behind = 0;                                /* It goes behind, or stays in front for want of memory. */
    if (!rnd(15) || piece_count == 8) { ++piece_fails; return 0; }
    for (u32 i = 0; i < 8; ++i) if (!pieces[i]) { pieces[i] = calloc(1, bytes); ++piece_count; ++kept_count; return pieces[i]; }
    return 0;
}
u32 xo_heap_give(const void *base) {
    for (u32 i = 0; i < 8; ++i) if (pieces[i] && pieces[i] == base) { free(pieces[i]); pieces[i] = 0; --piece_count; return 0; }
    FAIL("a piece given back that was not out");
    return 1;
}
u32 xo_heap_give_all(u32 owner) {
    u32 p = owner == XO_OWNER_OF(0) ? 0u : owner == XO_OWNER_OF(1) ? 1u : XO_PROGRAMS;
    MUST(p < XO_PROGRAMS && m[p].open);
    if (m[p].alive || m[p].stuck) FAIL("program %u's memory given back while a thread of it runs", p);
    m[p].given = 1;
    return 0;
}
void xo_spread_copy(volatile u32 *to, const u32 *from, u32 words) { for (u32 i = 0; i < words; ++i) to[i] = from[i]; }
static void begin_model(u32 p);
/* Its place is emptied first: a free one, the first free one. */
void xo_spread_fill(volatile u32 *to, u32 words, u32 value) {
    MUST(place_expected < XO_PROGRAMS && (u32)to == xo_app_base(place_expected) && !value && words == (XO_APP_END - XO_APP_BASE) / 4u);
    MUST(opened[place_expected].state == OPEN_NONE);
    launching = place_expected;
    begin_model(launching);
}
u32 xo_app_base(u32 p) { return p ? XO_APP_SECOND : XO_APP_BASE; }
u32 xo_app_tasks(u32 p) { return m[p].tasks; }
u32 xo_app_needs(u32 p) { (void)p; return 12; }                /* V1.20.0. */
static int socks;                                             /* V1.21.0: the connections, not modelled. */
#define xo_sock_close_all(n, owner) ((void)(n), (void)(owner))

/* ---- the screen, the text and the sound */
u32 xo_console_cols(void) { return 64; }
u32 xo_console_rows(void) { return 22; }
static void kernel_text(void) { console_owner = KERNEL_TEXT; console_version = ++versions; }
void xo_console_color(u32 c) { (void)c; }
void xo_console_puts(const char *t) { (void)t; kernel_text(); }
void xo_console_dec(u32 v) { (void)v; kernel_text(); }
static void console_hex(u32 v, u32 d) { (void)v; (void)d; kernel_text(); }
static void api_clear(void) { console_owner = 0; console_version = ++versions; }
void xo_console_keep(struct xo_console_kept *out) {
    memcpy(out->text[0], &console_owner, 4);
    memcpy(out->text[1], &console_version, 4);
}
void xo_console_bring(const struct xo_console_kept *in) {
    memcpy(&console_owner, in->text[0], 4);
    memcpy(&console_version, in->text[1], 4);
}
static void publish(void) {}
static void api_gfx_present(void) {}
void xo_gfx_touch_all(void) {}
void xo_xe_scene_end(void) {}                   /* V1.23.0: a program sent behind lets go of the chip. */
static void api_gfx_end(void) { ui.app = 0; g3d.on = 0; }
void xo_sound_stop(void) { sound_owner = 0; }
void xo_netlog_line(const char *line) { MUST(strlen(line) < XO_NETLOG_WIDTH); }

/* ---- the files and the menu */
static struct xo_fat volume;
static struct xo_fat_entry file;
struct xo_fat *xo_disk_current(u32 *problem) { if (problem) *problem = 0; return &volume; }
const struct xo_fat_entry *xo_files_selected(void) { return &file; }
u32 xo_files_directory(void) { return directory; }
u32 xo_disk_source(void) { return source; }
u32 xo_usb_storage_generation(void) { return generation; }
u32 xo_disk_on_disc(void) { return source != XO_DISK_KEY; }
u32 xo_save_name(const char *name, char *out) { (void)name; if (!wanted.save) return 1; strcpy(out, "P.SAV"); return 0; }
u32 xo_user_is_kernel_save(const char *name) { (void)name; return 0; }
u32 xo_app_load(struct xo_fat *fs, const struct xo_fat_entry *f, u32 p, u32 *entry) {
    MUST(fs == &volume && f == &file && p == launching);
    if (wanted.load_fails) return XO_APP_BAD_FORMAT;
    if (!wanted.protected && p) return XO_APP_NOT_ALONE;
    *entry = (wanted.protected ? XO_APP_USER_SHIFT : 0u) + XO_APP_BASE + 0x100u;
    return XO_APP_OK;
}
static u32 all_rights_accepted(void) { return !wanted.cancel; }
void xo_files_resume(const char *name, u32 failed, u32 code) {
    resumed_name = name;
    resumed_failed = failed;
    resumed_code = code;
    ++resumed;
    kernel_text();
}
u32 xo_menu_input(const struct xo_pad_state *pad) { (void)pad; return 0; }
void xo_menu_files(void) { menu_files = 1; }
void xo_menu_game_list_again(void) {}            /* V1.26.0: no game here. */
void xo_menu_sections(void) {}                   /* V1.27.0: started from the browser here. */
u32 xo_files_direct(void) { return 0; }
static struct { u32 frames; } face;              /* V1.27.0: no note drawn here. */
/* V1.15.0: the player and its document are not this model's; LECTEUR.XOA is never found. */
static void pcm_reset(void) {}
struct xo_fat *xo_disk_volume(u32 *problem) { if (problem) *problem = 0; return &volume; }
u32 xo_app_find(struct xo_fat *fs, u32 directory_cluster, const char *name, struct xo_fat_entry *out) {
    (void)fs; (void)directory_cluster; (void)name; (void)out;
    return 1;
}
u32 xo_disk_mounts(void) { return 0; }
/* V1.27.0: a program that ended as it should goes straight back to the list: its outcome too. */
void xo_files_after_picture(u32 problem) { (void)problem; resumed_failed = resumed_code = 0; ++resumed; kernel_text(); }
/* V1.17.0: a WAV without LECTEUR.XOA goes to the kernel's player; none here. */
u32 xo_wav_is(const char *name) { (void)name; return 0; }
static void play_file(void) {}

/* What a program finds and does: each request checks its world first. */
static u32 serve(u32 call, const u32 *values) {
    u32 p = serving;
    (void)values;
    MUST(p < XO_PROGRAMS);
    if (!m[p].alive || !m[p].asking || call != m[p].call || asked_stop[p])
        FAIL("served for request %u, which program %u did not make", call, p);
    if (opened[p].state == OPEN_KEPT) {             /* The one behind (serve_behind). */
        if (call == CALL_SLEEP) FAIL("program %u's wait behind holds the kernel", p);
        if (!behind_ok(call)) FAIL("program %u behind is served for request %u", p, call);
        if (files_here(p) != (m[p].source == source && (source != XO_DISK_KEY || m[p].generation == generation)))
            FAIL("program %u reaches files where it was not started", p);
        if (!save_of(p) != !(m[p].save && m[p].source == XO_DISK_KEY && m[p].generation == generation))
            FAIL("program %u's save is wrong", p);
        m[p].served = 1;
        ++served_behind;
        return 0;
    }
    MUST(opened[p].state == OPEN_FRONT && loop.app_running);
    if (call == CALL_SLEEP && m[p].behind_ask) FAIL("program %u's wait begun behind is waited again in front", p);
    m[p].served = 1;
    for (u32 q = 0; q < XO_PROGRAMS; ++q) if (q != p) MUST(opened[q].state != OPEN_FRONT);
    if (m[p].drawing && (!ui.app || back[0] != sig(p, m[p].image)))
        FAIL("program %u finds another picture: %08x, not %08x", p, back[0], sig(p, m[p].image));
    if (!m[p].drawing) MUST(!ui.app);
    if (call == CALL_GFX_PRESENT && !m[p].early) FAIL("program %u's image shown before it is answered", p);
    if (call != CALL_GFX_PRESENT && m[p].early) FAIL("program %u answered early for request %u", p, call);
    if (m[p].wrote && (console_owner != 1u + p || console_version != m[p].text))
        FAIL("program %u finds another text: %x %u, not its own %u", p, console_owner, console_version, m[p].text);
    MUST(sound_owner == 0 || sound_owner == 1u + p);
    MUST(!g3d.on || g3d_owner == p);
    if (files_here(p) != (m[p].source == source && (source != XO_DISK_KEY || m[p].generation == generation)))
        FAIL("program %u reaches files where it was not started", p);
    if (!save_of(p) != !(m[p].save && m[p].source == XO_DISK_KEY && m[p].generation == generation))
        FAIL("program %u's save is wrong", p);
    if (sent_behind == 1u + p) FAIL("program %u answered in front after it was sent behind", p);
    ++served[p];
    switch (call % 8u) {
    case 0: console_owner = 1u + p; console_version = m[p].text = ++versions; m[p].wrote = 1; break;
    case 1: ui.app = m[p].drawing = 1; back[0] = sig(p, m[p].image = ++versions); break;
    case 2: if (m[p].drawing) back[0] = sig(p, m[p].image = ++versions); break;
    case 3: if (!g3d.on) ui.app = m[p].drawing = 0; break;
    case 4: sound_owner = 1u + p; break;
    case 5: if (m[p].drawing && !g3d.on && !rnd(3)) { g3d.on = 1; g3d_owner = p; } break;
    case 6: if (g3d.on && !rnd(2)) g3d.on = 0; break;
    default: break;
    }
    if (m[p].early) m[p].served = m[p].asking = m[p].early = 0;     /* V1.23.2: answered before; over now. */
    return 1;
}

static u32 waiting(void) {
    for (u32 p = 0; p < XO_PROGRAMS; ++p) if (opened[p].state == OPEN_KEPT) return p;
    return XO_PROGRAMS;
}

/* The panel: what it offers is checked, the user's answer is random. */
static u32 panel(struct xo_shell_panel *p_, u32 helper) {
    const char *line1 = p_->name;               /* V1.18.0: what is open, and the choices, in one record. */
    const char *const *choices = p_->choices;
    u32 count = p_->count;
    MUST(line1[0] && p_->label[0] && count >= 2 && count <= 3 && p_->danger == count - 1u);
    if (!strncmp(choices[0], "Non, ", 5)) {                     /* V1.27.0: "Arrêter" asks first. */
        MUST(count == 2 && !strcmp(choices[1], "Oui, quitter l'application")
             && !strcmp(p_->label, "Souhaitez-vous vraiment quitter") && !strcmp(line1, "cette application ?"));
        u32 yes = rnd(4) != 0, q = helper ? serving : waiting();
        if (!yes && q < XO_PROGRAMS) m[q].stop_wanted = 0;      /* "Non": it goes on. */
        return yes ? 2u : 1u;
    }
    if (!strcmp(choices[0], "Revenir au programme")) {          /* In the menu. */
        u32 k = waiting(), c = rnd(3);
        MUST(count == 2 && !strcmp(choices[1], "Arr\xeater le programme") && !helper && k < XO_PROGRAMS);
        MUST(!loop.app_running);
        /* The real panel closes at its first turn while a stop is asked (tests/test_panel.py). */
        if (loop.app_stop) FAIL("the menu's panel opened with a stop still asked: it would close at once");
        if (c == 2) m[k].stop_wanted = 1;
        return c;
    }
    u32 p = serving, other = p ^ 1u, may = m[p].protected && m[p].thread;      /* V1.23.0: in 3D too. */
    MUST(opened[p].state == OPEN_FRONT && helper == m[p].thread);
    MUST(!strcmp(choices[0], "Reprendre le programme") && !strcmp(choices[count - 1u], "Arr\xeater le programme"));
    if (count != (may ? 3u : 2u)) FAIL("program %u: %u choices, protected %u, 3D %u", p, count, m[p].protected, g3d.on);
    if (may) MUST(!strcmp(choices[1], opened[other].state == OPEN_KEPT ? "Passer \xe0 l'autre programme"
                                                                       : "Garder ouvert, revenir au menu"));
    u32 c = rnd(count + 2u);
    if (c > count) c = 0;
    if (c == count) m[p].stop_wanted = 1;
    if (c == 2u && count == 3u) {
        switches += opened[other].state == OPEN_KEPT;
        sent_behind = 1u + p;                       /* It must not be answered again in front. */
    }
    return c;
}

@KERNEL@

/* ---- what holds whenever thread 0 is back in its menu */
static void settled(const char *what) {
    u32 kept = 0;
    MUST(!loop.app_running && !ui.app && sound_owner == 0 && !g3d.on);
    if (loop.app_stop) FAIL("%s: a stop asked is left after its program", what);   /* Seen on the console with M67. */
    for (u32 p = 0; p < XO_PROGRAMS; ++p) {
        struct model *x = &m[p];
        MUST(opened[p].state != OPEN_FRONT);
        if (opened[p].state == OPEN_KEPT) {
            ++kept;
            MUST(x->open && x->protected && opened[p].aside && !x->ended && !x->given);
        }
        if (opened[p].state == OPEN_LOST) MUST(x->open);
        if (opened[p].state != OPEN_KEPT) MUST(!opened[p].aside);
        if (opened[p].state == OPEN_NONE && x->open) {          /* It has just ended. */
            if (x->alive || x->stuck) FAIL("%s: program %u's place is free while a thread of it runs", what, p);
            MUST(x->given && (!x->team || x->ended));
            ++ends;
            memset(x, 0, sizeof(*x));
            asked_stop[p] = 0;
        }
    }
    MUST(kept <= 1u && piece_count == kept);
    for (u32 p = 0; p < XO_PROGRAMS; ++p)
        if (behind_sleep[p].noted && opened[p].state != OPEN_KEPT) FAIL("%s: a wait is kept for program %u, which is not behind", what, p);
}

/* A program that was given up and whose threads all came back since. */
static u32 back_again(u32 p) { return opened[p].state == OPEN_LOST && !m[p].alive && !m[p].stuck; }

/* What was there has ended for good (or never was): the new one's model. */
static void begin_model(u32 p) {
    struct model *x = &m[p];
    if (x->open) {
        if (!x->given || (x->team && !x->ended)) FAIL("place %u reused before its program has gone", p);
        ++ends;
    }
    memset(x, 0, sizeof(*x));
    asked_stop[p] = 0;
    x->protected = wanted.protected;
    x->tasks = wanted.tasks;
    x->stubborn = wanted.stubborn;
    x->source = source;
    x->generation = generation;
    x->save = wanted.save;
    strcpy(x->name, wanted.name);
}

static void launch(void) {
    u32 free_place = XO_PROGRAMS, others = 0, alone = 0, waits = 0, kept_before = waiting();
    for (u32 p = XO_PROGRAMS; p--;) {
        if (opened[p].state == OPEN_NONE || back_again(p)) { free_place = p; continue; }
        ++others;
        if (!opened[p].protected) alone = 1;
        if (opened[p].state == OPEN_KEPT) waits = 1;
    }
    (void)waits;
    wanted.protected = rnd(6) != 0;
    wanted.tasks = wanted.protected ? rnd(4) : 0;
    wanted.save = rnd(2);
    wanted.stubborn = !rnd(10);
    wanted.load_fails = !rnd(25);
    wanted.cancel = !rnd(5);
    wanted.thread0 = !rnd(4);
    sprintf(wanted.name, "P%u.XOA", rnd(1000));
    strcpy(file.name, wanted.name);
    place_expected = free_place;
    launching = XO_PROGRAMS;
    u32 before = resumed;
    run_program(xo_disk_current(0), xo_files_selected(), xo_disk_source(), xo_files_directory(), 0);
    MUST(resumed == before + 1u);                   /* One outcome, always shown. */
    if (free_place >= XO_PROGRAMS || alone) {
        MUST(launching == XO_PROGRAMS && resumed_failed && resumed_code == XO_APP_READ_ERROR);
        ++refusals;
        return;
    }
    MUST(launching == free_place);
    if (wanted.load_fails || (!wanted.protected && others)) {
        MUST(resumed_failed && resumed_code == (wanted.load_fails ? XO_APP_BAD_FORMAT : XO_APP_NOT_ALONE));
        MUST(opened[free_place].state == OPEN_NONE && waiting() == kept_before);
        notalone += !wanted.load_fails;
        memset(&m[free_place], 0, sizeof(m[free_place]));
        return;
    }
    if (!wanted.protected && wanted.cancel) {
        MUST(!resumed_failed && resumed_code == 0xfffffffbu && opened[free_place].state == OPEN_NONE);
        memset(&m[free_place], 0, sizeof(m[free_place]));
        return;
    }
    MUST(m[free_place].open);
}

int main(int argc, char **argv) {
    u32 rounds = argc > 1 ? (u32)atoi(argv[1]) : 2000;
    seed = argc > 2 ? (u32)atoi(argv[2]) : 1;
    for (u32 n = 0; n < rounds; ++n) {
        u32 what = rnd(12), kept_before = waiting();
        if (what < 5) {
            launch();
        } else if (what < 9 && kept_before < XO_PROGRAMS) {
            if (!m[kept_before].alive || m[kept_before].told) {}       /* Its end is shown when it is chosen. */
            kept_panel();                           /* As the menu's loop does on the guide button. */
        } else if (what == 9) {
            source = rnd(4) ? XO_DISK_KEY : 1u + rnd(2);
        } else if (what == 10) {
            ++generation;                           /* The key was plugged in again. */
        } else {
            u32 entered = loop.uptime_ms;
            for (u32 i = rnd(200); i--;) {
                step();
                serve_behind();                     /* As the menu's loop does at each turn. */
                u32 k = waiting();
                if (k < XO_PROGRAMS && m[k].alive && m[k].asking && m[k].call == CALL_SLEEP && !asked_stop[k]) {
                    u32 from = m[k].asked_at > entered ? m[k].asked_at : entered;
                    if (loop.uptime_ms > from + m[k].sleep_ms + 1u) FAIL("program %u's wait behind is not answered in time", k);
                }
            }
        }
        for (u32 p = 0; p < XO_PROGRAMS; ++p) {
            if (opened[p].state == OPEN_KEPT && opened[p].state != OPEN_NONE) kept_count += 0;
            if (opened[p].state == OPEN_LOST) ++losses;
        }
        settled("menu");
        if (resumed_code == XO_FILES_WAITING) {
            u32 k = waiting();
            MUST(k < XO_PROGRAMS && !strcmp(resumed_name, m[k].name) && menu_files && !resumed_failed);
            resumed_code = 0;
        }
        menu_files = 0;
    }
    /* Everything ends: what waits is stopped, what was given up comes back. */
    for (u32 round = 0; round < 1000 && (waiting() < XO_PROGRAMS || opened[0].state || opened[1].state); ++round) {
        for (u32 p = 0; p < XO_PROGRAMS; ++p) { m[p].stubborn = 0; m[p].stuck = 0; m[p].stop_wanted = 1; }
        if (waiting() < XO_PROGRAMS) kept_panel();
        for (u32 i = 0; i < 5000; ++i) { step(); serve_behind(); }
        lost_came_back();
        settled("the end");
    }
    for (u32 p = 0; p < XO_PROGRAMS; ++p) MUST(opened[p].state == OPEN_NONE && !programs[p].running);
    MUST(piece_count == 0);
    printf("%u turns: %u + %u requests answered, %u ends, %u put behind, %u of them for the other one, %u refused beside another, "
           "%u places refused, %u starts without a thread, %u pieces refused, %u answered behind, %u waits behind, "
           "%u waits ended in front \n", turn, served[0], served[1], ends, kept_count,
           switches, notalone, refusals, starts_failed, piece_fails, served_behind, waits_behind, waits_ended_in_front);
    printf("ALL GOOD\n");
    return 0;
}
'''

QUICK = ("its sound goes on", "its text not kept", "its picture not brought back", "3D kept behind",
         "all rights beside another", "a stop left for the menu", "the one behind answered for the screen")
FAULTS = [
    # V1.23.2: the image of the one in front is answered before it is shown, and only once.
    ("the image never answered", "            if (early) xo_smp_answer(program, 0);" + chr(10), ""),
    ("the image answered again after", "            if (!early) xo_smp_answer(program, answer);", "            xo_smp_answer(program, answer);"),
    ("everything answered before it is done", "u32 early = call == CALL_GFX_PRESENT;", "u32 early = 1;"),
    ("its sound goes on", "    xo_sound_stop();                            /* Only the one in front is heard. */\n", ""),
    ("its text not kept", "    xo_console_keep((struct xo_console_kept *)aside);\n", ""),
    ("its text not brought back", "        xo_console_bring((const struct xo_console_kept *)aside);\n", ""),
    ("its picture not kept", "    if (drawing) xo_spread_copy((volatile u32 *)(aside + ASIDE_TEXT_BYTES / 4u), (const u32 *)XO_BACK_BASE, video.bytes / 4u);\n", ""),
    ("its picture not brought back", "            xo_spread_copy((volatile u32 *)XO_BACK_BASE, (const u32 *)(aside + ASIDE_TEXT_BYTES / 4u), video.bytes / 4u);\n", ""),
    ("the image not given back to it", "            ui.app = 1;\n            xo_gfx_touch_all();", "            xo_gfx_touch_all();"),
    ("the image kept from the kernel", "    ui.app = 0;\n    ui.face = 0;                                /* The kernel's page is drawn again, whole. */",
     "    ui.face = 0;                                /* The kernel's page is drawn again, whole. */"),
    ("3D kept behind", "                g3d_let_go();                   /* V1.23.0: never behind with the chip. */\n", ""),
    ("3D refused behind", "&& display && ui.on && hidden_image();", "&& display && ui.on && hidden_image() && !g3d.on;"),
    ("all rights put behind", "return program < XO_PROGRAMS && opened[program].protected && opened[program].helper",
     "return program < XO_PROGRAMS && opened[program].helper"),
    ("all rights beside another", "if (!error && entry < XO_APP_USER_SHIFT && others) error = XO_APP_NOT_ALONE;", ""),
    ("files on any key", "&& (opened[program].source != XO_DISK_KEY || opened[program].generation == xo_usb_storage_generation());",
     ";"),
    ("files on any disc", "return program < XO_PROGRAMS && opened[program].source == xo_disk_source()", "return program < XO_PROGRAMS"),
    ("a save on any key", "        || opened[program].generation != xo_usb_storage_generation()) return 0;", ") return 0;"),
    ("its thread free for anybody while it is open", "        xo_smp_hold(helper, 1);\n", ""),
    ("its thread held after its end", "    xo_smp_hold(helper, 0);                     /* V1.23.8: its end is read: its thread is anybody's again. */\n", ""),
    ("its screen kept for ever", "    if (opened[program].aside) xo_heap_give(opened[program].aside);\n", ""),
    ("a stop from the menu that answers first", "            xo_smp_ask_stop(program, 1);        /* Before anything it asked is looked at. */\n", ""),
    ("given back while a thread runs", "        if (opened[program].state != OPEN_LOST || (xo_smp_busy() >> opened[program].lost & 1u)) continue;",
     "        if (opened[program].state != OPEN_LOST) continue;"),
    ("memory of a lost one given back", "    if (opened[program].lost) {\n        opened[program].state = OPEN_LOST;\n    } else {\n"
     "        xo_heap_give_all(XO_OWNER_OF(program));         /* What it still held comes back. */",
     "    xo_heap_give_all(XO_OWNER_OF(program));\n    if (opened[program].lost) {\n        opened[program].state = OPEN_LOST;\n    } else {\n"),
    ("back without its screen", "    if (chosen == 1u) {\n        bring_back(program);\n        front(program, 0);",
     "    if (chosen == 1u) {\n        front(program, 0);"),
    ("always the first place", "            program = p;                        /* The first free place. */", "            program = 0;"),
    ("the menu while it is in front", "        loop.app_running = 0;\n        xenonos_mailbox.stage = 5;\n        xo_menu_input(0);\n        xo_menu_files();",
     "        xenonos_mailbox.stage = 5;\n        xo_menu_input(0);\n        xo_menu_files();"),
    ("a lost one never comes back", "        if (opened[program].lost) continue;\n        if (programs[program].running) user_end(program);",
     "        if (1) continue;\n        if (programs[program].running) user_end(program);"),
    ("the one sent behind answered", "            if (chosen == PANEL_KEEP || chosen == PANEL_SWITCH) {\n                g3d_let_go();",
     "            if (0) {\n                g3d_let_go();"),
    ("a stop left for the menu", "    loop.app_stop = 0;\n    if (opened[program].lost) {", "    if (opened[program].lost) {"),
    ("the one behind answered for the screen", "    return call == CALL_UPTIME || call == CALL_SLEEP ||",
     "    return call != 0u || call == CALL_SLEEP ||"),
    ("the one behind served as the one in front", "        serving = program;                      /* Whose memory, files and save. */\n", ""),
    ("a wait behind answered at once", "            if (loop.uptime_ms - behind_sleep[program].since < ms) return;\n", ""),
    ("a wait behind never answered", "            if (loop.uptime_ms - behind_sleep[program].since < ms) return;\n",
     "            return;\n"),
    ("a wait begun behind waited again",
     "    if (behind_sleep[program].noted && xo_smp_asked(program, &call, values) && call == CALL_SLEEP) xo_smp_answer(program, 0);\n", ""),
    ("any wait ended when brought back", "    if (behind_sleep[program].noted && xo_smp_asked(", "    if (xo_smp_asked("),
    ("a wait of the program before",
     "        behind_sleep[program].noted = 0;        /* What it waited for behind is over (bring_back). */\n", ""),
    ("the one behind answered twice a turn", "        serve_behind();                         /* One answer a turn at most for the other one. */\n",
     "        serve_behind();\n        serve_behind();\n"),
]


NAS_STUB = """/* V1.36.0: the network drive, absent here. */
__attribute__((unused)) static struct { u32 none; } nas;
__attribute__((unused)) static u32 xo_nas_generation(const void *drive) { (void)drive; return 0; }
__attribute__((unused)) static struct xo_fat *nas_volume_get(u32 *problem) { if (problem) *problem = 0; return 0; }
/* V1.77.0: the launch's picture over the screen, the chip's: nothing to show here. */
__attribute__((unused)) static void launch_show(const char *file) { (void)file; }
__attribute__((unused)) static void launch_named(const char *name, const char *detail, u32 ending) { (void)name; (void)detail; (void)ending; }
__attribute__((unused)) static void launch_end(void) {}
/* What was played last, kept for "Reprendre": not here. */
enum { XO_RECENT_GAME = 1, XO_RECENT_FILM, XO_RECENT_MUSIC };
__attribute__((unused)) static void media_played(const void *file, u32 kind) { (void)file; (void)kind; }
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name, change=None):
    main = MAIN
    if change:
        assert main.count(change[0]) == 1, change[0]
        main = main.replace(*change)
    start = main.index("#define ROOM(out)")
    helpers = main[start:main.index(NL, main.index("#define log_number(", start)) + 1]
    for helper in ("static u32 put_in(char *out, u32 room, u32 n, const char *text) {",
                   "static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {",
                   "static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits) {",
                   "static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail) {"):
        helpers += function(main, helper) + NL
    start = main.index("enum {" + NL + "    CALL_CLEAR = 1")
    calls = main[start:main.index("};", start) + 2]
    start = main.index("enum { OPEN_NONE")
    records = main[start:main.index("    return opened[program].save;" + NL + "}" + NL, start) + 36] + NL
    records = vob_shim.TEXT + records                    # V1.40.0: a DVD's film.
    start = main.index("/* What the panel of a program in front offers. */")
    dvd = main[main.index("static struct xo_vob dvd_next;"):main.index("static u32 api_doc_name(char *name, u32 capacity) {")]
    kernel = NAS_STUB + dvd + main[start:main.index("/* Loads the program chosen in the file browser and runs it to its end. */", start)]   # V1.40.0: dvd.
    start = main.index("/* ---- a program in front, and one that waits")
    kernel += main[start:main.index("/* ---- the graphics chip, read only (docs/PUCE-GRAPHIQUE.md) ----", start)]   # V1.35.0
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@CALLS@", calls).replace("@RECORDS@", records)
                      .replace("@KERNEL@", kernel), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", str(ROOT / "include"),
                             str(source), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


def play(program, rounds=3000, seed=1):
    try:
        result = subprocess.run([str(program), str(rounds), str(seed)], capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return None, ""
    return result.returncode, result.stdout


# V1.23.0: since a program in 3D may be sent behind too, the turns go other ways; this rule's fault shows
# itself later (3.2 million turns), so it is given more of them.
LONGER = {"any wait ended when brought back": 400000}


def try_fault(number):
    name, *change = FAULTS[number]
    return name, play(build("kept_fault%d" % number, change), rounds=LONGER.get(name, 20000))


@unittest.skipUnless(os.name == "nt", "a Windows program")
class KeptTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build("kept")

    def test_every_rule_holds_whatever_the_user_does(self):
        for seed in (1, 2, 3, 4):
            code, said = play(self.program, 20000, seed)
            self.assertEqual(code, 0, said)
            self.assertTrue(said.rstrip().endswith("ALL GOOD"), said)
            counts = [int(n) for n in re.findall(r"(\d+) ", said.split(NL)[0])]
            turns, first, second, ends, kept, switched, beside = counts[:7]
            self.assertTrue(first and second and ends > 1000 and kept > 200 and switched > 20 and beside, said)
            answered, waits, ended_in_front = counts[-3:]
            self.assertTrue(answered > 100 and waits > 20 and ended_in_front, said)

    def test_a_rule_broken_is_noticed(self):
        names = [fault[0] for fault in FAULTS]
        self.assertEqual(len(set(names)), len(names))
        for name in QUICK:
            _, (code, said) = try_fault(names.index(name))
            self.assertEqual(code, 3, (name, said))


class FormTests(unittest.TestCase):
    def test_the_menu_s_guide_button_opens_the_panel_of_the_one_that_waits(self):
        loop = MAIN[MAIN.index("    u32 guide_before = 1;" + NL + "    for (;;) {"):]
        loop = loop[:loop.index("if (!irq_tried")]
        self.assertIn("if (guide && !guide_before && !action && !xo_menu_private() && waiting_program() < XO_PROGRAMS) {", loop)
        self.assertIn("kept_panel();", loop)
        self.assertLess(loop.index("step();"), loop.index("serve_behind();"))     # Each turn of the menu.

    def test_who_answers_a_program(self):
        """attend_program the one in front, which only front() calls; serve_behind the
        one behind, once at each turn of attend_program and of the menu (V1.17.0: and
        of the guide's panel and the picture shown, through serve_media; serve_aside
        answers, the player's pad and drawing too); bring_back ends a wait begun behind."""
        self.assertEqual(MAIN.count("xo_smp_answer("), 9)        # V1.23.2: the image, answered before it is shown;
                                                                 # V1.25.0: a film's picture taken, and refused behind.
        behind = function(MAIN, "static void serve_aside(u32 program) {")
        self.assertEqual(behind.count("xo_smp_answer("), 5)       # V1.25.0: a film's picture, never waited for.
        self.assertEqual(function(MAIN, "static void bring_back(u32 program) {").count("xo_smp_answer("), 1)
        self.assertEqual(len(re.findall(r"\bserve_behind\(\);", MAIN)), 3)
        self.assertEqual(len(re.findall(r"\bserve_media\(\);", MAIN)), 2)
        self.assertEqual(MAIN.count("attend_program(program, opened[program].helper, &leave)"), 1)
        self.assertEqual(len(re.findall(r"\battend_program\(", MAIN)), 2)       # Its definition and that call.


if __name__ == "__main__":
    if "--faults" in sys.argv:
        for i in range(len(FAULTS)):
            fault, (ended, words) = try_fault(i)
            print("%-45s %s" % (fault, "NOT NOTICED" if ended == 0 else (words.strip().split(NL) or [""])[-1][:110] or ended), flush=True)
    else:
        unittest.main()
