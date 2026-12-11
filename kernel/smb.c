/* V1.36.0: the SMB 2 client of the network drives (include/smb.h), written from [MS-SMB2], [MS-NLMP],
 * RFC 4178 (SPNEGO) and RFC 1002 (the length before each message). */
#include "smb.h"
#include "digest.h"

#define FRAME 4u                                /* RFC 1002: a zero, then the message's length (24 bits). */
#define HEADER 64u
#define INFO_MOST 1024u                         /* The NAS's description of itself (NTLM's target info). */
#define TEXT_MOST 64u                           /* Characters of a user or domain name sent. */

enum { NEGOTIATE = 0, SESSION_SETUP = 1, TREE_CONNECT = 3, TREE_DISCONNECT = 4, CREATE = 5, CLOSE = 6, READ = 8,
       IOCTL = 11, QUERY_DIRECTORY = 14 };
#define FLAG_RESPONSE 0x1u
#define FLAG_ASYNC 0x2u
#define FLAG_SIGNED 0x8u

#define STATUS_PENDING 0x00000103u
#define STATUS_NO_MORE_FILES 0x80000006u
#define STATUS_MORE_PROCESSING 0xc0000016u
#define STATUS_END_OF_FILE 0xc0000011u
#define STATUS_NO_SUCH_FILE 0xc000000fu
#define STATUS_BUFFER_OVERFLOW 0x80000005u     /* A pipe's message longer than asked: the rest follows. */

/* NTLM: Unicode, the target's name and description, signing (SMB's own), NTLM, extended session security,
 * 128 and 56 bits, a random session key sent under RC4. */
#define NTLM_FLAGS 0xe0888215u
#define NTLM_ANONYMOUS 0x00000800u
#define NTLM_KEY_EXCH 0x40000000u

static const u8 ntlmssp[8] = {'N', 'T', 'L', 'M', 'S', 'S', 'P', 0};

static void put16(u8 *p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}
static void put32(u8 *p, u32 v) {
    put16(p, v);
    put16(p + 2, v >> 16);
}
static u32 get16(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8); }
static u32 get32(const u8 *p) { return get16(p) | (get16(p + 2) << 16); }
static void zero(u8 *p, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) p[i] = 0;
}
static void copy(u8 *to, const u8 *from, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) to[i] = from[i];
}
static void wipe(void *at, u32 bytes) {
    volatile u8 *p = (volatile u8 *)at;         /* Keys and their makings: erased, not left on the stack. */
    for (u32 i = 0; i < bytes; ++i) p[i] = 0;
}
static u32 differs(const u8 *a, const u8 *b, u32 bytes) {
    u32 wrong = 0;
    for (u32 i = 0; i < bytes; ++i) wrong |= (u32)(a[i] ^ b[i]);
    return wrong;
}

void xo_smb_start(struct xo_smb *s, const struct xo_smb_io *io, u8 *buffer) {
    wipe(s, sizeof(*s));
    s->io.self = io->self;
    s->io.send = io->send;
    s->io.receive = io->receive;
    s->io.pump = io->pump;
    s->io.now_ms = io->now_ms;
    s->buffer = buffer;
}

/* NT statuses, as this module tells them. */
static u32 failure(u32 status) {
    switch (status) {
    case 0xc000006du: case 0xc000006au: case 0xc0000064u: case 0xc000006eu: case 0xc0000071u: case 0xc0000072u:
    case 0xc0000234u: case 0xc000015bu:
        return XO_SMB_DENIED;                   /* Logon failure, wrong password, no such user, the account's. */
    case 0xc0000022u: return XO_SMB_NO_ACCESS;
    case 0xc00000ccu: return XO_SMB_NO_SHARE;   /* Bad network name. */
    case 0xc0000034u: case 0xc000003au: case 0xc0000033u: case STATUS_NO_SUCH_FILE: case 0xc0000103u:
    case 0xc00000bau:
        return XO_SMB_NOT_FOUND;
    case 0xc0000203u: case 0xc00000c9u: case 0xc000035cu: case 0xc0000128u: case 0xc0000008u:
        return XO_SMB_CLOSED;                   /* The session, the share or the handle is gone: start again. */
    case 0xc000000du: case 0xc00000bbu: case 0xc0000010u:
        return XO_SMB_BAD_REQUEST;
    default: return XO_SMB_REFUSED;
    }
}

/* ---- One request, its answer ---- */

static u8 *request(struct xo_smb *s, u32 command) {
    u8 *h = s->buffer + FRAME;
    zero(h, HEADER);
    h[0] = 0xfe;
    h[1] = 'S';
    h[2] = 'M';
    h[3] = 'B';
    put16(h + 4, HEADER);
    put16(h + 6, s->multi_credit ? 1u : 0u);    /* Credit charge: 64 KiB at most, one credit. */
    put16(h + 12, command);
    put16(h + 14, 64u);                         /* Credits asked for. */
    put32(h + 24, s->message_id);
    copy(h + 36, s->tree, 4);
    copy(h + 40, s->session, 8);
    return h + HEADER;
}

/* The first 16 bytes of HMAC-SHA256 over the whole message, its signature counted as zeros. */
static void sign(struct xo_smb *s, u8 *h, u32 size, u8 out[16]) {
    u8 mac[32];
    zero(h + 48, 16);
    xo_hmac(XO_SHA256, s->key, 16, h, size, 0, 0, 0, 0, mac);
    copy(out, mac, 16);
    wipe(mac, sizeof(mac));
}

/* V1.40.1: the caller's wait (a film's read), else the usual one. */
static u32 longest(const struct xo_smb *s) { return s->wait_ms ? s->wait_ms : XO_SMB_WAIT_MS; }

