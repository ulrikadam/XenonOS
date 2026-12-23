"""The keys and the NAND onto the USB key (M130, V1.5.0, docs/SAUVEGARDE.md).

kernel/backup.c, with the real kernel/fat.c and kernel/crypto.c, run on the PC
against a model of the console: twelve lines of fuses, the NAND controller
(its configuration, status, address, command and data registers; a raw NAND
of 16 MiB and its spare read by command 03, its logical pages by command 02:
the flash header, a keyvault encrypted as the console does it, with the
drive's key inside), and no logical window: since V1.5.1 a read at
0xC8000000 is a fault, as it was on the console (V1.5.0, exception 300),
the bridge's revision, and a USB key: a FAT32 volume with clusters of 4 KiB
spread over the disk, holding CLES.SAV, NAND.SAV and another file.

Checked: CLES.SAV holds the CPU key, the drive's key and the fuses as text;
NAND.SAV holds the NAND byte for byte; nothing else on the key changes; the
controller only ever gets its status cleared, an address, and commands 03
and 00 (never its configuration, never a write, an erase or a DMA); nothing
at all is touched when the flash is an eMMC, a controller interrupts, the
NAND is another size or a file is not ours; a wrong CPU key leaves the
drive's key out; B stops the copy; a write that fails or reads back wrong is
said; the work area is wiped. Each rule taken out is seen (FAULTS).

What the real console does, only the console can say.
"""
import hashlib
import hmac
import os
import random
import subprocess
import unittest
from pathlib import Path

from fat_image import FatImage
from native_video import find_zig
from parties import part

