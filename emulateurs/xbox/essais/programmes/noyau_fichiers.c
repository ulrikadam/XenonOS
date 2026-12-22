/* XBOX.XOA (GPL-2.0): trial program noyau_fichiers: the files of the disc D:.
 *
 * essai_noyau.py puts in the image: data/un.bin (1 MiB, byte i = (i * 7) & 255), data/Deux.TXT (a known text),
 * data/sous/trois.bin (3000 bytes, byte i = (i * 3 + 1) & 255), vide.bin (0 bytes). Opens (\??\D:, D:, the device,
 * a directory handle, both separators, any case), reads at offsets and at the file's position, the size, the end of
 * file, the event of a read, the directory listing with masks, the links, the missing files and directories, the
 * write refused. Says "OK ..." or "FAUX ...", returns its failures. */
#include "xboxkrnl.h"

#define MIB (1024u * 1024u)

static int failures;
static const char deux[] = "Deux fichiers, deux lignes.\r\nSeconde ligne.\r\n";
static u8 buffer[8192];
static struct { u16 length, maximum; u32 buffer; } ostring, mask_string, link_name, link_target;
static struct { u32 root, name, attributes; } oattr;

static void check(int ok, const char *what, u32 a, u32 b) {
    if (ok) {
        DbgPrint("OK %s\n", what);
    } else {
        DbgPrint("FAUX %s %x %x\n", what, a, b);
        failures++;
    }
}

static u32 length_of(const char *s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

static void set_string(void *at, const char *text) {
    u16 *s = at;
    s[0] = (u16)length_of(text);
    s[1] = (u16)(s[0] + 1u);
    *(u32 *)(s + 2) = (u32)text;
}

static u32 attributes_of(const char *path, u32 root) {
    set_string(&ostring, path);
    oattr.root = root;
    oattr.name = (u32)&ostring;
    oattr.attributes = XBOX_OBJ_CASE_INSENSITIVE;
    return (u32)&oattr;
}

static u32 open_at(u32 *h, const char *path, u32 root, u32 options) {
    u32 iosb[2] = {0, 0};
    *h = 0;
    return NtOpenFile((u32)h, XBOX_GENERIC_READ | XBOX_SYNCHRONIZE, attributes_of(path, root), (u32)iosb,
                      XBOX_FILE_SHARE_READ, options | XBOX_FILE_SYNCHRONOUS_IO_NONALERT);
}

static u32 read_at(u32 h, u32 offset, u32 bytes, u32 *got) {
    u32 iosb[2] = {0xFFFFFFFFu, 0xFFFFFFFFu}, where[2] = {offset, 0};
    u32 status = NtReadFile(h, 0, 0, 0, (u32)iosb, (u32)buffer, bytes, (u32)where);
    *got = iosb[1];
    return status;
}

static u32 read_here(u32 h, u32 bytes, u32 *got) {
    u32 iosb[2] = {0xFFFFFFFFu, 0xFFFFFFFFu};
    u32 status = NtReadFile(h, 0, 0, 0, (u32)iosb, (u32)buffer, bytes, 0);
    *got = iosb[1];
    return status;
}

static int un_bin_ok(u32 offset, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i)
        if (buffer[i] != (u8)((offset + i) * 7u)) return 0;
    return 1;
}

/* One entry of a listing: its name in out (a C string), or the status that ended it. */
static u32 next_entry(u32 dir, const char *mask, u32 restart, char *out) {
    u8 info[0x40 + 64];
    u32 iosb[2] = {0, 0}, status;
    if (mask) set_string(&mask_string, mask);
    status = NtQueryDirectoryFile(dir, 0, 0, 0, (u32)iosb, (u32)info, sizeof(info), XBOX_FILE_DIRECTORY_INFORMATION,
                                  mask ? (u32)&mask_string : 0u, restart);
    out[0] = 0;
    if (status == 0) {
        u32 n = *(u32 *)(info + 0x3C);
        if (n > 63u) n = 63u;
        for (u32 i = 0; i < n; ++i) out[i] = (char)info[0x40 + i];
        out[n] = 0;
    }
    return status;
}

