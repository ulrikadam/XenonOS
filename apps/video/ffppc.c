/* VIDEO.XOA (V1.20.0): FFmpeg's PowerPC functions of these eight families
 * are not built. Each of their files holds AltiVec instructions the Xenon's
 * vector unit does not have (the integer multiplications of vec_mladd,
 * vec_msum, vec_mule, vec_mulo, vec_mradds, and vec_sums), which
 * scripts/build.py refuses. FFmpeg's own set-up calls these functions; empty,
 * they leave its C versions in place. On the PC: nothing (no PowerPC). */
#if defined(__powerpc__)
#include "libavcodec/h264chroma.h"
#include "libavcodec/h264dsp.h"
#include "libavcodec/h264qpel.h"
#include "libavcodec/idctdsp.h"
#include "libavcodec/me_cmp.h"
#include "libavcodec/mpeg4videodsp.h"
#include "libavcodec/mpegvideo_unquantize.h"
#include "libavcodec/vp8dsp.h"

void ff_h264chroma_init_ppc(H264ChromaContext *c, int bit_depth) { (void)c; (void)bit_depth; }
void ff_h264dsp_init_ppc(H264DSPContext *c, const int bit_depth, const int chroma_format_idc) {
    (void)c; (void)bit_depth; (void)chroma_format_idc;
}
void ff_h264qpel_init_ppc(H264QpelContext *c, int bit_depth) { (void)c; (void)bit_depth; }
void ff_idctdsp_init_ppc(IDCTDSPContext *c, AVCodecContext *avctx, unsigned high_bit_depth) {
    (void)c; (void)avctx; (void)high_bit_depth;
}
void ff_me_cmp_init_ppc(MECmpContext *c, AVCodecContext *avctx) { (void)c; (void)avctx; }
void ff_mpeg4videodsp_init_ppc(Mpeg4VideoDSPContext *c) { (void)c; }
void ff_mpv_unquantize_init_ppc(MPVUnquantDSPContext *s, int bitexact) { (void)s; (void)bitexact; }
void ff_vp78dsp_init_ppc(VP8DSPContext *c) { (void)c; }
#endif