static u32 send_all(struct xo_smb *s, const u8 *data, u32 bytes) {
    u32 sent = 0, since = s->io.now_ms(s->io.self);
    for (;;) {
        u32 n = s->io.send(s->io.self, data + sent, bytes - sent);
        sent += n;
        if (sent >= bytes) return XO_SMB_OK;
        if (n) since = s->io.now_ms(s->io.self);
        if (!s->io.pump(s->io.self)) return XO_SMB_CLOSED;
        if (s->io.now_ms(s->io.self) - since > longest(s)) return XO_SMB_NO_ANSWER;
    }
}

static u32 receive_all(struct xo_smb *s, u8 *out, u32 bytes) {
    u32 got = 0, since = s->io.now_ms(s->io.self);
    for (;;) {
        u32 n = s->io.receive(s->io.self, out + got, bytes - got);
        got += n;
        if (got >= bytes) return XO_SMB_OK;
        if (n) since = s->io.now_ms(s->io.self);
        if (!s->io.pump(s->io.self)) {          /* Gone: what came before is still there to read. */
            got += s->io.receive(s->io.self, out + got, bytes - got);
            return got >= bytes ? XO_SMB_OK : XO_SMB_CLOSED;
        }
        if (s->io.now_ms(s->io.self) - since > longest(s)) return XO_SMB_NO_ANSWER;
    }
}

/* Sends the request whose body is `bytes` long (request() wrote its header): its message number in *id. */
static u32 ask(struct xo_smb *s, u32 bytes, u32 *id) {
    u8 *frame = s->buffer, *h = frame + FRAME;
    u32 size = HEADER + bytes;
    *id = s->message_id;
    if (size > XO_SMB_BUFFER - FRAME) return XO_SMB_TOO_BIG;
    frame[0] = 0;
    frame[1] = (u8)(size >> 16);
    frame[2] = (u8)(size >> 8);
    frame[3] = (u8)size;
    if (s->signing) {
        put32(h + 16, get32(h + 16) | FLAG_SIGNED);
        sign(s, h, size, h + 48);
    }
    s->message_id += 1u;
    return send_all(s, frame, FRAME + size);
}

/* Waits for the answer to message `id`: its body and its length; its status in s->status. Another one's is
 * let go (V1.38.0: the READ asked ahead with it). */
static u32 answer(struct xo_smb *s, u32 id, const u8 **body, u32 *length) {
    u8 *frame = s->buffer, *h = frame + FRAME;
    u32 size, error;
    for (;;) {
        error = receive_all(s, frame, FRAME);
        if (error) return error;
        size = ((u32)frame[1] << 16) | ((u32)frame[2] << 8) | frame[3];
        if (frame[0] || size < HEADER + 2u) return XO_SMB_BAD_ANSWER;
        if (size > XO_SMB_BUFFER - FRAME) return XO_SMB_TOO_BIG;   /* Out of step now: the caller hangs up. */
        error = receive_all(s, h, size);
        if (error) return error;
        if (h[0] != 0xfe || h[1] != 'S' || h[2] != 'M' || h[3] != 'B' || get16(h + 4) != HEADER)
            return XO_SMB_BAD_ANSWER;
        u32 flags = get32(h + 16), status = get32(h + 8);
        if (!(flags & FLAG_RESPONSE)) return XO_SMB_BAD_ANSWER;
        if (get32(h + 24) != id || get32(h + 28)) {                 /* Not this one's (a break, a late one). */
            if (s->pending && get32(h + 24) == s->pending_id && !get32(h + 28)) s->pending = 0;
            continue;
        }
        if ((flags & FLAG_ASYNC) && status == STATUS_PENDING) continue;     /* A promise: the answer follows. */
        if (s->signing || s->checking) {
            /* Signed: checked. Not signed, once signed in: refused when it says yes; an error stays one. */
            if (flags & FLAG_SIGNED) {
                u8 theirs[16], mine[16];
                copy(theirs, h + 48, 16);
                sign(s, h, size, mine);
                if (differs(theirs, mine, 16)) return XO_SMB_SIGNATURE;
            } else if (s->signing && (!(status & 0xc0000000u) || status == STATUS_MORE_PROCESSING)) {
                return XO_SMB_SIGNATURE;
            }
        }
        s->status = status;
        *body = h + HEADER;
        *length = size - HEADER;
        return XO_SMB_OK;
    }
}

static u32 exchange(struct xo_smb *s, u32 bytes, const u8 **body, u32 *length) {
    u32 id, error = ask(s, bytes, &id);
    return error ? error : answer(s, id, body, length);
}

/* ---- Negotiate ---- */

u32 xo_smb_negotiate(struct xo_smb *s, const u8 guid[16]) {
    const u8 *r;
    u32 n;
    u8 *b = request(s, NEGOTIATE);
    zero(b, 40);
    put16(b, 36);
    put16(b + 2, 2);                            /* Two dialects, */
    put16(b + 4, 1);                            /* signing possible. */
    copy(b + 12, guid, 16);
    put16(b + 36, 0x0202);
    put16(b + 38, 0x0210);
    u32 error = exchange(s, 40, &r, &n);
    if (error) return error;
    if (s->status) return s->status == 0xc00000bbu ? XO_SMB_NO_DIALECT : failure(s->status);
    if (n < 64u || get16(r) != 65u) return XO_SMB_BAD_ANSWER;
    u32 dialect = get16(r + 4);
    if (dialect != 0x0202u && dialect != 0x0210u) return XO_SMB_NO_DIALECT;
    s->dialect = dialect;
    s->multi_credit = dialect != 0x0202u && (get32(r + 24) & 4u);  /* "Large MTU": credits charged. */
    s->max_transact = get32(r + 28);
    s->max_read = get32(r + 32);
    if (s->max_transact > XO_SMB_READ_MOST) s->max_transact = XO_SMB_READ_MOST;
    if (s->max_read > XO_SMB_READ_MOST) s->max_read = XO_SMB_READ_MOST;
    if (s->max_transact < 4096u || s->max_read < 4096u) return XO_SMB_BAD_ANSWER;
    return XO_SMB_OK;
}

