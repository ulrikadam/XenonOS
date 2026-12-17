/* PS1.XOA: the program of the trial disc (essais/essai_disque.py), for the PlayStation's processor. Loaded by the
 * BIOS from the disc as any game is; it draws a shaded triangle on blue through the picture chip's two ports, and a
 * square that the first pad's cross moves, so that the disc, the loading, the picture and the pad are all seen. */
typedef unsigned int u32;
#define GP0 (*(volatile u32 *)0x1f801810u)
#define GP1 (*(volatile u32 *)0x1f801814u)
#define PAD_DATA (*(volatile unsigned char *)0x1f801040u)
#define PAD_STAT (*(volatile unsigned short *)0x1f801044u)
#define PAD_CTRL (*(volatile unsigned short *)0x1f80104au)
#define XY(x, y) ((u32)(((y) << 16) | ((x) & 0xffff)))

static u32 pad_byte(u32 out) {
    PAD_DATA = (unsigned char)out;
    for (u32 wait = 0; wait < 2000u && !(PAD_STAT & 2u); ++wait) {}
    for (u32 wait = 0; wait < 600u; ++wait) { volatile u32 idle = wait; (void)idle; }
    return PAD_DATA;
}

static u32 pad(void) {                                 /* The sixteen buttons, 0 when held; all ones without a pad. */
    u32 low, high;
    PAD_CTRL = 0x0003;
    pad_byte(0x01);
    if (pad_byte(0x42) != 0x41u) { PAD_CTRL = 0; return 0xffffu; }
    pad_byte(0x00);
    low = pad_byte(0x00);
    high = pad_byte(0x00);
    PAD_CTRL = 0;
    return low | (high << 8);
}

void start(void) {
    u32 x = 150, y = 100;
    GP1 = 0x00000000u;                                  /* Reset. */
    GP1 = 0x08000001u;                                  /* 320 by 240. */
    GP1 = 0x06c60260u;
    GP1 = 0x07040010u;
    GP1 = 0x05000000u;
    GP0 = 0xe1000400u;                                  /* Drawing on what is shown is allowed. */
    GP0 = 0xe3000000u;
    GP0 = 0xe4000000u | (239u << 10) | 319u;
    GP0 = 0xe5000000u;
    GP1 = 0x03000000u;                                  /* The picture on. */
    for (;;) {
        u32 held = ~pad();
        if (held & 0x0080u) x -= 2u;                    /* Left, right, up, down. */
        if (held & 0x0020u) x += 2u;
        if (held & 0x0010u) y -= 2u;
        if (held & 0x0040u) y += 2u;
        GP0 = 0x02400000u;                              /* Blue all over. */
        GP0 = 0;
        GP0 = (240u << 16) | 320u;
        GP0 = 0x300000ffu; GP0 = XY(160, 30);           /* Red at the top, */
        GP0 = 0x0000ff00u; GP0 = XY(60, 200);           /* green at the left, */
        GP0 = 0x00ff0000u; GP0 = XY(260, 200);          /* blue at the right. */
        GP0 = 0x60ffffffu; GP0 = XY(x, y); GP0 = (20u << 16) | 20u;        /* The white square. */
        while (GP1 & 0x80000000u) {}                    /* A picture's time: an odd scanline, then the blank. */
        for (u32 lines = 0; lines < 240u; ++lines) {
            while (!(GP1 & 0x80000000u)) {}
            while (GP1 & 0x80000000u) {}
        }
    }
}
