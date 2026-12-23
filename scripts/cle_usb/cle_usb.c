/*
 * XenonOS-Cle: prepares a USB key for XenonOS on Windows.
 *
 * The release files travel inside the program itself: scripts/cle_usb/construire.py
 * appends them to the .exe (a list of entries, then a trailer that says where
 * the list starts). The program copies them to a FAT32 key the user picks.
 *
 * Formatting (formateur.c, the user's decision of 22 December 2026) happens
 * only when the user ticks it and answers yes to its warnings; it needs
 * administrator rights, asked for that step alone by starting this program
 * again with --formater. Without it, the tool never deletes a file, never
 * writes a .SAV file that already exists, never touches BadUpdatePayload,
 * FreeMyXe.ini or Content. It brings
 * no exploit: the start-up chain (ABadAvatar, BadUpdate, FreeMyXe) stays the
 * user's business. A replaced xenon.elf that is not one of ours is renamed,
 * never lost. Every written file is read back and checked by its SHA-256.
 *
 * Test mode, with no window and no key checks:
 *   XenonOS-Cle.exe --dossier DIR --journal FILE [--facon 2] [--sans-exemples]
 *                   [--sans-dossiers] [--sauvegarde-nand]
 *   XenonOS-Cle.exe --image FILE --taille-mo N     (formats an image file)
 *   XenonOS-Cle.exe --formater E --journal FILE    (formats key E:, as administrator)
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "formateur.h"

/* ------------------------------------------------------------------ SHA-256 */

typedef struct { uint32_t h[8]; uint64_t len; uint8_t buf[64]; size_t n; } sha256_ctx;

static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(sha256_ctx *s, const uint8_t *p) {
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    memcpy(v, s->h, sizeof v);
    for (int i = 0; i < 64; i++) {
        uint32_t e = v[4], a = v[0];
        uint32_t t1 = v[7] + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & v[5]) ^ (~e & v[6])) + K256[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1;
        v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) s->h[i] += v[i];
}

static void sha_init(sha256_ctx *s) {
    static const uint32_t h0[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, h0, sizeof h0);
    s->len = 0;
    s->n = 0;
}

static void sha_update(sha256_ctx *s, const uint8_t *p, size_t n) {
    s->len += n;
    while (n) {
        size_t take = 64 - s->n < n ? 64 - s->n : n;
        memcpy(s->buf + s->n, p, take);
        s->n += take; p += take; n -= take;
        if (s->n == 64) { sha_block(s, s->buf); s->n = 0; }
    }
}

