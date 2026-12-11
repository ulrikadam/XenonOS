#ifndef XENONOS_SMB_H
#define XENONOS_SMB_H
#include "xenonos.h"

/* V1.36.0: a client of the shared folders of a NAS or a PC (SMB 2.0.2 and
 * 2.1, [MS-SMB2]), signed in with NTLMv2 ([MS-NLMP]) inside SPNEGO
 * (RFC 4178), on its TCP port 445 (RFC 1002's four-byte length before each
 * message). The user's request of 9 December 2026: "un module pour lire les
 * lecteurs réseau, NAS, etc." with "SMB" and "garder sur la clé".
 *
 * READ ONLY: files and folders are opened with the rights to read them and
 * nothing else (no WRITE, no DELETE ever asked), so the NAS refuses any
 * change even if this code went wrong. Every message is signed once signed
 * in (HMAC-SHA256), and the answers' signatures are checked.
 *
 * Pure: the connection is the caller's (struct xo_smb_io); one request at a
 * time, waiting for its answer. Written from the public specifications.
 *
 * V1.38.0 (the user's "si je ne mets pas de nom de partage ça ne fonctionne
 * pas", "fait toutes les améliorations"): the server's shares, asked of its
 * "srvsvc" pipe on IPC$ ([MS-SRVS] NetrShareEnum, level 1, over [MS-RPCE]):
 * that pipe is the only thing ever opened with the right to write, because
 * a question is written into it; files and folders stay read only. Another
 * share on the same session (TREE_DISCONNECT). One READ may be asked ahead
 * (xo_smb_read_ask) and its answer taken later (xo_smb_read_take): it comes
 * meanwhile into the connection's own buffer; any other request lets it go.
 */
#define XO_SMB_PORT 445u
#define XO_SMB_READ_MOST 65536u                 /* At most this much asked at once (no "large MTU"). */
#define XO_SMB_BUFFER (XO_SMB_READ_MOST + 1024u)        /* One message in or out, lent by the caller. */
#define XO_SMB_WAIT_MS 8000u                    /* Nothing came for that long: no answer. */
#define XO_SMB_NAME_MOST 255u                   /* Characters of a name, as in Windows. */
#define XO_SMB_PATH_MOST 1024u                  /* Characters of a path from the share's top. */

enum {
    XO_SMB_OK, XO_SMB_END,                      /* END: no more entries in the folder, or past the file's end. */
    XO_SMB_NO_ANSWER, XO_SMB_CLOSED, XO_SMB_BAD_ANSWER, XO_SMB_TOO_BIG, XO_SMB_SIGNATURE,
    XO_SMB_NO_DIALECT,                          /* The NAS speaks neither 2.0.2 nor 2.1 (SMB 3 only?). */
    XO_SMB_DENIED,                              /* Wrong user or password, or no guest. */
    XO_SMB_NO_SHARE, XO_SMB_NOT_FOUND, XO_SMB_NO_ACCESS, XO_SMB_REFUSED, XO_SMB_BAD_REQUEST,
    XO_SMB_DROPPED                              /* V1.38.0: the READ asked ahead was let go (another request). */
};

/* The caller's connection: `send` takes what it can (0 to bytes), `receive` gives what came (0 when nothing
 * yet), `pump` lets time pass (the network's turn) and returns 0 once the connection is gone, `now_ms` is a
 * clock in milliseconds. */
struct xo_smb_io {
    void *self;
    u32 (*send)(void *self, const u8 *data, u32 bytes);
    u32 (*receive)(void *self, u8 *out, u32 capacity);
    u32 (*pump)(void *self);
    u32 (*now_ms)(void *self);
};

struct xo_smb {
    struct xo_smb_io io;
    u8 *buffer;                                 /* XO_SMB_BUFFER bytes. */
    u32 dialect, multi_credit, signing, checking, guest;
    u32 message_id, status;                     /* status: the last answer's NT status. */
    u32 max_read, max_transact;
    u8 session[8], tree[4];
    u8 key[16];                                 /* The signing key. */
    u32 pending, pending_id, pending_bytes;     /* V1.38.0: the READ asked ahead, while its answer is awaited. */
    u32 wait_ms;                                /* V1.40.1: how long nothing may come; 0: XO_SMB_WAIT_MS. */
};

