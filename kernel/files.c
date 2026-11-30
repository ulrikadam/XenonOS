#include "files.h"
#include "console.h"
#include "disk.h"
#include "app.h"
#include "image.h"

/* Browser for the FAT32 volume of the USB key. It only lists folders and
 * shows the first bytes of a file: nothing is ever written to the key.
 */
#define PAGE 14u                /* Entries per screen. */
#define DEPTH 8u                /* Nested folders that can be entered. */
#define PREVIEW_BYTES 600u
#define PREVIEW_LINES 12u

static struct {
    u32 depth, top, cursor, count, more, problem, viewing;
    u32 cluster[DEPTH];
    char name[DEPTH][XO_FAT_NAME_BYTES];
    struct xo_fat_entry page[PAGE];
} files;

static void heading(const char *text) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts(text);
    xo_console_puts("\n\n");
    xo_console_color(XO_WHITE);
}

static void footer(const char *text) {
    xo_console_color(XO_GREY);
    xo_console_putc('\n');
    xo_console_puts(text);
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
}

static const char *explain(u32 problem) {
    if (xo_disk_on_disc()) {
        if (problem == XO_DISK_NO_DRIVE) return "LE LECTEUR DE DISQUE NE REPOND PAS";
        if (problem == XO_DISK_NO_DISC) return "PAS DE DISQUE LISIBLE DANS LE LECTEUR";
        if (problem == XO_DISK_DRIVE_ERROR) return "LE LECTEUR A REFUSE LA LECTURE DE CE DISQUE";
        switch (problem % 100u) {
        case XO_FAT_READ_ERROR: return "ERREUR DE LECTURE DU DISQUE";
        case XO_FAT_NO_PARTITION: return "CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660)";
        default: return "LE CONTENU DU DISQUE EST INCOHERENT OU NON GERE";
        }
    }
    if (problem == XO_DISK_NO_KEY) return "AUCUNE CLE USB LISIBLE N'EST BRANCHEE";
    switch (problem % 100u) {
    case XO_FAT_READ_ERROR: return "ERREUR DE LECTURE DE LA CLE";
    case XO_FAT_NO_PARTITION: return "AUCUNE PARTITION FAT32 SUR LA CLE";
    case XO_FAT_NOT_FAT32: return "LA CLE N'EST PAS FORMATEE EN FAT32";
    default: return "LE SYSTEME DE FICHIERS DE LA CLE EST INCOHERENT";
    }
}

static void load(void) {
    files.count = files.more = 0;
    struct xo_fat *fs = xo_disk_current(&files.problem);
    if (!fs) {
        if (!files.problem) files.problem = XO_FAT_READ_ERROR;
        return;
    }
    u32 error = xo_fat_list(fs, files.cluster[files.depth], files.top, files.page, PAGE,
                            &files.count, &files.more);
    files.problem = error ? 200u + error : 0;
    if (files.cursor >= files.count) files.cursor = files.count ? files.count - 1u : 0;
}

static void draw_list(void) {
    heading(xo_disk_on_disc() ? "FICHIERS DU DISQUE" : "FICHIERS DE LA CLE USB");
    if (files.problem) {
        xo_console_color(XO_AMBER);
        xo_console_puts(explain(files.problem));
        xo_console_putc('\n');
        footer("A : REESSAYER     B : RETOUR");
        return;
    }
    xo_console_color(XO_GREY);
    xo_console_puts("DOSSIER : ");
    xo_console_puts(files.depth ? files.name[files.depth]
                    : xo_disk_on_disc() ? "RACINE DU DISQUE" : "RACINE DE LA CLE");
    xo_console_putc('\n');
    u32 columns = xo_console_cols();
    u32 width = columns > 30u ? columns - 16u : 14u;        /* Room for the size. */
    for (u32 i = 0; i < files.count; ++i) {
        const struct xo_fat_entry *entry = &files.page[i];
        xo_console_color(i == files.cursor ? XO_TITLE : XO_WHITE);
        xo_console_puts(i == files.cursor ? "> " : "  ");
        u32 end = 0;
        for (u32 k = 0; k < width; ++k) {
            if (!end && !entry->name[k]) end = 1;
            xo_console_putc(end ? ' ' : entry->name[k]);
        }
        xo_console_putc(' ');
        if (entry->directory) xo_console_puts("<DOSSIER>");
        else xo_console_dec(entry->size);
        xo_console_putc('\n');
    }
    xo_console_color(XO_GREY);
    if (!files.count) xo_console_puts("  (DOSSIER VIDE)\n");
    if (files.top || files.more) {
        xo_console_puts("ELEMENTS ");
        xo_console_dec(files.top + 1u);
        xo_console_puts(" A ");
        xo_console_dec(files.top + files.count);
        if (files.more) xo_console_puts(", LA SUITE EN DESCENDANT");
        xo_console_putc('\n');
    }
    footer("A : OUVRIR     B : RETOUR");
}