static void sha_final(sha256_ctx *s, uint8_t out[32]) {
    uint64_t bits = s->len * 8;
    uint8_t pad = 0x80, zero = 0, size[8];
    sha_update(s, &pad, 1);
    while (s->n != 56) sha_update(s, &zero, 1);
    for (int i = 0; i < 8; i++) size[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha_update(s, size, 8);
    for (int i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(s->h[i] >> 24); out[4 * i + 1] = (uint8_t)(s->h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(s->h[i] >> 8); out[4 * i + 3] = (uint8_t)s->h[i];
    }
}

/* ------------------------------------------------------------------ texts */

static int g_french;

enum {
    T_TITLE, T_KEY, T_REFRESH, T_START, T_WAY1, T_WAY2, T_SAMPLES, T_FOLDERS, T_NANDSAVE, T_GO,
    T_NOKEY, T_NOTFAT32, T_CONFIRM, T_LOOK, T_UPTODATE, T_WRITE, T_KEEPSAV, T_BACKUP, T_CHECK,
    T_DONE, T_FAILED, T_CHAIN_YES, T_CHAIN_NO, T_EJECT, T_NOSPACE, T_INTRO, T_NOPAYLOAD, T_DIRS,
    T_SKIPSAMPLE, T_READY, T_ERRORS, T_LEFT, T_BIOS_YES, T_BIOS_NO, T_GAMES_YES, T_GAMES_NO, T_NETWORK,
    T_UPDATED, T_ALREADY, T_FOUNDWAY2, T_FORMAT, T_FMT_NEEDED, T_FMT_WARN1, T_FMT_WARN2, T_FMT_START,
    T_FMT_CANCEL, T_FMT_FAILED, T_FMT_DONE, T_FMT_NOTFOUND, T_FMT_SMALL, T_FMT_BIG, T_FMT_ADMIN, T_FMT_NOTUSB,
    T_FMT_SYSTEM, T_FMT_PARTS, T_FMT_SECTOR, T_FMT_BUSY, T_FMT_IO, T_FMT_FOUND, T_TIDY, T_TIDY_KEPT, T_COUNT
};

static const wchar_t *TEXTS[T_COUNT][2] = {
    {L"XenonOS : préparer une clé USB", L"XenonOS: prepare a USB key"},
    {L"Clé USB :", L"USB key:"},
    {L"Actualiser", L"Refresh"},
    {L"Démarrage", L"Start-up"},
    {L"XeLL lance XenonOS (la plus simple, conseillée)", L"XeLL starts XenonOS (simplest, recommended)"},
    {L"Le petit chargeur de XenonOS (NOYAU.ELF)", L"XenonOS's small loader (NOYAU.ELF)"},
    {L"Fichiers d'exemple (un film, des sons, des images)", L"Sample files (a film, sounds, pictures)"},
    {L"Dossiers vides pour les jeux, la musique, les films et les images",
     L"Empty folders for games, music, films and pictures"},
    {L"Fichiers pour la sauvegarde des clés et de la NAND (17 Mo)",
     L"Files for the console keys and NAND backup (17 MB)"},
    {L"Préparer la clé", L"Prepare the key"},
    {L"Aucune clé USB trouvée. Branchez-en une, puis Actualiser.",
     L"No USB key found. Plug one in, then Refresh."},
    {L"Cette clé n'est pas en FAT32 (elle est en %ls).\n\nXenonOS ne lit que le FAT32 : cochez « Formater la "
     L"clé d'abord » pour la mettre en FAT32 (cela efface tout ce qu'elle contient).",
     L"This key is not FAT32 (it is %ls).\n\nXenonOS only reads FAT32: tick \"Format the key first\" to make it "
     L"FAT32 (this erases everything on it)."},
    {L"Préparer la clé %ls ?\n\nRien n'est effacé ni formaté. Les fichiers de XenonOS sont copiés ou "
     L"remplacés ; vos fichiers .SAV, vos jeux et la chaîne de démarrage ne sont pas touchés.",
     L"Prepare key %ls?\n\nNothing is deleted or formatted. XenonOS's files are copied or replaced; your .SAV "
     L"files, your games and the start-up chain are left alone."},
    {L"Clé : %ls", L"Key: %ls"},
    {L"déjà à jour : %ls", L"already up to date: %ls"},
    {L"écrit : %ls", L"written: %ls"},
    {L"gardé (vous l'avez déjà) : %ls", L"kept (you already have it): %ls"},
    {L"l'ancien %ls est gardé sous le nom %ls", L"the old %ls is kept as %ls"},
    {L"Vérification : les %u fichiers écrits ont été relus et sont exacts.",
     L"Check: the %u files written were read back and are exact."},
    {L"Copie terminée : %u fichiers écrits, %u déjà à jour, %u gardés.",
     L"Copy finished: %u files written, %u already up to date, %u kept."},
    {L"ÉCHEC : %ls", L"FAILED: %ls"},
    {L"\x2714 Chaîne de démarrage : trouvée (dossier BadUpdatePayload), pas touchée.",
     L"\x2714 Start-up chain: found (BadUpdatePayload folder), not touched."},
    {L"\x2718 Chaîne de démarrage : À AJOUTER vous-même à la racine de la clé, par exemple ABadAvatar, "
     L"BadUpdate et FreeMyXe, en suivant le guide de ces outils. XenonOS ne la fournit pas : sans elle, la "
     L"console ne peut pas démarrer XenonOS.",
     L"\x2718 Start-up chain: TO ADD yourself at the root of the key, for example ABadAvatar, BadUpdate and "
     L"FreeMyXe, following those tools' guide. XenonOS does not provide it: without it the console cannot "
     L"start XenonOS."},
    {L"Avant de débrancher la clé, utilisez « Éjecter » dans Windows.",
     L"Before unplugging the key, use \"Eject\" in Windows."},
    {L"Pas assez de place : il faut %llu Mo, la clé en a %llu.", L"Not enough room: %llu MB needed, %llu free."},
    {L"Version de XenonOS dans cet outil : %ls. Choisissez la clé, puis « Préparer la clé ».",
     L"XenonOS version in this tool: %ls. Pick the key, then \"Prepare the key\"."},
    {L"Les fichiers de XenonOS manquent dans ce programme (fichier abîmé ?).",
     L"XenonOS's files are missing from this program (damaged file?)."},
    {L"Dossiers Games, Audio, Video et Pictures prêts.", L"Folders Games, Audio, Video and Pictures ready."},
    {L"déjà sur la clé, pas remplacé : %ls", L"already on the key, not replaced: %ls"},
    {L"La clé est prête.", L"The key is ready."},
    {L"La clé n'est pas prête : voyez les lignes « ÉCHEC » du journal.",
     L"The key is not ready: see the \"FAILED\" lines in the log."},
    {L"Ce qu'il reste à faire :", L"What is left to do:"},
    {L"\x2714 BIOS de la PlayStation : trouvé dans XENONOS\\BIOS.",
     L"\x2714 PlayStation BIOS: found in XENONOS\\BIOS."},
    {L"\x2718 BIOS de la PlayStation (seulement pour la PlayStation) : posez celui de votre console, par "
     L"exemple SCPH5502.BIN, dans XENONOS\\BIOS. Il n'est pas fourni.",
     L"\x2718 PlayStation BIOS (only for the PlayStation): put your own console's, for example SCPH5502.BIN, "
     L"in XENONOS\\BIOS. It is not provided."},
    {L"\x2714 Jeux : trouvés dans Games\\Emulator.", L"\x2714 Games: found in Games\\Emulator."},
    {L"\x2718 Vos jeux (facultatif) : rangez-les dans Games\\Emulator\\<marque>\\<console>, par exemple "
     L"Games\\Emulator\\Nintendo\\Snes. De petites démos sont déjà dans XENONOS\\Emulateurs.",
     L"\x2718 Your games (optional): put them in Games\\Emulator\\<maker>\\<console>, for example "
     L"Games\\Emulator\\Nintendo\\Snes. Small demos are already in XENONOS\\Emulateurs."},
    {L"Avant de lancer la chaîne de démarrage : débranchez le câble réseau et coupez le Wi-Fi de la console.",
     L"Before starting the start-up chain: unplug the network cable and switch off the console's Wi-Fi."},
    {L"mis à jour : %ls", L"updated: %ls"},
    {L"XenonOS est déjà sur cette clé : ses fichiers sont mis à jour ; vos .SAV, vos jeux et vos fichiers "
     L"sont gardés.",
     L"XenonOS is already on this key: its files are updated; your .SAV files, games and files are kept."},
    {L"Cette clé démarre par le petit chargeur (NOYAU.ELF) : il est choisi.",
     L"This key starts through the small loader (NOYAU.ELF): it is selected."},
    {L"Formater la clé d'abord (EFFACE TOUT ce qu'elle contient)",
     L"Format the key first (ERASES EVERYTHING on it)"},
    {L"Cette clé n'est pas en FAT32 : la case « Formater » est cochée. Formater efface tout ce qu'elle contient.",
     L"This key is not FAT32: \"Format\" is ticked. Formatting erases everything on it."},
    {L"ATTENTION : le formatage EFFACE TOUT ce qui est sur la clé %ls (%ls) :\n\n"
     L"\x2022 vos fichiers, vos musiques, vos films, vos images et vos jeux ;\n"
     L"\x2022 vos sauvegardes .SAV : réglages, réseaux Wi-Fi retenus, parties ;\n"
     L"\x2022 la chaîne de démarrage (BadUpdate, FreeMyXe...), s'il y en a une.\n\n"
     L"Rien ne pourra être récupéré. La clé sera mise en FAT32 et nommée XENONOS, puis XenonOS y sera "
     L"copié. Windows va demander l'autorisation d'administrateur.\n\nFormater la clé %ls ?",
     L"WARNING: formatting ERASES EVERYTHING on key %ls (%ls):\n\n"
     L"\x2022 your files, music, films, pictures and games;\n"
     L"\x2022 your .SAV saves: settings, remembered Wi-Fi networks, games in progress;\n"
     L"\x2022 the start-up chain (BadUpdate, FreeMyXe...), if there is one.\n\n"
     L"Nothing can be recovered. The key will be made FAT32 and named XENONOS, then XenonOS will be copied. "
     L"Windows will ask for administrator permission.\n\nFormat key %ls?"},
    {L"Dernière vérification : cette clé contient déjà XenonOS, des sauvegardes .SAV ou une chaîne de "
     L"démarrage. Tout sera perdu.\n\nAvez-vous gardé une copie de ce dont vous avez besoin ? Formater quand même ?",
     L"Last check: this key already holds XenonOS, .SAV saves or a start-up chain. All of it will be lost."
     L"\n\nDid you keep a copy of what you need? Format anyway?"},
    {L"Formatage de la clé %ls en FAT32...", L"Formatting key %ls as FAT32..."},
    {L"Formatage annulé : l'autorisation d'administrateur a été refusée. Rien n'a été effacé.",
     L"Formatting cancelled: administrator permission was refused. Nothing was erased."},
    {L"Le formatage a échoué (code %d). La copie n'a pas été faite.",
     L"Formatting failed (code %d). Nothing was copied."},
    {L"Clé formatée en FAT32 : %llu Mo, grappes de %u Ko, nommée XENONOS.",
     L"Key formatted as FAT32: %llu MB, %u KB clusters, named XENONOS."},
    {L"La clé formatée n'est pas réapparue dans Windows. Débranchez-la, rebranchez-la, puis relancez "
     L"« Préparer la clé » (sans formater).",
     L"The formatted key did not come back in Windows. Unplug it, plug it in again, then run \"Prepare the "
     L"key\" again (without formatting)."},
    {L"Refusé : la clé est trop petite pour le FAT32.", L"Refused: the key is too small for FAT32."},
    {L"Refusé : la clé dépasse 2 To.", L"Refused: the key is larger than 2 TB."},
    {L"Refusé : les droits d'administrateur manquent pour écrire sur la clé.",
     L"Refused: administrator rights are missing to write to the key."},
    {L"Refusé : ce disque n'est pas une clé USB amovible.", L"Refused: this disk is not a removable USB key."},
    {L"Refusé : c'est le disque de Windows.", L"Refused: this is the Windows disk."},
    {L"Refusé : la clé a plusieurs partitions. Supprimez-les d'abord avec la Gestion des disques de Windows.",
     L"Refused: the key has several partitions. Delete them first with Windows Disk Management."},
    {L"Refusé : cette clé n'a pas des secteurs de 512 octets.", L"Refused: this key does not have 512-byte sectors."},
    {L"La clé est utilisée par un autre programme : fermez les fenêtres ouvertes sur la clé, puis réessayez.",
     L"The key is used by another program: close the windows open on the key, then try again."},
    {L"Erreur d'écriture sur la clé (Windows : %lu). Elle n'est peut-être plus lisible : relancez le formatage.",
     L"Write error on the key (Windows: %lu). It may be unreadable now: run the formatting again."},
    {L"La clé formatée est revenue : %ls", L"The formatted key is back: %ls"},
    {L"Ancienne organisation rangée dans XENONOS : %u éléments déplacés (rien n'est lu ni effacé).",
     L"Old layout tidied into XENONOS: %u items moved (nothing is read or deleted)."},
    {L"laissé à sa place (déjà présent dans XENONOS) : %ls", L"left where it was (already in XENONOS): %ls"},
};

static const wchar_t *T(int id) { return TEXTS[id][g_french ? 0 : 1]; }

/* ------------------------------------------------------------------ payload */

enum { KIND_DATA = 0, KIND_ZEROS = 1 };
enum { G_KERNEL = 0, G_LOADER = 1, G_APP = 2, G_SAMPLE = 3, G_SAVE = 4, G_SAVE_OPT = 5 };

typedef struct {
    char path[200];
    uint8_t kind, group;
    uint64_t size;
    uint8_t sha[32];
    const uint8_t *data;
} entry;

static uint8_t *g_image;
static entry *g_entries;
static uint32_t g_count;
static char g_version[32];
static wchar_t g_wversion[32];

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return rd32(p) | (uint64_t)rd32(p + 4) << 32; }

static int load_payload(void) {
    wchar_t self[MAX_PATH];
    if (!GetModuleFileNameW(NULL, self, MAX_PATH)) return 0;
    HANDLE h = CreateFileW(self, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 16 || size.QuadPart > 0x40000000) { CloseHandle(h); return 0; }
    uint64_t total = (uint64_t)size.QuadPart;
    g_image = malloc((size_t)total);
    DWORD got = 0;
    uint64_t done = 0;
    while (g_image && done < total) {
        DWORD want = total - done > 0x1000000 ? 0x1000000 : (DWORD)(total - done);
        if (!ReadFile(h, g_image + done, want, &got, NULL) || !got) break;
        done += got;
    }
    CloseHandle(h);
    if (!g_image || done != total) return 0;
    const uint8_t *tail = g_image + total - 16;
    if (memcmp(tail + 8, "XOSCLEFN", 8)) return 0;
    uint64_t start = rd64(tail);
    if (start + 48 > total - 16) return 0;
    const uint8_t *p = g_image + start, *end = g_image + total - 16;
    if (memcmp(p, "XOSCLE01", 8)) return 0;
    memcpy(g_version, p + 8, 31);
    g_version[31] = 0;
    MultiByteToWideChar(CP_UTF8, 0, g_version, -1, g_wversion, 32);
    g_count = rd32(p + 40);
    p += 44;
    if (g_count == 0 || g_count > 4096) return 0;
    g_entries = calloc(g_count, sizeof *g_entries);
    if (!g_entries) return 0;
    for (uint32_t i = 0; i < g_count; i++) {
        entry *e = &g_entries[i];
        if (p + 2 > end) return 0;
        unsigned len = p[0] | p[1] << 8;
        p += 2;
        if (len == 0 || len >= sizeof e->path || p + len + 42 > end) return 0;
        memcpy(e->path, p, len);
        e->path[len] = 0;
        p += len;
        e->kind = p[0];
        e->group = p[1];
        e->size = rd64(p + 2);
        memcpy(e->sha, p + 10, 32);
        p += 42;
        if (e->kind == KIND_DATA) {
            if (e->size > (uint64_t)(end - p)) return 0;
            e->data = p;
            p += e->size;
        } else if (e->kind != KIND_ZEROS) {
            return 0;
        }
        /* Only plain relative paths: no drive, no "..", nothing of the start-up chain. */
        if (e->path[0] == '/' || e->path[0] == '\\' || strchr(e->path, ':') || strstr(e->path, "..")) return 0;
        if (!_strnicmp(e->path, "BadUpdatePayload", 16) || !_strnicmp(e->path, "Content", 7) ||
            !_stricmp(e->path, "FreeMyXe.ini"))
            return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ log */

static HWND g_window, g_log;
static wchar_t g_summary[4096];
static FILE *g_journal;
#define WM_LOGLINE (WM_APP + 1)
#define WM_FINISHED (WM_APP + 2)

static void say(const wchar_t *format, ...) {
    wchar_t line[1024];
    va_list args;
    va_start(args, format);
    vswprintf(line, 1024, format, args);
    va_end(args);
    if (g_journal) {
        char utf8[3072];
        int n = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, sizeof utf8, NULL, NULL);
        if (n > 0) fprintf(g_journal, "%s\n", utf8);
        fflush(g_journal);
    }
    if (g_window) PostMessageW(g_window, WM_LOGLINE, 0, (LPARAM)_wcsdup(line));
}

/* Says a line and keeps it for the last window too. */
static void sum(const wchar_t *line) {
    say(L"%ls", line);
    size_t used = wcslen(g_summary);
    if (used + wcslen(line) + 3 < sizeof g_summary / sizeof *g_summary)
        swprintf(g_summary + used, sizeof g_summary / sizeof *g_summary - used, L"%ls\n\n", line);
}

/* ------------------------------------------------------------------ files */

typedef struct {
    wchar_t root[MAX_PATH];     /* "E:\" or a test folder, ending with a backslash */
    int way;                    /* 1: xenon.elf is the kernel; 2: the loader plus NOYAU.ELF */
    int samples, folders, nandsave;
    int checked;                /* key checks done by the window */
    int format;                 /* format the key first (the window asked twice) */
    wchar_t letter;
} options;

static void to_wide(const char *path, wchar_t *out, int room) {
    MultiByteToWideChar(CP_UTF8, 0, path, -1, out, room);
    for (wchar_t *c = out; *c; c++)
        if (*c == L'/') *c = L'\\';
}

static int exists(const wchar_t *path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

static void make_parents(const wchar_t *path) {
    wchar_t part[MAX_PATH * 2];
    wcsncpy(part, path, MAX_PATH * 2 - 1);
    part[MAX_PATH * 2 - 1] = 0;
    for (wchar_t *c = part + 3; *c; c++) {
        if (*c != L'\\') continue;
        *c = 0;
        CreateDirectoryW(part, NULL);
        *c = L'\\';
    }
}

static int hash_file(const wchar_t *path, uint8_t out[32], uint64_t *size) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    static uint8_t buffer[1 << 20];
    sha256_ctx s;
    sha_init(&s);
    DWORD got;
    uint64_t total = 0;
    while (ReadFile(h, buffer, sizeof buffer, &got, NULL) && got) {
        sha_update(&s, buffer, got);
        total += got;
    }
    CloseHandle(h);
    sha_final(&s, out);
    if (size) *size = total;
    return 1;
}

static int same_file(const wchar_t *path, const entry *e) {
    uint8_t sha[32];
    uint64_t size;
    return hash_file(path, sha, &size) && size == e->size && !memcmp(sha, e->sha, 32);
}

static int write_file(const wchar_t *dest, const entry *e) {
    static const uint8_t zeros[1 << 16];
    wchar_t temp[MAX_PATH * 2];
    swprintf(temp, MAX_PATH * 2, L"%ls.xos-tmp", dest);
    make_parents(dest);
    HANDLE h = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint64_t done = 0;
    int ok = 1;
    while (ok && done < e->size) {
        uint64_t left = e->size - done;
        DWORD want, put = 0;
        const void *from;
        if (e->kind == KIND_DATA) {
            want = left > 0x100000 ? 0x100000 : (DWORD)left;
            from = e->data + done;
        } else {
            want = left > sizeof zeros ? (DWORD)sizeof zeros : (DWORD)left;
            from = zeros;
        }
        ok = WriteFile(h, from, want, &put, NULL) && put == want;
        done += put;
    }
    ok = ok && FlushFileBuffers(h);
    CloseHandle(h);
    if (ok) ok = MoveFileExW(temp, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) DeleteFileW(temp);
    return ok;
}

/* A XenonOS kernel of any version says "XenonOS V"; a loader of any version is an ELF beside NOYAU.ELF. */
static int is_ours(const wchar_t *path) {
    uint8_t sha[32];
    uint64_t size;
    if (!hash_file(path, sha, &size)) return 0;
    for (uint32_t i = 0; i < g_count; i++)
        if (g_entries[i].size == size && !memcmp(g_entries[i].sha, sha, 32)) return 1;
    if (size < 16 || size > (16u << 20)) return 0;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint8_t *data = malloc((size_t)size);
    DWORD got = 0;
    int ok = data && ReadFile(h, data, (DWORD)size, &got, NULL) && got == size;
    CloseHandle(h);
    int ours = 0;
    if (ok && !memcmp(data, "\x7f" "ELF", 4)) {
        for (uint64_t i = 0; i + 9 <= size && !ours; i++)
            ours = !memcmp(data + i, "XenonOS V", 9);
        if (!ours) {
            wchar_t beside[MAX_PATH * 2];
            wcscpy(beside, path);
            wchar_t *slash = wcsrchr(beside, L'\\');
            if (slash) {
                wcscpy(slash + 1, L"NOYAU.ELF");
                ours = exists(beside);
            }
        }
    }
    free(data);
    return ours;
}

/* Keeps a xenon.elf that is not one of ours under a new name; never deletes it. */
static int keep_old(const wchar_t *dest, const wchar_t *shown) {
    wchar_t spare[MAX_PATH * 2], name[64];
    if (!exists(dest) || is_ours(dest)) return 1;
    for (int n = 1; n < 100; n++) {
        swprintf(name, 64, n == 1 ? L"xenon-ancien.elf" : L"xenon-ancien%d.elf", n);
        wcscpy(spare, dest);
        wchar_t *slash = wcsrchr(spare, L'\\');
        wcscpy(slash + 1, name);
        if (exists(spare)) continue;
        if (!MoveFileExW(dest, spare, MOVEFILE_WRITE_THROUGH)) return 0;
        say(T(T_BACKUP), shown, name);
        return 1;
    }
    return 0;
}

/* Whether a folder holds at least one file, looking this many levels down. */
static int any_file(const wchar_t *folder, const wchar_t *pattern, int depth) {
    wchar_t find[MAX_PATH * 2];
    WIN32_FIND_DATAW data;
    swprintf(find, MAX_PATH * 2, L"%ls\\*", folder);
    HANDLE h = FindFirstFileW(find, &data);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int found = 0;
    do {
        if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth > 0) {
                wchar_t inner[MAX_PATH * 2];
                swprintf(inner, MAX_PATH * 2, L"%ls\\%ls", folder, data.cFileName);
                found = any_file(inner, pattern, depth - 1);
            }
        } else {
            const wchar_t *dot = wcsrchr(data.cFileName, L'.');
            found = !pattern || (dot && !_wcsicmp(dot, pattern));
        }
    } while (!found && FindNextFileW(h, &data));
    FindClose(h);
    return found;
}

