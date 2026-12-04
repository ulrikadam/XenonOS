/* GARDE.XOA: tries what a program without rights must not be able to do
 * (docs/PROTECTION.md). It runs as every program does unless it asks for
 * all rights: in the processor's problem state, with nothing but its own
 * memory, asking the kernel for everything else.
 *
 *   A     : write a word in the kernel's memory
 *   X     : read a word of the kernel's memory
 *   Y     : read the machine state, an instruction kept for the kernel
 *   RB    : a vector instruction, not allowed to such a program
 *   START : borrow memory, use it, give it back, then read it again
 *   LB    : a loop without end that asks for nothing
 *   B     : leave
 *
 * Each of the first five must end with the kernel stopping this program
 * and saying why, never with the line that says it went through. The loop
 * must end from the Guide button's panel, or with the four buttons that
 * stop any program. When it starts, the program also looks at its floating
 * point registers: they must all be empty. Its result is the number of
 * seconds it ran.
 */
#define XO_APP_NEEDS 8                   /* Everything, without rights. */
#define XO_APP_FLOAT 1                  /* For the instructions that store the registers: nothing is computed. */
#include "xo_app.h"

#ifndef __powerpc__
int _fltused = 0;
#endif

#define KERNEL_ADDRESS 0x00100000u      /* Where the kernel's first instruction is. */
#define BORROWED 0x20000u               /* Two blocks of 64 KiB. */

/* What must not go through. On the PC nothing is tried: there, the tests
 * only follow the program's text and its buttons. */
static u32 poke(void) {
#if defined(__powerpc__)
    *(volatile u32 *)KERNEL_ADDRESS = 0;
    return 1;
#else
    return 0;
#endif
}

static u32 peek(u32 *value) {
#if defined(__powerpc__)
    *value = *(volatile u32 *)KERNEL_ADDRESS;
    return 1;
#else
    *value = 0;
    return 0;
#endif
}

static u32 machine_state(u32 *value) {
#if defined(__powerpc__)
    u32 state;
    __asm__ volatile ("mfmsr %0" : "=r"(state));
    *value = state;
    return 1;
#else
    *value = 0;
    return 0;
#endif
}

static u32 vector(void) {
#if defined(__powerpc__)
    __asm__ volatile (".long 0x100004c4");      /* vxor v0, v0, v0 */
    return 1;
#else
    return 0;
#endif
}

static void endless(void) {
#if defined(__powerpc__)
    for (;;) __asm__ volatile ("");
#endif
}

/* 1 when the thirty-two floating point registers hold zero, 0 when one
 * does not, 2 where it cannot be known. Called before anything else. */
static u32 empty_registers(void) {
#if defined(__powerpc__)
    static u32 words[64] __attribute__((aligned(8)));
    u32 sum = 0;
    __asm__ volatile (
        "stfd 0,0(%0)\n stfd 1,8(%0)\n stfd 2,16(%0)\n stfd 3,24(%0)\n stfd 4,32(%0)\n stfd 5,40(%0)\n"
        "stfd 6,48(%0)\n stfd 7,56(%0)\n stfd 8,64(%0)\n stfd 9,72(%0)\n stfd 10,80(%0)\n stfd 11,88(%0)\n"
        "stfd 12,96(%0)\n stfd 13,104(%0)\n stfd 14,112(%0)\n stfd 15,120(%0)\n stfd 16,128(%0)\n"
        "stfd 17,136(%0)\n stfd 18,144(%0)\n stfd 19,152(%0)\n stfd 20,160(%0)\n stfd 21,168(%0)\n"
        "stfd 22,176(%0)\n stfd 23,184(%0)\n stfd 24,192(%0)\n stfd 25,200(%0)\n stfd 26,208(%0)\n"
        "stfd 27,216(%0)\n stfd 28,224(%0)\n stfd 29,232(%0)\n stfd 30,240(%0)\n stfd 31,248(%0)\n"
        : : "b"(words) : "memory");
    for (u32 i = 0; i < 64u; ++i) sum |= words[i];
    return !sum;
#else
    return 2;
#endif
}

static void line(const struct xo_api *api, u32 row, u32 color, const char *text) {
    api->locate(row, 0);
    api->color(color);
    api->puts(text);
}

#define BLANK "                                                            "

static void went_through(const struct xo_api *api, const char *what, u32 done, u32 value) {
    line(api, 16, XO_COLOR_WHITE, BLANK);
    line(api, 17, XO_COLOR_WHITE, BLANK);
    api->locate(16, 0);
    if (done) {
        api->color(XO_COLOR_RED);
        api->puts(what);
        api->puts(" : C'EST PASSE, VALEUR ");
        api->put_hex(value);
        line(api, 17, XO_COLOR_RED, "LE PROGRAMME N'EST PAS TENU A L'ECART.");
    } else {
        api->color(XO_COLOR_GREY);
        api->puts(what);
        api->puts(" : PAS TENTE ICI.");
    }
}

