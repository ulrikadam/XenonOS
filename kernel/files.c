#include "files.h"
#include "console.h"
#include "disk.h"
#include "app.h"
#include "image.h"
#include "picture.h"
#include "wav.h"
#include "fatx_write.h"

/* Browser for the FAT32 volume of the USB key. It only lists folders and
 * shows the text of a file page by page: nothing is ever written.
 */
#define PAGE 14u                /* Entries per screen. */
#define DEPTH 8u                /* Nested folders that can be entered. */
#define WINDOW 16384u           /* Bytes of a file read for one page: always more than a page. */
#define TEXT_PAGES 2048u        /* Pages whose start is remembered. */
#define TEXT_WIDTH 255u

static struct {
    u32 page, last;             /* Page shown, from 0; 1 when nothing follows it. */
    u32 start[TEXT_PAGES + 1u]; /* Where each page starts in the file. */
} text;

static struct {
    u32 depth, top, cursor, count, more, problem, viewing;
    u32 home;                   /* Hard disk's root: 1 XENONOS is there, 2 it is not, 0 not known. */
    u32 note;                   /* Inside XENONOS: 1 BONJOUR.TXT is there, 2 it is not, 0 not known. */
    u32 folders;                /* Inside XENONOS: 1 the four folders are there, 2 one is not, 0 not known. */
    u32 cluster[DEPTH];
    char name[DEPTH][XO_FAT_NAME_BYTES];
    struct xo_fat_entry page[PAGE];
} files;

static void heading(const char *title) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts(title);
    xo_console_puts("\n\n");
    xo_console_color(XO_WHITE);
}

static void footer(const char *keys) {
    xo_console_color(XO_GREY);
    xo_console_putc('\n');
    xo_console_puts(keys);
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
}

static const char *explain(u32 problem) {
    if (xo_disk_source() == XO_DISK_HARD) {
        if (problem == XO_DISK_NO_HARD) return "PAS DE DISQUE DUR INTERNE";
        if (problem == XO_DISK_HARD_ERROR) return "LE DISQUE DUR NE REPOND PAS COMME ATTENDU";
        switch (problem % 100u) {
        case XO_FAT_READ_ERROR: return "ERREUR DE LECTURE DU DISQUE DUR";
        case XO_FAT_NO_PARTITION: return "PAS DE PARTITION XBOX 360 A L'ENDROIT ATTENDU";
        default: return "LE CONTENU DU DISQUE DUR EST INCOHERENT OU NON GERE";
        }
    }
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

/* `name` (upper case) and `shown`, the case of the letters set aside. */
static u32 same_name(const char *name, const char *shown) {
    u32 k = 0;
    for (; name[k]; ++k) {
        u32 c = (u8)shown[k];
        if ((c >= 'a' && c <= 'z' ? c - 32u : c) != (u8)name[k]) return 0;
    }
    return !shown[k];
}

/* Is `name` in a folder of the hard disk, in any case? 1 yes, 2 no, 0 not
 * known (M88: XENONOS at the root; M89: BONJOUR.TXT inside it). */
static u32 name_state(struct xo_fat *fs, u32 directory, const char *name) {
    static struct xo_fat_entry seen[PAGE];
    for (u32 skip = 0; skip < 4096u; skip += PAGE) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, directory, skip, seen, PAGE, &count, &more)) return 0;
        for (u32 i = 0; i < count; ++i)
            if (same_name(name, seen[i].name)) return 1;
        if (!more) return 2;
    }
    return 0;
}

static void load(void) {
    files.count = files.more = files.home = files.note = files.folders = 0;
    struct xo_fat *fs = xo_disk_current(&files.problem);
    if (!fs) {
        if (!files.problem) files.problem = XO_FAT_READ_ERROR;
        return;
    }
    u32 error = xo_fat_list(fs, files.cluster[files.depth], files.top, files.page, PAGE,
                            &files.count, &files.more);
    files.problem = error ? 200u + error : 0;
    if (files.cursor >= files.count) files.cursor = files.count ? files.count - 1u : 0;
    if (!files.problem && xo_disk_source() == XO_DISK_HARD) {
        if (!files.depth) files.home = name_state(fs, 0, "XENONOS");
        if (files.depth == 1u && same_name("XENONOS", files.name[1])) {
            static const char *const standard[] = {"IMAGES", "MUSIQUE", "VIDEOS", "TEXTES"};
            u32 state = 1;
            files.note = name_state(fs, files.cluster[1], "BONJOUR.TXT");
            for (u32 i = 0; i < 4u && state; ++i) {
                u32 one = name_state(fs, files.cluster[1], standard[i]);
                state = !one ? 0 : one == 2u ? 2u : state;
            }
            files.folders = state;
        }
    }
}

/* A file of the USB key under the cursor, that may be copied (M92). */
static u32 copiable(void) {
    return xo_disk_source() == XO_DISK_KEY && !files.problem && files.cursor < files.count
           && !files.page[files.cursor].directory && xo_disk_copy_allowed(files.page[files.cursor].name);
}

/* Inside XENONOS on the hard disk, with an entry under the cursor (M97). */
static u32 changeable(void) {
    return xo_disk_source() == XO_DISK_HARD && !files.problem && files.depth >= 1u
           && same_name("XENONOS", files.name[1]) && files.cursor < files.count;
}