static int has_suffix(const char *s, const char *suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && !_stricmp(s + a - b, suffix);
}

static const wchar_t *FOLDERS[] = {
    L"Games\\Emulator\\Nintendo\\Nes", L"Games\\Emulator\\Nintendo\\Snes", L"Games\\Emulator\\Nintendo\\GB",
    L"Games\\Emulator\\Nintendo\\GBC", L"Games\\Emulator\\Nintendo\\Gamecube",
    L"Games\\Emulator\\Sega\\Mastersystem", L"Games\\Emulator\\Sega\\Megadrive", L"Games\\Emulator\\Sony\\PS1",
    L"Games\\Emulator\\Microsoft\\XBOX Original", L"Games\\HomeBrew", L"Audio", L"Video", L"Pictures"};

/* V1.86.0 (the user's "réorganiser la structure de la clé", then "Dossier XENONOS", 23 December 2026): a key of
 * before is tidied into XENONOS before anything is copied: the .SAV of the top and of APP into Sauvegardes,
 * APP\\Emulator into Emulateurs, APP\\Themes and APP\\Langues, the PlayStation's BIOS (SCPH*.BIN) into BIOS,
 * INTERFACE.DAT and the "Reprendre" list into Systeme, everything else of APP into Programmes. Moves on the same
 * key only (Windows renames them: nothing is read, copied or deleted); a save already in XENONOS is never written
 * over (the old one is left where it was); an empty APP is removed. */