static int same(const char *a, const char *b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

int main(void) {
    u32 h, h2, dir, status, got, iosb[2];

    /* Open, size, reads. */
    status = open_at(&h, "\\??\\D:\\data\\un.bin", 0, XBOX_FILE_NON_DIRECTORY_FILE);
    check(status == 0 && h != 0, "ouverture de \\??\\D:\\data\\un.bin", status, h);
    {
        u32 info[6];
        status = NtQueryInformationFile(h, (u32)iosb, (u32)info, sizeof(info), XBOX_FILE_STANDARD_INFORMATION);
        check(status == 0 && info[2] == MIB && info[3] == 0 && info[0] == MIB && (info[5] & 0xFF00u) == 0,
              "taille (FileStandardInformation)", info[2], info[0]);
    }
    status = read_at(h, 0, 4096, &got);
    check(status == 0 && got == 4096u && un_bin_ok(0, 4096), "lecture de 4096 octets au debut", status, got);
    status = read_at(h, 1000000u, 100, &got);
    check(status == 0 && got == 100u && un_bin_ok(1000000u, 100), "lecture a 1000000", status, got);
    status = read_here(h, 50, &got);
    check(status == 0 && got == 50u && un_bin_ok(1000100u, 50), "lecture a la position (synchrone)", status, got);
    {
        u32 position[2] = {0, 0};
        status = NtQueryInformationFile(h, (u32)iosb, (u32)position, 8, XBOX_FILE_POSITION_INFORMATION);
        check(status == 0 && position[0] == 1000150u, "FilePositionInformation", position[0], 1000150);
        position[0] = 5;
        status = NtSetInformationFile(h, (u32)iosb, (u32)position, 8, XBOX_FILE_POSITION_INFORMATION);
        check(status == 0 && read_here(h, 3, &got) == 0 && got == 3u && un_bin_ok(5, 3),
              "NtSetInformationFile (position 5)", status, got);
    }
    status = read_at(h, MIB - 6u, 100, &got);
    check(status == 0 && got == 6u && un_bin_ok(MIB - 6u, 6), "lecture qui deborde la fin : 6 octets", status, got);
    status = read_at(h, MIB, 10, &got);
    check(status == XBOX_STATUS_END_OF_FILE && got == 0, "lecture a la fin : END_OF_FILE", status, got);
    {
        u32 event, where[2] = {16, 0}, info[14];
        s64 zero = 0;
        NtCreateEvent((u32)&event, 0, 0, 0);
        status = NtReadFile(h, event, 0, 0, (u32)iosb, (u32)buffer, 16, (u32)where);
        check(status == 0 && NtWaitForSingleObject(event, 0, (u32)&zero) == 0, "l'evenement d'une lecture est signale",
              status, 0);
        check(NtWaitForSingleObject(h, 0, (u32)&zero) == 0, "une poignee de fichier est toujours signalee", 0, 0);
        NtClose(event);
        status = NtQueryInformationFile(h, (u32)iosb, (u32)info, 4, XBOX_FILE_STANDARD_INFORMATION);
        check(status == XBOX_STATUS_INFO_LENGTH_MISMATCH, "place trop petite : INFO_LENGTH_MISMATCH", status, 0);
        status = NtQueryInformationFile(h, (u32)iosb, (u32)info, sizeof(info), 99);
        check(status == XBOX_STATUS_INVALID_INFO_CLASS, "classe inconnue : INVALID_INFO_CLASS", status, 0);
        status = NtQueryInformationFile(h, (u32)iosb, (u32)info, 56, XBOX_FILE_NETWORK_OPEN_INFORMATION);
        check(status == 0 && info[10] == MIB && (info[12] & XBOX_FILE_ATTRIBUTE_DIRECTORY) == 0,
              "FileNetworkOpenInformation", info[10], info[12]);
    }
    status = NtWriteFile(h, 0, 0, 0, (u32)iosb, (u32)buffer, 4, 0);
    check(status == XBOX_STATUS_MEDIA_WRITE_PROTECTED, "ecriture refusee (NtWriteFile)", status, 0);
    check(NtClose(h) == 0, "NtClose du fichier", 0, 0);

    /* Names: any case, both separators, the device, a directory handle. */
    status = open_at(&h, "\\??\\D:\\DATA\\deux.txt", 0, 0);
    check(status == 0 && read_at(h, 0, sizeof(buffer), &got) == 0 && got == sizeof(deux) - 1u,
          "noms sans casse (DATA\\deux.txt)", status, got);
    {
        u32 ok = 1;
        for (u32 i = 0; i + 1u < sizeof(deux); ++i) ok &= buffer[i] == (u8)deux[i];
        check(ok, "contenu de Deux.TXT", 0, 0);
    }
    NtClose(h);
    status = open_at(&h, "D:/data/sous/trois.bin", 0, 0);
    check(status == 0 && read_at(h, 2990, 100, &got) == 0 && got == 10u && buffer[0] == (u8)(2990u * 3u + 1u),
          "D:/data/sous/trois.bin (separateur /)", status, got);
    NtClose(h);
    status = open_at(&h, "\\Device\\CdRom0\\data\\sous\\trois.bin", 0, 0);
    check(status == 0, "\\Device\\CdRom0\\data\\sous\\trois.bin", status, 0);
    NtClose(h);
    status = open_at(&dir, "\\??\\D:\\data", 0, XBOX_FILE_DIRECTORY_FILE);
    check(status == 0, "ouverture du dossier data", status, 0);
    status = open_at(&h, "sous\\trois.bin", dir, 0);
    check(status == 0 && read_at(h, 0, 4, &got) == 0 && buffer[0] == 1u && buffer[1] == 4u,
          "ouverture relative a un dossier (RootDirectory)", status, buffer[1]);
    NtClose(h);
    status = open_at(&h, "\\??\\D:\\vide.bin", 0, 0);
    check(status == 0 && read_at(h, 0, 10, &got) == XBOX_STATUS_END_OF_FILE, "fichier vide : END_OF_FILE", status, got);
    NtClose(h);
    status = open_at(&h, "\\Device\\CdRom0", 0, XBOX_FILE_DIRECTORY_FILE);
    check(status == 0, "le peripherique seul : sa racine", status, 0);
    NtClose(h);

    /* Missing, refused. */
    status = open_at(&h, "\\??\\D:\\data\\absent.bin", 0, 0);
    check(status == XBOX_STATUS_OBJECT_NAME_NOT_FOUND, "fichier absent : OBJECT_NAME_NOT_FOUND", status, 0);
    status = open_at(&h, "\\??\\D:\\absent\\un.bin", 0, 0);
    check(status == XBOX_STATUS_OBJECT_PATH_NOT_FOUND, "dossier absent : OBJECT_PATH_NOT_FOUND", status, 0);
    status = open_at(&h, "\\??\\T:\\donnees.bin", 0, 0);
    check(status == XBOX_STATUS_OBJECT_PATH_NOT_FOUND, "autre lecteur (T:) : OBJECT_PATH_NOT_FOUND", status, 0);
    status = open_at(&h, "\\??\\D:\\data\\un.bin", 0, XBOX_FILE_DIRECTORY_FILE);
    check(status == XBOX_STATUS_NOT_A_DIRECTORY, "un fichier pris pour un dossier : NOT_A_DIRECTORY", status, 0);
    status = open_at(&h, "\\??\\D:\\data", 0, XBOX_FILE_NON_DIRECTORY_FILE);
    check(status == XBOX_STATUS_FILE_IS_A_DIRECTORY, "un dossier pris pour un fichier : FILE_IS_A_DIRECTORY", status,
          0);
    status = NtCreateFile((u32)&h, XBOX_GENERIC_WRITE, attributes_of("\\??\\D:\\data\\un.bin", 0), (u32)iosb, 0, 0, 0,
                          XBOX_FILE_OPEN, 0);
    check(status == XBOX_STATUS_ACCESS_DENIED, "ouverture en ecriture : ACCESS_DENIED", status, 0);
    status = NtCreateFile((u32)&h, XBOX_GENERIC_READ, attributes_of("\\??\\D:\\nouveau.bin", 0), (u32)iosb, 0, 0, 0,
                          XBOX_FILE_CREATE, 0);
    check(status == XBOX_STATUS_MEDIA_WRITE_PROTECTED, "creation : MEDIA_WRITE_PROTECTED", status, 0);
    status = NtCreateFile((u32)&h, XBOX_GENERIC_READ, attributes_of("\\??\\D:\\data\\un.bin", 0), (u32)iosb, 0, 0, 0,
                          XBOX_FILE_OPEN_IF, 0);
    check(status == 0, "FILE_OPEN_IF d'un fichier present", status, 0);
    NtClose(h);
    status = NtDeleteFile(attributes_of("\\??\\D:\\data\\un.bin", 0));
    check(status == XBOX_STATUS_MEDIA_WRITE_PROTECTED, "NtDeleteFile : MEDIA_WRITE_PROTECTED", status, 0);
    check(NtClose(0x7FFC) == XBOX_STATUS_INVALID_HANDLE, "NtClose d'une poignee inconnue", 0, 0);

    /* The listing of data. */
    {
        char name[64];
        u32 seen = 0, count = 0;
        status = next_entry(dir, "*", 1, name);
        while (status == 0 && count < 10u) {
            count++;
            if (same(name, "un.bin")) seen |= 1u;
            if (same(name, "Deux.TXT")) seen |= 2u;
            if (same(name, "sous")) seen |= 4u;
            status = next_entry(dir, 0, 0, name);
        }
        check(count == 3u && seen == 7u && status == XBOX_STATUS_NO_MORE_FILES, "liste de data (*) : 3 noms", count,
              seen);
        status = next_entry(dir, "*.BIN", 1, name);
        check(status == 0 && same(name, "un.bin") && next_entry(dir, 0, 0, name) == XBOX_STATUS_NO_MORE_FILES,
              "liste avec le masque *.BIN", status, 0);
        status = next_entry(dir, "d?ux.*", 1, name);
        check(status == 0 && same(name, "Deux.TXT"), "liste avec le masque d?ux.*", status, 0);
        status = next_entry(dir, "zz*", 1, name);
        check(status == XBOX_STATUS_NO_SUCH_FILE, "aucun nom : NO_SUCH_FILE", status, 0);
    }
    NtClose(dir);

    /* Attributes without opening; the volume. */
    {
        u32 info[14];
        status = NtQueryFullAttributesFile(attributes_of("\\??\\D:\\data\\sous", 0), (u32)info);
        check(status == 0 && (info[12] & XBOX_FILE_ATTRIBUTE_DIRECTORY), "NtQueryFullAttributesFile (dossier)", status,
              info[12]);
        open_at(&h, "\\??\\D:\\data\\un.bin", 0, 0);
        status = NtQueryVolumeInformationFile(h, (u32)iosb, (u32)info, 24, XBOX_FILE_FS_SIZE_INFORMATION);
        check(status == 0 && info[0] > 512u && info[4] == 1u && info[5] == 2048u, "FileFsSizeInformation", info[0],
              info[5]);
        status = NtQueryVolumeInformationFile(h, (u32)iosb, (u32)info, sizeof(info),
                                              XBOX_FILE_FS_ATTRIBUTE_INFORMATION);
        check(status == 0 && info[2] == 6u && ((char *)info)[12] == 'X' && ((char *)info)[17] == 'S',
              "FileFsAttributeInformation (XDVDFS)", status, info[2]);
        status = NtQueryVolumeInformationFile(h, (u32)iosb, (u32)info, 8, XBOX_FILE_FS_DEVICE_INFORMATION);
        check(status == 0 && info[0] == 2u && info[1] == 1u, "FileFsDeviceInformation (CD-ROM amovible)", info[0],
              info[1]);
        NtClose(h);
    }

    /* Links. */
    set_string(&link_name, "\\??\\E:");
    set_string(&link_target, "\\Device\\CdRom0\\data");
    status = IoCreateSymbolicLink((u32)&link_name, (u32)&link_target);
    check(status == 0, "IoCreateSymbolicLink E: vers data", status, 0);
    status = open_at(&h, "E:\\sous\\trois.bin", 0, 0);
    check(status == 0, "ouverture par le lien E:", status, 0);
    NtClose(h);
    status = IoDeleteSymbolicLink((u32)&link_name);
    check(status == 0 && open_at(&h, "E:\\sous\\trois.bin", 0, 0) == XBOX_STATUS_OBJECT_PATH_NOT_FOUND,
          "IoDeleteSymbolicLink", status, 0);
    status = NtOpenSymbolicLinkObject((u32)&h2, attributes_of("\\??\\D:", 0));
    check(status == 0, "NtOpenSymbolicLinkObject \\??\\D:", status, 0);
    {
        char target[64];
        u32 n = 0;
        link_target.length = 0;
        link_target.maximum = sizeof(target);
        link_target.buffer = (u32)target;
        status = NtQuerySymbolicLinkObject(h2, (u32)&link_target, (u32)&n);
        target[link_target.length < 63u ? link_target.length : 63u] = 0;
        check(status == 0 && n == 14u && same(target, "\\Device\\CdRom0"), "NtQuerySymbolicLinkObject", status, n);
    }
    NtClose(h2);
    return failures;
}