static void draw_list(void) {
    heading(xo_disk_source() == XO_DISK_HARD ? "DISQUE DUR INTERNE (LECTURE SEULE)"
            : xo_disk_audio() ? "CD AUDIO"
            : xo_disk_on_disc() ? "FICHIERS DU DISQUE" : "FICHIERS DE LA CLE USB");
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
                    : xo_disk_source() == XO_DISK_HARD ? "RACINE DU DISQUE DUR"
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
        if (entry->directory) {
            xo_console_puts("<DOSSIER>");
        } else if (xo_disk_audio()) {
            /* A track: its length, 176 400 bytes of sound a second. */
            u32 seconds = entry->size / 176400u;
            xo_console_dec(seconds / 60u);
            xo_console_putc(':');
            xo_console_putc((char)('0' + seconds % 60u / 10u));
            xo_console_putc((char)('0' + seconds % 10u));
        } else {
            xo_console_dec(entry->size);
        }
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
    if (changeable()) {                             /* M97: above the keys' line, which stays the last. */
        xo_console_color(XO_GREY);
        xo_console_puts("\nSTART : EFFACER OU DEPLACER\n");
    }
    footer(xo_disk_audio() ? "A : ECOUTER     B : RETOUR"
           : copiable() ? "A : OUVRIR     Y : COPIER SUR LE DISQUE DUR     B : RETOUR"
           : files.home == 2u ? "A : OUVRIR     Y : CREER XENONOS     B : RETOUR"
           : files.folders == 2u && files.note == 2u ? "A : OUVRIR  X : CREER LES DOSSIERS  Y : BONJOUR.TXT  B : RETOUR"
           : files.folders == 2u ? "A : OUVRIR     X : CREER LES DOSSIERS     B : RETOUR"
           : files.note == 2u ? "A : OUVRIR     Y : ECRIRE BONJOUR.TXT     B : RETOUR" : "A : OUVRIR     B : RETOUR");
}

/* One character of a text file at `d`, of which `left` bytes were read
 * (`whole`: up to the end of the file). Returns the bytes it takes, 0 when
 * it is cut by the end of what was read; *code receives what to print: a
 * character of the font, a line feed, or 0 for nothing.
 *
 * Texts are written either one byte a character (ISO 8859-1, what the font
 * knows) or in UTF-8, where an accented letter takes two bytes and a
 * typographic sign three. Both are read: a byte that does not start a
 * well-formed UTF-8 sequence is taken as it is. */
static u32 decode(const u8 *d, u32 left, u32 whole, u32 *code) {
    u32 b = d[0];
    *code = 0;
    if (b == '\r') return 1;
    if (b == '\n' || b == '\t') {
        *code = b == '\t' ? ' ' : '\n';
        return 1;
    }
    u32 length = b >= 0xf8u ? 1u : b >= 0xf0u ? 4u : b >= 0xe0u ? 3u : b >= 0xc2u ? 2u : 1u;
    if (length > 1u) {
        if (left < length && !whole) return 0;
        u32 fine = left >= length;
        for (u32 i = 1; fine && i < length; ++i) fine = (d[i] & 0xc0u) == 0x80u;
        if (!fine) length = 1;
    }
    u32 c = b;
    if (length == 2u) c = ((b & 0x1fu) << 6) | (d[1] & 0x3fu);
    if (length == 3u) c = ((b & 0x0fu) << 12) | ((u32)(d[1] & 0x3fu) << 6) | (d[2] & 0x3fu);
    if (length == 4u) c = 0x10000u;
    if (c == 0xfeffu) return length;                    /* The mark some programs put first. */
    /* Signs the font does not have, as their plain look-alike. */
    if (c == 0xa0u || (c >= 0x2000u && c <= 0x200au) || c == 0x202fu) c = ' ';
    else if (c == 0x2018u || c == 0x2019u) c = '\'';
    else if (c == 0x201cu || c == 0x201du) c = '"';
    else if (c == 0x2013u || c == 0x2014u) c = '-';
    else if (c == 0x2022u) c = '*';
    else if (c == 0x2026u) c = '.';
    else if (c == 0x20acu) c = 'E';
    *code = (c < 0x100u && xo_video_printable(c)) ? c : '.';   /* Anything else shows as a dot. */
    return length;
}

/* Shows the page text.page of a file, cutting lines between words, and
 * notes where the next page starts. */
static void draw_file(const struct xo_fat_entry *entry) {
    static u8 data[WINDOW];
    static u8 line[TEXT_WIDTH];
    heading(entry->name);
    xo_console_color(XO_GREY);
    xo_console_puts("TAILLE : ");
    xo_console_dec(entry->size);
    xo_console_puts(" OCTETS");
    if (text.page) {
        xo_console_puts("     PAGE ");
        xo_console_dec(text.page + 1u);
    }
    xo_console_puts("\n\n");
    xo_console_color(XO_WHITE);
    u32 offset = text.start[text.page], done = 0, problem = 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    u32 error = fs ? xo_fat_read(fs, entry->cluster, entry->size, offset, data, WINDOW, &done)
                   : XO_FAT_READ_ERROR;
    if (error) done = 0;
    u32 whole = offset + done >= entry->size;
    u32 width = xo_console_cols() - 1u, rows = xo_console_rows();
    u32 most = rows > 11u ? rows - 7u : 4u, lines = 0, at = 0, cut = 0;
    if (width > TEXT_WIDTH) width = TEXT_WIDTH;
    while (lines < most && at < done && !cut) {
        u32 n = 0, next = at, space_n = 0, space_at = 0;
        while (next < done) {
            u32 code = 0, used = decode(data + next, done - next, whole, &code);
            if (!used) {
                cut = 1;                        /* The rest belongs to the next page. */
                break;
            }
            if (code == '\n') {
                next += used;
                break;
            }
            if (!code) {
                next += used;
                continue;
            }
            if (n == width) {                   /* Full: the line ends at the last space, if any. */
                if (code == ' ') next += used;
                else if (space_n) {
                    n = space_n;
                    next = space_at;
                }
                break;
            }
            line[n++] = (u8)code;
            next += used;
            if (code == ' ') {
                space_n = n;
                space_at = next;
            }
        }
        for (u32 i = 0; i < n; ++i) xo_console_putc((char)line[i]);
        xo_console_putc('\n');
        at = next;
        lines++;
    }
    text.start[text.page + 1u] = offset + at;
    text.last = error || !at || offset + at >= entry->size || text.page + 1u >= TEXT_PAGES;
    if (error) {
        xo_console_color(XO_AMBER);
        xo_console_puts(explain(error));
        xo_console_putc('\n');
    }
    footer(text.last ? (text.page ? "HAUT : PAGE PRECEDENTE     B : RETOUR     (FIN DU FICHIER)" : "B : RETOUR")
           : text.page ? "HAUT, BAS : PAGES     B : RETOUR" : "BAS : PAGE SUIVANTE     B : RETOUR");
}