static unsigned g_moved, g_left;

static int is_dir(const wchar_t *path) {
    DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int ends_with(const wchar_t *name, const wchar_t *end) {
    size_t a = wcslen(name), b = wcslen(end);
    return a >= b && !_wcsicmp(name + a - b, end);
}

static int is_bios(const wchar_t *name) { return !_wcsnicmp(name, L"SCPH", 4) && ends_with(name, L".BIN"); }

/* The names inside `folder` (files and folders, "." and ".." left out), listed before anything moves. */
static wchar_t (*names_in(const wchar_t *folder, unsigned *count))[MAX_PATH] {
    wchar_t pattern[MAX_PATH * 2], (*list)[MAX_PATH] = NULL;
    WIN32_FIND_DATAW data;
    unsigned n = 0, room = 0;
    *count = 0;
    swprintf(pattern, MAX_PATH * 2, L"%ls\\*", folder);
    HANDLE h = FindFirstFileW(pattern, &data);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    do {
        if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
        if (n == room) {
            void *more = realloc(list, (room = room ? room * 2 : 64) * sizeof *list);
            if (!more) break;
            list = more;
        }
        wcsncpy(list[n], data.cFileName, MAX_PATH - 1);
        list[n++][MAX_PATH - 1] = 0;
    } while (n < 8192 && FindNextFileW(h, &data));
    FindClose(h);
    *count = n;
    return list;
}

static void move_item(const wchar_t *from, const wchar_t *to, const wchar_t *shown) {
    if (is_dir(from)) {
        if (!exists(to)) {
            if (MoveFileW(from, to)) g_moved++;
            else { g_left++; say(T(T_TIDY_KEPT), shown); }
            return;
        }
        unsigned count = 0;                     /* Both there: what is inside, one by one. */
        wchar_t (*list)[MAX_PATH] = names_in(from, &count);
        for (unsigned i = 0; i < count; i++) {
            wchar_t a[MAX_PATH * 2], b[MAX_PATH * 2], c[MAX_PATH * 2];
            swprintf(a, MAX_PATH * 2, L"%ls\\%ls", from, list[i]);
            swprintf(b, MAX_PATH * 2, L"%ls\\%ls", to, list[i]);
            swprintf(c, MAX_PATH * 2, L"%ls\\%ls", shown, list[i]);
            move_item(a, b, c);
        }
        free(list);
        RemoveDirectoryW(from);                 /* Only when it is empty. */
        return;
    }
    if (exists(to)) {
        if (ends_with(from, L".SAV")) { g_left++; say(T(T_TIDY_KEPT), shown); return; }    /* Never over a save. */
        if (MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING)) g_moved++;    /* The release's copy comes after. */
        else { g_left++; say(T(T_TIDY_KEPT), shown); }
        return;
    }
    if (MoveFileW(from, to)) g_moved++;
    else { g_left++; say(T(T_TIDY_KEPT), shown); }
}