/* Called for each entry of a folder ("." and ".." left out): its name in UTF-16, little end first, `bytes`
 * long; its attributes (0x10: a folder); its size. */
typedef void (*xo_smb_entry)(void *self, const u8 *name, u32 bytes, u32 attributes, u32 size_low,
                             u32 size_high);

/* Everything forgotten, for a new connection. */
void xo_smb_start(struct xo_smb *s, const struct xo_smb_io *io, u8 *buffer);
/* The first exchange: the dialect (2.0.2 or 2.1) and the NAS's limits. `guid`: 16 random bytes. */
u32 xo_smb_negotiate(struct xo_smb *s, const u8 guid[16]);
/* Signs in. `user` empty: as a guest (anonymous; nothing signed). `secret`: xo_smb_secret's 16 bytes.
 * `random`: 24 unpredictable bytes. `filetime`: the time, Windows' way (100 ns since 1601), little end
 * first; the NAS's own is used when it gives it. */
u32 xo_smb_login(struct xo_smb *s, const char *user, const char *domain, const u8 secret[16],
                 const u8 random[24], const u8 filetime[8]);
/* Opens \\server\share (`server`: the address as typed). */
u32 xo_smb_tree(struct xo_smb *s, const char *server, const char *share);
/* V1.38.0: the same, the share's name in UTF-16 (`chars` characters); `pipe` 1: IPC$, the pipes' share. */
u32 xo_smb_tree16(struct xo_smb *s, const char *server, const u8 *share, u32 chars, u32 pipe);
/* V1.38.0: leaves the share opened last (its handles with it). */
u32 xo_smb_tree_close(struct xo_smb *s);
/* V1.38.0: the server's shares of files, its tree being IPC$ (xo_smb_tree16, pipe 1): each one's name in
 * UTF-16, `bytes` long. Printers, pipes and the hidden ones (C$, ADMIN$, a name ending with '$') left out.
 * `room`: `capacity` bytes lent for the answer (16 KiB at least). */
typedef void (*xo_smb_share)(void *self, const u8 *name, u32 bytes);
u32 xo_smb_shares(struct xo_smb *s, const char *server, u8 *room, u32 capacity, xo_smb_share each, void *self);
/* Opens a folder (`directory` 1) or a file to read, by its path from the share's top in UTF-16 (characters
 * little end first, '\' between names, none first; `chars` 0: the top). Its 16-byte handle and size. */
u32 xo_smb_open(struct xo_smb *s, const u8 *path, u32 chars, u32 directory, u8 handle[16], u32 *size_low,
                u32 *size_high);
/* The folder's entries, a message's worth: `restart` 1 for the first call. XO_SMB_END once all were given. */
u32 xo_smb_list(struct xo_smb *s, const u8 handle[16], u32 restart, xo_smb_entry each, void *self);
/* Reads at most XO_SMB_READ_MOST bytes (and the NAS's limit) from `offset`; XO_SMB_END past the end. */
u32 xo_smb_read(struct xo_smb *s, const u8 handle[16], u32 offset, u8 *out, u32 bytes, u32 *done);
/* V1.38.0: the same READ, sent now; its answer taken by xo_smb_read_take (XO_SMB_DROPPED when another request
 * came between: its answer was let go). One at a time. */
u32 xo_smb_read_ask(struct xo_smb *s, const u8 handle[16], u32 offset, u32 bytes);
u32 xo_smb_read_take(struct xo_smb *s, u8 *out, u32 *done);
u32 xo_smb_close(struct xo_smb *s, const u8 handle[16]);

/* What is kept instead of the password: NTOWFv2 = HMAC-MD5(MD4(password), USER + domain), all in UTF-16.
 * It cannot give the password back, but it signs in to that NAS as that user: never shown, logged or sent.
 * The texts are UTF-8. */
void xo_smb_secret(const char *password, const char *user, const char *domain, u8 out[16]);
/* A UTF-8 text in UTF-16, little end first: the characters written (at most `most`). */
u32 xo_smb_utf16(const char *text, u8 *out, u32 most);

#endif