/* ---- Signing in: NTLMv2 in SPNEGO ---- */

/* A DER element at *at: its tag, its content's start (in *at) and length. 0 when it does not fit. */
static u32 element(const u8 *p, u32 end, u32 *at, u32 *tag, u32 *length) {
    u32 i = *at;
    if (i + 2u > end) return 0;
    *tag = p[i++];
    u32 size = p[i++];
    if (size & 0x80u) {
        u32 count = size & 0x7fu;
        if (!count || count > 3u || i + count > end) return 0;
        size = 0;
        for (u32 k = 0; k < count; ++k) size = (size << 8) | p[i++];
    }
    if (size > end - i) return 0;
    *at = i;
    *length = size;
    return 1;
}

/* The NTLM message in the NAS's answer: itself, or inside SPNEGO's negTokenResp ([1] SEQUENCE { [2] OCTET
 * STRING }). *rejected: SPNEGO said no. */
static const u8 *ntlm_token(const u8 *blob, u32 n, u32 *size, u32 *rejected) {
    u32 at = 0, tag, length;
    if (n >= 8u && !differs(blob, ntlmssp, 8)) {
        *size = n;
        return blob;
    }
    if (!element(blob, n, &at, &tag, &length) || tag != 0xa1u) return 0;
    u32 end = at + length;
    if (!element(blob, end, &at, &tag, &length) || tag != 0x30u) return 0;
    end = at + length;
    while (at < end) {
        if (!element(blob, end, &at, &tag, &length)) return 0;
        u32 inner = at, inner_tag, inner_length, next = at + length;
        if (element(blob, next, &inner, &inner_tag, &inner_length)) {
            if (tag == 0xa0u && inner_tag == 0x0au && inner_length == 1u && blob[inner] == 2u) *rejected = 1;
            if (tag == 0xa2u && inner_tag == 0x04u) {
                *size = inner_length;
                return blob + inner;
            }
        }
        at = next;
    }
    return 0;
}

static u32 der_size(u32 n) { return n < 128u ? 2u : n < 256u ? 3u : 4u; }
static u32 der_put(u8 *p, u32 tag, u32 n) {
    p[0] = (u8)tag;
    if (n < 128u) {
        p[1] = (u8)n;
        return 2;
    }
    if (n < 256u) {
        p[1] = 0x81;
        p[2] = (u8)n;
        return 3;
    }
    p[1] = 0x82;
    p[2] = (u8)(n >> 8);
    p[3] = (u8)n;
    return 4;
}

u32 xo_smb_utf16(const char *text, u8 *out, u32 most) {
    u32 n = 0;
    for (u32 i = 0; text && text[i] && n < most;) {
        u32 c = (u8)text[i], extra = c >= 0xf0u ? 3u : c >= 0xe0u ? 2u : c >= 0xc0u ? 1u : 0u;
        u32 code = extra == 3u ? c & 7u : extra == 2u ? c & 15u : extra ? c & 31u : c;
        for (u32 k = 1; k <= extra; ++k) {
            u32 next = (u8)text[i + k];
            if ((next & 0xc0u) != 0x80u) {      /* Not UTF-8: the byte stands for itself (Latin-1). */
                extra = 0;
                code = c;
                break;
            }
            code = (code << 6) | (next & 63u);
        }
        i += 1u + extra;
        if (code > 0xffffu) {                   /* Two halves. */
            if (code > 0x10ffffu || n + 2u > most) break;
            code -= 0x10000u;
            put16(out + 2u * n++, 0xd800u | (code >> 10));
            code = 0xdc00u | (code & 0x3ffu);
        }
        put16(out + 2u * n++, code);
    }
    return n;
}

/* Capitals, as NTLM's user names are compared: ASCII and Latin-1. */
static u32 upper(u32 c) {
    if ((c >= 'a' && c <= 'z') || (c >= 0xe0u && c <= 0xfeu && c != 0xf7u)) return c - 32u;
    return c == 0xffu ? 0x178u : c;
}

void xo_smb_secret(const char *password, const char *user, const char *domain, u8 out[16]) {
    u8 text[2u * 256u], hash[16], who[2u * 2u * TEXT_MOST];
    struct xo_digest h;
    u32 n = xo_smb_utf16(password, text, 256u);
    xo_digest_start(&h, XO_MD4);
    xo_digest_add(&h, text, 2u * n);
    xo_digest_finish(&h, hash);
    n = xo_smb_utf16(user, who, TEXT_MOST);
    for (u32 i = 0; i < n; ++i) put16(who + 2u * i, upper(get16(who + 2u * i)));
    n += xo_smb_utf16(domain, who + 2u * n, TEXT_MOST);
    xo_hmac(XO_MD5, hash, 16, who, 2u * n, 0, 0, 0, 0, out);
    wipe(text, sizeof(text));
    wipe(hash, sizeof(hash));
    wipe(who, sizeof(who));
}

static void field(u8 *message, u32 at, u32 offset, u32 bytes) {
    put16(message + at, bytes);
    put16(message + at + 2u, bytes);
    put32(message + at + 4u, offset);
}