static void move_named(const wchar_t *root, const wchar_t *from_dir, const wchar_t *name, const wchar_t *place) {
    wchar_t a[MAX_PATH * 2], b[MAX_PATH * 2], c[MAX_PATH * 2];
    swprintf(a, MAX_PATH * 2, L"%ls%ls%ls", root, from_dir, name);
    swprintf(b, MAX_PATH * 2, L"%lsXENONOS\\%ls\\%ls", root, place, name);
    swprintf(c, MAX_PATH * 2, L"%ls%ls", from_dir, name);
    move_item(a, b, c);
}

static void tidy(const wchar_t *root) {
    static const wchar_t *const places[] = {L"Programmes", L"Emulateurs", L"BIOS", L"Themes", L"Langues", L"Systeme",
                                            L"Sauvegardes"};
    wchar_t path[MAX_PATH * 2];
    unsigned count = 0;
    g_moved = g_left = 0;
    swprintf(path, MAX_PATH * 2, L"%lsAPP", root);
    int app = is_dir(path), saves = 0;
    wchar_t (*top)[MAX_PATH] = names_in(root, &count);
    for (unsigned i = 0; i < count; i++) {
        swprintf(path, MAX_PATH * 2, L"%ls%ls", root, top[i]);
        saves |= ends_with(top[i], L".SAV") && !is_dir(path);
    }
    if (!app && !saves) { free(top); return; }  /* Nothing of before. */
    swprintf(path, MAX_PATH * 2, L"%lsXENONOS", root);
    CreateDirectoryW(path, NULL);
    for (size_t k = 0; k < sizeof places / sizeof *places; k++) {
        swprintf(path, MAX_PATH * 2, L"%lsXENONOS\\%ls", root, places[k]);
        CreateDirectoryW(path, NULL);
    }
    for (unsigned i = 0; i < count; i++) {      /* The saves of the top. */
        swprintf(path, MAX_PATH * 2, L"%ls%ls", root, top[i]);
        if (ends_with(top[i], L".SAV") && !is_dir(path)) move_named(root, L"", top[i], L"Sauvegardes");
    }
    free(top);
    if (app) {
        swprintf(path, MAX_PATH * 2, L"%lsAPP", root);
        wchar_t (*list)[MAX_PATH] = names_in(path, &count);
        for (unsigned i = 0; i < count; i++) {
            const wchar_t *n = list[i];
            swprintf(path, MAX_PATH * 2, L"%lsAPP\\%ls", root, n);
            int folder = is_dir(path);
            if (folder && !_wcsicmp(n, L"Emulator")) {
                wchar_t to[MAX_PATH * 2];
                swprintf(to, MAX_PATH * 2, L"%lsXENONOS\\Emulateurs", root);
                move_item(path, to, L"APP\\Emulator");
            } else if (folder && (!_wcsicmp(n, L"Themes") || !_wcsicmp(n, L"Langues"))) {
                wchar_t to[MAX_PATH * 2], shown[MAX_PATH * 2];
                swprintf(to, MAX_PATH * 2, L"%lsXENONOS\\%ls", root, !_wcsicmp(n, L"Themes") ? L"Themes" : L"Langues");
                swprintf(shown, MAX_PATH * 2, L"APP\\%ls", n);
                move_item(path, to, shown);
            } else if (!folder && is_bios(n)) {
                move_named(root, L"APP\\", n, L"BIOS");
            } else if (!folder && (!_wcsicmp(n, L"INTERFACE.DAT") || !_wcsnicmp(n, L"DERNIERS.TXT", 12))) {
                move_named(root, L"APP\\", n, L"Systeme");
            } else if (!folder && ends_with(n, L".SAV")) {
                move_named(root, L"APP\\", n, L"Sauvegardes");
            } else {
                move_named(root, L"APP\\", n, L"Programmes");
            }
        }
        free(list);
        swprintf(path, MAX_PATH * 2, L"%lsAPP", root);
        RemoveDirectoryW(path);                 /* Only when it is empty. */
    }
    swprintf(path, MAX_PATH * 2, L"%lsXENONOS\\Emulateurs\\PS1", root);     /* A BIOS kept beside the emulator. */
    wchar_t (*ps1)[MAX_PATH] = names_in(path, &count);
    for (unsigned i = 0; i < count; i++)
        if (is_bios(ps1[i])) move_named(root, L"XENONOS\\Emulateurs\\PS1\\", ps1[i], L"BIOS");
    free(ps1);
    say(T(T_TIDY), g_moved);
}

