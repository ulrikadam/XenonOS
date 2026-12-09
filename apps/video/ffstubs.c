/* VIDEO.XOA's two empty lists of FFmpeg's transforms (V1.19.0): the
 * double precision and 32-bit integer versions of libavutil/tx are not
 * built (none of the decoders kept uses them, and their tables would take
 * 768 KiB of the program's 4 MiB): libavutil/tx.c finds nothing in them. */
#include "libavutil/tx.h"
#include "libavutil/tx_priv.h"

const FFTXCodelet * const ff_tx_codelet_list_double_c[] = { NULL };
const FFTXCodelet * const ff_tx_codelet_list_int32_c[] = { NULL };
