/* VIDEO.XOA's sound (V1.19.0): what FFmpeg's audio decoders give (8, 16,
 * 32-bit or floating point samples, interleaved or planar, mono to 7.1)
 * becomes 16-bit stereo in a ring of its own, at the film's rate, which
 * main.c gives the kernel as it can take it (sound_pcm turns it into the
 * console's 48 000 frames a second). The ring also says where in the film
 * the sound being heard is: the clock the pictures follow. */
#include "video.h"
#include <stdlib.h>
#include <string.h>
#include "libavutil/frame.h"
#include "libavutil/samplefmt.h"
#include "libavutil/channel_layout.h"

#define RING (1u << 18)                         /* Frames: 5 seconds at 48 kHz. */

static struct {
    int16_t *points;                            /* RING stereo frames. */
    uint32_t debut, quantite;
    int frequence;
    int64_t fin_ms;                             /* Where in the film the ring's last frame ends. */
    int a_temps;
    uint32_t reglees;                           /* V1.23.0: frames from `debut` already at the volume. */
} anneau;

int son_prepare(void) {                         /* Once, at the program's start: its memory is new. */
    anneau.points = malloc(RING * 4u);
    son_vide(0);
    return anneau.points != 0;
}

void son_vide(int frequence) {
    anneau.debut = anneau.quantite = anneau.reglees = 0;
    anneau.frequence = frequence;
    anneau.fin_ms = 0;
    anneau.a_temps = 0;
}

int son_frequence(void) { return anneau.frequence; }
uint32_t son_place(void) { return RING - anneau.quantite; }
uint32_t son_attente(void) { return anneau.quantite; }

/* One sample, from -1 to 1. */
static float valeur(const AVFrame *f, int canal, int i) {
    int fmt = f->format, planar = av_sample_fmt_is_planar(fmt);
    int at = planar ? i : i * f->ch_layout.nb_channels + canal;
    const uint8_t *data = f->extended_data[planar ? canal : 0];
    switch (av_get_packed_sample_fmt(fmt)) {
    case AV_SAMPLE_FMT_U8: return ((int)data[at] - 128) / 128.0f;
    case AV_SAMPLE_FMT_S16: return ((const int16_t *)(const void *)data)[at] / 32768.0f;
    case AV_SAMPLE_FMT_S32: return (float)(((const int32_t *)(const void *)data)[at] / 2147483648.0);
    case AV_SAMPLE_FMT_FLT: return ((const float *)(const void *)data)[at];
    case AV_SAMPLE_FMT_DBL: return (float)((const double *)(const void *)data)[at];
    default: return 0.0f;
    }
}

static int canal(const AVFrame *f, enum AVChannel which) {
    return av_channel_layout_index_from_channel(&f->ch_layout, which);
}

/* V1.23.0: the volume, as a factor out of 65536: the notches squared, as the ear hears them. Put on the
 * sound as it leaves for the kernel (son_morceau), not as it is decoded ahead: heard at once. */
static int32_t gain = 65536;

void son_volume(int crans) {
    if (crans < 0) crans = 0;
    if (crans > SON_CRANS) crans = SON_CRANS;
    gain = (int32_t)(65536 * crans * crans / (SON_CRANS * SON_CRANS));
}

static int16_t entier(float v) {
    int s = (int)(v * 32767.0f + (v >= 0.0f ? 0.5f : -0.5f));
    return (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
}

/* Adds a decoded frame, `debut_ms` where it starts in the film (or -1:
 * right after the previous one). Returns 0 when the ring cannot take it
 * (the caller keeps it and tries again), or when it is not sound at all. */
int son_ajoute(const AVFrame *f, int64_t debut_ms) {
    int n = f->nb_samples, canaux = f->ch_layout.nb_channels;
    if (!anneau.points || n <= 0 || canaux <= 0 || f->sample_rate < 4000 || f->sample_rate > 192000) return 0;
    if ((uint32_t)n > son_place()) return 0;
    if (f->sample_rate != anneau.frequence) {    /* A new rate: what is left was given, start again. */
        if (anneau.quantite) return 0;
        anneau.frequence = f->sample_rate;
        anneau.a_temps = 0;
    }
    if (debut_ms >= 0 && (!anneau.a_temps || !anneau.quantite)) {
        anneau.fin_ms = debut_ms;
        anneau.a_temps = 1;
    }
    /* Which channels make the left and the right: the front ones, with the
     * centre and the surrounds at -3 dB, the whole scaled down to fit. */
    int gauche = canal(f, AV_CHAN_FRONT_LEFT), droite = canal(f, AV_CHAN_FRONT_RIGHT);
    int centre = canal(f, AV_CHAN_FRONT_CENTER);
    int arg = canal(f, AV_CHAN_SIDE_LEFT), ard = canal(f, AV_CHAN_SIDE_RIGHT);
    if (arg < 0) arg = canal(f, AV_CHAN_BACK_LEFT);
    if (ard < 0) ard = canal(f, AV_CHAN_BACK_RIGHT);
    if (gauche < 0 || droite < 0) {             /* Mono, or a layout without fronts: the first two. */
        gauche = 0;
        droite = canaux > 1 ? 1 : 0;
        centre = arg = ard = -1;
    }
    float echelle = 1.0f / (1.0f + (centre >= 0 ? 0.7071f : 0.0f) + (arg >= 0 ? 0.7071f : 0.0f));
    for (int i = 0; i < n; ++i) {
        float l = valeur(f, gauche, i), r = valeur(f, droite, i);
        if (centre >= 0) { float c = valeur(f, centre, i) * 0.7071f; l += c; r += c; }
        if (arg >= 0) l += valeur(f, arg, i) * 0.7071f;
        if (ard >= 0) r += valeur(f, ard, i) * 0.7071f;
        uint32_t at = (anneau.debut + anneau.quantite) & (RING - 1u);
        anneau.points[at * 2u] = entier(l * echelle);
        anneau.points[at * 2u + 1u] = entier(r * echelle);
        ++anneau.quantite;
    }
    anneau.fin_ms += (int64_t)n * 1000 / f->sample_rate;
    return 1;
}

/* The next frames to give, in one piece (at most `most`). */
const int16_t *son_morceau(uint32_t most, uint32_t *frames) {
    uint32_t n = anneau.quantite, jusqu_au_bout = RING - anneau.debut;
    if (n > jusqu_au_bout) n = jusqu_au_bout;
    if (n > most) n = most;
    *frames = n;
    int16_t *p = anneau.points + anneau.debut * 2u;
    if (gain != 65536)                          /* Each frame once, even when given again. */
        for (uint32_t i = anneau.reglees * 2u; i < n * 2u; ++i) p[i] = (int16_t)(((int32_t)p[i] * gain) >> 16);
    if (n > anneau.reglees) anneau.reglees = n;
    return p;
}

void son_pris(uint32_t frames) {
    if (frames > anneau.quantite) frames = anneau.quantite;
    anneau.debut = (anneau.debut + frames) & (RING - 1u);
    anneau.quantite -= frames;
    anneau.reglees = anneau.reglees > frames ? anneau.reglees - frames : 0;
}

/* Where in the film the sound heard now is: the end of the ring, less what
 * the ring and the kernel (`attente_ms`) still hold. -1 before any sound. */
int64_t son_horloge(uint32_t attente_ms) {
    if (!anneau.a_temps || !anneau.frequence) return -1;
    return anneau.fin_ms - (int64_t)anneau.quantite * 1000 / anneau.frequence - attente_ms;
}