/* The session-setup request around a security token; its answer. */
static u32 session_setup(struct xo_smb *s, const u8 *token, u32 bytes, const u8 **r, u32 *n) {
    u8 *b = request(s, SESSION_SETUP);
    zero(b, 24);
    put16(b, 25);
    b[3] = 1;                                   /* Signing possible. */
    put16(b + 12, HEADER + 24u);
    put16(b + 14, bytes);
    copy(b + 24, token, bytes);
    return exchange(s, 24u + bytes, r, n);
}

u32 xo_smb_login(struct xo_smb *s, const char *user, const char *domain, const u8 secret[16],
                 const u8 random[24], const u8 filetime[8]) {
    /* SPNEGO's negTokenInit offering NTLM only, around NTLM's first message (32 bytes, lengths fixed). */
    static const u8 init[34] = {0x60, 0x40, 0x06, 0x06, 0x2b, 0x06, 0x01, 0x05, 0x05, 0x02, 0xa0, 0x36,
                                0x30, 0x34, 0xa0, 0x0e, 0x30, 0x0c, 0x06, 0x0a, 0x2b, 0x06, 0x01, 0x04,
                                0x01, 0x82, 0x37, 0x02, 0x02, 0x0a, 0xa2, 0x22, 0x04, 0x20};
    u8 first[66], info[INFO_MOST], challenge[8], ntproof[16], base[16], exported[16], mac[16];
    u8 auth[64u + 4u * TEXT_MOST + 24u + 16u + 28u + INFO_MOST + 4u + 16u], token[sizeof(auth) + 16u];
    const u8 *r;
    u32 n, error;
    copy(first, init, 34);
    copy(first + 34, ntlmssp, 8);
    put32(first + 42, 1);
    put32(first + 46, NTLM_FLAGS);
    zero(first + 50, 16);
    s->signing = s->guest = 0;
    error = session_setup(s, first, sizeof(first), &r, &n);
    if (error) return error;
    if (s->status != STATUS_MORE_PROCESSING) return s->status ? failure(s->status) : XO_SMB_BAD_ANSWER;
    copy(s->session, r - HEADER + 40u, 8);
    if (n < 8u || get16(r) != 9u) return XO_SMB_BAD_ANSWER;
    u32 offset = get16(r + 4), length = get16(r + 6), size = 0, rejected = 0;
    if (offset < HEADER + 8u || offset - HEADER > n || length > n - (offset - HEADER)) return XO_SMB_BAD_ANSWER;
    const u8 *c = ntlm_token(r - HEADER + offset, length, &size, &rejected);
    if (!c || size < 48u || differs(c, ntlmssp, 8) || get32(c + 8) != 2u)
        return rejected ? XO_SMB_DENIED : XO_SMB_BAD_ANSWER;
    u32 flags = get32(c + 20) & NTLM_FLAGS, info_bytes = get16(c + 40), info_at = get32(c + 44);
    if (info_at > size || info_bytes > size - info_at || info_bytes > INFO_MOST) return XO_SMB_BAD_ANSWER;
    copy(challenge, c + 24, 8);
    copy(info, c + info_at, info_bytes);        /* The buffer is written over from here. */
    const u8 *time = filetime;
    for (u32 at = 0; at + 4u <= info_bytes;) {  /* The NAS's own time, when it gives it (MsvAvTimestamp). */
        u32 id = get16(info + at), bytes = get16(info + at + 2u);
        if (!id || at + 4u + bytes > info_bytes) break;
        if (id == 7u && bytes == 8u) time = info + at + 4u;
        at += 4u + bytes;
    }
    u32 guest = !user || !user[0];
    zero(auth, 64);
    copy(auth, ntlmssp, 8);
    put32(auth + 8, 3);
    u32 a = 64, chars = xo_smb_utf16(guest ? "" : domain, auth + a, TEXT_MOST);
    field(auth, 28, a, 2u * chars);
    a += 2u * chars;
    chars = xo_smb_utf16(guest ? "" : user, auth + a, TEXT_MOST);
    field(auth, 36, a, 2u * chars);
    a += 2u * chars;
    field(auth, 44, a, 0);                      /* No workstation name. */
    if (guest) {                                /* Anonymous: no answer, no key. */
        flags = (flags & ~NTLM_KEY_EXCH) | NTLM_ANONYMOUS;
        auth[a] = 0;
        field(auth, 12, a, 1);
        a += 1u;
        field(auth, 20, a, 0);
        field(auth, 52, a, 0);
    } else {
        u8 *blob = auth + a + 16u;              /* NTLMv2's "temp", after the proof. */
        u32 blob_bytes = 28u + info_bytes + 4u;
        zero(blob, blob_bytes);
        blob[0] = blob[1] = 1;
        copy(blob + 8, time, 8);
        copy(blob + 16, random, 8);             /* The client's challenge. */
        copy(blob + 28, info, info_bytes);
        xo_hmac(XO_MD5, secret, 16, challenge, 8, blob, blob_bytes, 0, 0, ntproof);
        copy(auth + a, ntproof, 16);
        field(auth, 20, a, 16u + blob_bytes);
        a += 16u + blob_bytes;
        if (time != filetime) {                 /* The NAS gave its time: no LMv2 (MS-NLMP 3.1.5.1.2). */
            zero(auth + a, 24);
        } else {
            xo_hmac(XO_MD5, secret, 16, challenge, 8, random, 8, 0, 0, mac);
            copy(auth + a, mac, 16);
            copy(auth + a + 16u, random, 8);
        }
        field(auth, 12, a, 24);
        a += 24u;
        xo_hmac(XO_MD5, secret, 16, ntproof, 16, 0, 0, 0, 0, base);
        if (flags & NTLM_KEY_EXCH) {            /* A random session key, sent under RC4. */
            copy(exported, random + 8, 16);
            copy(auth + a, exported, 16);
            xo_rc4(base, auth + a, 16);
            field(auth, 52, a, 16);
            a += 16u;
        } else {
            copy(exported, base, 16);
            field(auth, 52, a, 0);
        }
    }
    put32(auth + 60, flags);
    /* SPNEGO's negTokenResp: [1] { SEQUENCE { [2] { OCTET STRING } } }. */
    u32 s3 = der_size(a) + a, s2 = der_size(s3) + s3, s1 = der_size(s2) + s2, t = 0;
    t += der_put(token + t, 0xa1, s1);
    t += der_put(token + t, 0x30, s2);
    t += der_put(token + t, 0xa2, s3);
    t += der_put(token + t, 0x04, a);
    copy(token + t, auth, a);
    t += a;
    wipe(auth, sizeof(auth));
    if (!guest) copy(s->key, exported, 16);
    wipe(exported, sizeof(exported));
    wipe(base, sizeof(base));
    wipe(ntproof, sizeof(ntproof));
    wipe(mac, sizeof(mac));
    s->checking = !guest;                       /* Not signed itself; its answer checked when signed. */
    error = session_setup(s, token, t, &r, &n);
    s->checking = 0;
    wipe(token, sizeof(token));
    if (error) return error;
    if (s->status) return failure(s->status);
    if (n < 8u || get16(r) != 9u) return XO_SMB_BAD_ANSWER;
    s->guest = guest || (get16(r + 2) & 3u);    /* Taken as a guest, or anonymous: nothing to sign with. */
    s->signing = !s->guest;
    if (!s->signing) wipe(s->key, sizeof(s->key));
    return XO_SMB_OK;
}