static int prepare(const options *o) {
    unsigned written = 0, uptodate = 0, kept = 0, failed = 0;
    uint8_t *done = calloc(g_count, 1);
    wchar_t dest[MAX_PATH * 2], shown[260];

    say(T(T_LOOK), o->root);
    swprintf(dest, MAX_PATH * 2, L"%lsNOYAU.ELF", o->root);
    int had = exists(dest);
    swprintf(dest, MAX_PATH * 2, L"%lsxenon.elf", o->root);
    had = had || (exists(dest) && is_ours(dest));
    if (had) say(T(T_ALREADY));
    tidy(o->root);                              /* V1.86.0: a key of before, into XENONOS. */

    /* Room first: everything that may be written. */
    if (o->checked) {
        ULARGE_INTEGER freebytes;
        uint64_t need = 0;
        for (uint32_t i = 0; i < g_count; i++) need += g_entries[i].size;
        if (GetDiskFreeSpaceExW(o->root, &freebytes, NULL, NULL) && freebytes.QuadPart < need) {
            say(T(T_NOSPACE), (unsigned long long)(need >> 20), (unsigned long long)(freebytes.QuadPart >> 20));
            free(done);
            return 0;
        }
    }

    for (uint32_t i = 0; i < g_count; i++) {
        const entry *e = &g_entries[i];
        const char *name = e->path;
        int replace = 1, backup = 0;
        switch (e->group) {
        case G_KERNEL: name = o->way == 2 ? "NOYAU.ELF" : "xenon.elf"; backup = o->way != 2; break;
        case G_LOADER: if (o->way != 2) continue; name = "xenon.elf"; backup = 1; break;
        case G_APP: break;
        case G_SAMPLE: if (!o->samples) continue; replace = 0; break;
        case G_SAVE: replace = 0; break;
        case G_SAVE_OPT: if (!o->nandsave) continue; replace = 0; break;
        default: continue;
        }
        if (has_suffix(name, ".SAV")) replace = 0;    /* a save that exists is never written */
        to_wide(name, shown, 260);
        swprintf(dest, MAX_PATH * 2, L"%ls%ls", o->root, shown);
        int there = exists(dest);
        if (there) {
            if (same_file(dest, e)) { uptodate++; say(T(T_UPTODATE), shown); continue; }
            if (!replace) {
                kept++;
                say(has_suffix(name, ".SAV") ? T(T_KEEPSAV) : T(T_SKIPSAMPLE), shown);
                continue;
            }
            if (backup && !keep_old(dest, shown)) { failed++; say(T(T_FAILED), shown); continue; }
        }
        if (!write_file(dest, e)) { failed++; say(T(T_FAILED), shown); continue; }
        done[i] = 1;
        written++;
        say(there && exists(dest) ? T(T_UPDATED) : T(T_WRITE), shown);
    }

    swprintf(dest, MAX_PATH * 2, L"%lsXENONOS\\BIOS\\", o->root);     /* V1.86.0: where a console's BIOS goes. */
    make_parents(dest);
    if (o->folders) {
        for (size_t i = 0; i < sizeof FOLDERS / sizeof *FOLDERS; i++) {
            swprintf(dest, MAX_PATH * 2, L"%ls%ls\\", o->root, FOLDERS[i]);
            make_parents(dest);
        }
        say(T(T_DIRS));
    }

    /* Read every written file back. */
    for (uint32_t i = 0; i < g_count; i++) {
        if (!done[i]) continue;
        const entry *e = &g_entries[i];
        const char *name = e->group == G_KERNEL ? (o->way == 2 ? "NOYAU.ELF" : "xenon.elf")
                         : e->group == G_LOADER ? "xenon.elf" : e->path;
        to_wide(name, shown, 260);
        swprintf(dest, MAX_PATH * 2, L"%ls%ls", o->root, shown);
        if (!same_file(dest, e)) { failed++; say(T(T_FAILED), shown); }
    }
    free(done);
    if (failed) return 0;
    if (written) say(T(T_CHECK), written);

    say(T(T_DONE), written, uptodate, kept);

    /* What the tool cannot bring, checked on the key. */
    g_summary[0] = 0;
    sum(T(T_READY));
    sum(T(T_LEFT));
    swprintf(dest, MAX_PATH * 2, L"%lsBadUpdatePayload", o->root);
    sum(exists(dest) ? T(T_CHAIN_YES) : T(T_CHAIN_NO));
    swprintf(dest, MAX_PATH * 2, L"%lsXENONOS\\BIOS", o->root);
    sum(any_file(dest, L".BIN", 0) ? T(T_BIOS_YES) : T(T_BIOS_NO));
    swprintf(dest, MAX_PATH * 2, L"%lsGames\\Emulator", o->root);
    sum(any_file(dest, NULL, 3) ? T(T_GAMES_YES) : T(T_GAMES_NO));
    sum(T(T_NETWORK));
    if (o->checked) sum(T(T_EJECT));
    return 1;
}

/* ------------------------------------------------------------------ formatting */

static void say_format(int code, const fat32_layout_t *l, DWORD error) {
    switch (code) {
    case FMT_OK:
        say(T(T_FMT_DONE), (unsigned long long)l->part_sectors / 2048ull, l->per_cluster / 2u);
        break;
    case FMT_TOO_SMALL: say(T(T_FMT_SMALL)); break;
    case FMT_TOO_BIG: say(T(T_FMT_BIG)); break;
    case FMT_NEED_ADMIN: say(T(T_FMT_ADMIN)); break;
    case FMT_NOT_USB: say(T(T_FMT_NOTUSB)); break;
    case FMT_SYSTEM: say(T(T_FMT_SYSTEM)); break;
    case FMT_PARTS: say(T(T_FMT_PARTS)); break;
    case FMT_SECTOR: say(T(T_FMT_SECTOR)); break;
    case FMT_BUSY: say(T(T_FMT_BUSY)); break;
    default: say(T(T_FMT_IO), (unsigned long)error); break;
    }
}

/* Runs this program again as administrator to format one key; returns its exit code. */
static int format_as_admin(wchar_t letter) {
    wchar_t self[MAX_PATH], journal[MAX_PATH], arguments[MAX_PATH * 2];
    if (!GetModuleFileNameW(NULL, self, MAX_PATH) || !GetTempPathW(MAX_PATH - 40, journal)) return FMT_ARGS;
    wcscat(journal, L"xenonos-formatage.txt");
    DeleteFileW(journal);
    swprintf(arguments, MAX_PATH * 2, L"--formater %lc --journal \"%ls\" %ls", letter, journal,
             g_french ? L"--francais" : L"--anglais");
    SHELLEXECUTEINFOW run;
    memset(&run, 0, sizeof run);
    run.cbSize = sizeof run;
    run.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    run.hwnd = g_window;
    run.lpVerb = L"runas";
    run.lpFile = self;
    run.lpParameters = arguments;
    run.nShow = SW_HIDE;
    if (!ShellExecuteExW(&run) || !run.hProcess) return GetLastError() == ERROR_CANCELLED ? -1 : FMT_ARGS;
    WaitForSingleObject(run.hProcess, INFINITE);
    DWORD code = FMT_ARGS;
    GetExitCodeProcess(run.hProcess, &code);
    CloseHandle(run.hProcess);
    FILE *f = _wfopen(journal, L"rb");             /* its lines, shown here */
    if (f) {
        char line[2048];
        wchar_t wide[2048];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            MultiByteToWideChar(CP_UTF8, 0, line, -1, wide, 2048);
            say(L"%ls", wide);
        }
        fclose(f);
        DeleteFileW(journal);
    }
    return (int)code;
}

/* After formatting, the key comes back as a new FAT32 volume on the same disk. */
static int find_formatted(uint32_t disk, wchar_t *root) {
    for (int tries = 0; tries < 60; tries++) {
        DWORD mask = GetLogicalDrives();
        for (int d = 0; d < 26; d++) {
            wchar_t path[4] = {(wchar_t)(L'A' + d), L':', L'\\', 0}, fs[16] = L"";
            uint32_t on = 0xFFFFFFFFu;
            if (!(mask & (1u << d)) || GetDriveTypeW(path) != DRIVE_REMOVABLE) continue;
            if (!fat32_disk_of(path[0], &on) || on != disk) continue;
            if (!GetVolumeInformationW(path, NULL, 0, NULL, NULL, NULL, fs, 16) || _wcsicmp(fs, L"FAT32")) continue;
            wcscpy(root, path);
            return 1;
        }
        Sleep(500);
    }
    return 0;
}

