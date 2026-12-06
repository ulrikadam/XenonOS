#include "screen.h"
#include "version.h"

void xo_screen_boot(u32 selftest_error, const struct xo_video_config *video,
                    u32 msr, u32 pir) {
    xo_console_color(XO_TITLE);
    xo_console_puts("XENONOS " XO_VERSION "\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("BONJOUR ! NOYAU DEMARRE\n");
    xo_console_color(selftest_error ? XO_RED : XO_GREEN);
    xo_console_puts(selftest_error ? "TEST MEMOIRE ECHEC " : "TEST MEMOIRE OK");
    if (selftest_error) xo_console_dec(selftest_error);
    xo_console_putc('\n');
    xo_console_color(XO_GREY);
    xo_console_puts("VIDEO ");
    xo_console_dec(video->width);
    xo_console_putc('X');
    xo_console_dec(video->height);
    xo_console_puts(" PAS ");
    xo_console_dec(video->pitch);
    xo_console_puts("  TEXTE ");
    xo_console_dec(xo_console_cols());
    xo_console_putc('X');
    xo_console_dec(xo_console_rows());
    xo_console_puts("\nMSR ");
    xo_console_hex(msr);
    xo_console_puts("  PIR ");
    xo_console_dec(pir);
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
}

static char *append(char *out, const char *text) {
    while (*text) *out++ = *text++;
    return out;
}

static char *append_hex(char *out, u32 value, u32 digits) {
    while (digits--) *out++ = "0123456789ABCDEF"[(value >> (digits * 4u)) & 15u];
    return out;
}

void xo_screen_status(u32 count, u32 fallback, const struct xo_pad_state *pad) {
    char line[72];
    char *out = append(line, fallback ? "BOUCLES  " : "SECONDES ");
    count %= 100000u;
    for (u32 divisor = 10000u; divisor; divisor /= 10u)
        *out++ = (char)('0' + count / divisor % 10u);
    if (pad && !pad->connected) {
        out = append(out, "  MANETTE EN ATTENTE");
    } else if (pad) {
        /* Triggers, then left and right stick as raw hexadecimal X Y. */
        out = append_hex(append(out, " LT "), pad->lt, 2);
        out = append_hex(append(out, " RT "), pad->rt, 2);
        out = append_hex(append(out, " G "), pad->lx, 4);
        out = append_hex(append(out, " "), pad->ly, 4);
        out = append_hex(append(out, " D "), pad->rx, 4);
        out = append_hex(append(out, " "), pad->ry, 4);
    }
    *out = 0;
    xo_console_status(line, fallback ? XO_AMBER : XO_WHITE);
}

void xo_screen_pad_buttons(u32 buttons) {
    static const struct { u32 bit; const char *name; } names[] = {
        {XO_PAD_UP, "HAUT"}, {XO_PAD_DOWN, "BAS"}, {XO_PAD_LEFT, "GAUCHE"},
        {XO_PAD_RIGHT, "DROITE"}, {XO_PAD_START, "START"}, {XO_PAD_BACK, "BACK"},
        {XO_PAD_LS, "LS"}, {XO_PAD_RS, "RS"}, {XO_PAD_LB, "LB"}, {XO_PAD_RB, "RB"},
        {XO_PAD_GUIDE, "GUIDE"}, {XO_PAD_A, "A"}, {XO_PAD_B, "B"}, {XO_PAD_X, "X"},
        {XO_PAD_Y, "Y"}
    };
    xo_console_color(XO_TITLE);
    xo_console_puts("MANETTE :");
    u32 any = 0;
    for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (!(buttons & names[i].bit)) continue;
        xo_console_putc(' ');
        xo_console_puts(names[i].name);
        any = 1;
    }
    if (!any) xo_console_puts(" RELACHEE");
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
}

static const char *vector_name(u32 vector) {
    switch (vector) {
    case 0x100: return "REINITIALISATION";
    case 0x200: return "ERREUR MACHINE";
    case 0x300: return "ACCES DONNEES";
    case 0x380: return "SEGMENT DONNEES";
    case 0x400: return "ACCES CODE";
    case 0x480: return "SEGMENT CODE";
    case 0x500: return "INTERRUPTION EXTERNE";
    case 0x600: return "ALIGNEMENT";
    case 0x700: return "PROGRAMME";
    case 0x800: return "FLOTTANT INDISPONIBLE";
    case 0x900: return "DECREMENTEUR";
    case 0xc00: return "APPEL SYSTEME";
    default: return "AUTRE";
    }
}

static void pair(const char *name, u32 high, u32 low) {
    xo_console_puts(name);
    xo_console_hex(high);
    xo_console_putc(' ');
    xo_console_hex(low);
    xo_console_putc('\n');
}

static void word(const char *name, u32 value) {
    xo_console_puts(name);
    xo_console_hex(value);
}

/* V1.5.1: set while the backup holds the console's keys (kernel/main.c,
 * backup_run): the registers that may carry a piece of them are not shown. */
volatile u32 xo_screen_hide_registers;

u32 xo_screen_crash(const struct xo_crash_frame *f, const struct xo_video_config *video,
                    volatile u32 *pixels, u32 capacity_bytes) {
    if (!f) return 1;
    u32 error = xo_console_init(video, pixels, capacity_bytes, XO_BACKGROUND_CRASH);
    if (error) return error;
    xo_console_color(XO_AMBER);
    xo_console_puts("*** XENONOS : EXCEPTION ");
    xo_console_hex(f->vector);
    xo_console_puts(" ***\n");
    xo_console_puts(vector_name(f->vector));
    xo_console_puts("\n\n");
    xo_console_color(XO_WHITE);
    pair("ADRESSE (SRR0) ", f->srr0_high, f->srr0);
    pair("ETAT    (SRR1) ", f->srr1_high, f->srr1);
    pair("DONNEE  (DAR)  ", f->dar_high, f->dar);
    word("DSISR ", f->dsisr);
    word("  PIR ", f->pir);
    xo_console_putc('\n');
    word("LR ", f->lr);
    if (!xo_screen_hide_registers) word("  CTR ", f->ctr);
    word("  R1 ", f->r1);
    xo_console_putc('\n');
    if (xo_screen_hide_registers) {             /* 40 columns at most, as the rest. */
        xo_console_puts("R0 R3 R4 CTR : CACHES (SAUVEGARDE)");
    } else {
        word("R0 ", f->r0);
        word("  R3 ", f->r3);
        word("  R4 ", f->r4);
    }
    xo_console_puts("\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("NOYAU ARRETE. RIEN N'A ETE ECRIT SUR LA CONSOLE.\n");
    xo_console_puts("ETEINDRE AVEC LE BOUTON D'ALIMENTATION.\n");
    xo_console_status("ARRET SUR EXCEPTION", XO_AMBER);
    return 0;
}