/* ---- The share, its folders and files ---- */

static u32 put_text(u8 *out, u32 n, const char *text) {
    return n + xo_smb_utf16(text, out + 2u * n, 128u);
}

u32 xo_smb_tree(struct xo_smb *s, const char *server, const char *share) {
    u8 name[2u * 128u];
    u32 chars = xo_smb_utf16(share, name, 128u);
    return xo_smb_tree16(s, server, name, chars, 0);
}

u32 xo_smb_tree16(struct xo_smb *s, const char *server, const u8 *share, u32 chars, u32 pipe) {
    const u8 *r;
    u32 n;
    if (!chars || chars > XO_SMB_NAME_MOST) return XO_SMB_NO_SHARE;
    u8 *b = request(s, TREE_CONNECT);
    zero(b - HEADER + 36u, 4);                  /* No tree yet. */
    u32 at = put_text(b + 8, 0, "\\\\");
    at = put_text(b + 8, at, server);
    at = put_text(b + 8, at, "\\");
    copy(b + 8 + 2u * at, share, 2u * chars);
    chars += at;
    put16(b, 9);
    put16(b + 2, 0);
    put16(b + 4, HEADER + 8u);
    put16(b + 6, 2u * chars);
    u32 error = exchange(s, 8u + 2u * chars, &r, &n);
    if (error) return error;
    if (s->status) return failure(s->status);
    if (n < 16u || get16(r) != 16u) return XO_SMB_BAD_ANSWER;
    if (r[2] != (pipe ? 2u : 1u)) return XO_SMB_NO_SHARE;     /* Not a disk: a printer or a pipe. */
    copy(s->tree, r - HEADER + 36u, 4);
    return XO_SMB_OK;
}

u32 xo_smb_tree_close(struct xo_smb *s) {
    const u8 *r;
    u32 n;
    u8 *b = request(s, TREE_DISCONNECT);
    zero(b, 4);
    put16(b, 4);
    u32 error = exchange(s, 4, &r, &n);
    zero(s->tree, 4);
    if (error) return error;
    return s->status ? failure(s->status) : XO_SMB_OK;
}

static u32 create(struct xo_smb *s, const u8 *path, u32 chars, u32 access, u32 options, u8 handle[16],
                  u32 *size_low, u32 *size_high) {
    const u8 *r;
    u32 n;
    if (chars > XO_SMB_PATH_MOST) return XO_SMB_BAD_REQUEST;
    u8 *b = request(s, CREATE);
    zero(b, 64);
    put16(b, 57);
    put32(b + 4, 2);                            /* Impersonation. */
    put32(b + 24, access);
    put32(b + 32, 7);                           /* Others may do anything meanwhile. */
    put32(b + 36, 1);                           /* Open what is there, never create. */
    put32(b + 40, options);
    put16(b + 44, HEADER + 56u);
    put16(b + 46, 2u * chars);
    copy(b + 56, path, 2u * chars);
    u32 error = exchange(s, 56u + (chars ? 2u * chars : 8u), &r, &n);
    if (error) return error;
    if (s->status) return failure(s->status);
    if (n < 88u || get16(r) != 89u) return XO_SMB_BAD_ANSWER;
    copy(handle, r + 64, 16);
    if (size_low) *size_low = get32(r + 48);
    if (size_high) *size_high = get32(r + 52);
    return XO_SMB_OK;
}

u32 xo_smb_open(struct xo_smb *s, const u8 *path, u32 chars, u32 directory, u8 handle[16], u32 *size_low,
                u32 *size_high) {
    /* Read only: to list (and read the attributes), or to read the file. Nothing that writes. A folder, or
     * a file that is not one. */
    return create(s, path, chars, directory ? 0x00100081u : 0x00120089u, directory ? 1u : 0x40u, handle, size_low,
                  size_high);
}

