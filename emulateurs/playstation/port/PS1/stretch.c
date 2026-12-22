/* PS1.XOA (GPL-2.0): the sound stretched to the time the console really takes. See stretch.h. */
#include "stretch.h"

#define TEMPO_ONE 65536u
#define ENTER (TEMPO_ONE / 100u * 93u)          /* Slower than 93 % of a real machine: stretched. */
#define LEAVE (TEMPO_ONE / 100u * 97u)          /* 97 % again: as it is made. */
#define LEAST (TEMPO_ONE / 5u)                  /* Never stretched more than five times. */
#define MEASURE_MS 500u                         /* The speed measured on half a second... */
#define PAUSED_MS 2000u                         /* ...not on one where the program waited. */
#define AS_MADE_MS 150u                         /* As before V1.82.2: given while less than this waits. */
#define STEP (STRETCH_PIECE - STRETCH_OVERLAP)  /* Frames made by a piece. */
#define READY (STRETCH_SEEK + STRETCH_PIECE)    /* Frames needed to make a piece. */
#define LOW (READY + STRETCH_PIECE / 2u)        /* Fewer waiting: the next steps a little shorter... */
#define HIGH (STRETCH_KEEP - STRETCH_PIECE)     /* ...more: a little longer. */

void stretch_reset(struct stretch *s, u32 now_ms) {
    s->have = s->resume = s->started = s->stretching = s->fraction = 0;
    s->tempo = TEMPO_ONE;
    s->made = s->given = 0;
    s->since_ms = now_ms;
}

u32 stretch_percent(const struct stretch *s) { return s->stretching ? (s->tempo * 100u + TEMPO_ONE / 2u) >> 16 : 100u; }

/* The oldest `frames` of what waits, let go. */
static void drop(struct stretch *s, u32 frames) {
    if (frames > s->have) frames = s->have;
    for (u32 i = 0; i < 2u * (s->have - frames); ++i) s->in[i] = s->in[i + 2u * frames];
    s->have -= frames;
    s->resume = s->resume > frames ? s->resume - frames : 0;
}

static void give(struct stretch *s, const s16 *pcm, u32 frames, const struct stretch_out *o) {
    while (frames) {
        u32 now = frames < STRETCH_OUT ? frames : STRETCH_OUT, taken = o->pcm(pcm, now, STRETCH_RATE, 2u);
        s->given += taken;
        if (taken < now) return;                /* The kernel's queue is full: the rest is let go. */
        pcm += 2u * now;
        frames -= now;
    }
}

/* A frame as one channel of 10 bits, for the likeness of two overlaps (176 products of them fit 32 bits). */
static s32 mono(const s16 *frame) { return ((s32)frame[0] + (s32)frame[1]) >> 7; }