static void draw_file(const struct xo_fat_entry *entry) {
    static u8 data[PREVIEW_BYTES];
    heading(entry->name);
    xo_console_color(XO_GREY);
    xo_console_puts("TAILLE : ");
    xo_console_dec(entry->size);
    xo_console_puts(" OCTETS\n\n");
    xo_console_color(XO_WHITE);
    u32 done = 0, problem = 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    u32 error = fs ? xo_fat_read(fs, entry->cluster, entry->size, 0, data, PREVIEW_BYTES, &done)
                   : XO_FAT_READ_ERROR;
    u32 columns = xo_console_cols(), column = 0, lines = 0, shown = 0;
    for (; shown < done && lines < PREVIEW_LINES; ++shown) {
        u8 byte = data[shown];
        if (byte == '\r') continue;
        if (byte == '\n') {
            xo_console_putc('\n');
            column = 0;
            lines++;
            continue;
        }
        /* Accented letters written the usual way of today's text files
         * (UTF-8, two bytes) become the one-byte code the font knows. */
        if ((byte == 0xc2u || byte == 0xc3u) && shown + 1u < done && (data[shown + 1u] & 0xc0u) == 0x80u) {
            byte = (u8)((byte == 0xc3u ? 0xc0u : 0x80u) | (data[shown + 1u] & 0x3fu));
            shown++;
        }
        /* Anything the font cannot draw shows as a dot. */
        xo_console_putc(byte == '\t' ? ' ' : xo_video_printable(byte) ? (char)byte : '.');
        if (++column >= columns) {
            column = 0;
            lines++;
        }
    }
    if (column) xo_console_putc('\n');
    if (error) {
        xo_console_color(XO_AMBER);
        xo_console_puts(explain(error));
        xo_console_putc('\n');
    } else if (shown < entry->size) {
        xo_console_color(XO_GREY);
        xo_console_puts("(DEBUT DU FICHIER SEULEMENT)\n");
    }
    footer("B : RETOUR");
}

enum { LIST, PREVIEW, CONFIRM, RESULT, PICTURE };