enum { LIST, PREVIEW, CONFIRM, RESULT, PICTURE, TRACK, MAKE, NOTE, FOLDERS, COPY, ACTIONS, ERASE, DEST, MOVE };

/* Deleting and moving inside XENONOS, and the folder a copy goes in (M97):
 * the folders of XENONOS as read from the hard disk, XENONOS itself first. */
#define PATH_BYTES (DEPTH * XO_FAT_NAME_BYTES + 8u)
static struct {
    u32 row, count, for_copy, chosen, chosen_set;
    u32 home;                                       /* XENONOS's cluster: XENONOS itself, wherever it is listed. */
    struct xo_fat_entry folder[XO_DISK_FOLDERS_MOST];
    char path[PATH_BYTES], to[PATH_BYTES], where[PATH_BYTES];
} pick;

/* Kinds of files that are neither text nor anything read yet: showing
 * them as text would only fill the screen with signs. Returns what to
 * call them, 0 for any other file. */
static const char *unread(const char *name) {
    static const struct { const char *ending, *kind; } known[] = {
        {"MP3", "SON MP3"}, {"OGG", "SON OGG"}, {"FLAC", "SON FLAC"}, {"AAC", "SON AAC"}, {"M4A", "SON M4A"},
        {"WMA", "SON WMA"}, {"MP4", "VIDEO"}, {"AVI", "VIDEO"}, {"MKV", "VIDEO"}, {"WMV", "VIDEO"},
        {"MOV", "VIDEO"}, {"MPG", "VIDEO"}, {"GIF", "IMAGE GIF"}, {"WEBP", "IMAGE WEBP"}, {"TIF", "IMAGE TIFF"},
        {"PDF", "DOCUMENT PDF"}, {"DOC", "DOCUMENT WORD"}, {"DOCX", "DOCUMENT WORD"}, {"ODT", "DOCUMENT"},
        {"XLS", "TABLEAU"}, {"XLSX", "TABLEAU"}, {"ZIP", "ARCHIVE ZIP"}, {"RAR", "ARCHIVE RAR"},
        {"7Z", "ARCHIVE 7Z"}, {"EXE", "PROGRAMME WINDOWS"}, {"XEX", "PROGRAMME XBOX 360"},
        {"ISO", "IMAGE DE DISQUE"}
    };
    u32 length = 0, dot = 0;
    while (name[length]) ++length;
    for (u32 i = 0; i < length; ++i) if (name[i] == '.') dot = i + 1u;
    if (!dot || length - dot > 4u) return 0;
    for (u32 k = 0; k < sizeof(known) / sizeof(known[0]); ++k) {
        u32 i = 0;
        for (; known[k].ending[i]; ++i) {
            char c = name[dot + i];
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            if (c != known[k].ending[i]) break;
        }
        if (!known[k].ending[i] && dot + i == length) return known[k].kind;
    }
    return 0;
}