static u32 root(u32 v) {
    u32 r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* Where, among the first STRETCH_SEEK frames waiting, the next piece best follows the last one's end: the sum of
 * the overlaps' products (one frame in two), divided by the new overlap's own loudness; every fourth place first,
 * then each one around the best. */
static u32 best(const struct stretch *s) {
    s32 tail[STRETCH_OVERLAP / 2u], top = -0x7fffffff;
    u32 at = 0;
    for (u32 i = 0; i < STRETCH_OVERLAP / 2u; ++i) tail[i] = mono(s->tail + 4u * i);
    for (u32 pass = 0; pass < 2u; ++pass) {
        u32 from = pass ? (at > 3u ? at - 3u : 0u) : 0u, to = pass ? (at + 4u < STRETCH_SEEK ? at + 4u : STRETCH_SEEK) : STRETCH_SEEK;
        for (u32 place = from; place < to; place += pass ? 1u : 4u) {
            const s16 *x = s->in + 2u * place;
            s32 sum = 0;
            u32 loud = 0;
            for (u32 i = 0; i < STRETCH_OVERLAP / 2u; ++i) {
                s32 v = mono(x + 4u * i);
                sum += v * tail[i];
                loud += (u32)(v * v);
            }
            sum /= (s32)root(loud) + 1;
            if (sum > top) {
                top = sum;
                at = place;
            }
        }
    }
    return at;
}

/* One piece, in s->out: its start faded in from the last one's end, then as it is; its own end kept for the next.
 * Returns the frames made (STEP). */
static u32 piece(struct stretch *s) {
    u32 at = s->started ? best(s) : 0u, n = 0;
    const s16 *x = s->in + 2u * at;
    for (u32 i = 0; i < STRETCH_OVERLAP; ++i)
        for (u32 c = 0; c < 2u; ++c, ++n) {
            s32 v = x[n];
            if (s->started) v = ((s32)s->tail[n] * (s32)(STRETCH_OVERLAP - i) + v * (s32)i) / (s32)STRETCH_OVERLAP;
            s->out[n] = (s16)v;
        }
    for (; n < 2u * STEP; ++n) s->out[n] = x[n];
    for (u32 i = 0; i < 2u * STRETCH_OVERLAP; ++i) s->tail[i] = x[2u * STEP + i];
    s->resume = at + STRETCH_PIECE;
    s->started = 1;
    return STEP;
}

void stretch_give(struct stretch *s, const s16 *pcm, u32 frames, u32 now_ms, const struct stretch_out *o) {
    u32 spent = now_ms - s->since_ms;
    s->made += frames;
    if (spent >= PAUSED_MS) {                   /* The program waited: not a measure. */
        s->made = 0;
        s->since_ms = now_ms;
    } else if (spent >= MEASURE_MS) {
        u32 real = spent * (STRETCH_RATE / 100u) / 10u, now;     /* Frames a real machine makes meanwhile. */
        now = s->made >= real ? TEMPO_ONE : ((s->made << 10) / real) << 6;     /* (made < 88 200: no overflow.) */
        if (now + TEMPO_ONE / 10u < s->tempo || now > s->tempo + TEMPO_ONE / 10u) s->tempo = now;  /* Far: at once; */
        else s->tempo = (3u * s->tempo + now) / 4u;                                         /* near: smoothed. */
        if (s->tempo < LEAST) s->tempo = LEAST;
        s->made = 0;
        s->since_ms = now_ms;
    }
    if (!s->stretching && s->tempo < ENTER) {   /* Slower: stretched from here on. */
        s->stretching = 1;
        s->started = s->have = s->resume = s->fraction = 0;
    } else if (s->stretching && s->tempo >= LEAVE) {    /* As fast as a real one again: the last piece's end, then */
        if (s->started) {                               /* what follows it, then the sound as it is made. */
            give(s, s->tail, STRETCH_OVERLAP, o);
            if (s->resume < s->have) give(s, s->in + 2u * s->resume, s->have - s->resume, o);
        }
        s->stretching = s->started = s->have = s->resume = 0;
    }
    if (!s->stretching) {
        if (frames && o->waiting() < AS_MADE_MS) give(s, pcm, frames, o);
        return;
    }
    if (frames > STRETCH_KEEP) {
        pcm += 2u * (frames - STRETCH_KEEP);
        frames = STRETCH_KEEP;
    }
    if (s->have + frames > STRETCH_KEEP) drop(s, s->have + frames - STRETCH_KEEP);     /* Too much: the oldest go. */
    for (u32 i = 0; i < 2u * frames; ++i) s->in[2u * s->have + i] = pcm[i];
    s->have += frames;
    while (s->have >= READY && o->waiting() < STRETCH_AIM_MS) {
        u32 tempo = s->tempo, step;
        give(s, s->out, piece(s), o);
        if (s->have < LOW) tempo -= tempo / 8u;         /* Little left: used a little slower, */
        else if (s->have > HIGH) tempo += tempo / 8u;   /* much: a little faster. */
        s->fraction += tempo * STEP;
        step = s->fraction >> 16;
        s->fraction &= 0xffffu;
        drop(s, step);
    }
}