/* Memory is lent full of zeros, can be used, and is out of reach once it
 * was given back, which the last read checks. */
static void borrow(const struct xo_api *api) {
    volatile u32 *memory = (volatile u32 *)api->memory_take(BORROWED);
    u32 wrong = 0;
    line(api, 16, XO_COLOR_WHITE, BLANK);
    line(api, 17, XO_COLOR_WHITE, BLANK);
    if (!memory) {
        line(api, 16, XO_COLOR_AMBER, "MEMOIRE : LE NOYAU N'EN PRETE PAS.");
        return;
    }
    for (u32 i = 0; i < BORROWED / 4u; ++i) wrong |= memory[i];
    for (u32 i = 0; i < BORROWED / 4u; ++i) memory[i] = i * 0x01000193u + 1u;
    for (u32 i = 0; i < BORROWED / 4u; ++i) wrong |= memory[i] ^ (i * 0x01000193u + 1u);
    line(api, 16, wrong ? XO_COLOR_RED : XO_COLOR_GREEN, wrong ? "MEMOIRE PRETEE : FAUSSE" : "MEMOIRE PRETEE : BONNE");
    api->sleep_ms(1500);                /* Long enough to be read. */
    api->memory_give((void *)memory);
#if defined(__powerpc__)
    u32 value = memory[0];
    went_through(api, "MEMOIRE RENDUE RELUE", 1, value);
#endif
}

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    u32 empty = empty_registers();
    u32 held = 0xffffffffu, started = api->uptime_ms(), shown = 0xffffffffu, value = 0;

    api->clear();
    line(api, 0, XO_COLOR_TITLE, "GARDE : UN PROGRAMME SANS DROITS");
    line(api, 2, XO_COLOR_WHITE, "IL NE VOIT QUE SA MEMOIRE ET DEMANDE TOUT LE RESTE AU NOYAU.");
    line(api, 4, XO_COLOR_GREY, "A     : ECRIRE DANS LE NOYAU");
    line(api, 5, XO_COLOR_GREY, "X     : LIRE DANS LE NOYAU");
    line(api, 6, XO_COLOR_GREY, "Y     : INSTRUCTION RESERVEE AU NOYAU");
    line(api, 7, XO_COLOR_GREY, "RB    : CALCUL VECTORIEL");
    line(api, 8, XO_COLOR_GREY, "START : MEMOIRE PRETEE, RENDUE, PUIS RELUE");
    line(api, 9, XO_COLOR_GREY, "LB    : BOUCLE SANS FIN");
    line(api, 10, XO_COLOR_GREY, "B     : QUITTER");
    line(api, 12, XO_COLOR_AMBER, "A, X, Y, RB, START : LE NOYAU DOIT ARRETER CE PROGRAMME.");
    line(api, 13, XO_COLOR_AMBER, "LB : BOUTON GUIDE, PUIS \"ARRETER LE PROGRAMME\".");
    line(api, 14, empty ? XO_COLOR_GREEN : XO_COLOR_RED,
         empty == 2u ? "REGISTRES DE CALCUL : PAS REGARDES ICI" : empty ? "REGISTRES DE CALCUL VIDES AU DEPART : OUI"
                                                                       : "REGISTRES DE CALCUL VIDES AU DEPART : NON");

    for (;;) {
        u32 buttons = api->pad(&pad) ? pad.buttons : 0, pressed = buttons & ~held;
        u32 seconds = (api->uptime_ms() - started) / 1000u;
        held = buttons;
        if (seconds != shown) {
            shown = seconds;
            api->locate(19, 0);
            api->color(XO_COLOR_WHITE);
            api->puts("EN ROUTE DEPUIS ");
            api->put_dec(seconds);
            api->puts(" S   ");
        }
        if (pressed & XO_PAD_B) return seconds;
        if (pressed & XO_PAD_A) went_through(api, "ECRITURE DANS LE NOYAU", poke(), 0);
        if (pressed & XO_PAD_X) went_through(api, "LECTURE DU NOYAU", peek(&value), value);
        if (pressed & XO_PAD_Y) went_through(api, "INSTRUCTION RESERVEE", machine_state(&value), value);
        if (pressed & XO_PAD_RB) went_through(api, "CALCUL VECTORIEL", vector(), 0);
        if (pressed & XO_PAD_START) borrow(api);
        if (pressed & XO_PAD_LB) {
            line(api, 16, XO_COLOR_AMBER, "BOUCLE SANS FIN...");
            api->sleep_ms(100);         /* The line is shown before the program stops asking. */
            endless();
        }
        api->sleep_ms(20);
    }
}

XO_APP(run);
