#ifndef XENONOS_DNS_H
#define XENONOS_DNS_H
#include "xenonos.h"

/* M103: one question to a name server (RFC 1035), for the names of a fixed
 * list only (kernel/dns.c), and its answer read field by field. Pure: it
 * builds and reads messages and touches no hardware. Answers are untrusted
 * input. See docs/RESEAU.md. */
#define XO_DNS_PORT 53u
#define XO_DNS_QUERY_MAX 80u                /* Room for the longest question of the list. */
enum {
    XO_DNS_IGNORED,                         /* Not the answer to our question, or unreadable. */
    XO_DNS_FOUND,                           /* `address` holds a public IPv4 address of the name. */
    XO_DNS_NO_SUCH_NAME,                    /* The server says the name does not exist. */
    XO_DNS_NO_ADDRESS,                      /* Answered, without a public IPv4 address for it. */
    XO_DNS_FAILED,                          /* The server failed, refused, or cut its answer short. */
};
/* 1 for a name of the list (lower case, as written there). */
u32 xo_dns_allowed(const char *name);
/* The question "address of `name`?" with number `id`: its length, or 0 when
 * the name is not on the list or there is no room. */
u32 xo_dns_query(u8 *out, u32 capacity, u32 id, const char *name);
/* V1.21.0: a name a program may ask for (kernel/sock.c): 1 to 253 characters, in lower case, labels of
 * 1 to 63 letters, digits or hyphens, none beginning or ending with a hyphen, two labels at least, the
 * last not all digits. */
u32 xo_dns_name_valid(const char *name);
#define XO_DNS_NAME_QUERY_MAX 272u          /* 12 + 255 + 4, and room. */
/* The same question for any valid name: its length, or 0. */
u32 xo_dns_query_name(u8 *out, u32 capacity, u32 id, const char *name);
/* An answer to the question `id` about `name`: XO_DNS_..., and the address. */
u32 xo_dns_answer(const u8 *message, u32 length, u32 id, const char *name, u32 *address);
/* 1 for an address of the public Internet (not private, local, reserved,
 * documentation, group or broadcast). */
u32 xo_dns_public(u32 address);

#endif
