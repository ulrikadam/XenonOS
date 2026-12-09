/* libxo: the pad and the mouse, as a game reads them (xo.h). */
#define XO_APP_LIBRARY 1                       /* One of libxo's own files (xo_app.h). */
#include "xo.h"

#define REPEAT_FIRST_MS 400u
#define REPEAT_NEXT_MS 80u
#define DEAD_ZONE 7849                          /* About a quarter of the stick's travel. */

static struct xo_pad_state pad;
static u32 connected, before, now_held, repeat_at, repeat_due;
static struct xo_app_mouse mouse;
static u32 mouse_before, mouse_known;
static int wheel;

void xo_pad_reset(void) {
    memset(&pad, 0, sizeof(pad));
    connected = before = now_held = repeat_at = repeat_due = 0;
    mouse_before = mouse_known = 0;
    wheel = 0;
    xo_pad_update();
    before = now_held;                          /* What is already held at the start is not "pressed". */
    mouse_before = mouse.buttons;
}

void xo_pad_update(void) {
    u32 t = xo->uptime_ms();
    before = now_held;
    connected = xo->pad(&pad);
    now_held = pad.buttons;
    /* Repeated presses: the first at once, the next after 400 ms, then every 80 ms. */
    u32 fresh = now_held & ~before;
    repeat_due = fresh;
    if (fresh) {
        repeat_at = t + REPEAT_FIRST_MS;
    } else if (now_held && (int)(t - repeat_at) >= 0) {
        repeat_due = now_held;
        repeat_at = t + REPEAT_NEXT_MS;
    }
    mouse_before = mouse.buttons;
    wheel = 0;
    if (xo->version >= 10u) {
        mouse_known = xo->mouse(&mouse);
        wheel = mouse.wheel;
    }
}

u32 xo_held(u32 buttons) { return (now_held & buttons) != 0; }
u32 xo_pressed(u32 buttons) { return (now_held & ~before & buttons) != 0; }
u32 xo_released(u32 buttons) { return (~now_held & before & buttons) != 0; }
u32 xo_repeat(u32 buttons) { return (repeat_due & buttons) != 0; }
u32 xo_pad_connected(void) { return connected; }
const struct xo_pad_state *xo_pad_state(void) { return &pad; }

/* A raw 16-bit stick value as -100 to 100, 0 inside the dead zone. */
static int scaled(u32 raw) {
    int v = (int)(raw & 0xffffu);
    if (v >= 0x8000) v -= 0x10000;
    int a = v < 0 ? -v : v;
    if (a <= DEAD_ZONE) return 0;
    if (a > 32767) a = 32767;
    int s = (a - DEAD_ZONE) * 100 / (32767 - DEAD_ZONE);
    return v < 0 ? -s : s;
}

int xo_stick_x(void) { return scaled(pad.lx); }
int xo_stick_y(void) { return -scaled(pad.ly); }   /* The pad says up positive; the screen, down. */
int xo_stick2_x(void) { return scaled(pad.rx); }
int xo_stick2_y(void) { return -scaled(pad.ry); }
u32 xo_trigger_left(void) { return pad.lt; }
u32 xo_trigger_right(void) { return pad.rt; }

u32 xo_direction(void) {
    u32 d = now_held & (XO_PAD_UP | XO_PAD_DOWN | XO_PAD_LEFT | XO_PAD_RIGHT);
    int x = xo_stick_x(), y = xo_stick_y();
    if (x < -40) d |= XO_PAD_LEFT;
    if (x > 40) d |= XO_PAD_RIGHT;
    if (y < -40) d |= XO_PAD_UP;
    if (y > 40) d |= XO_PAD_DOWN;
    return d;
}

void xo_canvas_map(int *x, int *y);            /* xo_draw.c's: the screen's point as the canvas's. */

int xo_mouse_x(void) {
    int x = (int)mouse.x, y = (int)mouse.y;
    if (!mouse_known) return -1;
    xo_canvas_map(&x, &y);
    return x;
}
int xo_mouse_y(void) {
    int x = (int)mouse.x, y = (int)mouse.y;
    if (!mouse_known) return -1;
    xo_canvas_map(&x, &y);
    return y;
}
u32 xo_mouse_held(u32 button) { return (mouse.buttons & button) != 0; }
u32 xo_mouse_pressed(u32 button) { return (mouse.buttons & ~mouse_before & button) != 0; }
int xo_mouse_wheel(void) { return wheel; }
