#include "smb.h"                        /* V1.36.0: the network drive's results. */
#include "files.h"
#include "menu.h"                       /* V1.86.0: whether the key's system files are shown. */
#include "console.h"
#include "disk.h"
#include "app.h"
#include "image.h"
#include "picture.h"
#include "wav.h"
#include "fatx_write.h"
#include "keyboard.h"
#include "view.h"
#include "french.h"
#include "games.h"                      /* V1.39.0: the search's words. */
#include "vob.h"                        /* V1.40.0: a DVD-Video's folder. */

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
    u32 floor;                  /* M125: B at this depth leaves the browser (a folder Multimédia opened). */
    u32 direct;                 /* M125: opened at a program's question: B leaves the browser. */
    u32 cluster[DEPTH];
    char name[DEPTH][XO_FAT_NAME_BYTES];
    struct xo_fat_entry page[PAGE];
} files;

/* V1.8.0 (the user's request): files marked to be copied together (RB one,
 * LB every file of the folder), or every track of an audio CD (X, "rip").
 * Forgotten when the folder or the source changes, and after the copy. */
#define MARKS 64u
static struct {
    u32 count, rip;
    struct xo_fat_entry entry[MARKS];
} marks;

static void marks_clear(void) { marks.count = marks.rip = 0; }

static u32 same_text(const char *a, const char *b) {
    for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 1;
}

static u32 marked(const struct xo_fat_entry *e) {
    for (u32 i = 0; i < marks.count; ++i)
        if (marks.entry[i].cluster == e->cluster && marks.entry[i].size == e->size && same_text(marks.entry[i].name, e->name))
            return i + 1u;
    return 0;
}

static void mark_copy(struct xo_fat_entry *to, const struct xo_fat_entry *from) {
    for (u32 k = 0; k < XO_FAT_NAME_BYTES; ++k) to->name[k] = from->name[k];
    to->directory = from->directory;
    to->size = from->size;
    to->cluster = from->cluster;
    to->attributes = from->attributes;
}

static u32 markable(const struct xo_fat_entry *e) {
    return !files.problem && !e->directory && xo_disk_copy_allowed(e->name)
           && (xo_disk_source() == XO_DISK_KEY || xo_disk_source() == XO_DISK_DISC
               || (xo_disk_source() == XO_DISK_HARD && xo_disk_key_ready()));   /* V1.31.0: onto the key. */
}

static void mark_toggle(const struct xo_fat_entry *e) {
    u32 at = marked(e);
    if (at) {
        for (u32 i = at; i < marks.count; ++i) mark_copy(&marks.entry[i - 1u], &marks.entry[i]);
        marks.count--;
    } else if (markable(e) && marks.count < MARKS) {
        mark_copy(&marks.entry[marks.count++], e);
    }
    if (!marks.count) marks.rip = 0;
}

static u32 system_entry(const struct xo_fat_entry *e);       /* V1.86.0. */

/* Every file of the folder shown, page after page, MARKS at most. */
static void mark_all(void) {
    static struct xo_fat_entry seen[PAGE];
    struct xo_fat *fs = xo_disk_current(0);
    marks_clear();
    for (u32 skip = 0; fs && skip < 4096u && marks.count < MARKS; skip += PAGE) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, files.cluster[files.depth], skip, seen, PAGE, &count, &more)) break;
        for (u32 i = 0; i < count && marks.count < MARKS; ++i)
            if (markable(&seen[i]) && !system_entry(&seen[i])) mark_copy(&marks.entry[marks.count++], &seen[i]);
        if (!more) break;
    }
}

/* V1.39.0 (the user's "comme pour les rom de jeux partout dans lecteur reseau ajoute lb/rb pour changer de
 * page et X pour recherche"): on the network drive, LB and RB (left and right too) go from page to page, round,
 * and X asks for words: the folder then shows only the entries whose name holds each of them, the case and the
 * accents aside (xo_games_match, as in a list of games); B gives the whole folder back. Its list is in memory
 * (kernel/nas.c): it is gone through whole for each page. */
#define FILES_SEARCH_BYTES 32u
static struct {
    char text[FILES_SEARCH_BYTES];      /* The words, "" when none. */
    u32 total, all;                     /* Entries shown (those found), and the folder's. */
    u32 keep;                           /* An entry to come back to (its cluster + 1), once the search let go. */
} finding;

static u32 nas_here(void) { return xo_disk_source() == XO_DISK_NAS; }

/* V1.86.0 (the user's "un système de fichiers cachés activable ou non dans Réglages, de base cacher le noyau, les
 * .sav, etc."): on the key, unless Réglages › Personnalisation › Fichiers système says shown, the browser leaves
 * out what is the system's: at its top the kernel, the start-up chain, the folders XENONOS and APP, the
 * authorities' file; everywhere the saves (.SAV), the files left half written (.new) and what Windows marks hidden
 * or the system's; in GAMES the favourites and the last game. Only shown: nothing is changed on the key. */
static u32 upper_is(const char *name, const char *upper) {
    u32 k = 0;
    for (; upper[k]; ++k) {
        u32 c = (u8)name[k];
        if ((c >= 'a' && c <= 'z' ? c - 32u : c) != (u8)upper[k]) return 0;
    }
    return !name[k];
}

static u32 ends_upper(const char *name, const char *end) {
    u32 n = 0, e = 0;
    while (name[n]) ++n;
    while (end[e]) ++e;
    return n > e && upper_is(name + n - e, end);
}

static u32 hiding(void) { return xo_disk_source() == XO_DISK_KEY && !xo_menu_system_files(); }

static u32 system_entry(const struct xo_fat_entry *e) {
    static const char *const top[] = {"XENON.ELF", "NOYAU.ELF", "BADUPDATEPAYLOAD", "CONTENT", "SYSTEM VOLUME INFORMATION",
                                      "XENONOS", "APP", "CACERT.PEM", "FREEMYXE.INI", "$RECYCLE.BIN"};
    if (!hiding()) return 0;
    if (e->attributes & 0x06u) return 1;                    /* Hidden, system. */
    if (!e->directory && (ends_upper(e->name, ".SAV") || ends_upper(e->name, ".NEW"))) return 1;
    if (!files.depth) {
        if (!e->directory && ends_upper(e->name, ".ELF")) return 1;    /* A kernel kept aside (xenon-ancien.elf). */
        for (u32 k = 0; k < sizeof(top) / sizeof(top[0]); ++k)
            if (upper_is(e->name, top[k])) return 1;
    } else if (files.depth == 1u && upper_is(files.name[1], "GAMES") && !e->directory) {
        return upper_is(e->name, "FAVORIS.TXT") || upper_is(e->name, "DERNIER.TXT");
    }
    return 0;
}
static void finding_clear(void) { finding.text[0] = 0; finding.total = finding.all = finding.keep = 0; }
static u32 nas_pages(void) { return finding.total ? (finding.total + PAGE - 1u) / PAGE : 1u; }

/* The page at files.top of the network drive's folder, among the entries found; files.top moved onto the page
 * of the entry finding.keep names, when it is there, and onto the last page when it went past the end. */
