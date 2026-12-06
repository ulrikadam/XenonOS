/* LECTEUR.XOA's bars (V1.16.0): what is being heard, 1024 frames of it at a
 * time, weighed by a Hann window and cut into bands by a Fourier transform,
 * each band's loudest bin in decibels. The frames are kept as they were
 * decoded, before the volume: the bars do not shrink when the sound does. */
#include "lecteur.h"
#include <math.h>
#include <string.h>

#define FFT 1024u
#define RING 65536u                             /* A third of a second at 192 000 frames a second. */
static int16_t ring[RING];
static uint32_t pushed;
static float re[FFT], im[FFT], weight[FFT], cosine[FFT / 2u], sine[FFT / 2u];
static uint16_t reverse[FFT];
static int ready;

void spectre_debut(void) {
    pushed = 0;
    memset(ring, 0, sizeof(ring));
    if (ready) return;
    for (uint32_t n = 0; n < FFT; ++n) {
        weight[n] = (float)(0.5 - 0.5 * cos(2.0 * M_PI * n / FFT));
        uint32_t r = 0;
        for (uint32_t bit = 1, v = n; bit < FFT; bit <<= 1, v >>= 1) r = (r << 1) | (v & 1u);
        reverse[n] = (uint16_t)r;
    }
    for (uint32_t k = 0; k < FFT / 2u; ++k) {
        cosine[k] = (float)cos(2.0 * M_PI * k / FFT);
        sine[k] = (float)-sin(2.0 * M_PI * k / FFT);
    }
    ready = 1;
}

void spectre_pousse(const int16_t *stereo, uint32_t frames) {
    for (uint32_t i = 0; i < frames; ++i)
        ring[(pushed + i) & (RING - 1u)] = (int16_t)(((int)stereo[i * 2u] + stereo[i * 2u + 1u]) / 2);
    pushed += frames;
}

uint32_t spectre_compte(void) { return pushed; }

static void transform(void) {
    for (uint32_t size = 2; size <= FFT; size <<= 1) {
        uint32_t half = size / 2u, step = FFT / size;
        for (uint32_t start = 0; start < FFT; start += size)
            for (uint32_t k = 0; k < half; ++k) {
                float c = cosine[k * step], s = sine[k * step];
                uint32_t a = start + k, b = a + half;
                float tr = re[b] * c - im[b] * s, ti = re[b] * s + im[b] * c;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
            }
    }
}

void spectre_mesure(uint32_t heard, uint32_t rate, float *levels, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) levels[i] = 0.0f;
    if (!ready || !rate || !count) return;
    if (heard > pushed) heard = pushed;
    if (pushed - heard > RING - FFT) heard = pushed - (RING - FFT);        /* Too old: the oldest kept. */
    if (heard < FFT) return;
    uint32_t start = heard - FFT;
    for (uint32_t n = 0; n < FFT; ++n) {
        re[reverse[n]] = ring[(start + n) & (RING - 1u)] * weight[n] / 32768.0f;
        im[reverse[n]] = 0.0f;
    }
    transform();
    double top = rate * 0.45 < 16000.0 ? rate * 0.45 : 16000.0, low = 40.0;
    for (uint32_t b = 0; b < count; ++b) {
        double f0 = low * pow(top / low, (double)b / count), f1 = low * pow(top / low, (double)(b + 1u) / count);
        uint32_t k0 = (uint32_t)(f0 * FFT / rate), k1 = (uint32_t)(f1 * FFT / rate);
        if (k0 < 1u) k0 = 1u;
        if (k1 <= k0) k1 = k0 + 1u;
        if (k1 > FFT / 2u) k1 = FFT / 2u;
        float most = 0.0f;
        for (uint32_t k = k0; k < k1; ++k) {
            float p = re[k] * re[k] + im[k] * im[k];
            if (p > most) most = p;
        }
        /* A sine at full scale gives FFT / 4 through the window: 0 dB. */
        double magnitude = sqrt((double)most) / (FFT / 4.0);
        double db = 8.685889638 * log(magnitude > 1e-6 ? magnitude : 1e-6);
        double level = (db + 60.0) / 54.0;
        levels[b] = (float)(level < 0.0 ? 0.0 : level > 1.0 ? 1.0 : level);
    }
}