static void draw_confirm(const struct xo_fat_entry *entry) {
    heading(entry->name);
    xo_console_puts("PROGRAMME XENONOS, ");
    xo_console_dec(entry->size);
    xo_console_puts(" OCTETS\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("UN PROGRAMME A TOUS LES DROITS SUR LA CONSOLE.\n");
    xo_console_puts("NE LANCE QUE CEUX DONT TU CONNAIS L'ORIGINE.\n");
    footer("A : LANCER     B : ANNULER");
}

const struct xo_fat_entry *xo_files_selected(void) {
    return ((files.viewing == CONFIRM || files.viewing == PICTURE) && files.cursor < files.count)
           ? &files.page[files.cursor] : 0;
}

u32 xo_files_directory(void) { return files.cluster[files.depth]; }

void xo_files_resume(u32 failed, u32 code) {
    static const char *const problems[] = {
        "", "ERREUR DE LECTURE DU PROGRAMME", "CE FICHIER N'EST PAS UN PROGRAMME XENONOS",
        "FICHIER PROGRAMME MAL FORME", "PROGRAMME PREVU POUR UNE AUTRE ADRESSE MEMOIRE",
        "EN-TETE DE PROGRAMME ABSENT OU INVALIDE",
        "PROGRAMME PREVU POUR UNE AUTRE VERSION DE XENONOS", "ERREUR DE LECTURE DU PROGRAMME"
    };
    heading(files.cursor < files.count ? files.page[files.cursor].name : "PROGRAMME");
    if (failed) {
        xo_console_color(XO_AMBER);
        xo_console_puts(problems[code < 8u ? code : 1u]);
        xo_console_puts("\nLE PROGRAMME N'A PAS ETE LANCE.\n");
    } else if (code == 0xffffffffu) {
        xo_console_color(XO_AMBER);
        xo_console_puts("PROGRAMME INTERROMPU DEPUIS LA MANETTE.\n");
    } else {
        xo_console_color(XO_GREEN);
        xo_console_puts("PROGRAMME TERMINE, RESULTAT ");
        xo_console_dec(code);
        xo_console_putc('\n');
    }
    files.viewing = RESULT;
    footer("B : RETOUR");
}

void xo_files_after_picture(u32 problem) {
    static const char *const problems[] = {
        "", "IMAGE ILLISIBLE", "CE FICHIER N'EST PAS UNE IMAGE BMP",
        "FORMAT D'IMAGE NON PRIS EN CHARGE.\nSEULS LES BMP NON COMPRESSES 8, 24 OU 32 BITS SONT LUS.",
        "FICHIER IMAGE INCOHERENT", "ERREUR DE LECTURE DE L'IMAGE",
        "IMAGE TROP GRANDE (4096 PIXELS DE COTE AU PLUS)"
    };
    if (!problem || problem >= sizeof(problems) / sizeof(problems[0])) {
        files.viewing = LIST;                   /* Shown, or stopped with B. */
        load();
        draw_list();
        return;
    }
    heading(files.cursor < files.count ? files.page[files.cursor].name : "IMAGE");
    xo_console_color(XO_AMBER);
    xo_console_puts(problems[problem]);
    xo_console_putc('\n');
    files.viewing = RESULT;
    footer("B : RETOUR");
}

static void open(u32 disc) {
    xo_disk_select(disc);
    files.depth = files.top = files.cursor = files.viewing = 0;
    files.cluster[0] = 0;
    load();
    draw_list();
}

void xo_files_open(void) { open(0); }
void xo_files_open_disc(void) { open(1); }

u32 xo_files_input(u32 keys) {
    if (files.viewing == CONFIRM && (keys & XO_KEY_OK)) return 2;
    if (files.viewing) {
        if (keys & XO_KEY_BACK) {
            files.viewing = 0;
            load();                         /* The key may have been removed. */
            draw_list();
        }
        return 0;
    }
    if (files.problem) {
        if (keys & XO_KEY_BACK) return 1;
        if (keys & XO_KEY_OK) {
            files.depth = files.top = files.cursor = 0;
            load();
            draw_list();
        }
        return 0;
    }
    if (keys & XO_KEY_UP) {
        if (files.cursor) {
            files.cursor--;
        } else if (files.top) {
            files.top = files.top > PAGE ? files.top - PAGE : 0;
            load();
            files.cursor = files.count ? files.count - 1u : 0;
        }
        draw_list();
    } else if (keys & XO_KEY_DOWN) {
        if (files.cursor + 1u < files.count) {
            files.cursor++;
        } else if (files.more) {
            files.top += PAGE;
            files.cursor = 0;
            load();
        }
        draw_list();
    } else if (keys & XO_KEY_OK) {
        if (!files.count) return 0;
        const struct xo_fat_entry *entry = &files.page[files.cursor];
        if (!entry->directory && xo_image_is_bmp(entry->name)) {
            files.viewing = PICTURE;            /* The caller draws it. */
            return 3;
        } else if (!entry->directory && xo_app_is_program(entry->name)) {
            files.viewing = CONFIRM;
            draw_confirm(entry);
        } else if (!entry->directory) {
            files.viewing = PREVIEW;
            draw_file(entry);
        } else if (files.depth + 1u < DEPTH) {
            files.depth++;
            files.cluster[files.depth] = entry->cluster;
            for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) files.name[files.depth][i] = entry->name[i];
            files.top = files.cursor = 0;
            load();
            draw_list();
        }
    } else if (keys & XO_KEY_BACK) {
        if (!files.depth) return 1;
        files.depth--;
        files.top = files.cursor = 0;
        load();
        draw_list();
    }
    return 0;
}