static u32 nas_page(struct xo_fat *fs) {
    static struct xo_fat_entry seen[PAGE];
    for (u32 pass = 0; pass < 2u; ++pass) {
        u32 found = 0, all = 0, kept = 0xffffffffu;
        files.count = files.more = 0;
        for (u32 skip = 0; skip < 4096u + PAGE; skip += PAGE) {
            u32 count = 0, more = 0;
            u32 error = xo_fat_list(fs, files.cluster[files.depth], skip, seen, PAGE, &count, &more);
            if (error) return error;
            for (u32 i = 0; i < count; ++i, ++all) {
                if (system_entry(&seen[i])) continue;              /* V1.86.0. */
                if (finding.text[0] && !xo_games_match(seen[i].name, finding.text)) continue;
                if (finding.keep && seen[i].cluster + 1u == finding.keep) kept = found;
                if (found >= files.top && files.count < PAGE) mark_copy(&files.page[files.count++], &seen[i]);
                found++;
            }
            if (!more) break;
        }
        finding.total = found;
        finding.all = all;
        files.more = found > files.top + files.count;
        if (finding.keep && kept != 0xffffffffu && kept / PAGE * PAGE != files.top) {
            files.top = kept / PAGE * PAGE;
            continue;
        }
        if (finding.keep && kept != 0xffffffffu) files.cursor = kept % PAGE;
        finding.keep = 0;
        if (!files.count && files.top && found) {
            files.top = (found - 1u) / PAGE * PAGE;
            continue;
        }
        break;
    }
    return XO_FAT_OK;
}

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
    if (xo_disk_source() == XO_DISK_NAS) {      /* V1.36.0: what went wrong with the network drive. */
        u32 code = problem == XO_DISK_NO_NAS ? 0xffu
                   : problem >= XO_DISK_NAS_PROBLEM ? problem - XO_DISK_NAS_PROBLEM : xo_disk_nas_why();
        switch (code) {
        case 0xffu: return "AUCUN LECTEUR RESEAU : REGLAGES, RESEAU, LECTEUR RESEAU";
        case XO_SMB_NO_ANSWER: return "LE NAS NE REPOND PAS : SON ADRESSE, LE RESEAU ?";
        case XO_SMB_CLOSED: return "LA CONNEXION AU NAS S'EST COUPEE";
        case XO_SMB_DENIED: return "LE NAS REFUSE CET UTILISATEUR OU CE MOT DE PASSE";
        case XO_SMB_NO_SHARE: return "CE DOSSIER PARTAGE N'EXISTE PAS SUR LE NAS";
        case XO_SMB_NO_DIALECT: return "LE NAS NE PARLE PAS SMB 2 (SEULEMENT SMB 3 ?)";
        case XO_SMB_NO_ACCESS: return "LE NAS REFUSE L'ACCES A CE DOSSIER";
        case XO_SMB_NOT_FOUND: return "CE DOSSIER N'EXISTE PLUS SUR LE NAS";
        case XO_SMB_SIGNATURE: return "SIGNATURE DU NAS INCORRECTE : CONNEXION REFUSEE";
        case XO_SMB_TOO_BIG: return "TROP DE DOSSIERS VUS : RETOUR AU DEBUT DU PARTAGE";
        default: return "LE NAS A REPONDU DE FACON INATTENDUE";
        }
    }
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
        /* M100: B, or another disc. */
        if (problem == XO_DISK_DISC_STOPPED || xo_dvd_report()->outcome == XO_DVD_STOPPED)
            return "LECTURE DU DISQUE ARRETEE (B)";
        if (problem == XO_DISK_DISC_CHANGED || xo_disk_changed()) return "LE DISQUE A CHANGE : B, PUIS IL EST RELU";
        if (problem == XO_DISK_NO_DRIVE) return "LE LECTEUR DE DISQUE NE REPOND PAS";
        if (problem == XO_DISK_NO_DISC) return "PAS DE DISQUE LISIBLE DANS LE LECTEUR";
        if (problem == XO_DISK_DRIVE_ERROR) return "LE LECTEUR A REFUSE LA LECTURE DE CE DISQUE";
        switch (problem % 100u) {
        case XO_FAT_READ_ERROR: return "ERREUR DE LECTURE DU DISQUE";
        case XO_FAT_NO_PARTITION:               /* V1.8.0: named when it can be. */
            return xo_disk_disc_kind() == XO_DISK_KIND_XBOX ? "DISQUE DE JEU XBOX : XENONOS NE LIT PAS LES JEUX"
                   : xo_disk_disc_kind() == XO_DISK_KIND_MAC ? "DISQUE DE MAC SANS VOLUME HFS : NON LU"
                   : "CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660, UDF, HFS)";
        default:                                /* V1.13.0: a Mac's disc the reader could not take. */
            return xo_disk_hfs() == 2u ? "DISQUE DE MAC (HFS) ABIME OU NON GERE : VOIR LE JOURNAL"
                                       : "LE CONTENU DU DISQUE EST INCOHERENT OU NON GERE";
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

static u32 dvd_main;                    /* V1.40.0: inside VIDEO_TS, its main film's title set. */

static void load(void) {
    struct xo_fat *fs = 0;
    for (u32 again = 0; again < 2u; ++again) {
        files.count = files.more = files.home = files.note = files.folders = 0;
        if (xo_disk_changed()) {                /* Another disc, or the tray moved: from its root (M100). */
            xo_disk_renew();
            marks_clear();
            files.depth = files.top = files.cursor = 0;
            files.cluster[0] = 0;
        }
        fs = xo_disk_current(&files.problem);
        if (!fs) {
            if (!files.problem) files.problem = XO_FAT_READ_ERROR;
            return;
        }
        u32 error = nas_here() || hiding() ? nas_page(fs)  /* V1.39.0: its pages, its search; V1.86.0: hidden. */
                  : xo_fat_list(fs, files.cluster[files.depth], files.top, files.page, PAGE,
                                &files.count, &files.more);
        files.problem = error ? 200u + error : 0;
        if (!error || !xo_disk_changed()) break;   /* Else it changed under this very listing. */
    }
    if (files.cursor >= files.count) files.cursor = files.count ? files.count - 1u : 0;
    dvd_main = !files.problem && files.depth && xo_vob_dvd_folder(files.name[files.depth])   /* V1.40.0. */
               ? xo_vob_main(fs, files.cluster[files.depth]) : 0;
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

/* V1.31.0: the key shown; the screens of a write say where it goes (`target_key`: onto the key). */
static u32 on_key(void) { return xo_disk_source() == XO_DISK_KEY; }
static u32 target_key;
static u32 here(char *out);
static u32 append(char *out, u32 n, const char *name);

/* A file of the USB key under the cursor, that may be copied (M92); since
 * M105 a file of a data disc too, or a track of an audio CD (as WAV); since
 * V1.31.0 a file of the hard disk onto the key (Y keeps making XENONOS at
 * the root and BONJOUR.TXT inside it while they are not there). */
static u32 copiable(void) {
    u32 hard = xo_disk_source() == XO_DISK_HARD && !(files.depth == 0u && files.home == 2u)
               && !(files.depth == 1u && files.note == 2u) && xo_disk_key_ready();
    return (xo_disk_source() == XO_DISK_KEY || xo_disk_source() == XO_DISK_DISC || hard) && !files.problem
           && files.cursor < files.count
           && !files.page[files.cursor].directory && xo_disk_copy_allowed(files.page[files.cursor].name);
}

/* The folder of its kind, from the name it takes (M105: a track, MUSIQUE). */
static const char *kind_folder(void) {
    char name[XO_DISK_COPY_NAME];
    xo_disk_copy_target(&files.page[files.cursor], name);
    return xo_disk_copy_folder(name);
}

/* A file of a data disc under the cursor, whose reading may be measured (M98). */
static u32 measurable(void) {
    return xo_disk_source() == XO_DISK_DISC && !xo_disk_audio() && !files.problem && files.cursor < files.count
           && !files.page[files.cursor].directory && files.page[files.cursor].size;
}

/* Inside XENONOS on the hard disk, with an entry under the cursor (M97);
 * since V1.31.0 anywhere on the key, the entry neither protected
 * (xo_fatw_protected) nor read-only. */
static char probe[DEPTH * XO_FAT_NAME_BYTES + 8u];
static u32 changeable(void) {
    if (on_key()) {
        if (files.problem || files.cursor >= files.count || (files.page[files.cursor].attributes & 0x01u)) return 0;
        u32 n = here(probe);
        if (n) n = append(probe, n, "/");
        append(probe, n, files.page[files.cursor].name);
        return xo_disk_key_changeable(probe);
    }
    return xo_disk_source() == XO_DISK_HARD && !files.problem && files.depth >= 1u
           && same_name("XENONOS", files.name[1]) && files.cursor < files.count;
}

/* V1.8.0: inside XENONOS on the hard disk, where a folder may be made;
 * V1.31.0: on the key, but inside what is protected. */
static u32 creatable(void) {
    if (on_key()) return !files.problem && files.depth + 1u < DEPTH && (!here(probe) || xo_disk_key_changeable(probe));
    return xo_disk_source() == XO_DISK_HARD && !files.problem && files.depth >= 1u && files.depth + 1u < DEPTH
           && same_name("XENONOS", files.name[1]);
}

/* V1.40.0 (the user's "tu vas implémenter la lecture de DVD vidéo"): a folder VIDEO_TS is a DVD-Video's (on a
 * disc, or copied onto the key, the hard disk, the network drive). Shown inside it: its main film (the title
 * set whose pieces are the biggest, xo_vob_main) chosen on the way in; A on a film's first piece gives Cinéma
 * the whole film (kernel/main.c, dvd_ready). */
static u32 in_dvd(void) { return files.depth && xo_vob_dvd_folder(files.name[files.depth]); }

/* What a piece is, for its row; 0 for anything else. */
static const char *dvd_kind(const struct xo_fat_entry *e) {
    u32 set = 0, part = 0, n = 0;
    if (!in_dvd() || e->directory) return 0;
    if (xo_vob_name(e->name, &set, &part)) return !part ? "Menu du DVD" : part > 1u ? "Suite du film"
                                                  : set == dvd_main ? "Film du DVD" : "Autre film du DVD";
    while (e->name[n]) ++n;
    if (n > 4u && e->name[n - 4u] == '.' && (same_name("IFO", e->name + n - 3u) || same_name("BUP", e->name + n - 3u)))
        return "Index du DVD";
    return same_name("VIDEO_TS.VOB", e->name) ? "Menu du DVD" : 0;
}

/* Inside VIDEO_TS: the cursor on the main film's first piece, from the page it is on. */
static void dvd_choose(void) {
    char wanted[13] = {'V', 'T', 'S', '_', '0', '0', '_', '1', '.', 'V', 'O', 'B', 0};
    if (!in_dvd() || !dvd_main) return;
    wanted[4] = (char)('0' + dvd_main / 10u);
    wanted[5] = (char)('0' + dvd_main % 10u);
    for (u32 top = 0; top < 1024u; top += PAGE) {
        files.top = top;
        load();
        for (u32 i = 0; i < files.count; ++i)
            if (same_name(wanted, files.page[i].name)) {
                files.cursor = i;
                return;
            }
        if (!files.more) break;
    }
    files.top = files.cursor = 0;
    load();
}

/* M125: a file's pictogram, from its kind. */
static const char *unread(const char *name);
static u32 file_icon(const struct xo_fat_entry *entry) {
    if (entry->directory) return xo_vob_dvd_folder(entry->name) ? XO_ICON_VIDEO : XO_ICON_FOLDER;   /* V1.40.0. */
    if (xo_disk_audio() || xo_wav_is(entry->name)) return XO_ICON_MUSIC;
    if (xo_image_is_bmp(entry->name) || xo_picture_is(entry->name)) return XO_ICON_IMAGE;
    if (xo_app_is_program(entry->name)) return XO_ICON_PLAY;
    const char *kind = unread(entry->name);
    if (kind && kind[0] == 'S') return XO_ICON_MUSIC;
    if (kind && kind[0] == 'V') return XO_ICON_VIDEO;
    if (kind && kind[0] == 'I') return XO_ICON_IMAGE;
    return kind ? XO_ICON_FILE : XO_ICON_TEXT;
}

static u32 put_number(char *out, u32 room, u32 n, u32 value) {
    char digits[11];
    u32 at = 10;
    digits[at] = 0;
    do {
        digits[--at] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (digits[at] && n + 1u < room) out[n++] = digits[at++];
    out[n] = 0;
    return n;
}

static u32 put_words(char *out, u32 room, u32 n, const char *words) {
    while (words && *words && n + 1u < room) out[n++] = *words++;
    out[n] = 0;
    return n;
}

/* "512 o", "14 Ko", "3,4 Mo", "1,2 Go". */
static void size_words(u32 bytes, char *out, u32 room) {
    u32 n;
    if (bytes < 1024u) {
        n = put_number(out, room, 0, bytes);
        put_words(out, room, n, " o");
    } else if (bytes < 1024u * 1024u) {
        n = put_number(out, room, 0, (bytes + 1023u) / 1024u);
        put_words(out, room, n, " Ko");
    } else {
        u32 unit = bytes < 1024u * 1024u * 1024u ? 1024u * 1024u : 1024u * 1024u * 1024u;
        n = put_number(out, room, 0, bytes / unit);
        n = put_words(out, room, n, ",");
        n = put_number(out, room, n, (bytes % unit) / (unit / 10u));
        put_words(out, room, n, unit == 1024u * 1024u ? " Mo" : " Go");
    }
}

/* V1.39.0: on the network drive, what was looked for and how many were found, the page among the pages. */
static u32 nas_place(char *out, u32 room, u32 n) {
    if (finding.text[0]) {
        n = put_words(out, room, n, "  \xb7  \xab ");
        n = put_words(out, room, n, finding.text);
        n = put_words(out, room, n, " \xbb : ");
        n = put_number(out, room, n, finding.total);
        n = put_words(out, room, n, " sur ");
        n = put_number(out, room, n, finding.all);
    }
    if (nas_pages() > 1u) {
        n = put_words(out, room, n, "  \xb7  page ");
        n = put_number(out, room, n, files.top / PAGE + 1u);
        n = put_words(out, room, n, " sur ");
        n = put_number(out, room, n, nas_pages());
    }
    return n;
}

/* The page's description: where it is, its entries, its buttons. */
static void view_list(const char *keys) {
    u32 source = xo_disk_source();
    xo_view_begin(XO_VIEW_LIST, source == XO_DISK_NAS ? XO_ICON_NETWORK : source == XO_DISK_HARD ? XO_ICON_HARDDISK
                  : xo_disk_on_disc() ? XO_ICON_DISC : XO_ICON_USB,
                  source == XO_DISK_NAS ? "Lecteur r\xe9seau" : source == XO_DISK_HARD ? "Disque dur"
                  : xo_disk_audio() ? "CD audio" : xo_disk_on_disc() ? "Disque" : "Cl\xe9 USB");
    char place[112];
    u32 n = put_words(place, sizeof(place), 0, source == XO_DISK_NAS ? "Lecteur r\xe9seau" : source == XO_DISK_HARD
                      ? "Disque dur" : xo_disk_on_disc() ? "Disque" : "Cl\xe9 USB");
    for (u32 d = 1; d <= files.depth && d < DEPTH; ++d) {
        n = put_words(place, sizeof(place), n, "  /  ");
        n = put_words(place, sizeof(place), n, files.name[d]);
    }
    if (nas_here() && !files.problem) n = nas_place(place, sizeof(place), n);
    xo_view_place(place);
    if (files.problem) {
        char said[96];
        xo_french_line(explain(files.problem), said, sizeof(said), 1);
        xo_view_empty(said);
    } else {
        xo_view_empty(nas_here() && finding.text[0] ? "Rien ne correspond \xe0 la recherche." : "Ce dossier est vide");
        for (u32 i = 0; i < files.count; ++i) {
            const struct xo_fat_entry *entry = &files.page[i];
            char detail[32];
            if (entry->directory) {
                put_words(detail, sizeof(detail), 0, xo_vob_dvd_folder(entry->name) ? "DVD vid\xe9o" : "Dossier");
            } else if (xo_disk_audio()) {
                u32 seconds = entry->size / 176400u;
                u32 m = put_number(detail, sizeof(detail), 0, seconds / 60u);
                m = put_words(detail, sizeof(detail), m, ":");
                if (seconds % 60u < 10u) m = put_words(detail, sizeof(detail), m, "0");
                put_number(detail, sizeof(detail), m, seconds % 60u);
            } else if (dvd_kind(entry)) {          /* V1.40.0: a DVD's piece, and its size. */
                char size[16];
                size_words(entry->size, size, sizeof(size));
                put_words(detail, sizeof(detail), put_words(detail, sizeof(detail), put_words(detail, sizeof(detail), 0,
                          dvd_kind(entry)), "  \xb7  "), size);
            } else {
                size_words(entry->size, detail, sizeof(detail));
            }
            if (marked(entry)) {                    /* V1.8.0. */
                char was[32];
                u32 k = 0;
                for (; detail[k] && k + 1u < sizeof(was); ++k) was[k] = detail[k];
                was[k] = 0;
                put_words(detail, sizeof(detail), put_words(detail, sizeof(detail), 0, "Marqu\xe9  \xb7  "), was);
            }
            xo_view_row(file_icon(entry), entry->name, detail, i == files.cursor ? XO_VIEW_CHOSEN : 0u);
        }
        xo_view_scroll(files.top, nas_here() ? finding.total : 0, files.more);
    }
    xo_view_keys_text(keys);
}

static void draw_list(void) {
    heading(xo_disk_source() == XO_DISK_NAS ? "LECTEUR RESEAU (LECTURE SEULE)"
            : xo_disk_source() == XO_DISK_HARD ? "DISQUE DUR INTERNE (LECTURE SEULE)"
            : xo_disk_audio() ? "CD AUDIO"
            : xo_disk_on_disc() ? "FICHIERS DU DISQUE" : "FICHIERS DE LA CLE USB");
    if (files.problem) {
        xo_console_color(XO_AMBER);
        xo_console_puts(explain(files.problem));
        xo_console_putc('\n');
        footer("A : REESSAYER     B : RETOUR");
        view_list("A : REESSAYER     B : RETOUR");
        return;
    }
    xo_console_color(XO_GREY);
    xo_console_puts("DOSSIER : ");
    xo_console_puts(files.depth ? files.name[files.depth]
                    : xo_disk_source() == XO_DISK_NAS ? "RACINE DU DOSSIER PARTAGE"
                    : xo_disk_source() == XO_DISK_HARD ? "RACINE DU DISQUE DUR"
                    : xo_disk_on_disc() ? "RACINE DU DISQUE" : "RACINE DE LA CLE");
    xo_console_putc('\n');
    if (nas_here() && finding.text[0]) {           /* V1.39.0: the words looked for. */
        char plain[FILES_SEARCH_BYTES];
        xo_games_plain(finding.text, plain, sizeof(plain));
        xo_console_puts("RECHERCHE : ");
        xo_console_puts(plain);
        xo_console_puts(", ");
        xo_console_dec(finding.total);
        xo_console_puts(" SUR ");
        xo_console_dec(finding.all);
        xo_console_putc('\n');
    }
    u32 columns = xo_console_cols();
    u32 width = columns > 30u ? columns - 16u : 14u;        /* Room for the size. */
    for (u32 i = 0; i < files.count; ++i) {
        const struct xo_fat_entry *entry = &files.page[i];
        xo_console_color(i == files.cursor ? XO_TITLE : XO_WHITE);
        xo_console_putc(i == files.cursor ? '>' : ' ');
        xo_console_putc(marked(entry) ? '+' : ' ');          /* V1.8.0: marked to be copied. */
        u32 end = 0;
        for (u32 k = 0; k < width; ++k) {
            if (!end && !entry->name[k]) end = 1;
            xo_console_putc(end ? ' ' : entry->name[k]);
        }
        xo_console_putc(' ');
        if (entry->directory) {
            xo_console_puts(xo_vob_dvd_folder(entry->name) ? "<DVD VIDEO>" : "<DOSSIER>");   /* V1.40.0. */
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
    if (!files.count) xo_console_puts(nas_here() && finding.text[0] ? "  (RIEN NE CORRESPOND A LA RECHERCHE)\n"
                                                                     : "  (DOSSIER VIDE)\n");
    if (nas_here()) {                               /* V1.39.0: its pages, its search. */
        if (nas_pages() > 1u) {
            xo_console_puts("PAGE ");
            xo_console_dec(files.top / PAGE + 1u);
            xo_console_puts(" SUR ");
            xo_console_dec(nas_pages());
            xo_console_puts("   ");
        }
        xo_console_puts("LB RB : PAGE   X : CHERCHER\n");
    } else if (files.top || files.more) {
        xo_console_puts("ELEMENTS ");
        xo_console_dec(files.top + 1u);
        xo_console_puts(" A ");
        xo_console_dec(files.top + files.count);
        if (files.more) xo_console_puts(", LA SUITE EN DESCENDANT");
        xo_console_putc('\n');
    }
    if (changeable()) {                             /* M97: above the keys' line, which stays the last. */
        xo_console_color(XO_GREY);
        xo_console_puts("\nSTART : EFFACER, DEPLACER OU RENOMMER\n");
    }
    u32 copy_source = (xo_disk_source() == XO_DISK_KEY || xo_disk_source() == XO_DISK_DISC
                       || (xo_disk_source() == XO_DISK_HARD && xo_disk_key_ready())) && files.count;
    if (creatable()) {                              /* V1.8.0. */
        xo_console_color(XO_GREY);
        xo_console_puts(changeable() ? "BACK : NOUVEAU DOSSIER ICI\n" : "\nBACK : NOUVEAU DOSSIER ICI\n");
    }
    if (copy_source) {                              /* V1.8.0: marks, the whole CD. */
        xo_console_color(XO_GREY);
        xo_console_putc('\n');
        if (marks.count) {
            xo_console_dec(marks.count);
            xo_console_puts(marks.rip ? " PISTES : TOUT LE CD     " : marks.count > 1u ? " MARQUES     " : " MARQUE     ");
        }
        if (xo_disk_audio()) xo_console_puts("X : TOUT LE CD   ");
        xo_console_puts("RB : MARQUER   LB : TOUT");
        xo_console_putc('\n');
    }
    const char *keys = nas_here() ? (finding.text[0] ? "A : OUVRIR     B : TOUTE LA LISTE" : "A : OUVRIR     B : RETOUR")
           : marks.count ? "A : OUVRIR     Y : COPIER LES FICHIERS MARQUES     B : RETOUR"
           : xo_disk_audio() ? (copiable() ? "A : ECOUTER     Y : COPIER EN WAV     B : RETOUR" : "A : ECOUTER     B : RETOUR")
           : measurable() && copiable() ? "A : OUVRIR  X : MESURER LA LECTURE  Y : COPIER  B : RETOUR"
           : measurable() ? "A : OUVRIR     X : MESURER LA LECTURE     B : RETOUR"
           : copiable() && xo_disk_source() != XO_DISK_HARD ? "A : OUVRIR     Y : COPIER SUR LE DISQUE DUR     B : RETOUR"
           : files.home == 2u ? "A : OUVRIR     Y : CREER XENONOS     B : RETOUR"
           : files.folders == 2u && files.note == 2u ? "A : OUVRIR  X : CREER LES DOSSIERS  Y : BONJOUR.TXT  B : RETOUR"
           : files.folders == 2u ? "A : OUVRIR     X : CREER LES DOSSIERS     B : RETOUR"
           : files.note == 2u ? "A : OUVRIR     Y : ECRIRE BONJOUR.TXT     B : RETOUR"
           : copiable() ? "A : OUVRIR     Y : COPIER SUR LA CLE USB     B : RETOUR"     /* V1.31.0. */
           : "A : OUVRIR     B : RETOUR";
    footer(keys);
    view_list(nas_here() ? "A : OUVRIR" : keys);   /* M125: the page drawn as a list. */
    if (nas_here()) {                               /* V1.39.0. */
        xo_view_key(XO_BUTTON_X, "Chercher");
        xo_view_key(XO_VIEW_BUTTONS | 1u << XO_BUTTON_LB | 1u << XO_BUTTON_RB, "Page");
        xo_view_key(XO_BUTTON_B, finding.text[0] ? "Toute la liste" : "Retour");
    }
    if (changeable()) xo_view_key(XO_BUTTON_START, "Effacer, d\xe9placer, renommer");
    if (creatable()) xo_view_key(XO_BUTTON_BACK, "Nouveau dossier");
    if (copy_source) xo_view_key(XO_BUTTON_RB, "Marquer");
    if (xo_disk_audio()) xo_view_key(XO_BUTTON_X, "Tout le CD");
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
    {
        char place[64], size[24];                   /* M125: the page's description. */
        size_words(entry->size, size, sizeof(size));
        u32 m = put_words(place, sizeof(place), 0, "Taille : ");
        m = put_words(place, sizeof(place), m, size);
        m = put_words(place, sizeof(place), m, "   \xb7   page ");
        put_number(place, sizeof(place), m, text.page + 1u);
        xo_view_begin(XO_VIEW_TEXT, XO_ICON_TEXT, entry->name);
        xo_view_place(place);
    }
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
        {
            char shown[XO_VIEW_LINE_BYTES];
            u32 k = 0;
            for (; k < n && k + 1u < sizeof(shown); ++k) shown[k] = (char)line[k];
            shown[k] = 0;
            xo_view_line(shown, XO_TONE_NORMAL);
        }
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
    const char *keys = text.last ? (text.page ? "HAUT : PAGE PRECEDENTE     B : RETOUR     (FIN DU FICHIER)" : "B : RETOUR")
           : text.page ? "HAUT, BAS : PAGES     B : RETOUR" : "BAS : PAGE SUIVANTE     B : RETOUR";
    footer(keys);
    if (text.last && text.page) {
        xo_view_key(XO_BUTTON_CROSS, "Page pr\xe9" "c\xe9" "dente");
        xo_view_key(XO_BUTTON_B, "Retour");
    } else if (!text.last) {
        xo_view_key(XO_BUTTON_CROSS, text.page ? "Pages" : "Page suivante");
        xo_view_key(XO_BUTTON_B, "Retour");
    } else {
        xo_view_key(XO_BUTTON_B, "Retour");
    }
}

enum { LIST, PREVIEW, CONFIRM, RESULT, PICTURE, TRACK, MAKE, NOTE, FOLDERS, COPY, ACTIONS, ERASE, DEST, MOVE, MEASURE,
       TRAY, NAMING, NAME_BAD, RENAME, ERASE_ALL, MISSING, NEW_FOLDER };

/* Deleting and moving inside XENONOS, and the folder a copy goes in (M97):
 * the folders of XENONOS as read from the hard disk, XENONOS itself first. */
#define PATH_BYTES (DEPTH * XO_FAT_NAME_BYTES + 8u)
static struct {
    u32 row, count, for_copy, chosen, chosen_set;
    u32 home;                                       /* XENONOS's cluster: XENONOS itself, wherever it is listed. */
    struct xo_fat_entry folder[XO_DISK_FOLDERS_MOST];
    char path[PATH_BYTES], to[PATH_BYTES], where[PATH_BYTES];
    char typed[XO_KEYBOARD_MAX + 1u];               /* The new name (M109), as typed. */
    u32 in_files, in_folders, in_kilobytes;         /* Inside a folder to delete whole (M110). */
    u32 making;                                     /* V1.8.0: the name typed is a new folder's. */
} pick;


/* Kinds of files that are neither text nor anything read yet: showing
 * them as text would only fill the screen with signs. Returns what to
 * call them, 0 for any other file. */
static const char *unread(const char *name) {
    static const struct { const char *ending, *kind; } known[] = {
        {"MP3", "SON MP3"}, {"OGG", "SON OGG"}, {"FLAC", "SON FLAC"}, {"AAC", "SON AAC"}, {"M4A", "SON M4A"},
        {"MP2", "SON MP2"}, {"MP1", "SON MP1"}, {"OGA", "SON OGG"}, {"AIF", "SON AIFF"}, {"AIFF", "SON AIFF"},
        {"AIFC", "SON AIFF"}, {"WMA", "SON WMA"}, {"MP4", "VIDEO"}, {"AVI", "VIDEO"}, {"MKV", "VIDEO"},
        {"WMV", "VIDEO WMV"}, {"MOV", "VIDEO"}, {"MPG", "VIDEO"}, {"M4V", "VIDEO"}, {"WEBM", "VIDEO"},
        {"MPEG", "VIDEO"}, {"VOB", "VIDEO"}, {"TS", "VIDEO"}, {"M2TS", "VIDEO"}, {"3GP", "VIDEO"}, {"GIF", "IMAGE GIF"}, {"WEBP", "IMAGE WEBP"}, {"TIF", "IMAGE TIFF"},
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

/* V1.15.0: the sounds LECTEUR.XOA reads (docs/LECTEUR.md): "SON MP3", MP2,
 * MP1, OGG, FLAC and AIFF; since V1.16.0 "SON AAC" and "SON M4A" too; not
 * "SON WMA". */
static u32 media(const char *name) {
    const char *kind = unread(name);
    return kind && kind[0] == 'S' && kind[4] != 'W';
}

/* V1.17.0: and the WAV files (the user's "les fichiers .wav doivent s'ouvrir
 * aussi avec lecteur.xoa"; without it on the key, the kernel plays them). */
u32 xo_files_playable(const char *name) { return name && (media(name) || xo_wav_is(name)); }

/* V1.19.0: the films VIDEO.XOA plays (docs/LECTEUR-VIDEO.md): "VIDEO", not
 * "VIDEO WMV" (no decoder for it). */
u32 xo_files_watchable(const char *name) {
    const char *kind = name ? unread(name) : 0;
    return kind && kind[0] == 'V' && kind[1] == 'I' && !kind[5];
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
    char said[48], size[24];                        /* M125: the page's description. */
    xo_french_line(kind, said, sizeof(said), 1);
    size_words(entry->size, size, sizeof(size));
    xo_view_begin(XO_VIEW_DIALOG, file_icon(entry), entry->name);
    xo_view_line(said, XO_TONE_STRONG);
    xo_view_line("XenonOS ne sait pas encore lire ce genre de fichier.", XO_TONE_NORMAL);
    xo_view_line(size, XO_TONE_DIM);
    xo_view_key(XO_BUTTON_B, "Retour");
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
    char title[48], size[24], line[64];             /* M125: the page's description. */
    u32 n = put_words(title, sizeof(title), 0, "Lancer ");
    n = put_words(title, sizeof(title), n, entry->name);
    put_words(title, sizeof(title), n, " ?");
    size_words(entry->size, size, sizeof(size));
    n = put_words(line, sizeof(line), 0, "Un programme XenonOS de ");
    n = put_words(line, sizeof(line), n, size);
    put_words(line, sizeof(line), n, ".");
    xo_view_begin(XO_VIEW_DIALOG, XO_ICON_PLAY, title);
    xo_view_line(line, XO_TONE_NORMAL);
    xo_view_line("S'il demande tous les droits, tu seras pr\xe9venu ensuite.", XO_TONE_NORMAL);
    xo_view_line("Ne lance que ceux dont tu connais l'origine.", XO_TONE_ALERT);
    xo_view_key(XO_BUTTON_A, "Lancer");
    xo_view_key(XO_BUTTON_B, "Annuler");
}

/* Before the one write to the hard disk (M88): what will be written, what
 * will not, and the user's copy of their profile and saves. */
static void draw_make(void) {
    target_key = 0;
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
    target_key = 0;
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

/* The folder shown, as the writer is given it: XENONOS/... (V1.31.0: on the
 * key, from its root, "" the root itself). */
static u32 here(char *out) {
    u32 key = on_key(), n = key ? 0u : append(out, 0, "XENONOS");
    if (key) out[0] = 0;
    for (u32 d = key ? 1u : 2u; d <= files.depth; ++d) {
        if (n) n = append(out, n, "/");
        n = append(out, n, files.name[d]);
    }
    return n;
}

/* V1.31.0: the folder as the screens say it ("CLE USB/..." on the key). */
static void where_shown(char *out) {
    if (!on_key()) {
        here(out);
        return;
    }
    u32 n = append(out, 0, "CLE USB");
    for (u32 d = 1; d <= files.depth; ++d) {
        n = append(out, n, "/");
        n = append(out, n, files.name[d]);
    }
}

/* V1.31.0: the titles and what never changes, for the hard disk or the key. */
static const char *ask_title(void) { return target_key ? "ECRIRE SUR LA CLE USB ?" : "ECRIRE SUR LE DISQUE DUR ?"; }
static const char *done_title(void) { return target_key ? "ECRIRE SUR LA CLE USB" : "ECRIRE SUR LE DISQUE DUR"; }
static const char *spared(void) {
    return target_key ? "NI LE NOYAU, NI BADUPDATEPAYLOAD, NI CONTENT, NI LES .SAV.\n\n"
                      : "NI CONTENT, NI TES PROFILS, NI TES SAUVEGARDES.\n\n";
}

/* The rows of the actions: EFFACER, DEPLACER VERS... (files only: folders
 * do not move), RENOMMER (M109). */
enum { DO_ERASE, DO_MOVE, DO_RENAME };
static u32 action_rows(const struct xo_fat_entry *entry) { return entry->directory ? 2u : 3u; }
static u32 action_of(const struct xo_fat_entry *entry, u32 row) {
    return entry->directory && row == 1u ? DO_RENAME : row;
}

static void draw_actions(const struct xo_fat_entry *entry) {
    static const char *const shown[] = {"EFFACER\n", "DEPLACER VERS...\n", "RENOMMER\n"};
    target_key = on_key();
    where_shown(pick.where);
    heading(ask_title());
    xo_console_puts(entry->directory ? "QUE FAIRE DE CE DOSSIER ?\n\nNOM : " : "QUE FAIRE DE CE FICHIER ?\n\nNOM : ");
    xo_console_puts(entry->name);
    xo_console_puts("\nDOSSIER : ");
    xo_console_puts(pick.where);
    xo_console_puts("\n\n");
    for (u32 row = 0; row < action_rows(entry); ++row) {
        xo_console_color(pick.row == row ? XO_TITLE : XO_WHITE);
        xo_console_puts(pick.row == row ? "> " : "  ");
        xo_console_puts(shown[action_of(entry, row)]);
    }
    footer("A : CHOISIR     B : ANNULER");
}

static void draw_erase(const struct xo_fat_entry *entry) {
    target_key = on_key();
    heading(ask_title());
    xo_console_puts(target_key ? (entry->directory ? "XENONOS VA EFFACER CE DOSSIER VIDE DE LA CLE USB :\n\nNOM : "
                                                   : "XENONOS VA EFFACER CE FICHIER DE LA CLE USB :\n\nNOM : ")
                    : entry->directory ? "XENONOS VA EFFACER CE DOSSIER VIDE DU DISQUE DUR :\n\nNOM : "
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
    xo_console_puts(spared());
    xo_console_color(XO_AMBER);
    xo_console_puts("XENONOS NE SAIT PAS LE RECUPERER ENSUITE.\n");
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : EFFACER     B : ANNULER");
}

/* M110: a folder and everything in it, counted first. */
static void draw_erase_all(const struct xo_fat_entry *entry) {
    u32 big = pick.in_kilobytes >= 10240u;
    target_key = on_key();
    heading(ask_title());
    xo_console_puts("XENONOS VA EFFACER CE DOSSIER ET TOUT CE QU'IL CONTIENT :\n\nNOM : ");
    xo_console_puts(entry->name);
    xo_console_puts("\nDOSSIER : ");
    xo_console_puts(pick.where);
    xo_console_puts("\nDEDANS : ");
    xo_console_dec(pick.in_files);
    xo_console_puts(pick.in_files > 1u ? " FICHIERS, " : " FICHIER, ");
    xo_console_dec(pick.in_folders);
    xo_console_puts(pick.in_folders > 1u ? " DOSSIERS, " : " DOSSIER, ");
    xo_console_dec(big ? pick.in_kilobytes >> 10 : pick.in_kilobytes);
    xo_console_puts(big ? " MO\n\n" : " KO\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("TOUT EST LU ET VERIFIE AVANT. PUIS UNE FICHE APRES L'AUTRE,\n");
    xo_console_puts("CHAQUE SECTEUR RELU, LE DOSSIER LUI-MEME EN DERNIER.\n");
    if (target_key) {
        xo_console_puts("RIEN D'AUTRE NE CHANGE :\n");
        xo_console_puts(spared());
    } else {
        xo_console_puts("RIEN D'AUTRE NE CHANGE : NI CONTENT, NI TES PROFILS,\n");
        xo_console_puts("NI TES SAUVEGARDES.\n\n");
    }
    xo_console_color(XO_AMBER);
    xo_console_puts("XENONOS NE SAIT PAS LES RECUPERER ENSUITE.\n");
    xo_console_puts("B PENDANT L'EFFACEMENT : IL S'ARRETE, CE QUI EST EFFACE LE RESTE.\n");
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : TOUT EFFACER     B : ANNULER");
}

static u32 is_home(u32 i) { return pick.folder[i].cluster == pick.home; }

static void draw_dest(void) {
    target_key = pick.for_copy ? xo_disk_source() == XO_DISK_HARD : on_key();      /* V1.31.0. */
    heading(ask_title());
    if (!pick.count) {
        xo_console_color(XO_AMBER);
        xo_console_puts(target_key ? (pick.for_copy ? "CLE USB ILLISIBLE.\n" : "AUCUN AUTRE DOSSIER A LA RACINE DE LA CLE.\n")
                        : pick.for_copy ? "DOSSIER XENONOS INTROUVABLE SUR LE DISQUE DUR.\n"
                                        : "AUCUN AUTRE DOSSIER DANS XENONOS.\n");
        footer("B : RETOUR");
        return;
    }
    xo_console_puts(pick.for_copy ? "DANS QUEL DOSSIER COPIER CE FICHIER ?\n\n" : "VERS QUEL DOSSIER DEPLACER CE FICHIER ?\n\n");
    const char *kind = pick.for_copy && files.cursor < files.count ? kind_folder() : 0;
    for (u32 i = 0; i < pick.count; ++i) {
        xo_console_color(i == pick.row ? XO_TITLE : XO_WHITE);
        xo_console_puts(i == pick.row ? "> " : "  ");
        xo_console_puts(target_key ? "CLE USB" : "XENONOS");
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
    target_key = on_key();
    heading(ask_title());
    xo_console_puts("XENONOS VA DEPLACER CE FICHIER :\n\nNOM : ");
    xo_console_puts(entry->name);
    xo_console_puts("\nDE : ");
    xo_console_puts(pick.where);
    xo_console_puts("\nVERS : ");
    if (target_key) xo_console_puts(pick.to[0] ? "CLE USB/" : "CLE USB");
    xo_console_puts(pick.to);
    xo_console_puts("\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("SA FICHE ECRITE DANS LE DOSSIER D'ARRIVEE, PUIS L'ANCIENNE\n");
    xo_console_puts("MARQUEE EFFACEE, CHAQUE SECTEUR RELU ; LE CONTENU NE BOUGE\n");
    if (target_key) {
        xo_console_puts("PAS. RIEN D'AUTRE NE CHANGE :\n");
        xo_console_puts(spared());
    } else {
        xo_console_puts("PAS. RIEN D'AUTRE NE CHANGE : NI CONTENT, NI TES PROFILS,\n");
        xo_console_puts("NI TES SAUVEGARDES.\n\n");
    }
    xo_console_color(XO_AMBER);
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : DEPLACER     B : ANNULER");
}

static const char *write_problem(u32 code) {
    if (target_key) {                               /* V1.31.0. */
        if (code == XO_FATXW_READ_ERROR) return "ERREUR DE LECTURE DE LA CLE USB";
        if (code == XO_FATXW_WRITE_ERROR) return "LA CLE USB A REFUSE OU MAL GARDE UNE ECRITURE";
        if (code == XO_FATXW_NO_PARTITION || code == XO_FATXW_BAD_GEOMETRY) return "CLE USB ILLISIBLE OU NON FAT32";
        if (code == XO_FATXW_NO_SPACE) return "PLUS DE PLACE SUR LA CLE USB";
        if (code == XO_FATXW_NOT_FOUND) return "DOSSIER INTROUVABLE SUR LA CLE";
    }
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
    heading(done_title());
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
    target_key = 0;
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
    xo_disk_copy_target(entry, name);                /* M105: a track becomes "Piste NN.wav". */
    target_key = xo_disk_source() == XO_DISK_HARD;  /* V1.31.0: from the hard disk onto the key. */
    heading(ask_title());
    xo_console_puts(target_key ? "COPIER CE FICHIER DU DISQUE DUR SUR LA CLE USB :\n\n"
                    : xo_disk_source() == XO_DISK_KEY ? "COPIER CE FICHIER DE LA CLE USB SUR LE DISQUE DUR :\n\n"
                    : xo_disk_audio() ? "COPIER CETTE PISTE DU CD EN FICHIER WAV SUR LE DISQUE DUR :\n\n"
                    : "COPIER CE FICHIER DU DISQUE SUR LE DISQUE DUR :\n\n");
    xo_console_puts("NOM : ");
    xo_console_puts(name);
    xo_console_puts(target_key ? "\nDOSSIER : CLE USB" : "\nDOSSIER : XENONOS");
    if (folder[0]) {
        xo_console_putc('/');
        xo_console_puts(folder);
    }
    xo_console_puts("\nTAILLE : ");
    xo_console_dec(xo_disk_copy_size(entry));
    xo_console_puts(" OCTETS\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("UNE GRAPPE LIBRE APRES L'AUTRE, CHAQUE SECTEUR RELU,\n");
    xo_console_puts("LA FICHE EN DERNIER. B PENDANT LA COPIE : TOUT EST RENDU.\n");
    if (target_key) {
        xo_console_puts("RIEN N'EST REMPLACE :\n");
        xo_console_puts(spared());
    } else {
        xo_console_puts("RIEN N'EST REMPLACE : NI CONTENT, NI TES PROFILS,\n");
        xo_console_puts("NI TES SAUVEGARDES.\n\n");
    }
    xo_console_color(XO_AMBER);
    if (!target_key) {
        xo_console_puts("TON PROFIL ET TES SAUVEGARDES SONT-ILS COPIES SUR UNE CLE,\n");
        xo_console_puts("DEPUIS LE TABLEAU DE BORD XBOX ? SINON : B.\n");
    }
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : COPIER     X : AUTRE DOSSIER     B : ANNULER");
}

/* V1.8.0: several files, or the whole CD (the files marked). */
static void draw_copy_many(void) {
    u32 kilobytes = 0;
    const char *chosen = xo_files_copy_destination();
    for (u32 i = 0; i < marks.count; ++i) kilobytes += (xo_disk_copy_size(&marks.entry[i]) + 1023u) / 1024u;
    target_key = xo_disk_source() == XO_DISK_HARD;  /* V1.31.0. */
    heading(ask_title());
    if (marks.rip) {
        xo_console_puts("COPIER TOUT LE CD EN FICHIERS WAV SUR LE DISQUE DUR :\n\nPISTES : ");
        xo_console_dec(marks.count);
        xo_console_puts("\nDOSSIER : XENONOS/");
        if (!chosen || chosen[0]) {
            xo_console_puts(chosen ? chosen : "MUSIQUE");
            xo_console_putc('/');
        }
        if (xo_disk_album_folder()[0]) {        /* V1.82.0: the album's name, each track its title's. */
            xo_console_puts(xo_disk_album_folder());
            xo_console_puts(", UN NOUVEAU DOSSIER\n(SUIVI DE (2) S'IL EXISTE DEJA, ET AINSI DE SUITE)"
                            "\nCHAQUE PISTE AU NOM DE SON TITRE");
        } else {
            xo_console_puts("CD 01, UN NOUVEAU DOSSIER\n(CD 02 S'IL EXISTE DEJA, ET AINSI DE SUITE)");
        }
    } else {
        xo_console_puts(target_key ? "COPIER CES FICHIERS DU DISQUE DUR SUR LA CLE USB :\n\n"
                        : xo_disk_source() == XO_DISK_KEY ? "COPIER CES FICHIERS DE LA CLE USB SUR LE DISQUE DUR :\n\n"
                        : xo_disk_audio() ? "COPIER CES PISTES DU CD EN FICHIERS WAV SUR LE DISQUE DUR :\n\n"
                        : "COPIER CES FICHIERS DU DISQUE SUR LE DISQUE DUR :\n\n");
        xo_console_puts("FICHIERS : ");
        xo_console_dec(marks.count);
        xo_console_puts("\nDOSSIER : ");
        if (!chosen) {
            xo_console_puts("CHACUN DANS LE DOSSIER DE SON GENRE");
        } else {
            xo_console_puts(target_key ? "CLE USB" : "XENONOS");
            if (chosen[0]) {
                xo_console_putc('/');
                xo_console_puts(chosen);
            }
        }
    }
    xo_console_puts("\nTAILLE : ");
    xo_console_dec(kilobytes >= 10240u ? kilobytes >> 10 : kilobytes);
    xo_console_puts(kilobytes >= 10240u ? " MO\n\n" : " KO\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("UN NOM DEJA PRIS DEVIENT \"NOM (2)\" : RIEN N'EST REMPLACE.\n");
    xo_console_puts("B PENDANT LA COPIE : LE FICHIER EN COURS EST RENDU,\n");
    if (target_key) {
        xo_console_puts("CEUX DEJA COPIES RESTENT. RIEN D'AUTRE NE CHANGE :\n");
        xo_console_puts(spared());
    } else {
        xo_console_puts("CEUX DEJA COPIES RESTENT. NI CONTENT, NI TES PROFILS,\n");
        xo_console_puts("NI TES SAUVEGARDES NE CHANGENT.\n\n");
    }
    xo_console_color(XO_AMBER);
    if (!target_key) {
        xo_console_puts("TON PROFIL ET TES SAUVEGARDES SONT-ILS COPIES SUR UNE CLE,\n");
        xo_console_puts("DEPUIS LE TABLEAU DE BORD XBOX ? SINON : B.\n");
    }
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : COPIER     X : AUTRE DOSSIER     B : ANNULER");
}

/* The copy's question: one file, or several. */
static void draw_copy_any(void) {
    if (marks.count) draw_copy_many();
    else if (files.cursor < files.count) draw_copy(&files.page[files.cursor]);
}

static const char *copy_said(u32 code) {
    return code == XO_DISK_COPY_KEY_ERROR ? "ERREUR DE LECTURE DE LA CLE USB"
           : code == XO_DISK_COPY_HARD_ERROR ? "ERREUR DE LECTURE DU DISQUE DUR"     /* V1.31.0. */
           : code == XO_DISK_COPY_DISC_ERROR ? "ERREUR DE LECTURE DU DISQUE"     /* M105. */
           : code == XO_DISK_DISC_CHANGED ? "LE DISQUE A CHANGE PENDANT LA COPIE"
           : code == XO_DISK_COPY_REFUSED ? "CE FICHIER NE SE COPIE PAS" : write_problem(code);
}

void xo_files_after_copy_many(const struct xo_disk_many *r) {
    heading(done_title());
    xo_console_color(r->code ? XO_AMBER : r->stopped ? XO_WHITE : XO_GREEN);
    if (r->code) {
        xo_console_puts(copy_said(r->code));
        xo_console_puts(" (CODE ");
        xo_console_dec(r->code);
        xo_console_puts(").");
    } else {
        xo_console_puts(r->stopped ? "COPIE ARRETEE PAR B : LE FICHIER EN COURS EST RENDU." : "COPIE FAITE.");
    }
    xo_console_color(XO_WHITE);
    xo_console_puts("\nCOPIES : ");
    xo_console_dec(r->done);
    xo_console_puts(" SUR ");
    xo_console_dec(r->total);
    if (r->made[0]) {
        xo_console_puts("\nDANS LE NOUVEAU DOSSIER : ");
        xo_console_puts(r->made);
    }
    if (r->renamed) {
        xo_console_puts("\nNOMS DEJA PRIS, COPIES SOUS \"NOM (2)\" : ");
        xo_console_dec(r->renamed);
    }
    xo_console_puts("\nSECTEURS ECRITS : ");
    xo_console_dec(r->written);
    xo_console_puts("\n\nATTENDS 30 SECONDES AVANT D'ETEINDRE LA CONSOLE.\n");
    marks_clear();
    files.viewing = RESULT;
    footer("B : RETOUR");
}

void xo_files_after_copy(u32 code, u32 written, u32 stopped) {
    heading(done_title());
    xo_console_color(code ? XO_AMBER : stopped ? XO_WHITE : XO_GREEN);
    marks_clear();
    if (code) {
        xo_console_puts(copy_said(code));
    } else {
        xo_console_puts(!stopped ? "COPIE FAITE." : target_key ? "COPIE ARRETEE : RIEN N'EST RESTE SUR LA CLE USB."
                                                        : "COPIE ARRETEE : RIEN N'EST RESTE SUR LE DISQUE DUR.");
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

/* A pass of the measure (M98, M99), in KB/s, and how long it waited. */
static void measured(const char *how, u32 bytes, u32 ms, u32 pauses) {
    xo_console_puts(how);
    xo_console_dec(bytes >> 10);
    xo_console_puts(" KO EN ");
    xo_console_dec(ms);
    xo_console_puts(" MS, ");
    xo_console_dec(ms ? (bytes >> 10) * 1000u / ms : bytes >> 10);
    xo_console_puts(" KO/S\n  DONT ");
    xo_console_dec(pauses);
    xo_console_puts(" PAUSES D'UNE MS A ATTENDRE LE LECTEUR\n");
}

void xo_files_after_measure(const struct xo_files_measure *m) {
    heading("MESURE DE LA LECTURE DU DISQUE");
    if (m->code) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LE LECTEUR A REFUSE OU N'A PAS REPONDU (CODE ");
        xo_console_dec(m->code);
        xo_console_puts(").\n\n");
    } else if (m->stopped) {
        xo_console_puts("MESURE ARRETEE.\n\n");
    }
    xo_console_color(XO_WHITE);
    if (m->bytes[0]) measured("VITESSE DU LECTEUR :        ", m->bytes[0], m->ms[0], m->pauses[0]);
    if (m->speed != 0xffffffffu && m->speed) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LE LECTEUR A REFUSE LA VITESSE MAXIMALE (CODE ");
        xo_console_dec(m->speed);
        xo_console_puts(").\n");
        xo_console_color(XO_WHITE);
    }
    if (m->bytes[1])
        measured(m->speed ? "SANS LA VITESSE MAXIMALE :  " : "VITESSE MAXIMALE DEMANDEE : ", m->bytes[1], m->ms[1], m->pauses[1]);
    xo_console_color(XO_GREY);
    xo_console_puts("\nRIEN N'A ETE ECRIT NI GARDE. LE LECTEUR OUBLIE\nSA VITESSE A L'ARRET DE LA CONSOLE.\n");
    files.viewing = RESULT;
    footer("B : RETOUR");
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
           : code == XO_FATXW_BAD_CHAIN ? "FICHIER OU DOSSIER INCOHERENT : RIEN N'A ETE FAIT"
           : code == XO_FATXW_TOO_MANY ? "TROP DE FICHIERS, DE DOSSIERS OU DE NIVEAUX : RIEN N'A ETE FAIT"
           : code == XO_FATXW_PROTECTED ? "PROTEGE (NOYAU, BADUPDATEPAYLOAD, CONTENT, .SAV) : RIEN N'A ETE FAIT"
           : 0;
}

/* ---- Renaming (M109) */

static void back_to_list(void);

/* What is wrong with a new name, as the writer judges it (good_name in
 * kernel/fatx_write.c), 0 when nothing; 5: the very same name. */
static u32 name_problem(const char *name, const char *old) {
    u32 length = 0, same_all = 1;
    while (name[length]) ++length;
    if (length > 42u) return 2;
    for (u32 i = 0; i < length; ++i) {
        char c = name[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-'
              || c == '_' || c == '.' || c == '(' || c == ')'))
            return 3;
    }
    if (!length) return 1;
    if (name[0] == ' ' || name[0] == '.' || name[length - 1u] == ' ' || name[length - 1u] == '.') return 4;
    for (u32 i = 0; i <= length && same_all; ++i) same_all = name[i] == old[i];
    return same_all ? 5u : 0u;
}

/* The keyboard, opened on `start`: the caller (the menu) types in it. */
static u32 ask_name(const char *start) {
    files.viewing = NAMING;
    xo_keyboard_open(pick.making ? "NOM DU NOUVEAU DOSSIER (42 CARACTERES AU PLUS)"
                     : files.cursor < files.count && files.page[files.cursor].directory
                         ? "NOUVEAU NOM DU DOSSIER (42 CARACTERES AU PLUS)"
                         : "NOUVEAU NOM DU FICHIER (42 CARACTERES AU PLUS)", 1);
    xo_keyboard_preset(start);
    return 13;
}

/* V1.8.0: a name already in the folder shown, in any case. */
static u32 taken_here(const char *name) {
    char upper[XO_KEYBOARD_MAX + 1u];
    u32 k = 0;
    for (; name[k] && k < XO_KEYBOARD_MAX; ++k) upper[k] = name[k] >= 'a' && name[k] <= 'z' ? (char)(name[k] - 32) : name[k];
    upper[k] = 0;
    struct xo_fat *fs = xo_disk_current(0);
    return fs && name_state(fs, files.cluster[files.depth], upper) == 1u;
}

static void draw_new_folder(void) {
    target_key = on_key();
    heading(ask_title());
    xo_console_puts("XENONOS VA CREER UN DOSSIER VIDE :\n\nNOM : ");
    xo_console_puts(pick.typed);
    xo_console_puts("\nDANS : ");
    xo_console_puts(pick.where);
    xo_console_puts("\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("UNE GRAPPE LIBRE, SA PLACE DANS LA TABLE, PUIS UNE FICHE\n");
    xo_console_puts("DANS LE DOSSIER, CHAQUE SECTEUR RELU. RIEN D'AUTRE NE CHANGE :\n");
    xo_console_puts(spared());
    xo_console_color(XO_AMBER);
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : CREER     B : ANNULER");
}

const char *xo_files_new_folder(void) { return files.viewing == NEW_FOLDER && pick.to[0] ? pick.to : 0; }

void xo_files_after_new_folder(u32 code, u32 written) {
    after_write("DOSSIER CREE.", code, written, change_problem(code));
}

static void draw_name_bad(u32 problem) {
    static const char *const said[] = {"", "UN NOM NE PEUT PAS ETRE VIDE.", "CE NOM EST TROP LONG (42 CARACTERES AU PLUS).",
        "CE NOM A UN SIGNE QUE LE DISQUE DUR N'ACCEPTE PAS.", "UN NOM NE COMMENCE NI NE FINIT PAR UN ESPACE OU UN POINT.",
        "LE NOM N'A PAS CHANGE : RIEN A ECRIRE.", "CE NOM EST DEJA PRIS DANS CE DOSSIER."};
    heading(pick.making ? "NOUVEAU DOSSIER" : "RENOMMER");
    xo_console_color(XO_AMBER);
    xo_console_puts(on_key() && problem == 3u ? "CE NOM A UN SIGNE QUE XENONOS N'ECRIT PAS SUR LA CLE."   /* V1.31.0. */
                    : said[problem < 7u ? problem : 3u]);
    xo_console_color(XO_WHITE);
    xo_console_puts("\n\nNOM TAPE : ");
    xo_console_puts(pick.typed);
    xo_console_color(XO_GREY);
    xo_console_puts("\n\nPERMIS : LETTRES SANS ACCENT, CHIFFRES, ESPACE, - _ . ( )\n");
    xo_console_puts("NI ESPACE NI POINT AU DEBUT OU A LA FIN.\n");
    footer("A : CORRIGER     B : ANNULER");
}

static u32 standard_folder(const struct xo_fat_entry *entry) {
    return entry->directory && files.depth == 1u && !on_key()
           && (same_name("IMAGES", entry->name) || same_name("MUSIQUE", entry->name) || same_name("VIDEOS", entry->name)
               || same_name("TEXTES", entry->name));
}

static void draw_rename(const struct xo_fat_entry *entry) {
    target_key = on_key();
    heading(ask_title());
    xo_console_puts(entry->directory ? "XENONOS VA RENOMMER CE DOSSIER :\n\nNOM : " : "XENONOS VA RENOMMER CE FICHIER :\n\nNOM : ");
    xo_console_puts(entry->name);
    xo_console_puts("\nNOUVEAU NOM : ");
    xo_console_puts(pick.typed);
    xo_console_puts("\nDOSSIER : ");
    xo_console_puts(pick.where);
    xo_console_puts("\n\n");
    if (standard_folder(entry)) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LES COPIES DE CE GENRE N'IRONT PLUS DANS CE DOSSIER ;\n");
        xo_console_puts("X DANS XENONOS EN RECREERA UN VIDE A SON ANCIEN NOM.\n\n");
    }
    xo_console_color(XO_GREY);
    xo_console_puts(target_key ? "SA NOUVELLE FICHE ECRITE, PUIS L'ANCIENNE MARQUEE EFFACEE.\n"
                               : "SEUL SON NOM CHANGE, DANS SA FICHE : UN SECTEUR, RELU.\n");
    xo_console_puts(entry->directory ? "CE QU'IL CONTIENT NE BOUGE PAS. RIEN D'AUTRE NE CHANGE :\n"
                                     : "SON CONTENU NE BOUGE PAS. RIEN D'AUTRE NE CHANGE :\n");
    xo_console_puts(spared());
    xo_console_color(XO_AMBER);
    xo_console_puts("APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE.\n");
    footer("A : RENOMMER     B : ANNULER");
}

void xo_files_named(u32 done) {
    u32 n = done ? xo_keyboard_text((u8 *)pick.typed, XO_KEYBOARD_MAX) : 0;
    xo_keyboard_close();                            /* The keyboard forgets it, whatever happened. */
    pick.typed[n] = 0;
    if (!done || files.viewing != NAMING || (!pick.making && files.cursor >= files.count)
        || (!pick.path[0] && !(pick.making && on_key()))) {      /* V1.31.0: the key's root is "". */
        back_to_list();
        return;
    }
    if (pick.making) {                              /* V1.8.0: a new folder's name. */
        u32 problem = name_problem(pick.typed, "");
        if (!problem && taken_here(pick.typed)) problem = 6;
        if (problem) {
            files.viewing = NAME_BAD;
            draw_name_bad(problem);
            return;
        }
        u32 m = append(pick.to, 0, pick.path);
        if (m) m = append(pick.to, m, "/");         /* V1.31.0: at the key's root, the name alone. */
        append(pick.to, m, pick.typed);
        files.viewing = NEW_FOLDER;
        draw_new_folder();
        return;
    }
    const struct xo_fat_entry *entry = &files.page[files.cursor];
    u32 problem = name_problem(pick.typed, entry->name);
    if (problem) {
        files.viewing = NAME_BAD;
        draw_name_bad(problem);
        return;
    }
    files.viewing = RENAME;
    draw_rename(entry);
}

const char *xo_files_new_name(void) { return files.viewing == RENAME && pick.typed[0] ? pick.typed : 0; }

void xo_files_after_rename(u32 code, u32 written) {
    after_write("RENOMME.", code, written, change_problem(code));
}

/* M110: a folder and everything in it. */
u32 xo_files_erase_total(void) {
    return files.viewing == ERASE_ALL ? pick.in_files + pick.in_folders + 1u : 0u;
}

void xo_files_after_delete_all(u32 code, u32 written, u32 deleted) {
    u32 total = pick.in_files + pick.in_folders + 1u;
    heading(done_title());
    xo_console_color(code == XO_FATXW_STOPPED ? XO_WHITE : code ? XO_AMBER : XO_GREEN);
    if (code == XO_FATXW_STOPPED) {
        xo_console_puts("EFFACEMENT ARRETE PAR B : ");
        xo_console_dec(deleted);
        xo_console_puts(" SUR ");
        xo_console_dec(total);
        xo_console_puts(" EFFACES ;\nLE RESTE EST INTACT.\n");
    } else if (!code) {
        xo_console_puts("DOSSIER EFFACE AVEC TOUT CE QU'IL CONTENAIT.\n");
    } else {
        const char *problem = deleted ? 0 : change_problem(code);
        xo_console_puts(problem ? problem : write_problem(code));
        xo_console_puts(" (CODE ");
        xo_console_dec(code);
        xo_console_puts(").\n");
        if (deleted) {
            xo_console_puts("EFFACES AVANT L'ARRET : ");
            xo_console_dec(deleted);
            xo_console_puts(" SUR ");
            xo_console_dec(total);
            xo_console_puts(" ; LE RESTE EST INTACT.\n");
        }
    }
    xo_console_color(XO_WHITE);
    xo_console_puts("SECTEURS ECRITS : ");
    xo_console_dec(written);
    xo_console_puts("\n\nATTENDS 30 SECONDES AVANT D'ETEINDRE LA CONSOLE.\n");
    files.viewing = RESULT;
    footer("B : RETOUR");
}

void xo_files_after_delete(u32 code, u32 written) {
    after_write(target_key ? "EFFACE DE LA CLE USB." : "EFFACE DU DISQUE DUR.", code, written, change_problem(code));
}

void xo_files_after_move(u32 code, u32 written) {
    after_write("FICHIER DEPLACE.", code, written, change_problem(code));
}

const char *xo_files_target(void) {
    return (files.viewing == ERASE || files.viewing == MOVE || files.viewing == RENAME || files.viewing == ERASE_ALL)
           && pick.path[0] ? pick.path : 0;
}

const char *xo_files_destination(void) { return files.viewing == MOVE && pick.to[0] ? pick.to : 0; }

u32 xo_files_copy_list(const struct xo_fat_entry **list, u32 *rip) {
    if (!list || !rip || files.viewing != COPY) return 0;
    if (marks.count) {
        *list = marks.entry;
        *rip = marks.rip;
        return marks.count;
    }
    if (files.cursor >= files.count) return 0;
    *list = &files.page[files.cursor];
    *rip = 0;
    return 1;
}

const char *xo_files_copy_destination(void) {
    if (!pick.chosen_set) return 0;
    return pick.chosen < pick.count && !is_home(pick.chosen) ? pick.folder[pick.chosen].name : "";
}

const char *xo_files_copy_folder(void) {
    if (marks.count) {                              /* V1.8.0: what the copy's screen says. */
        const char *chosen = xo_files_copy_destination();
        return chosen ? chosen : marks.rip ? "MUSIQUE" : "";
    }
    if (files.cursor >= files.count) return "";
    if (pick.chosen_set) return pick.chosen < pick.count && !is_home(pick.chosen) ? pick.folder[pick.chosen].name : "";
    return kind_folder();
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
    u32 key = for_copy ? xo_disk_source() == XO_DISK_HARD : on_key();     /* V1.31.0: the key's root and folders. */
    pick.count = key ? xo_disk_key_folders(pick.folder, XO_DISK_FOLDERS_MOST)
                     : xo_disk_home_folders(pick.folder, XO_DISK_FOLDERS_MOST);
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
        const char *kind = kind_folder();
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
    u32 rows = action_rows(entry), act = action_of(entry, pick.row % rows);
    if (keys & (XO_KEY_UP | XO_KEY_DOWN)) {
        pick.row = (pick.row + ((keys & XO_KEY_UP) ? rows - 1u : 1u)) % rows;
        draw_actions(entry);
    } else if ((keys & XO_KEY_OK) && act == DO_RENAME) {
        pick.making = 0;
        u32 n = here(pick.path);
        if (n) n = append(pick.path, n, "/");
        append(pick.path, n, entry->name);
        return ask_name(entry->name);
    } else if ((keys & XO_KEY_OK) && act == DO_ERASE && entry->directory && !folder_empty(entry)) {
        u32 n = here(pick.path);                    /* M110: it and everything in it, counted first. */
        if (n) n = append(pick.path, n, "/");
        append(pick.path, n, entry->name);
        u32 code = xo_disk_survey(pick.path, &pick.in_files, &pick.in_folders, &pick.in_kilobytes);
        if (code) {
            const char *problem = change_problem(code);
            pick.path[0] = 0;
            target_key = on_key();
            heading(done_title());
            xo_console_color(XO_AMBER);
            xo_console_puts(problem ? problem : write_problem(code));
            xo_console_puts(" (CODE ");
            xo_console_dec(code);
            xo_console_puts(").\n");
            files.viewing = RESULT;
            footer("B : RETOUR");
        } else {
            files.viewing = ERASE_ALL;
            draw_erase_all(entry);
        }
    } else if ((keys & XO_KEY_OK) && act == DO_ERASE) {
        u32 n = here(pick.path);
        if (n) n = append(pick.path, n, "/");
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
        if (pick.for_copy && (marks.count || files.cursor < files.count)) {
            files.viewing = COPY;                   /* The folder as it was. */
            draw_copy_any();
        } else {
            back_to_list();
        }
        return 0;
    }
    if (!pick.count || (files.cursor >= files.count && !marks.count)) return 0;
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
        draw_copy_any();
    } else if (keys & XO_KEY_OK) {
        const struct xo_fat_entry *entry = &files.page[files.cursor];
        u32 n = on_key() ? 0u : append(pick.to, 0, "XENONOS");    /* V1.31.0: the key from its root. */
        pick.to[n] = 0;
        if (!is_home(pick.row)) {
            if (n) n = append(pick.to, n, "/");
            append(pick.to, n, pick.folder[pick.row].name);
        }
        n = here(pick.path);
        if (n) n = append(pick.path, n, "/");
        append(pick.path, n, entry->name);
        files.viewing = MOVE;
        draw_move(entry);
    }
    return 0;
}

const struct xo_fat_entry *xo_files_selected(void) {
    return ((files.viewing == CONFIRM || files.viewing == PICTURE || files.viewing == TRACK || files.viewing == COPY
             || files.viewing == MEASURE) && files.cursor < files.count)
           ? &files.page[files.cursor] : 0;
}

u32 xo_files_directory(void) { return files.cluster[files.depth]; }
u32 xo_files_direct(void) { return files.direct; }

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
        "FICHIER TROP GROS (32 MO AU PLUS)",
        "PAS ASSEZ DE MEMOIRE LIBRE POUR CETTE IMAGE :\nDES PROGRAMMES EN TIENNENT : FERME-LES, PUIS REESSAIE.",
        "CE SON SE LIT AVEC PULSAR.XOA,\nA COPIER DANS LE DOSSIER APP DE LA CLE USB.",
        "CETTE VIDEO SE LIT AVEC CINEMA.XOA,\nA COPIER DANS LE DOSSIER APP DE LA CLE USB.",
        "UN AUTRE LECTEUR ATTEND DERRIERE LE MENU :\nARRETEZ-LE D'ABORD (BOUTON GUIDE).",
        "CE DVD EST PROTEGE CONTRE LA COPIE (CSS) :\nXENONOS NE SAIT PAS LE LIRE.",
        "LE DEBUT DE CE FILM NE SE LIT PAS :\nDVD PROTEGE (CSS), RAYE OU ABIME ?"
    };
    if (!problem || problem >= sizeof(problems) / sizeof(problems[0])) {
        files.viewing = LIST;                   /* Shown, or stopped with B. */
        load();
        draw_list();
        return;
    }
    const char *said = problems[problem];
    if (xo_disk_source() == XO_DISK_DISC && xo_disk_changed()) said = "LE DISQUE A CHANGE : B, PUIS IL EST RELU";
    else if (xo_disk_source() == XO_DISK_DISC && xo_dvd_report()->outcome == XO_DVD_STOPPED) said = "LECTURE ARRETEE (B).";
    heading(files.cursor < files.count ? files.page[files.cursor].name : "FICHIER");
    xo_console_color(XO_AMBER);
    xo_console_puts(said);
    xo_console_putc('\n');
    files.viewing = RESULT;
    footer("B : RETOUR");
}

/* M100: the tray moved while the disc's page was shown. */
static void draw_tray(void) {
    heading("FICHIERS DU DISQUE");
    xo_console_color(XO_AMBER);
    xo_console_puts("LE TIROIR A BOUGE.\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("LE DISQUE SERA RELU DEPUIS SA RACINE QUAND LE TIROIR\n");
    xo_console_puts("SERA IMMOBILE. B ARRETE LA LECTURE.\n");
    footer("B : RETOUR");
}

u32 xo_files_watch(u32 now_ms) {
    if (xo_disk_source() != XO_DISK_DISC || (files.viewing != LIST && files.viewing != TRAY)) return 0;
    u32 state = xo_disk_tray_state(now_ms);
    if (state == 1u && files.viewing != TRAY) {
        files.viewing = TRAY;
        draw_tray();
        return 1;
    }
    if (state != 2u) return 0;
    xo_disk_tray_done();
    files.viewing = LIST;
    files.depth = files.top = files.cursor = 0;
    files.cluster[0] = 0;
    load();
    draw_list();
    return 1;
}

static void open_quietly(u32 disc) {
    xo_disk_select(disc);
    marks_clear();
    finding_clear();                            /* V1.39.0. */
    files.depth = files.top = files.cursor = files.viewing = files.floor = files.direct = 0;
    files.cluster[0] = 0;
    load();
}

static void open(u32 disc) {
    open_quietly(disc);
    draw_list();
}

void xo_files_open(void) { open(XO_DISK_KEY); }
void xo_files_open_disc(void) { open(XO_DISK_DISC); }
u32 xo_files_disc_game(void) { return xo_disk_source() == XO_DISK_DISC && xo_disk_playstation(); }    /* V1.82.0. */

u32 xo_files_names_changed(void) {
    if (xo_disk_source() != XO_DISK_DISC || !xo_disk_audio() || files.viewing != LIST || files.depth) return 0;
    load();
    draw_list();
    return 1;
}
void xo_files_open_hard(void) { open(XO_DISK_HARD); }
void xo_files_open_nas(void) { open(XO_DISK_NAS); }

/* V1.39.0: the network drive's search: what was typed last ("" when none), and the words typed (0: the keyboard
 * let go, nothing changes): the folder shown again from its first page, only what holds each word. */
const char *xo_files_search_text(void) { return finding.text; }

void xo_files_search(const char *typed) {
    if (typed) {
        u32 k = 0, words = 0;
        for (; typed[k] && k + 1u < FILES_SEARCH_BYTES; ++k) {
            finding.text[k] = typed[k];
            if (typed[k] != ' ') words = 1;
        }
        finding.text[k] = 0;
        if (!words) finding.text[0] = 0;
        finding.keep = 0;
        files.top = files.cursor = 0;
        load();
    }
    draw_list();
}

static u32 same_any_case(const char *a, const char *b) {
    for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) {
        char x = a[i] >= 'a' && a[i] <= 'z' ? (char)(a[i] - 32) : a[i];
        char y = b[i] >= 'a' && b[i] <= 'z' ? (char)(b[i] - 32) : b[i];
        if (x != y) return 0;
        if (!x) return 1;
    }
    return 1;
}

static u32 enter_named(const char *name);

/* M124: the browser on the key, at the program `name` of its root, its
 * question already asked (A launches it, B goes back to the list), as when
 * it is chosen there. 1 when found; else 0 and the root's list. V1.22.0:
 * in the folder APP first (the user's), then at the root. */
u32 xo_files_open_program(const char *name) {
    for (u32 where = 0; name && where < 2u; ++where) {
        open_quietly(XO_DISK_KEY);
        if (where == 0 && (files.problem || !enter_named(XO_APP_FOLDER))) continue;
        for (u32 pages = 0; pages < 64u; ++pages) {
            for (u32 i = 0; i < files.count; ++i) {
                const struct xo_fat_entry *entry = &files.page[i];
                if (!entry->directory && xo_app_is_program(entry->name) && same_any_case(entry->name, name)) {
                    files.cursor = i;
                    files.viewing = CONFIRM;
                    files.direct = 1;               /* M125: B goes back to the section. */
                    draw_confirm(entry);
                    return 1;
                }
            }
            if (!files.more) break;
            files.top += PAGE;
            files.cursor = 0;
            load();
        }
    }
    open_quietly(XO_DISK_KEY);
    if (files.top) {
        files.top = files.cursor = 0;
        load();
    }
    draw_list();
    return 0;
}

/* V1.26.0 (the user's "il faudra un nouvel onglet Jeux"): the browser on the key, in the folder `folder`
 * of its folder Games, at the program `name`, its question already asked, as xo_files_open_program. 1
 * when found; else 0 and the root's list. */
/* V1.33.0: a game's folder may be "HomeBrew/<its folder>": each piece entered in turn. */
static u32 enter_path(const char *path) {
    char piece[XO_FAT_NAME_BYTES];
    u32 i = 0;
    while (path[i]) {
        u32 n = 0;
        while (path[i] && path[i] != '/') {
            if (n + 1u >= sizeof(piece)) return 0;
            piece[n++] = path[i++];
        }
        piece[n] = 0;
        if (path[i] == '/') ++i;
        if (!n || !enter_named(piece)) return 0;
    }
    return 1;
}

u32 xo_files_open_game(const char *folder, const char *name) {
    open_quietly(XO_DISK_KEY);
    if (folder && name && !files.problem && enter_named(XO_GAMES_FOLDER) && enter_path(folder)) {
        for (u32 pages = 0; pages < 64u; ++pages) {
            for (u32 i = 0; i < files.count; ++i) {
                const struct xo_fat_entry *entry = &files.page[i];
                if (!entry->directory && xo_app_is_program(entry->name) && same_any_case(entry->name, name)) {
                    files.cursor = i;
                    files.viewing = CONFIRM;
                    files.direct = 1;               /* B goes back to the section. */
                    draw_confirm(entry);
                    return 1;
                }
            }
            if (!files.more) break;
            files.top += PAGE;
            files.cursor = 0;
            load();
        }
    }
    open_quietly(XO_DISK_KEY);
    draw_list();
    return 0;
}

/* V1.77.0: see include/files.h. */
u32 xo_files_path(char *out, u32 room) {
    u32 n = 0;
    if (!out || !room) return 0;
    for (u32 d = 1; d <= files.depth; ++d) {
        if (d > 1u) {
            if (n + 1u >= room) return 0;
            out[n++] = '/';
        }
        for (u32 k = 0; k < XO_FAT_NAME_BYTES && files.name[d][k]; ++k) {
            if (n + 1u >= room) return 0;
            out[n++] = files.name[d][k];
        }
    }
    out[n] = 0;
    return 1;
}

u32 xo_files_open_file(u32 source, const char *path, const char *name) {
    open_quietly(source);
    if (path && name && !files.problem && enter_path(path)) {
        for (u32 pages = 0; pages < 64u; ++pages) {
            for (u32 i = 0; i < files.count; ++i) {
                const struct xo_fat_entry *entry = &files.page[i];
                if (entry->directory || !same_any_case(entry->name, name)) continue;
                files.cursor = i;
                files.direct = 1;
                draw_list();
                files.viewing = TRACK;                  /* As A on it leaves the browser: the caller plays it. */
                return 1;
            }
            if (!files.more) break;
            files.top += PAGE;
            files.cursor = 0;
            load();
        }
        files.top = files.cursor = 0;                   /* Not there any more: its folder, from its first page. */
        load();
    }
    files.direct = 1;
    draw_list();
    return 0;
}

/* M125: into the folder `name` of the folder shown, looked for page by
 * page; 1 when entered, else 0 and the folder's first page again. */
static u32 enter_named(const char *name) {
    files.top = files.cursor = 0;
    load();
    for (u32 pages = 0; !files.problem && pages < 64u && files.depth + 1u < DEPTH; ++pages) {
        for (u32 i = 0; i < files.count; ++i) {
            const struct xo_fat_entry *entry = &files.page[i];
            if (!entry->directory || !same_any_case(entry->name, name)) continue;
            files.depth++;
            files.cluster[files.depth] = entry->cluster;
            for (u32 k = 0; k < XO_FAT_NAME_BYTES; ++k) files.name[files.depth][k] = entry->name[k];
            files.top = files.cursor = 0;
            load();
            return 1;
        }
        if (!files.more) break;
        files.top += PAGE;
        files.cursor = 0;
        load();
    }
    files.top = files.cursor = 0;
    load();
    return 0;
}

static void draw_missing(const char *name, const char *on_key) {
    heading("DOSSIER INTROUVABLE");
    xo_console_puts("LE DOSSIER XENONOS/");
    xo_console_puts(name);
    xo_console_puts(" N'EXISTE PAS ENCORE SUR LE DISQUE DUR.\n");
    if (on_key) {                                   /* V1.28.0: nor on the key. */
        xo_console_puts("NI SUR LA CLE USB : ");
        xo_console_puts(on_key);
        xo_console_putc('\n');
    }
    xo_console_putc('\n');
    xo_console_color(XO_GREY);
    xo_console_puts("POUR LE CREER : FICHIERS, DISQUE DUR, Y A LA RACINE (LE\n");
    xo_console_puts("DOSSIER XENONOS), PUIS X DANS XENONOS (SES QUATRE DOSSIERS).\n");
    footer("B : RETOUR");
    char line[96], said[24];                        /* M125: the page's description. */
    xo_french_line(name, said, sizeof(said), 1);
    u32 n = put_words(line, sizeof(line), 0, "Le dossier XENONOS/");
    n = put_words(line, sizeof(line), n, name);
    put_words(line, sizeof(line), n, " n'existe pas encore sur le disque dur.");
    xo_view_begin(XO_VIEW_DIALOG, XO_ICON_FOLDER, "Dossier introuvable");
    xo_view_line(line, XO_TONE_NORMAL);
    if (on_key) {
        n = put_words(line, sizeof(line), 0, "Ni sur la cl\xe9 USB : ");
        put_words(line, sizeof(line), n, on_key);
        xo_view_line(line, XO_TONE_NORMAL);
    }
    xo_view_line("Pour le cr\xe9" "er : Fichiers, Disque dur, Y \xe0 la racine (le dossier XENONOS), "
                 "puis X dans XENONOS (ses quatre dossiers).", XO_TONE_DIM);
    xo_view_key(XO_BUTTON_B, "Retour");
    (void)said;
}

/* M125: the hard disk's XENONOS/`name` (Multimédia); B there leaves the
 * browser. 1 when it is shown; else the disk's problem or a page saying
 * that the folder is not there yet. */
u32 xo_files_open_hard_folder(const char *name) {
    open_quietly(XO_DISK_HARD);
    if (!files.problem && enter_named("XENONOS") && enter_named(name)) {
        files.floor = files.depth;
        draw_list();
        return 1;
    }
    if (files.problem) {
        files.depth = files.top = files.cursor = 0;
        draw_list();
        return 0;
    }
    files.viewing = MISSING;
    draw_missing(name, 0);
    return 0;
}

/* ---- V1.28.0 (the user's "en dessous de Images, Musique et Vidéos il faudrait noter Disque dur, ou alors que
 * ça scanne le hdd et les usb, puis le dossier correspondant") ----
 * Each kind on the hard disk (XENONOS\IMAGES, MUSIQUE, VIDEOS, as since M90) and on the key (its own names:
 * the first of these found at its root, any case). Read only. */
static const char *const hard_media[3] = {"IMAGES", "MUSIQUE", "VIDEOS"};
static const char *const key_media[3][3] = {{"Pictures", "Images", "Photos"}, {"Audio", "Music", "Musique"},
                                            {"Video", "Videos", "Films"}};
static const char *const key_media_text[3] = {"PICTURES, IMAGES OU PHOTOS", "AUDIO, MUSIC OU MUSIQUE", "VIDEO, VIDEOS OU FILMS"};

u32 xo_files_media_places(u32 kind) {
    u32 places = 0;
    if (kind >= 3u) return 0;
    open_quietly(XO_DISK_HARD);
    if (!files.problem && enter_named("XENONOS") && enter_named(hard_media[kind])) places |= 1u;
    open_quietly(XO_DISK_KEY);
    for (u32 i = 0; i < 3u && !files.problem && !(places & 2u); ++i)
        if (enter_named(key_media[kind][i])) places |= 2u;
    return places;
}

u32 xo_files_open_media(u32 kind, u32 place) {
    if (kind >= 3u) kind = 0;
    if (place != 2u) {
        u32 shown = xo_files_open_hard_folder(hard_media[kind]);
        if (!shown && files.viewing == MISSING) draw_missing(hard_media[kind], key_media_text[kind]);
        return shown;
    }
    open_quietly(XO_DISK_KEY);
    for (u32 i = 0; i < 3u && !files.problem; ++i)
        if (enter_named(key_media[kind][i])) {
            files.floor = files.depth;              /* B there leaves the browser, as from the hard disk's. */
            draw_list();
            return 1;
        }
    files.depth = files.top = files.cursor = 0;
    if (!files.problem) load();
    draw_list();
    return 0;
}

u32 xo_files_input(u32 keys) {
    if (files.viewing == NEW_FOLDER && (keys & XO_KEY_OK)) return 17;   /* The caller makes it (V1.8.0). */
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
    if (files.viewing == RENAME && (keys & XO_KEY_OK)) return 14;   /* The caller renames (M109). */
    if (files.viewing == ERASE_ALL && (keys & XO_KEY_OK)) return 15; /* The caller deletes it all (M110). */
    if (files.viewing == NAME_BAD && (keys & XO_KEY_OK) && (pick.making || files.cursor < files.count)
        && (pick.path[0] || (pick.making && on_key())))
        return ask_name(pick.typed);                                /* Corrected (M109). */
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
        if ((keys & XO_KEY_BACK) && (files.direct || files.viewing == MISSING)) return 1;   /* M125. */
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
            finding_clear();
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
        } else if (!entry->directory && xo_files_playable(entry->name)) {
            files.viewing = TRACK;              /* V1.15.0: LECTEUR.XOA plays it (V1.17.0: a WAV too). */
            return 18;
        } else if (!entry->directory && xo_files_watchable(entry->name)) {
            files.viewing = TRACK;              /* V1.19.0: VIDEO.XOA plays it. */
            return 19;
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
            marks_clear();
            finding_clear();                    /* V1.39.0: another folder, all of it. */
            files.depth++;
            files.cluster[files.depth] = entry->cluster;
            for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) files.name[files.depth][i] = entry->name[i];
            files.top = files.cursor = 0;
            load();
            dvd_choose();                       /* V1.40.0: a DVD's folder, on its main film. */
            draw_list();
        }
    } else if ((keys & (XO_KEY_PREVIOUS | XO_KEY_NEXT)) && nas_here()) {
        u32 pages = nas_pages(), page = files.top / PAGE;     /* V1.39.0: a page, round. */
        if (pages > 1u) {
            page = (keys & XO_KEY_NEXT) ? (page + 1u < pages ? page + 1u : 0u) : (page ? page - 1u : pages - 1u);
            files.top = page * PAGE;
            files.cursor = 0;
            load();
            draw_list();
        }
    } else if ((keys & XO_KEY_FOLDERS) && nas_here()) {
        return 20;                                  /* V1.39.0: the caller asks for the words. */
    } else if ((keys & XO_KEY_MARK) && files.cursor < files.count && (marked(&files.page[files.cursor])
               || markable(&files.page[files.cursor]))) {
        marks.rip = 0;                              /* V1.8.0: one more, or one less; then the next row. */
        mark_toggle(&files.page[files.cursor]);
        if (files.cursor + 1u < files.count) {
            files.cursor++;
        } else if (files.more) {
            files.top += PAGE;
            files.cursor = 0;
            load();
        }
        draw_list();
    } else if ((keys & XO_KEY_MARK_ALL) && (xo_disk_source() == XO_DISK_KEY || xo_disk_source() == XO_DISK_DISC
               || (xo_disk_source() == XO_DISK_HARD && xo_disk_key_ready())) && files.count) {
        if (marks.count) marks_clear();             /* V1.8.0: all, or none. */
        else mark_all();
        draw_list();
    } else if ((keys & XO_KEY_FOLDERS) && xo_disk_audio() && files.count) {
        mark_all();                                 /* V1.8.0: the whole CD, into a folder of its own. */
        if (marks.count) {
            marks.rip = 1;
            pick.chosen_set = 0;
            files.viewing = COPY;
            draw_copy_many();
        }
    } else if ((keys & XO_KEY_NEW) && creatable()) {
        pick.making = 1;                            /* V1.8.0: its name first. */
        here(pick.path);
        where_shown(pick.where);
        return ask_name("");
    } else if ((keys & XO_KEY_MAKE) && marks.count) {
        pick.chosen_set = 0;                        /* V1.8.0: the files marked, each by its kind. */
        files.viewing = COPY;
        draw_copy_many();
    } else if ((keys & XO_KEY_FOLDERS) && measurable()) {
        files.viewing = MEASURE;                    /* The caller measures (M98). */
        return 12;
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
    } else if ((keys & XO_KEY_BACK) && nas_here() && finding.text[0]) {
        finding.keep = files.cursor < files.count ? files.page[files.cursor].cluster + 1u : 0;  /* V1.39.0: */
        finding.text[0] = 0;                        /* the whole folder, the cursor on the entry it was on. */
        files.top = files.cursor = 0;
        load();
        draw_list();
    } else if (keys & XO_KEY_BACK) {
        if (files.depth <= files.floor) {           /* M125: the folder Multimédia opened, or the root. */
            finding_clear();
            return 1;
        }
        marks_clear();
        finding_clear();
        files.depth--;
        files.top = files.cursor = 0;
        load();
        draw_list();
    }
    return 0;
}