ROOT = Path(__file__).resolve().parents[1]
BACKUP = (ROOT / "kernel/backup.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)
PAGES, RAW = 0x8000, 528
NAND_BYTES = PAGES * RAW
OUT = ROOT / "build/host-tests"

FUSES = [(0xC0FFFFFF, 0xFFFFFFFF), (0x0F0F0F0F, 0x0F0F0F0F), (0x0F0F0F0F, 0x0F0F0F0F),
         (0x12345678, 0x9ABCDEF0), (0x12345678, 0x9ABCDEF0), (0x0FEDCBA9, 0x87654321), (0x0FEDCBA9, 0x87654321),
         (0, 0), (0, 0), (0, 0), (0, 0), (0x11111111, 0x22222222)]
CPU_KEY = bytes.fromhex("123456789ABCDEF00FEDCBA987654321")
DRIVE_KEY = bytes.fromhex("A1B2C3D4E5F60718293A4B5C6D7E8F90")

SOURCE = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "backup.h"
#include "app.h"

static u8 *disk, *nand, page_buffer[528], work[XO_BACKUP_WORK_BYTES];
static u32 disk_sectors, mode, wrong, writes, commands[256], config_writes, sfc_address, sfc_status, pointer, data;
static u32 busy_reads, fuse_reads, logical_page;
static u32 config_value, config_values[4], status_at_restore = 0xffffffffu;
static const u32 fuses[12][2] = {@FUSES@};

static u32 read_sector(u32 lba, u8 *out) {
    if (lba >= disk_sectors) return 1;
    memcpy(out, disk + lba * 512u, 512);
    return 0;
}
static u32 runs;
static u32 write_sector(u32 lba, const u8 *in);
static u32 write_run(u32 lba, u32 count, const u8 *in) {     /* V1.5.3: the backup's runs of the key. */
    if (!count || count > 16u) { ++wrong; return 1; }
    ++runs;
    for (u32 k = 0; k < count; ++k)
        if (write_sector(lba + k, in + k * 512u)) return 1;
    return 0;
}
static u32 write_sector(u32 lba, const u8 *in) {
    if (lba >= disk_sectors) { ++wrong; return 1; }
    ++writes;
    if (mode == 11u && writes > 40u) return 1;                  /* mode 11: the key fails. */
    memcpy(disk + lba * 512u, in, 512);
    if (mode == 12u && writes == 100u) disk[lba * 512u + 7u] ^= 1u;     /* mode 12: one byte of the NAND wrong. */
    if (mode == 14u && writes == 1u) disk[lba * 512u + 3u] ^= 1u;      /* mode 14: one byte of the keys wrong. */
    return 0;
}
void xo_fuse_line(u32 line, u32 out[2]) {
    if (line >= 12u) { ++wrong; return; }
    ++fuse_reads;
    out[0] = fuses[line][0] ^ (mode == 2u && line == 3u ? 1u : 0u);  /* mode 2: another CPU key. */
    out[1] = fuses[line][1];
}
u32 xo_mmio_read32be(u32 address) { (void)address; ++wrong; return 0; }     /* No window (V1.5.1). */
#define SFC 0xea00c000u
/* mode 7: the console's own (V1.5.1's backup, 5 December 2026): its interrupt on. mode 16: the same, and
 * the controller keeps its value whatever is written. */
static u32 config(void) {
    return mode == 7u || mode == 16u ? 0x000230d4u : mode == 8u ? 0x00020020u : mode == 15u ? 0x00040020u : 0x00020010u;
}
u32 xo_mmio_read32le(u32 address) {
    if (address == 0xd0000008u) return mode == 6u ? 0x12345670u : 0x12345660u;   /* The bridge's revision. */
    if (address == SFC + 0xfcu) return mode == 6u ? 1u : 0u;                      /* SFCX_PHISON. */
    if (address == SFC) return config_value;
    if (address == SFC + 4u) {
        if (mode == 9u) return 1u;                                                /* mode 9: busy for ever. */
        if (busy_reads) { --busy_reads; return 1u; }
        return sfc_status;
    }
    if (address == SFC + 0x10u) return data;
    ++wrong;
    return 0;
}
void xo_mmio_write32le(u32 address, u32 value) {
    if (address == SFC + 4u) { sfc_status &= ~value; return; }
    if (address == SFC + 0x0cu) {
        if (value == 0) pointer = 0;
        else sfc_address = value;
        if (value && (value & 0x1ffu)) ++wrong;
        return;
    }
    if (address == SFC + 8u) {
        ++commands[value & 0xffu];
        if (value == 3u || value == 2u) {
            u32 page = sfc_address / 512u;
            if (sfc_address >= 0x8000u * 512u) { ++wrong; return; }
            memcpy(page_buffer, nand + page * 528u, 528);
            logical_page = value == 2u;                 /* A logical page: its 512 bytes, no spare. */
            busy_reads = 3;
            sfc_status = (mode == 10u && page == 5u) ? 0x40u : 0x200u;            /* mode 10: page 5 marked bad. */
            sfc_address = 0;
        } else if (value == 0u) {
            if (pointer + 4u > (logical_page ? 512u : 528u)) { ++wrong; return; }
            data = page_buffer[pointer] | ((u32)page_buffer[pointer + 1u] << 8) | ((u32)page_buffer[pointer + 2u] << 16)
                 | ((u32)page_buffer[pointer + 3u] << 24);
            pointer += 4u;
        } else {
            ++wrong;
        }
        return;
    }
    if (address == SFC) {
        if (config_writes < 4u) config_values[config_writes] = value;
        ++config_writes;
        if (value == config()) status_at_restore = sfc_status;
        if (mode != 16u) config_value = value;
        return;
    }
    ++wrong;
}
u32 xo_mmio_read8(u32 a) { (void)a; ++wrong; return 0; }
void xo_mmio_write8(u32 a, u32 v) { (void)a; (void)v; ++wrong; }
u32 xo_mmio_read32be_unused(void) { return 0; }
void xo_mmio_write32be(u32 a, u32 v) { (void)a; (void)v; ++wrong; }
u32 xo_app_find(struct xo_fat *fs, u32 directory, const char *name, struct xo_fat_entry *out) {
    struct xo_fat_entry page[8];
    for (u32 skip = 0;;) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, directory, skip, page, 8, &count, &more)) return 1;
        for (u32 i = 0; i < count; ++i)
            if (!strcmp(page[i].name, name)) { *out = page[i]; return 0; }
        if (!more) return 1;
        skip += count;
    }
}
/* V1.86.0: the saves' folder XENONOS\\Sauvegardes: not on these keys (the root, as before). */
u32 xo_place_new(struct xo_fat *fs, u32 which, u32 *cluster) { (void)fs; (void)which; (void)cluster; return 0; }
static u32 progress(u32 done, u32 total) {
    if (total != 0x8000u || done % 32u) ++wrong;
    return mode == 5u && done >= 320u;                          /* mode 5: B after ten blocks. */
}
static u8 *load(const char *path, u32 *bytes) {
    FILE *f = fopen(path, "rb");
    fseek(f, 0, SEEK_END);
    *bytes = (u32)ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *p = malloc(*bytes);
    if (fread(p, 1, *bytes, f) != *bytes) exit(3);
    fclose(f);
    return p;
}
int main(int argc, char **argv) {
    u32 bytes = 0, dirty = 0;
    mode = (u32)atoi(argv[1]);
    disk = load(argv[2], &bytes);
    disk_sectors = bytes / 512u;
    nand = load(argv[3], &bytes);
    static struct xo_fat fs;
    if (xo_fat_mount(&fs, read_sector)) return 4;
    struct xo_backup_report report;
    memset(&report, 0xee, sizeof(report));
    memset(work, 0x5a, sizeof(work));
    config_value = config();
    xo_backup_quiet(&report);
    xo_backup_keys(&fs, write_sector, work, &report);
    for (u32 i = 0; i < sizeof(work); ++i) dirty |= work[i];
    memset(work, 0x5a, sizeof(work));
    xo_backup_nand(&fs, write_run, work, progress, &report);
    xo_backup_restore(&report);
    for (u32 i = 0; i < sizeof(work); ++i) dirty |= work[i];
    FILE *f = fopen(argv[4], "wb");
    fwrite(disk, 1, disk_sectors * 512u, f);
    fclose(f);
    u32 others = 0;
    for (u32 c = 0; c < 256u; ++c) if (c != 0u && c != 2u && c != 3u) others += commands[c];
    printf("%u %u %u %u %u %u %u %u %u %u %u %u %x %x %u %x %x %u\n", report.keys, report.vault, report.nand,
           report.pages, report.page_errors, wrong, config_writes, others, commands[3], dirty != 0, fuse_reads,
           commands[2], config_values[0], config_values[1], report.restored, status_at_restore, config_value, runs);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name="backup", change=None):
    source = BACKUP
    if change:
        assert source.count(change[0]) == 1, change[0]
        source = source.replace(*change)
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / (name + "_backup.c")).write_text(source, encoding="utf-8", newline=NL)
    harness = OUT / (name + ".c")
    fuses = ", ".join("{0x%08xu, 0x%08xu}" % f for f in FUSES)
    harness.write_text(SOURCE.replace("@FUSES@", fuses), encoding="utf-8", newline=NL)
    program = OUT / (name + ".exe")
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", str(ROOT / "include"),
                             str(harness), str(OUT / (name + "_backup.c")), str(ROOT / "kernel/fat.c"),
                             str(ROOT / "kernel/crypto.c"), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