u32 xo_smb_list(struct xo_smb *s, const u8 handle[16], u32 restart, xo_smb_entry each, void *self) {
    const u8 *r;
    u32 n;
    u8 *b = request(s, QUERY_DIRECTORY);
    zero(b, 34);
    put16(b, 33);
    b[2] = 1;                                   /* FileDirectoryInformation. */
    b[3] = restart ? 1u : 0u;
    copy(b + 8, handle, 16);
    put16(b + 24, HEADER + 32u);
    put16(b + 26, 2);
    put32(b + 28, s->max_transact - 256u);
    b[32] = '*';
    u32 error = exchange(s, 34, &r, &n);
    if (error) return error;
    if (s->status == STATUS_NO_MORE_FILES || s->status == STATUS_NO_SUCH_FILE) return XO_SMB_END;
    if (s->status) return failure(s->status);
    if (n < 8u || get16(r) != 9u) return XO_SMB_BAD_ANSWER;
    u32 offset = get16(r + 2), length = get32(r + 4);
    if (!length) return XO_SMB_END;
    if (offset < HEADER + 8u || offset - HEADER > n || length > n - (offset - HEADER)) return XO_SMB_BAD_ANSWER;
    const u8 *e = r - HEADER + offset;
    for (u32 at = 0;;) {
        if (length - at < 64u) return XO_SMB_BAD_ANSWER;
        u32 next = get32(e + at), bytes = get32(e + at + 60u);
        if (bytes > length - at - 64u || (bytes & 1u)) return XO_SMB_BAD_ANSWER;
        const u8 *name = e + at + 64u;
        u32 dots = (bytes == 2u && name[0] == '.' && !name[1])
                   || (bytes == 4u && name[0] == '.' && !name[1] && name[2] == '.' && !name[3]);
        if (!dots && bytes) each(self, name, bytes, get32(e + at + 56u), get32(e + at + 40u), get32(e + at + 44u));
        if (!next) return XO_SMB_OK;
        if (next < 64u || next > length - at) return XO_SMB_BAD_ANSWER;
        at += next;
    }
}

static void read_request(struct xo_smb *s, const u8 handle[16], u32 offset, u32 bytes) {
    u8 *b = request(s, READ);
    zero(b, 49);
    put16(b, 49);
    b[2] = 0x50;                                /* Where the data should start in the answer. */
    put32(b + 4, bytes);
    put32(b + 8, offset);
    copy(b + 16, handle, 16);
}

/* A READ's answer: its bytes into `out` (`bytes` were asked). A pipe's message longer than that is no
 * error (`more` set). */
static u32 read_answer(struct xo_smb *s, const u8 *r, u32 n, u8 *out, u32 bytes, u32 *done, u32 *more) {
    if (more) *more = s->status == STATUS_BUFFER_OVERFLOW;
    if (s->status == STATUS_END_OF_FILE) return XO_SMB_END;
    if (s->status && !(more && *more)) return failure(s->status);
    if (n < 16u || get16(r) != 17u) return XO_SMB_BAD_ANSWER;
    u32 at = r[2], length = get32(r + 4);
    if (!length) return XO_SMB_END;
    if (at < HEADER + 16u || at - HEADER > n || length > n - (at - HEADER) || length > bytes)
        return XO_SMB_BAD_ANSWER;
    copy(out, r - HEADER + at, length);
    *done = length;
    return XO_SMB_OK;
}

u32 xo_smb_read(struct xo_smb *s, const u8 handle[16], u32 offset, u8 *out, u32 bytes, u32 *done) {
    const u8 *r;
    u32 n;
    *done = 0;
    if (bytes > s->max_read) bytes = s->max_read;
    if (!bytes) return XO_SMB_OK;
    read_request(s, handle, offset, bytes);
    u32 error = exchange(s, 49, &r, &n);
    return error ? error : read_answer(s, r, n, out, bytes, done, 0);
}

u32 xo_smb_read_ask(struct xo_smb *s, const u8 handle[16], u32 offset, u32 bytes) {
    u32 id;
    s->pending = 0;
    if (bytes > s->max_read) bytes = s->max_read;
    if (!bytes) return XO_SMB_BAD_REQUEST;
    read_request(s, handle, offset, bytes);
    u32 error = ask(s, 49, &id);
    if (error) return error;
    s->pending = 1;
    s->pending_id = id;
    s->pending_bytes = bytes;
    return XO_SMB_OK;
}

u32 xo_smb_read_take(struct xo_smb *s, u8 *out, u32 *done) {
    const u8 *r;
    u32 n;
    *done = 0;
    if (!s->pending) return XO_SMB_DROPPED;
    s->pending = 0;
    u32 error = answer(s, s->pending_id, &r, &n);
    return error ? error : read_answer(s, r, n, out, s->pending_bytes, done, 0);
}

/* ---- V1.38.0: the server's shares, from its "srvsvc" pipe ([MS-SRVS] over [MS-RPCE]) ---- */

#define FSCTL_PIPE_TRANSCEIVE 0x0011c017u
#define RPC_FRAGMENT 4280u                      /* The fragments' size offered: [MS-RPCE]'s usual one. */
#define RPC_LAST 0x02u
#define SHARES_MOST 512u                        /* Shares read at most. */

/* What a Windows client asks for a pipe: to write the question and read the answer. Only this pipe. */
#define PIPE_ACCESS 0x0012019fu

static const u8 srvsvc_name[12] = {'s', 0, 'r', 0, 'v', 0, 's', 0, 'v', 0, 'c', 0};
/* SRVSVC 4b324fc8-1670-01d3-1278-5a47bf6ee188 version 3.0, then NDR 8a885d04-1ceb-11c9-9fe8-08002b104860
 * version 2, as they travel. */
