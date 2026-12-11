#ifndef XENONOS_VOB_H
#define XENONOS_VOB_H
#include "xenonos.h"
#include "fat.h"

/* V1.40.0 (the user's "tu vas implémenter la lecture de DVD vidéo"): the films of a DVD-Video, as a disc keeps
 * them, or a copy of one in a folder (the key, the hard disk, the network drive): VIDEO_TS/VTS_nn_k.VOB, title
 * set nn's film cut into pieces of 1 GiB at most (k from 1 to 9; k = 0 is its menu). kernel/vob.c, pure: it
 * lists and reads a volume through xo_fat_list and xo_fat_read and touches no device. A film may be bigger than
 * 4 GiB: its offsets are given as two words, the low one first. */
#define XO_VOB_PARTS 9u
#define XO_VOB_SETS 99u

struct xo_vob {
    u32 parts;                          /* Pieces, 1 to XO_VOB_PARTS; 0: none. */
    u32 cluster[XO_VOB_PARTS], size[XO_VOB_PARTS];
    u32 low, high;                      /* Their bytes together. */
};

/* 1 when `name` is VTS_nn_k.VOB (any case): its title set (1 to 99) and its piece (0 to 9). */
u32 xo_vob_name(const char *name, u32 *set, u32 *part);
/* 1 for a folder named VIDEO_TS (any case). */
u32 xo_vob_dvd_folder(const char *name);
/* Title set `set`'s pieces in `folder`, from piece `part` on, each one following the one before; 0 when piece
 * `part` is not there, or the folder could not be read. */
u32 xo_vob_gather(struct xo_fat *fs, u32 folder, u32 set, u32 part, struct xo_vob *out);
/* The title set of `folder` whose film (its pieces 1 to 9) is the biggest: its number, 0 when there is none. */
u32 xo_vob_main(struct xo_fat *fs, u32 folder);
/* `bytes` of the film from (low, high) on, across its pieces; *done gets how many (fewer past its end).
 * An XO_FAT_* code. */
u32 xo_vob_read(struct xo_fat *fs, const struct xo_vob *v, u32 low, u32 high, u8 *out, u32 bytes, u32 *done);
/* A pack of 2048 bytes of an MPEG program stream: what its first picture or sound packet says. */
enum { XO_VOB_CLEAR, XO_VOB_SCRAMBLED, XO_VOB_NO_PACKET, XO_VOB_NOT_A_PACK };
u32 xo_vob_pack(const u8 *pack);

#endif