def rc4(key, data):
    s, j, out = list(range(256)), 0, bytearray()
    for i in range(256):
        j = (j + s[i] + key[i % len(key)]) & 0xff
        s[i], s[j] = s[j], s[i]
    i = j = 0
    for byte in data:
        i = (i + 1) & 0xff
        j = (j + s[i]) & 0xff
        s[i], s[j] = s[j], s[i]
        out.append(byte ^ s[(s[i] + s[j]) & 0xff])
    return bytes(out)


def make_nand(seed=7):
    rng = random.Random(seed)
    raw = bytearray(rng.randbytes(NAND_BYTES))

    def put(offset, data):
        for k, b in enumerate(data):
            o = offset + k
            raw[(o // 512) * RAW + o % 512] = b
    put(0, b"\xff\x4f")
    put(0x60, (0x4000).to_bytes(4, "big"))
    put(0x6C, (0x4000).to_bytes(4, "big"))
    plain = bytearray(rng.randbytes(0x4000))
    plain[0x100:0x110] = DRIVE_KEY
    head = hmac.new(CPU_KEY, bytes(plain[16:]) + b"\x07\x12", hashlib.sha1).digest()[:16]
    key = hmac.new(CPU_KEY, head, hashlib.sha1).digest()[:16]
    put(0x4000, head + rc4(key, bytes(plain[16:])))
    return bytes(raw)


NAND = None


def image(keys=bytes(512), nand=None, other=b"une autre chose\n" * 40):
    tree = {"CLES.SAV": keys, "NAND.SAV": bytes(NAND_BYTES) if nand is None else nand, "AUTRE.TXT": other}
    img = FatImage(tree, sectors_per_cluster=8, clusters=9000, fragmented=True)
    return img, b"".join(img.read(lba) for lba in range(img.blocks))


def file_bytes(img, disk, name):
    """The bytes of a file of the root, read from the image along its chain (the test's own reading)."""
    import struct
    root = b"".join(disk[img.cluster_lba(img.root) * 512 + s * 512:][:512] for s in range(img.spc))
    short = name.split(".")[0].ljust(8).encode() + name.split(".")[1].ljust(3).encode()
    at = root.index(short)
    cluster = struct.unpack_from("<H", root, at + 20)[0] << 16 | struct.unpack_from("<H", root, at + 26)[0]
    size = struct.unpack_from("<I", root, at + 28)[0]
    out = bytearray()
    while cluster < 0x0ffffff8 and len(out) < size:
        lba = img.cluster_lba(cluster)
        out += disk[lba * 512:(lba + img.spc) * 512]
        cluster = img.fat[cluster]
    return bytes(out[:size]), cluster


KEYS = ("keys vault nand pages page_errors wrong config_writes others reads dirty fuse_reads logical first_write"
        " second_write restored status_at_restore final_config runs").split()
HEX_KEYS = ("first_write", "second_write", "status_at_restore", "final_config")


def play(program, mode, img_disk):
    img, disk = img_disk
    path, nand_path, out = OUT / "backup-key.img", OUT / "backup-nand.bin", OUT / "backup-after.img"
    path.write_bytes(disk)
    if not nand_path.exists() or nand_path.stat().st_size != NAND_BYTES:
        nand_path.write_bytes(make_nand())
    result = subprocess.run([str(program), str(mode), str(path), str(nand_path), str(out)], capture_output=True,
                            text=True, timeout=600)
    assert not result.returncode, (result.returncode, result.stdout, result.stderr)
    report = {k: int(w, 16) if k in HEX_KEYS else int(w) for k, w in zip(KEYS, result.stdout.split())}
    return report, out.read_bytes()


def keys_text():
    lines = ["XENONOS - SAUVEGARDE DES CLES (V1)", "A GARDER SECRET : NE JAMAIS PUBLIER NI ENVOYER.",
             "CLE CPU : " + CPU_KEY.hex().upper(), "CLE DU LECTEUR : " + DRIVE_KEY.hex().upper(), "FUSIBLES :"]
    lines += ["%02d : %08X%08X" % (i, a, b) for i, (a, b) in enumerate(FUSES)]
    return ("\r\n".join(lines) + "\r\n").encode().ljust(512, b"\0")


def changed_outside(before, after, img, names=("CLES.SAV", "NAND.SAV")):
    """Sectors that changed and belong to none of the named files."""
    import struct
    allowed = set()
    root = before[img.cluster_lba(img.root) * 512:(img.cluster_lba(img.root) + img.spc) * 512]
    for name in names:
        short = name.split(".")[0].ljust(8).encode() + name.split(".")[1].ljust(3).encode()
        at = root.index(short)
        cluster = struct.unpack_from("<H", root, at + 20)[0] << 16 | struct.unpack_from("<H", root, at + 26)[0]
        while cluster < 0x0ffffff8:
            allowed.update(range(img.cluster_lba(cluster), img.cluster_lba(cluster) + img.spc))
            cluster = img.fat[cluster]
    return [s for s in range(len(before) // 512)
            if s not in allowed and before[s * 512:(s + 1) * 512] != after[s * 512:(s + 1) * 512]]


def clean(r):
    return (r["wrong"], r["config_writes"], r["others"], r["dirty"]) == (0, 0, 0, 0)


FAULTS = [
    ("the configuration written each time the flash is looked at",
     "    *config = xo_mmio_read32le(SFC + SFC_CONFIG);\n",
     "    *config = xo_mmio_read32le(SFC + SFC_CONFIG);\n"
     "    xo_mmio_write32le(SFC + SFC_CONFIG, *config & ~0x4cu);\n"),
    ("a controller that interrupts taken", "    if (report->config & SFC_INT_EN) return", "    if (0) return"),
    ("the configuration not given back", "    xo_mmio_write32le(SFC + SFC_CONFIG, report->original);\n", ""),
    ("the configuration written when nothing asks for it",
     "    if (!(config & SFC_INT_EN)) return XO_BACKUP_OK;", "    if (0) return XO_BACKUP_OK;"),
    ("another value than libxenon's", "#define SFC_QUIET 0x3ccu", "#define SFC_QUIET 0x004u"),
    ("the reads' status left before giving it back",
     "    xo_mmio_write32le(SFC + SFC_STATUS, xo_mmio_read32le(SFC + SFC_STATUS));   /* What the reads left, first. */\n",
     ""),
    ("an eMMC taken", "&& xo_mmio_read32le(SFC + SFC_PHISON))", "&& 0)"),
    ("another size taken", "    if (!((kind == 0u && size == 1u) || (kind == 1u && size == 1u) || (kind == 2u && size == 0u)))",
     "    if (0)"),
    ("a NAND.SAV that is not ours taken", "(first[0] != 0xffu || first[1] != 0x4fu)) code = XO_BACKUP_FOREIGN;",
     "0) code = XO_BACKUP_FOREIGN;"),
    ("a CLES.SAV that is not ours taken", "            if (sector[i] != (u8)KEYS_TITLE[i]) code = XO_BACKUP_FOREIGN;",
     "            ;"),
    ("a logical read instead of the raw page", "#define SFC_PHY_PAGE_TO_BUF 0x03u", "#define SFC_PHY_PAGE_TO_BUF 0x02u"),
    ("the keyvault not checked", "    for (u32 i = 0; i < 16u; ++i) bad |= digest[i] != vault[i];\n", ""),
    ("the keys not read back", "        if (check[i] != sector[i]) code = XO_BACKUP_VERIFY_FAILED;", "        ;"),
    ("the NAND not read back", "        if (!code && again != written) code = XO_BACKUP_VERIFY_FAILED;\n", ""),
    ("the work area not wiped", "    wipe(work, XO_BACKUP_WORK_BYTES);\n    return report->nand = code;",
     "    return report->nand = code;"),
    ("the sectors taken as if the file were in one piece",
     "        if (xo_fat_next_cluster(w->fs, w->cluster, &next) || !next) return 1;", "        next = w->cluster + 1u;"),
    ("B not obeyed", "&& progress(report->pages, XO_BACKUP_NAND_PAGES)) code = XO_BACKUP_STOPPED;",
     "&& 0) code = XO_BACKUP_STOPPED;"),
    ("a run that crosses into the next cluster",
     "    while (more < most && w->left && w->index < w->fs->sectors_per_cluster && !walk_next(w, &lba)) ++more;",
     "    while (more < most && w->left && !walk_next(w, &lba)) ++more;"),
    ("the keys read without the controller's checks",
     "    u32 refused = controller(report);             /* The same checks as for the NAND, first. */",
     "    u32 refused = 0;"),
]


@unittest.skipUnless(os.name == "nt", "a Windows program")
class BackupTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        global NAND
        NAND = make_nand()
        cls.program = build()
        cls.blank = image()
        cls.foreign = image(keys=b"x" * 512, nand=b"y" * NAND_BYTES)

    def test_both_files_written_and_nothing_else(self):
        r, after = play(self.program, 0, self.blank)
        img, before = self.blank
        self.assertEqual((r["keys"], r["vault"], r["nand"], r["pages"], r["page_errors"]), (0, 1, 0, PAGES, 0), r)
        self.assertTrue(clean(r), r)
        self.assertEqual(r["reads"], PAGES)
        self.assertEqual(r["logical"], 33)                          # The header's page, the keyvault's 32.
        # V1.5.3: by runs of the key's sectors, never across a cluster (here 8 sectors): about 1 write in 6.
        self.assertLess(r["runs"], NAND_BYTES // 512 // 4, r)
        self.assertEqual(r["fuse_reads"], 12)
        self.assertEqual(file_bytes(img, after, "CLES.SAV")[0], keys_text())
        self.assertEqual(file_bytes(img, after, "NAND.SAV")[0], NAND)
        self.assertEqual(changed_outside(before, after, img), [])

    def test_a_backup_of_ours_is_written_again(self):
        img_disk = image(keys=keys_text(), nand=NAND)
        r, after = play(self.program, 0, img_disk)
        self.assertEqual((r["keys"], r["nand"]), (0, 0), r)
        self.assertEqual(file_bytes(img_disk[0], after, "NAND.SAV")[0], NAND)

    def test_files_that_are_not_ours_are_left_alone(self):
        r, after = play(self.program, 0, self.foreign)
        self.assertEqual((r["keys"], r["nand"], r["reads"], r["fuse_reads"], r["logical"]), (4, 4, 0, 0, 0), r)
        self.assertEqual(after, self.foreign[1])

    def test_a_file_of_another_size_is_left_alone(self):
        img_disk = image(keys=bytes(500), nand=bytes(16 << 20))
        r, after = play(self.program, 0, img_disk)
        self.assertEqual((r["keys"], r["nand"], r["reads"]), (2, 2, 0), r)
        self.assertEqual(after, img_disk[1])

    def test_another_cpu_key_leaves_the_drives_key_out(self):
        r, after = play(self.program, 2, self.blank)
        self.assertEqual((r["keys"], r["vault"], r["nand"]), (0, 0, 0), r)
        text = file_bytes(self.blank[0], after, "CLES.SAV")[0]
        self.assertIn(b"CLE DU LECTEUR : ILLISIBLE (KEYVAULT)", text)
        self.assertNotIn(DRIVE_KEY.hex().upper().encode(), text)

    def test_b_stops_the_copy(self):
        r, _ = play(self.program, 5, self.blank)
        self.assertEqual((r["nand"], r["pages"], r["reads"]), (11, 320, 320), r)
        self.assertTrue(clean(r), r)

    def test_nothing_sent_to_an_emmc_an_interrupting_or_another_controller(self):
        for mode, code in ((6, 7), (8, 8), (15, 8)):
            r, after = play(self.program, mode, self.blank)
            self.assertEqual((r["nand"], r["reads"], r["logical"], r["others"], r["config_writes"], r["keys"], r["vault"]),
                             (code, 0, 0, 0, 0, 0, 0), (mode, r))
            self.assertEqual(file_bytes(self.blank[0], after, "NAND.SAV")[0], bytes(NAND_BYTES))
            self.assertIn(b"CLE DU LECTEUR : NON LUE (CONTROLEUR DE LA NAND PAS PRIS)",
                          file_bytes(self.blank[0], after, "CLES.SAV")[0])

    def test_an_interrupting_controller_quieted_as_libxenon_then_given_back(self):
        # V1.5.2: the console's own configuration (000230D4, its interrupt on): libxenon's sfcx_init value
        # (interrupt, write protection, DMA length off: 00023010) for the backup, then its own back, the
        # status the reads left cleared first.
        r, after = play(self.program, 7, self.blank)
        self.assertEqual((r["keys"], r["vault"], r["nand"], r["pages"]), (0, 1, 0, PAGES), r)
        self.assertEqual((r["config_writes"], r["first_write"], r["second_write"], r["restored"],
                          r["status_at_restore"], r["final_config"]), (2, 0x23010, 0x230D4, 1, 0, 0x230D4), r)
        self.assertEqual((r["wrong"], r["others"], r["dirty"]), (0, 0, 0), r)
        self.assertEqual(file_bytes(self.blank[0], after, "NAND.SAV")[0], NAND)

    def test_a_controller_that_keeps_its_interrupt_is_left_alone(self):
        r, after = play(self.program, 16, self.blank)
        self.assertEqual((r["keys"], r["vault"], r["nand"], r["reads"], r["logical"]), (0, 0, 9, 0, 0), r)
        self.assertEqual((r["config_writes"], r["first_write"], r["second_write"], r["restored"]),
                         (2, 0x23010, 0x230D4, 1), r)
        self.assertEqual(file_bytes(self.blank[0], after, "NAND.SAV")[0], bytes(NAND_BYTES))

    def test_nothing_written_to_a_quiet_controller(self):
        r, _ = play(self.program, 0, self.blank)
        self.assertEqual((r["config_writes"], r["restored"]), (0, 0), r)

    def test_a_controller_that_never_answers(self):
        r, _ = play(self.program, 9, self.blank)
        self.assertEqual((r["keys"], r["vault"], r["nand"], r["reads"], r["logical"]), (0, 0, 10, 1, 1), r)

    def test_a_marked_page_is_counted_and_copied(self):
        r, after = play(self.program, 10, self.blank)
        self.assertEqual((r["nand"], r["page_errors"]), (0, 1), r)
        self.assertEqual(file_bytes(self.blank[0], after, "NAND.SAV")[0], NAND)

    def test_the_key_that_fails_and_what_reads_back_wrong(self):
        self.assertEqual(play(self.program, 11, self.blank)[0]["nand"], 5)
        self.assertEqual(play(self.program, 12, self.blank)[0]["nand"], 6)
        self.assertEqual(play(self.program, 14, self.blank)[0]["keys"], 6)

    # V1.21.1: the loop in three parts (tests/parties.py), each a test that another process may run.
    PARTS = 3

    def rules_taken_out(self, number):
        for name, *change in part(FAULTS, number, self.PARTS):
            self.assertFalse(self.all_good(build("backup_fault", change)), name)

    def test_each_rule_taken_out_is_noticed(self):
        self.rules_taken_out(0)

    def test_each_rule_taken_out_is_noticed_2(self):
        self.rules_taken_out(1)

    def test_each_rule_taken_out_is_noticed_3(self):
        self.rules_taken_out(2)

    def all_good(self, program):
        """What the good program does, every part of it (rules_taken_out takes the rules out one at a time)."""
        r, after = play(program, 0, self.blank)
        if not (clean(r) and (r["keys"], r["vault"], r["nand"]) == (0, 1, 0)
                and file_bytes(self.blank[0], after, "NAND.SAV")[0] == NAND
                and changed_outside(self.blank[1], after, self.blank[0]) == []):
            return False
        if play(program, 0, self.foreign)[1] != self.foreign[1]:
            return False
        for mode, code in ((6, 7), (8, 8)):
            r = play(program, mode, self.blank)[0]
            if (r["nand"], r["reads"], r["logical"], r["config_writes"]) != (code, 0, 0, 0):
                return False
        r7 = play(program, 7, self.blank)[0]
        if (r7["nand"], r7["vault"], r7["config_writes"], r7["first_write"], r7["second_write"], r7["restored"],
                r7["status_at_restore"]) != (0, 1, 2, 0x23010, 0x230D4, 1, 0):
            return False
        r16 = play(program, 16, self.blank)[0]
        if (r16["nand"], r16["reads"], r16["logical"]) != (9, 0, 0):
            return False
        r2 = play(program, 2, self.blank)[0]
        r5 = play(program, 5, self.blank)[0]
        return (r2["vault"] == 0 and r5["nand"] == 11 and play(program, 12, self.blank)[0]["nand"] == 6
                and play(program, 14, self.blank)[0]["keys"] == 6 and play(program, 9, self.blank)[0]["nand"] == 10)


class FormTests(unittest.TestCase):
    def test_only_read_commands_and_never_the_configuration(self):
        # V1.5.2: the configuration written twice, by xo_backup_quiet and xo_backup_restore only.
        self.assertEqual(BACKUP.count("xo_mmio_write32le(SFC + SFC_CONFIG, "), 2)
        quiet = function(BACKUP, "u32 xo_backup_quiet(struct xo_backup_report *report) {")
        restore = function(BACKUP, "void xo_backup_restore(struct xo_backup_report *report) {")
        self.assertIn("xo_mmio_write32le(SFC + SFC_CONFIG, config & ~SFC_QUIET);", quiet)
        self.assertIn("xo_mmio_write32le(SFC + SFC_CONFIG, report->original);", restore)
        self.assertIn("#define SFC_QUIET 0x3ccu", BACKUP)
        run = function(MAIN, "static void backup_run(void) {")
        self.assertLess(run.index("xo_backup_quiet(&backup);"), run.index("xo_backup_keys("))
        self.assertLess(run.index("xo_backup_nand("), run.index("xo_backup_restore(&backup);"))
        self.assertNotIn("0xc8000000", BACKUP.lower().replace("(0xc8000000)", ""))   # No window (V1.5.1).
        self.assertNotIn("xo_mmio_read32be(", BACKUP)
        self.assertIn("raw ? SFC_PHY_PAGE_TO_BUF : SFC_LOG_PAGE_TO_BUF", BACKUP)
        for name, value in (("SFC_PAGE_BUF_TO_REG", "0x00u"), ("SFC_LOG_PAGE_TO_BUF", "0x02u"),
                            ("SFC_PHY_PAGE_TO_BUF", "0x03u")):
            self.assertIn("#define %s %s" % (name, value), BACKUP)
        for value in ("0x01u", "0x04u", "0x05u", "0x06u", "0x07u", "0x08u", "0x55u", "0xaau"):
            self.assertNotIn("SFC_COMMAND, " + value, BACKUP)
        self.assertEqual(BACKUP.count("xo_mmio_write32le(SFC + SFC_COMMAND, "), 2)

    def test_nothing_secret_reaches_the_journal_or_the_screen(self):
        run = function(MAIN, "static void backup_run(void) {")
        page = function(MAIN, "static void backup_page(u32 copying) {")
        for body in (run, page):
            for word in ("xo_fuse_line", "fuse[", "vault +", "drive[", "cpu["):
                self.assertNotIn(word, body)
        self.assertNotIn("xo_netlog", BACKUP)
        self.assertNotIn("xo_console", BACKUP)

    def test_refused_from_the_pc_or_with_the_network_open(self):
        run = function(MAIN, "static void backup_run(void) {")
        for guard in ("loop.remote_until", "loop.remote_open", "inet.open", "programs_open()"):
            self.assertLess(run.index(guard), run.index("xo_backup_keys("))
        self.assertIn("for (u32 i = 0; i < XO_BACKUP_WORK_BYTES; ++i) ((volatile u8 *)work)[i] = 0;" + NL
                      + "    xo_heap_give(work);", run)
        self.assertEqual(MAIN.count("backup_run();"), 1)
        self.assertIn("} else if (action == XO_ACTION_BACKUP) {" + NL + "            backup_run();", MAIN)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertEqual(menu.count("return XO_ACTION_BACKUP;"), 1)
        self.assertIn("|| menu.screen == XO_MENU_ASK_BACKUP || menu.screen == XO_MENU_BACKUP      /* M130: never read "
                      "from the PC. */", menu)                     # V1.36.0: the network drive's follow.

    def test_the_loader_does_not_carry_it(self):
        build = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        start = build.index("loader_sources = [")
        loader = build[start:build.index("]", start)]
        for name in ("backup.c", "fuses.S", "crypto.c"):
            self.assertNotIn(name, loader)
        self.assertIn('if source.endswith(".c"):                               # M129-V1.6.0', build)


if __name__ == "__main__":
    unittest.main()