static void draw_unread(const struct xo_fat_entry *entry, const char *kind) {
    heading(entry->name);
    xo_console_color(XO_GREY);
    xo_console_puts("TAILLE : ");
    xo_console_dec(entry->size);
    xo_console_puts(" OCTETS\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts(kind);
    xo_console_puts("\nXENONOS NE SAIT PAS ENCORE LIRE CE GENRE DE FICHIER.\n");
    footer("B : RETOUR");
}

static void draw_confirm(const struct xo_fat_entry *entry) {
    heading(entry->name);
    xo_console_puts("PROGRAMME XENONOS, ");
    xo_console_dec(entry->size);
    xo_console_puts(" OCTETS\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("S'IL DEMANDE TOUS LES DROITS, TU SERAS PREVENU ENSUITE.\n");
    xo_console_puts("NE LANCE QUE CEUX DONT TU CONNAIS L'ORIGINE.\n");
    footer("A : LANCER     B : ANNULER");
}

/* Before the one write to the hard disk (M88): what will be written, what
 * will not, and the user's copy of their profile and saves. */
static void draw_make(void) {
    heading("ECRIRE SUR LE DISQUE DUR ?");
    xo_console_puts("XENONOS VA CREER UN DOSSIER VIDE NOMME XENONOS\n");
    xo_console_puts("A LA RACINE DU DISQUE DUR. RIEN D'AUTRE NE CHANGE :\n");
    xo_console_puts("NI CONTENT, NI TES PROFILS, NI TES SAUVEGARDES.\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("ECRIT : UNE GRAPPE LIBRE, SA PLACE DANS LA TABLE,\n");
    xo_console_puts("PUIS UNE FICHE DANS LA RACINE, CHAQUE SECTEUR RELU.\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("AS-TU COPIE TON PROFIL ET TES SAUVEGARDES SUR UNE CLE,\n");
    xo_console_puts("DEPUIS LE TABLEAU DE BORD XBOX ? SINON : B.\n");
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : ECRIRE     B : ANNULER");
}

/* Before the second write (M89): one small text file inside XENONOS. */
static void draw_note(void) {
    heading("ECRIRE SUR LE DISQUE DUR ?");
    xo_console_puts("XENONOS VA ECRIRE UN PETIT FICHIER TEXTE, BONJOUR.TXT,\n");
    xo_console_puts("DANS LE DOSSIER XENONOS. RIEN D'AUTRE NE CHANGE :\n");
    xo_console_puts("NI CONTENT, NI TES PROFILS, NI TES SAUVEGARDES.\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("ECRIT : UNE GRAPPE LIBRE, SA PLACE DANS LA TABLE,\n");
    xo_console_puts("PUIS UNE FICHE DANS XENONOS, CHAQUE SECTEUR RELU ;\n");
    xo_console_puts("ENSUITE LE FICHIER EST RELU EN ENTIER.\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("TON PROFIL ET TES SAUVEGARDES SONT-ILS COPIES SUR UNE CLE,\n");
    xo_console_puts("DEPUIS LE TABLEAU DE BORD XBOX ? SINON : B.\n");
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : ECRIRE     B : ANNULER");
}

/* ---- Deleting and moving (M97) */

/* `name` after the `n` bytes of `out`. Never cut: a path too long is
 * emptied, and the writer refuses an empty one. */
static u32 append(char *out, u32 n, const char *name) {
    for (u32 i = 0; name[i]; ++i) {
        if (n + 1u >= PATH_BYTES) {
            out[0] = 0;
            return PATH_BYTES - 1u;
        }
        out[n++] = name[i];
    }
    out[n] = 0;
    return n;
}

/* The folder shown, as the writer is given it: XENONOS/... */
static u32 here(char *out) {
    u32 n = append(out, 0, "XENONOS");
    for (u32 d = 2; d <= files.depth; ++d) {
        n = append(out, n, "/");
        n = append(out, n, files.name[d]);
    }
    return n;
}

static void draw_actions(const struct xo_fat_entry *entry) {
    here(pick.where);
    heading("ECRIRE SUR LE DISQUE DUR ?");
    xo_console_puts(entry->directory ? "QUE FAIRE DE CE DOSSIER ?\n\nNOM : " : "QUE FAIRE DE CE FICHIER ?\n\nNOM : ");
    xo_console_puts(entry->name);
    xo_console_puts("\nDOSSIER : ");
    xo_console_puts(pick.where);
    xo_console_puts("\n\n");
    xo_console_color(pick.row == 0u ? XO_TITLE : XO_WHITE);
    xo_console_puts(pick.row == 0u ? "> EFFACER\n" : "  EFFACER\n");
    if (!entry->directory) {                        /* Folders do not move. */
        xo_console_color(pick.row == 1u ? XO_TITLE : XO_WHITE);
        xo_console_puts(pick.row == 1u ? "> DEPLACER VERS...\n" : "  DEPLACER VERS...\n");
    }
    footer("A : CHOISIR     B : ANNULER");
}

static void draw_erase(const struct xo_fat_entry *entry) {
    heading("ECRIRE SUR LE DISQUE DUR ?");
    xo_console_puts(entry->directory ? "XENONOS VA EFFACER CE DOSSIER VIDE DU DISQUE DUR :\n\nNOM : "
                                     : "XENONOS VA EFFACER CE FICHIER DU DISQUE DUR :\n\nNOM : ");
    xo_console_puts(entry->name);
    xo_console_puts("\nDOSSIER : ");
    xo_console_puts(pick.where);
    if (!entry->directory) {
        xo_console_puts("\nTAILLE : ");
        xo_console_dec(entry->size);
        xo_console_puts(" OCTETS");
    }
    xo_console_puts("\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("SA FICHE MARQUEE EFFACEE, PUIS SES GRAPPES RENDUES,\n");
    xo_console_puts("CHAQUE SECTEUR RELU. RIEN D'AUTRE NE CHANGE :\n");
    xo_console_puts("NI CONTENT, NI TES PROFILS, NI TES SAUVEGARDES.\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("XENONOS NE SAIT PAS LE RECUPERER ENSUITE.\n");
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : EFFACER     B : ANNULER");
}

static u32 is_home(u32 i) { return pick.folder[i].cluster == pick.home; }

static void draw_dest(void) {
    heading("ECRIRE SUR LE DISQUE DUR ?");
    if (!pick.count) {
        xo_console_color(XO_AMBER);
        xo_console_puts(pick.for_copy ? "DOSSIER XENONOS INTROUVABLE SUR LE DISQUE DUR.\n"
                                      : "AUCUN AUTRE DOSSIER DANS XENONOS.\n");
        footer("B : RETOUR");
        return;
    }
    xo_console_puts(pick.for_copy ? "DANS QUEL DOSSIER COPIER CE FICHIER ?\n\n" : "VERS QUEL DOSSIER DEPLACER CE FICHIER ?\n\n");
    const char *kind = pick.for_copy && files.cursor < files.count ? xo_disk_copy_folder(files.page[files.cursor].name) : 0;
    for (u32 i = 0; i < pick.count; ++i) {
        xo_console_color(i == pick.row ? XO_TITLE : XO_WHITE);
        xo_console_puts(i == pick.row ? "> XENONOS" : "  XENONOS");
        if (!is_home(i)) {
            xo_console_putc('/');
            xo_console_puts(pick.folder[i].name);
        }
        if (kind && (is_home(i) ? !kind[0] : kind[0] && same_name(kind, pick.folder[i].name))) xo_console_puts("  (PREVU)");
        xo_console_putc('\n');
    }
    footer("A : CHOISIR     B : RETOUR");
}

static void draw_move(const struct xo_fat_entry *entry) {
    heading("ECRIRE SUR LE DISQUE DUR ?");
    xo_console_puts("XENONOS VA DEPLACER CE FICHIER :\n\nNOM : ");
    xo_console_puts(entry->name);
    xo_console_puts("\nDE : ");
    xo_console_puts(pick.where);
    xo_console_puts("\nVERS : ");
    xo_console_puts(pick.to);
    xo_console_puts("\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("SA FICHE ECRITE DANS LE DOSSIER D'ARRIVEE, PUIS L'ANCIENNE\n");
    xo_console_puts("MARQUEE EFFACEE, CHAQUE SECTEUR RELU ; LE CONTENU NE BOUGE\n");
    xo_console_puts("PAS. RIEN D'AUTRE NE CHANGE : NI CONTENT, NI TES PROFILS,\n");
    xo_console_puts("NI TES SAUVEGARDES.\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : DEPLACER     B : ANNULER");
}

static const char *write_problem(u32 code) {
    static const char *const problems[] = {
        "", "ERREUR DE LECTURE DU DISQUE DUR", "LE DISQUE DUR A REFUSE OU MAL GARDE UNE ECRITURE",
        "PAS DE PARTITION XBOX 360 A L'ENDROIT ATTENDU", "PARTITION DE FORME INATTENDUE",
        "DOSSIER INCOHERENT : RIEN N'A ETE FAIT", "", "", "CE NOM EST DEJA PRIS", "DOSSIER XENONOS INTROUVABLE", "",
        "LE DOSSIER EST PLEIN", "PLUS DE PLACE SUR LE DISQUE DUR",
        "LA CLOTURE A REFUSE UNE ECRITURE", "UNE GRAPPE A CHANGE ENTRE-TEMPS"
    };
    return code < sizeof(problems) / sizeof(problems[0]) && problems[code][0] ? problems[code] : "ECRITURE REFUSEE";
}

static void after_write(const char *done, u32 code, u32 written, const char *problem) {
    heading("ECRIRE SUR LE DISQUE DUR");
    if (!code) {
        xo_console_color(XO_GREEN);
        xo_console_puts(done);
        xo_console_putc('\n');
    } else {
        xo_console_color(XO_AMBER);
        xo_console_puts(problem ? problem : write_problem(code));
        xo_console_puts(" (CODE ");
        xo_console_dec(code);
        xo_console_puts(").\n");
    }
    xo_console_color(XO_WHITE);
    xo_console_puts("SECTEURS ECRITS : ");
    xo_console_dec(written);
    xo_console_puts("\n\nATTENDS 30 SECONDES AVANT D'ETEINDRE LA CONSOLE.\n");
    files.viewing = RESULT;
    footer("B : RETOUR");
}

/* Before the third write (M90): the four standard folders inside XENONOS. */
static void draw_folders(void) {
    heading("ECRIRE SUR LE DISQUE DUR ?");
    xo_console_puts("XENONOS VA CREER, DANS LE DOSSIER XENONOS, LES DOSSIERS\n");
    xo_console_puts("VIDES IMAGES, MUSIQUE, VIDEOS ET TEXTES : CEUX QUI N'Y\n");
    xo_console_puts("SONT PAS ENCORE. RIEN D'AUTRE NE CHANGE : NI CONTENT,\n");
    xo_console_puts("NI TES PROFILS, NI TES SAUVEGARDES.\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("POUR CHACUN : UNE GRAPPE LIBRE, SA PLACE DANS LA TABLE,\n");
    xo_console_puts("PUIS UNE FICHE DANS XENONOS, CHAQUE SECTEUR RELU.\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("TON PROFIL ET TES SAUVEGARDES SONT-ILS COPIES SUR UNE CLE,\n");
    xo_console_puts("DEPUIS LE TABLEAU DE BORD XBOX ? SINON : B.\n");
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : ECRIRE     B : ANNULER");
}

/* Before a copy (M92): what goes where, and what does not change. */
static void draw_copy(const struct xo_fat_entry *entry) {
    char name[XO_DISK_COPY_NAME];
    const char *folder = xo_files_copy_folder();     /* Chosen with X, or by its kind (M97). */
    xo_disk_copy_name(entry->name, name);
    heading("ECRIRE SUR LE DISQUE DUR ?");
    xo_console_puts("COPIER CE FICHIER DE LA CLE USB SUR LE DISQUE DUR :\n\n");
    xo_console_puts("NOM : ");
    xo_console_puts(name);
    xo_console_puts("\nDOSSIER : XENONOS");
    if (folder[0]) {
        xo_console_putc('/');
        xo_console_puts(folder);
    }
    xo_console_puts("\nTAILLE : ");
    xo_console_dec(entry->size);
    xo_console_puts(" OCTETS\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("UNE GRAPPE LIBRE APRES L'AUTRE, CHAQUE SECTEUR RELU,\n");
    xo_console_puts("LA FICHE EN DERNIER. B PENDANT LA COPIE : TOUT EST RENDU.\n");
    xo_console_puts("RIEN N'EST REMPLACE : NI CONTENT, NI TES PROFILS,\n");
    xo_console_puts("NI TES SAUVEGARDES.\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("TON PROFIL ET TES SAUVEGARDES SONT-ILS COPIES SUR UNE CLE,\n");
    xo_console_puts("DEPUIS LE TABLEAU DE BORD XBOX ? SINON : B.\n");
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : COPIER     X : AUTRE DOSSIER     B : ANNULER");
}

void xo_files_after_copy(u32 code, u32 written, u32 stopped) {
    heading("ECRIRE SUR LE DISQUE DUR");
    xo_console_color(code ? XO_AMBER : stopped ? XO_WHITE : XO_GREEN);
    if (code == XO_DISK_COPY_KEY_ERROR) {
        xo_console_puts("ERREUR DE LECTURE DE LA CLE USB");
    } else if (code == XO_DISK_COPY_REFUSED) {
        xo_console_puts("CE FICHIER NE SE COPIE PAS");
    } else if (code) {
        xo_console_puts(write_problem(code));
    } else {
        xo_console_puts(stopped ? "COPIE ARRETEE : RIEN N'EST RESTE SUR LE DISQUE DUR." : "COPIE FAITE.");
    }
    if (code) {
        xo_console_puts(" (CODE ");
        xo_console_dec(code);
        xo_console_puts(").");
    }
    xo_console_color(XO_WHITE);
    xo_console_puts("\nSECTEURS ECRITS : ");
    xo_console_dec(written);
    xo_console_puts("\n\nATTENDS 30 SECONDES AVANT D'ETEINDRE LA CONSOLE.\n");
    files.viewing = RESULT;
    footer("B : RETOUR");
}

void xo_files_after_folders(u32 code, u32 written, u32 made, u32 already) {
    heading("ECRIRE SUR LE DISQUE DUR");
    xo_console_color(code ? XO_AMBER : XO_GREEN);
    if (code) {
        xo_console_puts(write_problem(code));
        xo_console_puts(" (CODE ");
        xo_console_dec(code);
        xo_console_puts(").\n");
    }
    xo_console_puts("DOSSIERS CREES : ");
    xo_console_dec(made);
    xo_console_puts(", DEJA LA : ");
    xo_console_dec(already);
    xo_console_puts(".\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("SECTEURS ECRITS : ");
    xo_console_dec(written);
    xo_console_puts("\n\nATTENDS 30 SECONDES AVANT D'ETEINDRE LA CONSOLE.\n");
    files.viewing = RESULT;
    footer("B : RETOUR");
}

void xo_files_after_note(u32 code, u32 written, u32 same) {
    after_write(same ? "BONJOUR.TXT ECRIT ET RELU IDENTIQUE." : "BONJOUR.TXT ECRIT, MAIS PAS RELU IDENTIQUE !", code, written, 0);
}

void xo_files_after_home(u32 code, u32 written) { after_write("DOSSIER XENONOS CREE.", code, written, 0); }

/* What went wrong with a deletion or a move (M97). */
static const char *change_problem(u32 code) {
    return code == XO_DISK_PROGRAM_OPEN ? "UN PROGRAMME EST OUVERT : RIEN N'A ETE FAIT"
           : code == XO_FATXW_NOT_FOUND ? "INTROUVABLE : RIEN N'A ETE FAIT"
           : code == XO_FATXW_NOT_EMPTY ? "CE DOSSIER N'EST PAS VIDE : RIEN N'A ETE FAIT"
           : code == XO_FATXW_IS_FOLDER ? "UN DOSSIER NE SE DEPLACE PAS"
           : code == XO_FATXW_OUTSIDE ? "HORS DU DOSSIER XENONOS : RIEN N'A ETE FAIT"
           : code == XO_FATXW_BAD_NAME ? "CE NOM NE S'ECRIT PAS : RIEN N'A ETE FAIT"
           : code == XO_FATXW_BAD_CHAIN ? "FICHIER OU DOSSIER INCOHERENT : RIEN N'A ETE FAIT" : 0;
}

void xo_files_after_delete(u32 code, u32 written) {
    after_write("EFFACE DU DISQUE DUR.", code, written, change_problem(code));
}

void xo_files_after_move(u32 code, u32 written) {
    after_write("FICHIER DEPLACE.", code, written, change_problem(code));
}

const char *xo_files_target(void) {
    return (files.viewing == ERASE || files.viewing == MOVE) && pick.path[0] ? pick.path : 0;
}

const char *xo_files_destination(void) { return files.viewing == MOVE && pick.to[0] ? pick.to : 0; }

const char *xo_files_copy_folder(void) {
    if (files.cursor >= files.count) return "";
    if (pick.chosen_set) return pick.chosen < pick.count && !is_home(pick.chosen) ? pick.folder[pick.chosen].name : "";
    return xo_disk_copy_folder(files.page[files.cursor].name);
}

static void back_to_list(void) {
    files.viewing = LIST;
    load();
    draw_list();
}

/* Nothing alive in the folder (deleted entries are not listed). */
static u32 folder_empty(const struct xo_fat_entry *entry) {
    static struct xo_fat_entry one[1];
    u32 count = 0, more = 0;
    struct xo_fat *fs = xo_disk_current(0);
    if (!fs || xo_fat_list(fs, entry->cluster, 0, one, 1u, &count, &more)) return 0;   /* Not known: not offered. */
    return !count;
}

/* The list of folders, for a copy (1) or a move (0); a move never to the
 * folder the file is in. */
static void open_folders(u32 for_copy) {
    pick.for_copy = for_copy;
    pick.count = xo_disk_home_folders(pick.folder, XO_DISK_FOLDERS_MOST);
    pick.home = pick.count ? pick.folder[0].cluster : 0;
    pick.row = 0;
    if (!for_copy) {
        u32 kept = 0;
        for (u32 i = 0; i < pick.count; ++i) {
            if (pick.folder[i].cluster == files.cluster[files.depth]) continue;
            if (kept != i) {                        /* No structure copy: the kernel has no memcpy. */
                for (u32 k = 0; k < XO_FAT_NAME_BYTES; ++k) pick.folder[kept].name[k] = pick.folder[i].name[k];
                pick.folder[kept].cluster = pick.folder[i].cluster;
            }
            ++kept;
        }
        pick.count = kept;
    } else if (pick.chosen_set && pick.chosen < pick.count) {
        pick.row = pick.chosen;
    } else if (files.cursor < files.count) {
        const char *kind = xo_disk_copy_folder(files.page[files.cursor].name);
        for (u32 i = 0; i < pick.count && kind[0]; ++i)
            if (!is_home(i) && same_name(kind, pick.folder[i].name)) pick.row = i;
    }
    files.viewing = DEST;
    draw_dest();
}

static u32 actions_input(u32 keys) {
    if (keys & XO_KEY_BACK) {
        back_to_list();
        return 0;
    }
    if (files.cursor >= files.count) return 0;
    const struct xo_fat_entry *entry = &files.page[files.cursor];
    if ((keys & (XO_KEY_UP | XO_KEY_DOWN)) && !entry->directory) {
        pick.row ^= 1u;
        draw_actions(entry);
    } else if ((keys & XO_KEY_OK) && pick.row == 0u && entry->directory && !folder_empty(entry)) {
        heading("ECRIRE SUR LE DISQUE DUR");
        xo_console_color(XO_AMBER);
        xo_console_puts("CE DOSSIER N'EST PAS VIDE : EFFACE D'ABORD CE QU'IL CONTIENT.\n");
        files.viewing = RESULT;
        footer("B : RETOUR");
    } else if ((keys & XO_KEY_OK) && pick.row == 0u) {
        u32 n = here(pick.path);
        n = append(pick.path, n, "/");
        append(pick.path, n, entry->name);
        files.viewing = ERASE;
        draw_erase(entry);
    } else if (keys & XO_KEY_OK) {
        open_folders(0);
    }
    return 0;
}

static u32 folders_input(u32 keys) {
    if (keys & XO_KEY_BACK) {
        if (pick.for_copy && files.cursor < files.count) {
            files.viewing = COPY;                   /* The folder as it was. */
            draw_copy(&files.page[files.cursor]);
        } else {
            back_to_list();
        }
        return 0;
    }
    if (!pick.count || files.cursor >= files.count) return 0;
    if (keys & XO_KEY_UP) {
        pick.row = (pick.row + pick.count - 1u) % pick.count;
        draw_dest();
    } else if (keys & XO_KEY_DOWN) {
        pick.row = (pick.row + 1u) % pick.count;
        draw_dest();
    } else if ((keys & XO_KEY_OK) && pick.for_copy) {
        pick.chosen = pick.row;
        pick.chosen_set = 1;
        files.viewing = COPY;
        draw_copy(&files.page[files.cursor]);
    } else if (keys & XO_KEY_OK) {
        const struct xo_fat_entry *entry = &files.page[files.cursor];
        u32 n = append(pick.to, 0, "XENONOS");
        if (!is_home(pick.row)) {
            n = append(pick.to, n, "/");
            append(pick.to, n, pick.folder[pick.row].name);
        }
        n = here(pick.path);
        n = append(pick.path, n, "/");
        append(pick.path, n, entry->name);
        files.viewing = MOVE;
        draw_move(entry);
    }
    return 0;
}

const struct xo_fat_entry *xo_files_selected(void) {
    return ((files.viewing == CONFIRM || files.viewing == PICTURE || files.viewing == TRACK || files.viewing == COPY)
            && files.cursor < files.count)
           ? &files.page[files.cursor] : 0;
}

u32 xo_files_directory(void) { return files.cluster[files.depth]; }

void xo_files_resume(const char *name, u32 failed, u32 code) {
    static const char *const problems[] = {
        "", "ERREUR DE LECTURE DU PROGRAMME", "CE FICHIER N'EST PAS UN PROGRAMME XENONOS",
        "FICHIER PROGRAMME MAL FORME", "PROGRAMME PREVU POUR UNE AUTRE ADRESSE MEMOIRE",
        "EN-TETE DE PROGRAMME ABSENT OU INVALIDE",
        "PROGRAMME PREVU POUR UNE AUTRE VERSION DE XENONOS", "ERREUR DE LECTURE DU PROGRAMME",
        "CE PROGRAMME A TOUS LES DROITS : IL NE TOURNE QUE SEUL,\nET UN AUTRE PROGRAMME EST OUVERT"
    };
    heading(name ? name : files.cursor < files.count ? files.page[files.cursor].name : "PROGRAMME");
    if (failed) {
        xo_console_color(XO_AMBER);
        xo_console_puts(problems[code < sizeof(problems) / sizeof(problems[0]) ? code : 1u]);
        xo_console_puts("\nLE PROGRAMME N'A PAS ETE LANCE.\n");
    } else if (code == XO_FILES_WAITING) {
        xo_console_color(XO_GREEN);
        xo_console_puts("LE PROGRAMME RESTE OUVERT ET ATTEND.\n");
        xo_console_color(XO_WHITE);
        xo_console_puts("BOUTON GUIDE : Y REVENIR, OU L'ARRETER.\n");
    } else if (code == 0xffffffffu) {
        xo_console_color(XO_AMBER);
        xo_console_puts("PROGRAMME INTERROMPU DEPUIS LA MANETTE.\n");
    } else if (code == 0xfffffffcu) {
        /* A program without rights that did what it may not (docs/PROTECTION.md). */
        xo_console_color(XO_AMBER);
        xo_console_puts("PROGRAMME ARRETE PAR LE NOYAU : IL A FAIT UNE FAUTE.\n");
    } else if (code == 0xfffffffbu) {
        xo_console_color(XO_WHITE);
        xo_console_puts("PROGRAMME PAS LANCE, COMME TU L'AS DEMANDE.\n");
    } else if (code == 0xfffffffau) {
        xo_console_color(XO_AMBER);
        xo_console_puts("PROGRAMME ARRETE : INTERRUPTION INATTENDUE DU PROCESSEUR.\n");
    } else if (code == 0xfffffffdu) {
        xo_console_color(XO_AMBER);
        xo_console_puts("PROGRAMME SANS DROITS PAS LANCE :\nAUCUN FIL LIBRE, OU MINUTERIE ETEINTE.\n");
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
        "", "IMAGE ILLISIBLE", "CE FICHIER N'EST PAS L'IMAGE QUE SON NOM ANNONCE",
        "FORMAT D'IMAGE NON PRIS EN CHARGE.\nSEULS LES BMP NON COMPRESSES 8, 24 OU 32 BITS SONT LUS.",
        "FICHIER IMAGE INCOHERENT", "ERREUR DE LECTURE DU FICHIER",
        "IMAGE TROP GRANDE (4096 PIXELS DE COTE AU PLUS)",
        "CETTE SORTE D'IMAGE N'EST PAS LUE.\nJPEG PROGRESSIF OU PNG ENTRELACE : A REENREGISTRER AUTREMENT.",
        "IMAGE TROP GRANDE (32 MILLIONS DE POINTS AU PLUS)",
        "CE FICHIER N'EST PAS UN SON WAV LISIBLE",
        "SON NON PRIS EN CHARGE.\nSEULS LES WAV NON COMPRESSES (PCM) SONT LUS.",
        "FICHIER TROP GROS (32 MO AU PLUS)"
    };
    if (!problem || problem >= sizeof(problems) / sizeof(problems[0])) {
        files.viewing = LIST;                   /* Shown, or stopped with B. */
        load();
        draw_list();
        return;
    }
    heading(files.cursor < files.count ? files.page[files.cursor].name : "FICHIER");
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

void xo_files_open(void) { open(XO_DISK_KEY); }
void xo_files_open_disc(void) { open(XO_DISK_DISC); }
void xo_files_open_hard(void) { open(XO_DISK_HARD); }

u32 xo_files_input(u32 keys) {
    if (files.viewing == CONFIRM && (keys & XO_KEY_OK)) return 2;
    if (files.viewing == MAKE && (keys & XO_KEY_OK)) return 6;      /* The caller writes. */
    if (files.viewing == NOTE && (keys & XO_KEY_OK)) return 7;      /* The caller writes (M89). */
    if (files.viewing == FOLDERS && (keys & XO_KEY_OK)) return 8;   /* The caller writes (M90). */
    if (files.viewing == COPY && (keys & XO_KEY_OK)) return 9;      /* The caller copies (M92). */
    if (files.viewing == COPY && (keys & XO_KEY_FOLDERS)) {         /* Another folder of XENONOS (M97). */
        open_folders(1);
        return 0;
    }
    if (files.viewing == ERASE && (keys & XO_KEY_OK)) return 10;    /* The caller deletes (M97). */
    if (files.viewing == MOVE && (keys & XO_KEY_OK)) return 11;     /* The caller moves (M97). */
    if (files.viewing == ACTIONS) return actions_input(keys);
    if (files.viewing == DEST) return folders_input(keys);
    if (files.viewing == PREVIEW && files.cursor < files.count && !(keys & XO_KEY_BACK)) {
        if ((keys & (XO_KEY_DOWN | XO_KEY_NEXT | XO_KEY_OK)) && !text.last) text.page++;
        else if ((keys & (XO_KEY_UP | XO_KEY_PREVIOUS)) && text.page) text.page--;
        else return 0;
        draw_file(&files.page[files.cursor]);
        return 0;
    }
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
        if (!entry->directory && xo_disk_audio()) {
            files.viewing = TRACK;              /* The caller plays it. */
            return 4;
        } else if (!entry->directory && (xo_image_is_bmp(entry->name) || xo_picture_is(entry->name))) {
            files.viewing = PICTURE;            /* The caller draws it. */
            return 3;
        } else if (!entry->directory && xo_wav_is(entry->name)) {
            files.viewing = TRACK;              /* The caller plays it. */
            return 5;
        } else if (!entry->directory && xo_app_is_program(entry->name)) {
            files.viewing = CONFIRM;
            draw_confirm(entry);
        } else if (!entry->directory && unread(entry->name)) {
            files.viewing = RESULT;
            draw_unread(entry, unread(entry->name));
        } else if (!entry->directory) {
            files.viewing = PREVIEW;
            text.page = text.start[0] = 0;
            draw_file(entry);
        } else if (files.depth + 1u < DEPTH) {
            files.depth++;
            files.cluster[files.depth] = entry->cluster;
            for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) files.name[files.depth][i] = entry->name[i];
            files.top = files.cursor = 0;
            load();
            draw_list();
        }
    } else if ((keys & XO_KEY_MAKE) && copiable()) {
        pick.chosen_set = 0;                        /* Its kind's folder, until X chooses another. */
        files.viewing = COPY;
        draw_copy(&files.page[files.cursor]);
    } else if ((keys & XO_KEY_MAKE) && files.home == 2u && !files.depth && xo_disk_source() == XO_DISK_HARD) {
        files.viewing = MAKE;
        draw_make();
    } else if ((keys & XO_KEY_MAKE) && files.note == 2u && files.depth == 1u && xo_disk_source() == XO_DISK_HARD) {
        files.viewing = NOTE;
        draw_note();
    } else if ((keys & XO_KEY_FOLDERS) && files.folders == 2u && files.depth == 1u && xo_disk_source() == XO_DISK_HARD) {
        files.viewing = FOLDERS;
        draw_folders();
    } else if ((keys & XO_KEY_MENU) && changeable()) {
        pick.row = 0;
        files.viewing = ACTIONS;
        draw_actions(&files.page[files.cursor]);
    } else if (keys & XO_KEY_BACK) {
        if (!files.depth) return 1;
        files.depth--;
        files.top = files.cursor = 0;
        load();
        draw_list();
    }
    return 0;
}
