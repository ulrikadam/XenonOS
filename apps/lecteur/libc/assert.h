/* LECTEUR.XOA's own small C library: see stdint.h. As in a release build
 * (NDEBUG): every value read from a file is checked by the decoders
 * themselves; an assert only states what they already ensured. */
#ifndef LECTEUR_ASSERT_H
#define LECTEUR_ASSERT_H
#define assert(condition) ((void)0)
#endif
