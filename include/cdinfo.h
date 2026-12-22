#ifndef XENONOS_CDINFO_H
#define XENONOS_CDINFO_H
#include "xenonos.h"
#include "dvd.h"

/* V1.80.0 (the user's "comme on a le https on peut ajouter la détection du CD audio ?"): an audio CD's album,
 * artist and titles, asked of MusicBrainz (musicbrainz.org: no account, no key; its web service answers in plain
 * HTTP too, so the kernel asks it itself, as it asks the weather). What is sent: the disc's identifier and its
 * table of tracks (where each track begins, the same for everyone who has that CD), once a disc, only when an
 * audio CD is in the drive, the Internet is open and Réglages › Son says yes. Nothing else of the user.
 *
 * This file is the words only (kernel/cdinfo.c): the disc's identifier (MusicBrainz's own sum), the request, what
 * is read of the answer, and a WAV file's head that carries the titles (a LIST INFO chunk, which Pulsar reads).
 * Pure: no network, no clock. kernel/main.c sends and receives. */
#define XO_CDINFO_HOST "musicbrainz.org"
#define XO_CDINFO_ID_BYTES 32u              /* 28 signs and a zero. */
#define XO_CDINFO_TOC_BYTES 1024u           /* "1+12+267257+150+...": 100 numbers at most. */
#define XO_CDINFO_TEXT 48u                  /* A title, an album, an artist: Latin-1, cut, a sign it has not is '?'. */
#define XO_CDINFO_HEAD_MOST 256u            /* A WAV head with its titles. */

struct xo_cdinfo {
    char album[XO_CDINFO_TEXT], artist[XO_CDINFO_TEXT];
    u32 tracks;                             /* Titles read (the medium's tracks, in order). */
    char title[XO_DVD_TRACKS][XO_CDINFO_TEXT];
};

/* What an answer said. */
enum { XO_CDINFO_FOUND, XO_CDINFO_UNKNOWN, XO_CDINFO_BUSY, XO_CDINFO_WRONG };

/* The disc's identifier and its table, as MusicBrainz counts them (sectors + 150; an Enhanced CD's data track left
 * out, its sound ending 11 400 sectors before it). Its sound tracks' count; 0 when it has none (nothing written). */
u32 xo_cdinfo_disc(const struct xo_dvd_toc *toc, char id[XO_CDINFO_ID_BYTES], char toc_text[XO_CDINFO_TOC_BYTES]);
/* The request: its length, 0 when it does not fit. `agent`: what the request says it comes from ("XenonOS/1.80.0"). */
u32 xo_cdinfo_request(u8 *out, u32 room, const char *id, const char *toc_text, const char *agent);
/* What the answer says (XO_CDINFO_*): the release whose medium has this disc, else the first with as many tracks,
 * else the first. `out` written only when FOUND. */
u32 xo_cdinfo_read(const u8 *answer, u32 bytes, const char *id, u32 tracks, struct xo_cdinfo *out);
/* V1.82.4: the answer's HTTP status (200, 503...), 0 when it is not an HTTP answer (none, or cut off). */
u32 xo_cdinfo_status(const u8 *answer, u32 bytes);
/* A WAV file's head (44.1 kHz, 16 bits, stereo) for `sound` bytes of sound, with the titles given ("" or 0: left
 * out; none: the 44 bytes of a plain WAV). Its length, 0 when it does not fit. */
u32 xo_cdinfo_wav_head(u8 *out, u32 room, u32 sound, const char *title, const char *artist, const char *album);

#endif