static const u8 srvsvc_syntax[20] = {0xc8, 0x4f, 0x32, 0x4b, 0x70, 0x16, 0xd3, 0x01, 0x12, 0x78, 0x5a, 0x47,
                                     0xbf, 0x6e, 0xe1, 0x88, 3, 0, 0, 0};
static const u8 ndr_syntax[20] = {0x04, 0x5d, 0x88, 0x8a, 0xeb, 0x1c, 0xc9, 0x11, 0x9f, 0xe8, 0x08, 0x00,
                                  0x2b, 0x10, 0x48, 0x60, 2, 0, 0, 0};

static void rpc_header(u8 *p, u32 type, u32 length, u32 call) {
    zero(p, 16);
    p[0] = 5;                                   /* Version 5.0. */
    p[2] = (u8)type;
    p[3] = 0x03;                                /* First and last fragment. */
    p[4] = 0x10;                                /* Little end first, ASCII, IEEE. */
    put16(p + 8, length);
    put32(p + 12, call);
}

/* One question written into the pipe and its answer (whole fragments, as many as it takes) into `out`. */
static u32 transceive(struct xo_smb *s, const u8 handle[16], const u8 *in, u32 in_bytes, u8 *out, u32 capacity,
                      u32 *got) {
    const u8 *r;
    u32 n, more = 0, have = 0;
    *got = 0;
    u8 *b = request(s, IOCTL);
    zero(b, 56);
    put16(b, 57);
    put32(b + 4, FSCTL_PIPE_TRANSCEIVE);
    copy(b + 8, handle, 16);
    put32(b + 24, HEADER + 56u);
    put32(b + 28, in_bytes);
    put32(b + 44, RPC_FRAGMENT);                /* The answer: one fragment at most, the rest read after. */
    put32(b + 48, 1);                           /* A file system's control. */
    copy(b + 56, in, in_bytes);
    u32 error = exchange(s, 56u + in_bytes, &r, &n);
    if (error) return error;
    if (s->status && s->status != STATUS_BUFFER_OVERFLOW) return failure(s->status);
    more = s->status == STATUS_BUFFER_OVERFLOW;
    if (n < 48u || get16(r) != 49u) return XO_SMB_BAD_ANSWER;
    u32 at = get32(r + 32), length = get32(r + 36);
    if (length && (at < HEADER + 48u || at - HEADER > n || length > n - (at - HEADER))) return XO_SMB_BAD_ANSWER;
    if (length > capacity) return XO_SMB_TOO_BIG;
    copy(out, r - HEADER + at, length);
    have = length;
    /* The rest of a fragment (more), then the next fragments, until the last one is whole. */
    for (u32 turns = 0;; ++turns) {
        u32 whole = 0;
        for (u32 p = 0; p + 16u <= have;) {
            u32 size = get16(out + p + 8);
            if (size < 16u) return XO_SMB_BAD_ANSWER;
            if (p + size > have) break;
            if (out[p + 3] & RPC_LAST) {
                whole = 1;
                break;
            }
            p += size;
        }
        if (whole && !more) break;
        if (turns > 256u || have >= capacity) return XO_SMB_TOO_BIG;
        u32 piece = 0;
        u32 room = capacity - have < RPC_FRAGMENT ? capacity - have : RPC_FRAGMENT;
        read_request(s, handle, 0, room);
        error = exchange(s, 49, &r, &n);
        if (error) return error;
        error = read_answer(s, r, n, out + have, room, &piece, &more);
        if (error) return error;
        if (!piece) return XO_SMB_BAD_ANSWER;
        have += piece;
    }
    *got = have;
    return XO_SMB_OK;
}

/* NDR, little end first: a 32-bit number at *at (aligned to 4 first). 0 when it does not fit. */
static u32 ndr32(const u8 *p, u32 end, u32 *at, u32 *value) {
    u32 i = (*at + 3u) & ~3u;
    if (i > end || end - i < 4u) return 0;
    *value = get32(p + i);
    *at = i + 4u;
    return 1;
}

/* A conformant and varying string: its characters at *name (its final zero left out), `*bytes` long. */
static u32 ndr_string(const u8 *p, u32 end, u32 *at, const u8 **name, u32 *bytes) {
    u32 most, offset, count;
    if (!ndr32(p, end, at, &most) || !ndr32(p, end, at, &offset) || !ndr32(p, end, at, &count)) return 0;
    if (offset || count > most || count > XO_SMB_NAME_MOST + 1u || end - *at < 2u * count) return 0;
    *name = p + *at;
    *bytes = 2u * count;
    *at += 2u * count;
    if (*bytes >= 2u && !(*name)[*bytes - 2u] && !(*name)[*bytes - 1u]) *bytes -= 2u;
    return 1;
}

/* NetrShareEnum's answer, level 1: the shares of files, each told. */
static u32 shares_of(const u8 *p, u32 end, xo_smb_share each, void *self) {
    u32 at = 0, level, arm, container, count, buffer, most, kinds[3];
    if (!ndr32(p, end, &at, &level) || !ndr32(p, end, &at, &arm) || !ndr32(p, end, &at, &container)
        || level != 1u || arm != 1u)
        return XO_SMB_BAD_ANSWER;
    if (!container) return XO_SMB_OK;
    if (!ndr32(p, end, &at, &count) || !ndr32(p, end, &at, &buffer)) return XO_SMB_BAD_ANSWER;
    if (!buffer || !count) return XO_SMB_OK;
    if (!ndr32(p, end, &at, &most) || most < count || count > SHARES_MOST || end - at < 12u * count)
        return XO_SMB_BAD_ANSWER;
    u32 first = at;
    at += 12u * count;
    for (u32 i = 0; i < count; ++i) {
        const u8 *name = 0, *remark;
        u32 bytes = 0, remark_bytes;
        for (u32 k = 0; k < 3u; ++k) kinds[k] = get32(p + first + 12u * i + 4u * k);
        if (kinds[0] && !ndr_string(p, end, &at, &name, &bytes)) return XO_SMB_BAD_ANSWER;
        if (kinds[2] && !ndr_string(p, end, &at, &remark, &remark_bytes)) return XO_SMB_BAD_ANSWER;
        u32 hidden = bytes >= 2u && name[bytes - 2u] == '$' && !name[bytes - 1u];
        /* A share of files (STYPE_DISKTREE), not one of the system's (STYPE_SPECIAL), not hidden. */
        if (name && bytes && (kinds[1] & 0xffu) == 0u && !(kinds[1] & 0x80000000u) && !hidden)
            each(self, name, bytes);
    }
    return XO_SMB_OK;
}