/* ------------------------------------------------------------------ window */

enum { ID_DRIVE = 100, ID_REFRESH, ID_WAY1, ID_WAY2, ID_SAMPLES, ID_FOLDERS, ID_NANDSAVE, ID_GO, ID_LOG, ID_FORMAT };

#define CONTROLS 9
static HWND g_drive, g_controls[CONTROLS];
static HFONT g_font;
static options g_options;
static int g_ok;

static void pick_way(void) {
    LRESULT at = SendMessageW(g_drive, CB_GETCURSEL, 0, 0);
    if (at == CB_ERR) return;
    int d = (int)SendMessageW(g_drive, CB_GETITEMDATA, at, 0);
    wchar_t path[16], root[4] = {(wchar_t)(L'A' + d), L':', L'\\', 0}, fs[16] = L"";
    /* A key that is not FAT32 must be formatted: the box is ticked, the warnings still come. */
    int fat32 = GetVolumeInformationW(root, NULL, 0, NULL, NULL, NULL, fs, 16) && !_wcsicmp(fs, L"FAT32");
    SendMessageW(g_controls[8], BM_SETCHECK, fat32 ? BST_UNCHECKED : BST_CHECKED, 0);
    if (!fat32) say(T(T_FMT_NEEDED));
    swprintf(path, 16, L"%lc:\\NOYAU.ELF", (wchar_t)(L'A' + d));
    if (!exists(path)) return;
    SendMessageW(g_controls[2], BM_SETCHECK, BST_UNCHECKED, 0);
    SendMessageW(g_controls[3], BM_SETCHECK, BST_CHECKED, 0);
    say(T(T_FOUNDWAY2));
}

static void fill_drives(void) {
    SendMessageW(g_drive, CB_RESETCONTENT, 0, 0);
    DWORD mask = GetLogicalDrives();
    for (int d = 0; d < 26; d++) {
        if (!(mask & (1u << d))) continue;
        wchar_t root[4] = {(wchar_t)(L'A' + d), L':', L'\\', 0}, label[64] = L"", fs[16] = L"", item[160];
        if (GetDriveTypeW(root) != DRIVE_REMOVABLE) continue;
        if (!GetVolumeInformationW(root, label, 64, NULL, NULL, NULL, fs, 16)) wcscpy(fs, L"?");
        ULARGE_INTEGER total;
        double gb = GetDiskFreeSpaceExW(root, NULL, &total, NULL) ? total.QuadPart / 1e9 : 0;
        swprintf(item, 160, L"%lc:   %ls   (%.1f %ls, %ls)", root[0], label[0] ? label : L"-", gb,
                 g_french ? L"Go" : L"GB", fs);
        LRESULT at = SendMessageW(g_drive, CB_ADDSTRING, 0, (LPARAM)item);
        SendMessageW(g_drive, CB_SETITEMDATA, at, d);
    }
    SendMessageW(g_drive, CB_SETCURSEL, 0, 0);
    pick_way();
}

static DWORD WINAPI worker(LPVOID unused) {
    (void)unused;
    g_ok = 1;
    if (g_options.format) {
        uint32_t disk = 0;
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        g_ok = fat32_disk_of(g_options.letter, &disk);
        if (!g_ok) say(T(T_FMT_PARTS));
        if (g_ok) {
            say(T(T_FMT_START), g_options.root);
            int code = format_as_admin(g_options.letter);
            if (code == -1) say(T(T_FMT_CANCEL));
            else if (code != FMT_OK) say(T(T_FMT_FAILED), code);
            g_ok = code == FMT_OK;
        }
        if (g_ok) {
            g_ok = find_formatted(disk, g_options.root);
            say(g_ok ? T(T_FMT_FOUND) : T(T_FMT_NOTFOUND), g_options.root);
        }
        CoUninitialize();
    }
    if (g_ok) g_ok = prepare(&g_options);
    PostMessageW(g_window, WM_FINISHED, 0, 0);
    return 0;
}

static void enable_all(BOOL on) {
    for (int i = 0; i < CONTROLS; i++) EnableWindow(g_controls[i], on);
    EnableWindow(g_drive, on);
}

static HWND add(const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id, int scale) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x * scale / 96, y * scale / 96,
                             w * scale / 96, h * scale / 96, g_window, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}

