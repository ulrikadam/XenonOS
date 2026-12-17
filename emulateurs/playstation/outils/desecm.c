/* PS1.XOA's tools (GPL-2.0): an .ecm file turned back into the disc image it was made from. Written here from the
 * format's description: the file is "ECM" and a zero, then pieces, each a count and a kind:
 *   0: that many bytes, as they are;
 *   1: that many sectors of mode 1: 3 bytes of address and 2048 of data each; the rest is computed;
 *   2: that many sectors of mode 2, form 1, without their first 16 bytes: 2052 bytes each (the sub-header once, the data);
 *   3: the same, form 2: 2328 bytes each;
 * and, after the last piece, a check sum of the whole image. What was left out of a sector is what a CD computes
 * from the rest: the sector's check sum (EDC) and its two correction codes (ECC, P and Q), as ECMA-130 says them.
 * The image is right when the check sum at the end is the one found: said at the end.
 * Usage: desecm file.ecm image.bin */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t forward[256], backward[256];
static uint32_t edc_table[256];

static void tables(void) {
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t j = (i << 1) ^ ((i & 0x80) ? 0x11d : 0), edc = i;
        forward[i] = (uint8_t)j;
        backward[i ^ j] = (uint8_t)i;
        for (int k = 0; k < 8; ++k) edc = (edc >> 1) ^ ((edc & 1) ? 0xd8018001u : 0);
        edc_table[i] = edc;
    }
}

static uint32_t edc_of(uint32_t edc, const uint8_t *bytes, size_t count) {
    while (count--) edc = (edc >> 8) ^ edc_table[(edc ^ *bytes++) & 0xff];
    return edc;
}

static void put_edc(uint8_t *to, uint32_t edc) {
    to[0] = (uint8_t)edc;
    to[1] = (uint8_t)(edc >> 8);
    to[2] = (uint8_t)(edc >> 16);
    to[3] = (uint8_t)(edc >> 24);
}

static void code(const uint8_t *from, uint32_t major_count, uint32_t minor_count, uint32_t major_step, uint32_t minor_step, uint8_t *to) {
    uint32_t size = major_count * minor_count;
    for (uint32_t major = 0; major < major_count; ++major) {
        uint32_t index = (major >> 1) * major_step + (major & 1);
        uint8_t a = 0, b = 0;
        for (uint32_t minor = 0; minor < minor_count; ++minor) {
            uint8_t byte = from[index];
            index += minor_step;
            if (index >= size) index -= size;
            a ^= byte;
            b ^= byte;
            a = forward[a];
        }
        a = backward[forward[a] ^ b];
        to[major] = a;
        to[major + major_count] = a ^ b;
    }
}

/* The two correction codes of a sector; for mode 2 the address counts as zeros. */
static void codes(uint8_t *sector, int without_address) {
    uint8_t address[4];
    if (without_address) {
        memcpy(address, sector + 12, 4);
        memset(sector + 12, 0, 4);
    }
    code(sector + 12, 86, 24, 2, 86, sector + 0x81c);
    code(sector + 12, 52, 43, 86, 88, sector + 0x8c8);
    if (without_address) memcpy(sector + 12, address, 4);
}

int main(int argc, char **argv) {
    static uint8_t sector[2352], buffer[1 << 16];
    FILE *in, *out;
    uint32_t check = 0, found;
    unsigned long long written = 0, pieces = 0;
    if (argc != 3) {
        fprintf(stderr, "usage: desecm file.ecm image.bin\n");
        return 2;
    }
    in = fopen(argv[1], "rb");
    out = fopen(argv[2], "wb");
    if (!in || !out) {
        fprintf(stderr, "cannot open\n");
        return 2;
    }
    setvbuf(in, 0, _IOFBF, 1 << 20);
    setvbuf(out, 0, _IOFBF, 1 << 20);
    tables();
    if (fread(sector, 1, 4, in) != 4 || memcmp(sector, "ECM\0", 4)) {
        fprintf(stderr, "not an ECM file\n");
        return 1;
    }
    for (;;) {
        int c = fgetc(in), bits = 5;
        uint32_t kind, count;
        if (c == EOF) goto cut;
        kind = (uint32_t)c & 3u;
        count = ((uint32_t)c >> 2) & 0x1fu;
        while (c & 0x80) {
            c = fgetc(in);
            if (c == EOF) goto cut;
            count |= ((uint32_t)c & 0x7fu) << bits;
            bits += 7;
        }
        if (count == 0xffffffffu) break;
        count++;
        pieces++;
        if (kind == 0) {
            while (count) {
                size_t part = count > sizeof(buffer) ? sizeof(buffer) : count;
                if (fread(buffer, 1, part, in) != part) goto cut;
                check = edc_of(check, buffer, part);
                fwrite(buffer, 1, part, out);
                written += part;
                count -= (uint32_t)part;
            }
            continue;
        }
        while (count--) {
            memset(sector, 0, sizeof(sector));
            memset(sector + 1, 0xff, 10);
            if (kind == 1) {
                sector[15] = 1;
                if (fread(sector + 12, 1, 3, in) != 3 || fread(sector + 16, 1, 2048, in) != 2048) goto cut;
                put_edc(sector + 0x810, edc_of(0, sector, 0x810));
                codes(sector, 0);
                check = edc_of(check, sector, 2352);
                fwrite(sector, 1, 2352, out);
                written += 2352;
                continue;
            }
            sector[15] = 2;
            if (kind == 2) {
                if (fread(sector + 0x14, 1, 0x804, in) != 0x804) goto cut;
                memcpy(sector + 0x10, sector + 0x14, 4);
                put_edc(sector + 0x818, edc_of(0, sector + 0x10, 0x808));
                codes(sector, 1);
            } else {
                if (fread(sector + 0x14, 1, 0x918, in) != 0x918) goto cut;
                memcpy(sector + 0x10, sector + 0x14, 4);
                put_edc(sector + 0x92c, edc_of(0, sector + 0x10, 0x91c));
            }
            check = edc_of(check, sector + 16, 2336);
            fwrite(sector + 16, 1, 2336, out);
            written += 2336;
        }
    }
    if (fread(sector, 1, 4, in) != 4) goto cut;
    found = sector[0] | ((uint32_t)sector[1] << 8) | ((uint32_t)sector[2] << 16) | ((uint32_t)sector[3] << 24);     /* Low byte first. */
    if (fclose(out)) {
        fprintf(stderr, "cannot write\n");
        return 2;
    }
    printf("%llu octets, %llu morceaux, somme %08x, attendue %08x : %s\n", written, pieces, check, found, check == found ? "BONNE" : "FAUSSE");
    return check == found ? 0 : 1;
cut:
    fprintf(stderr, "the file ends too soon\n");
    return 1;
}