u32 xo_smb_shares(struct xo_smb *s, const char *server, u8 *room, u32 capacity, xo_smb_share each, void *self) {
    u8 handle[16], q[200];
    u32 got = 0;
    if (capacity < 16384u) return XO_SMB_TOO_BIG;
    u32 error = create(s, srvsvc_name, 6, PIPE_ACCESS, 0, handle, 0, 0);
    if (error) return error;
    /* The bind: SRVSVC 3.0 in NDR. */
    rpc_header(q, 11, 72, 1);
    put16(q + 16, RPC_FRAGMENT);
    put16(q + 18, RPC_FRAGMENT);
    put32(q + 20, 0);
    q[24] = 1;                                  /* One context, */
    q[25] = q[26] = q[27] = 0;
    put16(q + 28, 0);                           /* number 0, */
    q[30] = 1;                                  /* one way to write. */
    q[31] = 0;
    copy(q + 32, srvsvc_syntax, 20);
    copy(q + 52, ndr_syntax, 20);
    error = transceive(s, handle, q, 72, room, capacity, &got);
    if (!error && (got < 28u || room[2] != 12u || (room[4] & 0xf0u) != 0x10u)) error = XO_SMB_BAD_ANSWER;
    if (!error) {
        u32 at = 26u + get16(room + 24);        /* Past the address it gives, aligned to 4. */
        at = (at + 3u) & ~3u;
        if (at + 8u > got || !room[at] || get16(room + at + 4)) error = XO_SMB_REFUSED;    /* Not accepted. */
    }
    if (!error) {
        /* NetrShareEnum (15): \\server, level 1 with no container yet, as many as there are, from the start. */
        u8 name[2u * (XO_SMB_NAME_MOST + 3u)];
        u32 chars = put_text(name, 0, "\\\\");
        chars = put_text(name, chars, server);
        name[2u * chars] = name[2u * chars + 1u] = 0;
        chars += 1u;
        u32 at = 24u;
        put32(q + at, 0x00020000u);             /* The server's name: there, */
        put32(q + at + 4, chars);
        put32(q + at + 8, 0);
        put32(q + at + 12, chars);
        at += 16u;
        if (at + 2u * chars + 48u > sizeof(q)) error = XO_SMB_BAD_REQUEST;
        else {
            copy(q + at, name, 2u * chars);
            at += 2u * chars;
            while (at & 3u) q[at++] = 0;
            put32(q + at, 1);                   /* Level 1, */
            put32(q + at + 4, 1);               /* its arm, */
            put32(q + at + 8, 0x00020004u);     /* a container, */
            put32(q + at + 12, 0);              /* empty, */
            put32(q + at + 16, 0);              /* without its array. */
            put32(q + at + 20, 0xffffffffu);    /* As much as it has. */
            put32(q + at + 24, 0x00020008u);    /* Where to resume: */
            put32(q + at + 28, 0);              /* from the start. */
            at += 32u;
            rpc_header(q, 0, at, 2);
            put32(q + 16, at - 24u);
            put16(q + 20, 0);
            put16(q + 22, 15);
            error = transceive(s, handle, q, at, room, capacity, &got);
        }
    }
    if (!error) {
        /* The fragments' stubs, one after the other, at the room's start. */
        u32 stub = 0;
        for (u32 p = 0; !error && p + 24u <= got;) {
            u32 size = get16(room + p + 8), auth = get16(room + p + 10), last = room[p + 3] & RPC_LAST;
            /* V1.42.0: what follows the stub, counted whole (its verifier and the 8 bytes before it). With
             * `size < 24u + auth` alone, a fragment that said a verifier and held less than 8 bytes more made
             * `bytes` wrap around, and nearly 4 GiB were copied over the room (the review of 10 December
             * 2026). The drive's answer is untrusted. */
            u32 tail = auth ? auth + 8u : 0u;
            if (room[p + 2] == 3u) error = XO_SMB_REFUSED;                  /* A fault. */
            else if (room[p + 2] != 2u || get32(room + p + 12) != 2u || size < 24u + tail || p + size > got)
                error = XO_SMB_BAD_ANSWER;
            else {
                u32 bytes = size - 24u - tail;
                for (u32 i = 0; i < bytes; ++i) room[stub + i] = room[p + 24u + i];
                stub += bytes;
                p += size;
                if (last) break;
            }
        }
        if (!error) error = shares_of(room, stub, each, self);
    }
    u32 closed = xo_smb_close(s, handle);
    return error ? error : closed;
}

u32 xo_smb_close(struct xo_smb *s, const u8 handle[16]) {
    const u8 *r;
    u32 n;
    u8 *b = request(s, CLOSE);
    zero(b, 24);
    put16(b, 24);
    copy(b + 8, handle, 16);
    u32 error = exchange(s, 24, &r, &n);
    if (error) return error;
    return s->status ? failure(s->status) : XO_SMB_OK;
}