static void start(void) {
    LRESULT at = SendMessageW(g_drive, CB_GETCURSEL, 0, 0);
    if (at == CB_ERR) { MessageBoxW(g_window, T(T_NOKEY), T(T_TITLE), MB_ICONWARNING); return; }
    int d = (int)SendMessageW(g_drive, CB_GETITEMDATA, at, 0);
    wchar_t root[4] = {(wchar_t)(L'A' + d), L':', L'\\', 0}, fs[16] = L"", label[64] = L"", text[2048];
    if (GetDriveTypeW(root) != DRIVE_REMOVABLE) {
        MessageBoxW(g_window, T(T_NOKEY), T(T_TITLE), MB_ICONWARNING);
        fill_drives();
        return;
    }
    int readable = GetVolumeInformationW(root, label, 64, NULL, NULL, NULL, fs, 16);
    int format = SendMessageW(g_controls[8], BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (!format && (!readable || _wcsicmp(fs, L"FAT32"))) {
        swprintf(text, 2048, T(T_NOTFAT32), readable ? fs : L"?");
        MessageBoxW(g_window, text, T(T_TITLE), MB_ICONWARNING);
        return;
    }
    if (format) {
        wchar_t what[128];
        ULARGE_INTEGER total;
        double gb = GetDiskFreeSpaceExW(root, NULL, &total, NULL) ? total.QuadPart / 1e9 : 0;
        swprintf(what, 128, L"%ls, %.1f %ls", label[0] ? label : L"-", gb, g_french ? L"Go" : L"GB");
        swprintf(text, 2048, T(T_FMT_WARN1), root, what, root);
        if (MessageBoxW(g_window, text, T(T_TITLE), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
        wchar_t look[32];
        int holds = 0;
        const wchar_t *marks[] = {L"BadUpdatePayload", L"xenon.elf", L"NOYAU.ELF", L"XENONOS", L"REGLAGES.SAV", L"WIFI.SAV",
                                  L"CLES.SAV", L"NAND.SAV", L"NAS.SAV", L"Games"};
        for (size_t i = 0; i < sizeof marks / sizeof *marks; i++) {
            swprintf(look, 32, L"%ls%ls", root, marks[i]);
            holds = holds || exists(look);
        }
        if (holds && MessageBoxW(g_window, T(T_FMT_WARN2), T(T_TITLE), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) !=
                         IDYES)
            return;
    } else {
        swprintf(text, 2048, T(T_CONFIRM), root);
        if (MessageBoxW(g_window, text, T(T_TITLE), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    }
    memset(&g_options, 0, sizeof g_options);
    wcscpy(g_options.root, root);
    g_options.way = SendMessageW(g_controls[3], BM_GETCHECK, 0, 0) == BST_CHECKED ? 2 : 1;
    g_options.samples = SendMessageW(g_controls[4], BM_GETCHECK, 0, 0) == BST_CHECKED;
    g_options.folders = SendMessageW(g_controls[5], BM_GETCHECK, 0, 0) == BST_CHECKED;
    g_options.nandsave = SendMessageW(g_controls[6], BM_GETCHECK, 0, 0) == BST_CHECKED;
    g_options.checked = 1;
    g_options.format = format;
    g_options.letter = root[0];
    enable_all(FALSE);
    HANDLE t = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    if (t) CloseHandle(t); else enable_all(TRUE);
}

static LRESULT CALLBACK window_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_window = w;
        HDC dc = GetDC(w);
        int scale = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(w, dc);
        g_font = CreateFontW(-15 * scale / 96, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                             L"Segoe UI");
        add(L"STATIC", T(T_KEY), 0, 16, 18, 80, 22, 0, scale);
        g_drive = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 14, 380, 200, ID_DRIVE, scale);
        g_controls[0] = add(L"BUTTON", T(T_REFRESH), BS_PUSHBUTTON | WS_TABSTOP, 490, 13, 110, 28, ID_REFRESH, scale);
        g_controls[1] = add(L"BUTTON", T(T_START), BS_GROUPBOX, 16, 52, 584, 82, 0, scale);
        g_controls[2] = add(L"BUTTON", T(T_WAY1), BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 32, 74, 550, 24, ID_WAY1,
                            scale);
        g_controls[3] = add(L"BUTTON", T(T_WAY2), BS_AUTORADIOBUTTON, 32, 100, 550, 24, ID_WAY2, scale);
        g_controls[4] = add(L"BUTTON", T(T_SAMPLES), BS_AUTOCHECKBOX | WS_TABSTOP, 20, 144, 580, 24, ID_SAMPLES, scale);
        g_controls[5] = add(L"BUTTON", T(T_FOLDERS), BS_AUTOCHECKBOX | WS_TABSTOP, 20, 170, 580, 24, ID_FOLDERS, scale);
        g_controls[6] = add(L"BUTTON", T(T_NANDSAVE), BS_AUTOCHECKBOX | WS_TABSTOP, 20, 196, 580, 24, ID_NANDSAVE,
                            scale);
        g_controls[8] = add(L"BUTTON", T(T_FORMAT), BS_AUTOCHECKBOX | WS_TABSTOP, 20, 222, 580, 24, ID_FORMAT, scale);
        g_controls[7] = add(L"BUTTON", T(T_GO), BS_DEFPUSHBUTTON | WS_TABSTOP, 20, 258, 200, 34, ID_GO, scale);
        g_log = add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_BORDER, 16, 304, 584,
                    230, ID_LOG, scale);
        SendMessageW(g_controls[2], BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_controls[4], BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_controls[5], BM_SETCHECK, BST_CHECKED, 0);
        fill_drives();
        say(T(T_INTRO), g_wversion);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == ID_REFRESH) fill_drives();
        if (LOWORD(wp) == ID_DRIVE && HIWORD(wp) == CBN_SELCHANGE) pick_way();
        if (LOWORD(wp) == ID_GO) start();
        return 0;
    case WM_DEVICECHANGE:
        if (IsWindowEnabled(g_drive)) fill_drives();
        return TRUE;
    case WM_LOGLINE: {
        wchar_t *line = (wchar_t *)lp;
        if (line) {
            int end = GetWindowTextLengthW(g_log);
            SendMessageW(g_log, EM_SETSEL, end, end);
            SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)line);
            SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)L"\r\n");
            free(line);
        }
        return 0;
    }
    case WM_FINISHED:
        enable_all(TRUE);
        MessageBoxW(w, g_ok ? g_summary : T(T_ERRORS), T(T_TITLE), g_ok ? MB_ICONINFORMATION : MB_ICONERROR);
        return 0;
    case WM_CTLCOLORSTATIC:
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

/* ------------------------------------------------------------------ entry */

static int test_mode(int argc, wchar_t **argv) {
    options o;
    memset(&o, 0, sizeof o);
    o.way = 1;
    o.samples = o.folders = 1;
    const wchar_t *journal = NULL, *image = NULL;
    wchar_t drive = 0;
    uint64_t mib = 0;
    for (int i = 1; i < argc; i++) {
        if (!wcscmp(argv[i], L"--formater") && i + 1 < argc) { drive = argv[++i][0]; continue; }
        if (!wcscmp(argv[i], L"--image") && i + 1 < argc) { image = argv[++i]; continue; }
        if (!wcscmp(argv[i], L"--taille-mo") && i + 1 < argc) { mib = _wcstoui64(argv[++i], NULL, 10); continue; }
        if (!wcscmp(argv[i], L"--dossier") && i + 1 < argc) {
            wcsncpy(o.root, argv[++i], MAX_PATH - 2);
            size_t n = wcslen(o.root);
            if (n && o.root[n - 1] != L'\\') wcscat(o.root, L"\\");
        } else if (!wcscmp(argv[i], L"--journal") && i + 1 < argc) journal = argv[++i];
        else if (!wcscmp(argv[i], L"--facon") && i + 1 < argc) o.way = _wtoi(argv[++i]) == 2 ? 2 : 1;
        else if (!wcscmp(argv[i], L"--sans-exemples")) o.samples = 0;
        else if (!wcscmp(argv[i], L"--sans-dossiers")) o.folders = 0;
        else if (!wcscmp(argv[i], L"--sauvegarde-nand")) o.nandsave = 1;
        else if (!wcscmp(argv[i], L"--francais")) g_french = 1;
        else if (!wcscmp(argv[i], L"--anglais")) g_french = 0;
    }
    if (image || drive) {
        fat32_layout_t l;
        DWORD error = 0;
        if (journal) g_journal = _wfopen(journal, L"wb");
        int code = image ? fat32_image(image, mib, &l, &error)
                         : fat32_drive(drive >= L'a' && drive <= L'z' ? (wchar_t)(drive - 32) : drive, &l, NULL, &error);
        say_format(code, &l, error);
        if (g_journal) fclose(g_journal);
        return code;
    }
    if (!o.root[0] || !journal) return 2;
    g_journal = _wfopen(journal, L"wb");
    if (!g_journal) return 2;
    if (!g_count) { say(T(T_NOPAYLOAD)); fclose(g_journal); return 3; }
    int ok = prepare(&o);
    fclose(g_journal);
    return ok ? 0 : 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR line, int show) {
    (void)previous; (void)line;
    g_french = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH;
    if (!load_payload()) g_count = 0;
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1) return test_mode(argc, argv);
    SetProcessDPIAware();
    if (!g_count) { MessageBoxW(NULL, T(T_NOPAYLOAD), T(T_TITLE), MB_ICONERROR); return 3; }
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.lpszClassName = L"XenonOSCle";
    RegisterClassW(&wc);
    HDC dc = GetDC(NULL);
    int scale = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    RECT r = {0, 0, 616 * scale / 96, 550 * scale / 96};
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
    wchar_t title[96];
    swprintf(title, 96, L"%ls  (V%ls)", T(T_TITLE), g_wversion);
    CreateWindowExW(0, wc.lpszClassName, title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                    CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, instance, NULL);
    ShowWindow(g_window, show);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(g_window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return 0;
}
