/* PS1.XOA (GPL-2.0): the sound chip (ps1.h): where each voice is in the sound memory and how loud it is, as on the
 * machine, so that what a program waits for from it comes (a sound driver reads each voice's volume to know when its
 * sound is over); and its sound: each voice's samples decoded, smoothed between two, by its envelope and its two
 * volumes, the 24 mixed by the main volume, 44 100 frames a second (ps1_spu_take). The echo (reverb), the sound of
 * the disc (XA, CD-DA), the noise and the pitch modulation are to come.
 *
 * The samples (ADPCM): a block's first byte, its shift (bits 0-3, 13 to 15 act as 9) and its filter (bits 4-6);
 * then 28 samples of 4 bits, the low half of each byte first: each, at the top of 16 bits, shifted right, plus
 * what the filter makes of the two before (60/64, 115/64 - 52/64, 98/64 - 55/64, 122/64 - 60/64), clamped. A
 * voice's volume: bit 15 clear, fixed: bits 0-14 twice over, signed (bit 14 set: the sound turned upside down);
 * set: a sweep (for now its last fixed volume).
 *
 * 512 KiB of sound memory, filled by the program (port 0x1F801DA8 or a transfer). 24 voices, always running while
 * the chip is on and its interrupt armed, even silent: each reads its samples in blocks of 16 bytes (28 samples),
 * at its pitch (0x1000: 44 100 a second, one sample every 768 cycles of the processor). A block's second byte:
 * bit 0 the loop's end (the voice goes on at its repeat address, and its bit of ENDX is set; without bit 1, it falls
 * silent), bit 2 the loop's start (the repeat address becomes the block's, unless the program wrote one since).
 *
 * The envelope (ADSR), 0 to 0x7FFF: key on, it rises (attack) to the top, falls (decay) to the sustain level, then
 * moves as the sustain says until key off, then falls (release) to nothing. Each phase has a rate: a step every so
 * many samples, of so much; exponential: a rise slower near the top, a fall in proportion to the volume.
 *
 * The interrupt (line 9): when the chip's control (0x1F801DAA) has bit 6, a voice reading the 16 bytes where the
 * address of 0x1F801DA4 points, or a transfer reaching it, asks it, once, until the program clears bit 6. That is
 * how a program streams music: the voice plays a buffer round and round, and the interrupt says which half to fill.
 *
 * Registers: 0x1F801C00 + 16 n, voice n: +0 +2 volumes, +4 pitch, +6 start (8-byte units), +8 +A envelope,
 * +C its volume now, +E repeat address. 0x1F801D88 key on, 0x1F801D8C key off, 0x1F801D9C ENDX, 0x1F801DA4 the
 * interrupt's address, 0x1F801DA6 the transfer's address, 0x1F801DA8 the transfer's data, 0x1F801DAA control,
 * 0x1F801DAE state (bits 0-5 the control's, bit 6 the interrupt asked). */
#include "ps1.h"

#define BLOCK (28u << 12)                               /* A block's samples, in the counter's units. */
#define SAMPLE_CYCLES 768u
#define CONTROL 0xd5u                                   /* 0x1F801DAA, as a register's number. */
#define IRQ_ADDRESS 0xd2u                               /* 0x1F801DA4 */
#define TOP 0x7fff
enum { OFF, ATTACK, DECAY, SUSTAIN, RELEASE };

#ifdef PS1_PROFILE
u32 ps1_sound_reads[0x200], ps1_sound_writes[0x200];   /* For the trials on the PC only: by register. */
#endif
#ifdef PS1_TRACE_CD
/* For the trials on the PC only: the last 4096 reads and writes, as three words: the instruction, the address
 * (bit 31: written), the value. */
extern u32 ps1_trace_pc;
u32 ps1_spu_trace[4096u * 3u], ps1_spu_traced;
static u32 spu_traced(u32 a, u32 written, u32 value) {
    u32 *at = &ps1_spu_trace[(ps1_spu_traced++ & 4095u) * 3u];
    at[0] = ps1_trace_pc;
    at[1] = a | (written << 31);
    at[2] = value;
    return value;
}
#define SPU_TRACED(a, written, value) spu_traced((a), (written), (value))
#else
#define SPU_TRACED(a, written, value) (value)
#endif

void ps1_spu_reset(struct ps1 *p) {
    struct ps1_spu *s = &p->spu;
    u8 *bytes = (u8 *)s->voice;
    for (u32 i = 0; i < sizeof(s->voice); ++i) bytes[i] = 0;
    s->endx = s->irq_flag = s->units = 0;
    s->made = s->taken = 0;
}

/* A volume register, as a factor of 0x8000: fixed, or a sweep (its last fixed volume, kept beside). */
static s32 volume_of(u32 value, u16 *kept) {
    if (value & 0x8000u) return (s32)(s16)*kept;
    *kept = (u16)(value << 1);
    return (s32)(s16)(u16)(value << 1);
}

/* The block of 16 bytes at `at`, its 28 samples decoded after the 3 last of the one before. */
static void decode(const u8 *block, struct ps1_voice *v) {
    static const s32 pos[5] = {0, 60, 115, 98, 122}, neg[5] = {0, 0, -52, -55, -60};
    u32 shift = block[0] & 15u, filter = (block[0] >> 4) & 7u;
    s32 older = v->older, old = v->old;
    if (shift > 12u) shift = 9u;
    if (filter > 4u) filter = 4u;
    v->decoded[0] = v->decoded[28];
    v->decoded[1] = v->decoded[29];
    v->decoded[2] = v->decoded[30];
    for (u32 i = 0; i < 28u; ++i) {
        u32 nibble = (block[2u + i / 2u] >> ((i & 1u) * 4u)) & 15u;
        s32 sample = (s32)(s16)(u16)(nibble << 12) >> shift;
        sample += (old * pos[filter] + older * neg[filter] + 32) >> 6;
        sample = sample < -32768 ? -32768 : sample > 32767 ? 32767 : sample;
        v->decoded[3u + i] = (s16)sample;
        older = old;
        old = sample;
    }
    v->older = (s16)older;
    v->old = (s16)old;
}

static u32 irq_armed(const struct ps1 *p) { return (p->spu.reg[CONTROL] & 0x40u) && !p->spu.irq_flag; }

static void irq(struct ps1 *p) {
    p->spu.irq_flag = 1;
    ps1_interrupt(p, PS1_IRQ_SPU);
}

static u32 pitch(const struct ps1 *p, u32 n) {
    u32 step = p->spu.reg[n * 8u + 2u];
    return step > 0x3fffu ? 0x3fffu : step;
}

/* ---------------------------------------------------------------- the envelope */

/* A phase begins: its rate (the shift in bits 2-6, the step in bits 0-1), its way, whether exponential. A rate
 * with all its bits set (`mask`) never moves. */
static void phase(struct ps1_voice *v, u32 which, u32 rate, u32 mask, u32 down, u32 exponential) {
    s32 base = 7 - (s32)(rate & 3u);
    v->phase = (u8)which;
    v->env_down = (u8)down;
    v->env_exp = (u8)exponential;
    v->env_rate = (u8)rate;
    v->env_counter = 0;
    v->env_inc = 0x8000u;
    v->env_step = down ? ~base : base;
    if (rate < 44u) v->env_step *= (s32)(1u << (11u - (rate >> 2)));
    else if (rate >= 48u) {
        v->env_inc >>= (rate >> 2) - 11u;
        if ((rate & mask) == mask) v->env_inc = 0;
    }
}

static void envelope(const struct ps1 *p, struct ps1_voice *v, u32 n, u32 which) {
    u32 lo = p->spu.reg[n * 8u + 4u], hi = p->spu.reg[n * 8u + 5u];
    switch (which) {
    case ATTACK:
        v->target = TOP;
        phase(v, ATTACK, (lo >> 8) & 0x7fu, 0x7fu, 0, lo >> 15);
        break;
    case DECAY: {
        u32 level = ((lo & 15u) + 1u) * 0x800u;
        v->target = level > (u32)TOP ? TOP : (s32)level;
        phase(v, DECAY, ((lo >> 4) & 15u) << 2, 0x1fu << 2, 1, 1);
        break;
    }
    case SUSTAIN:
        v->target = 0;
        phase(v, SUSTAIN, (hi >> 6) & 0x7fu, 0x7fu, (hi >> 14) & 1u, hi >> 15);
        break;
    case RELEASE:
        v->target = 0;
        phase(v, RELEASE, (hi & 0x1fu) << 2, 0x1fu << 2, 1, (hi >> 5) & 1u);
        break;
    default:
        v->target = 0;
        v->phase = OFF;
        v->env_inc = 0;
        break;
    }
}

/* This step's increment and step: an exponential rise slows near the top, a fall is in proportion to the volume. */
static void now_rates(const struct ps1_voice *v, u32 *inc, s32 *step) {
    *inc = v->env_inc;
    *step = v->env_step;
    if (!v->env_exp) return;
    if (v->env_down) *step = (*step * v->level) >> 15;
    else if (v->level >= 0x6000) {
        if (v->env_rate < 40u) *step >>= 2;
        else if (v->env_rate >= 44u) *inc >>= 2;
        else { *step >>= 1; *inc >>= 1; }
    }
}

/* Samples until the envelope's next step (0: it does not move). */
static u32 env_wait(const struct ps1_voice *v) {
    u32 inc;
    s32 step;
    if (v->phase == OFF) return 0;
    now_rates(v, &inc, &step);
    if (!inc) return 0;
    return (0x8000u - v->env_counter + inc - 1u) / inc;
}

/* `samples` of the envelope, none of them past its next step; then the phase's end, if reached. */
static void env_run(const struct ps1 *p, struct ps1_voice *v, u32 n, u32 samples) {
    u32 inc;
    s32 step, level;
    if (v->phase == OFF) return;
    now_rates(v, &inc, &step);
    if (inc) {
        v->env_counter += inc * samples;
        if (v->env_counter & 0x8000u) {
            v->env_counter = 0;
            level = v->level + step;
            v->level = level < 0 ? 0 : level > TOP ? TOP : level;
        }
    }
    while (v->phase != SUSTAIN && v->phase != OFF && (v->env_down ? v->level <= v->target : v->level >= v->target))
        envelope(p, v, n, v->phase == ATTACK ? DECAY : v->phase == DECAY ? SUSTAIN : OFF);
}

/* ---------------------------------------------------------------- the voices */

/* Samples until the voice's block is done. */
static void reckon(const struct ps1 *p, struct ps1_voice *v, u32 n) {
    u32 step = pitch(p, n);
    v->left = step ? (BLOCK - v->counter + step - 1u) / step : 0xffffffffu;
}

/* A voice starts its block: the interrupt, the loop's start. */
static void read_block(struct ps1 *p, struct ps1_voice *v, u32 n) {
    u32 at = (v->address * 8u) & (PS1_SOUND_BYTES - 1u);
    if (irq_armed(p) && (u32)(p->spu.reg[IRQ_ADDRESS] * 8u - at) < 16u) irq(p);
    v->flags = p->spu.ram[at + 1u];
    if ((v->flags & 4u) && !v->ignore_loop) v->repeat = v->address;
    decode(p->spu.ram + at, v);
    v->read = 1;
    reckon(p, v, n);
}

/* ---------------------------------------------------------------- the echo (reverb) */
/* 22 050 times a second, on the sound memory's end from mBASE (0x1F801DA2, in 8-byte units): the voices sent to it
 * (EON, 0x1F801D98) by its input volumes, through two "same side" and two "other side" reflections, four combs and
 * two all-pass filters, by its output volumes (0x1F801D84); written to its work area only while the control's bit
 * 7 says so. Its 32 registers from 0x1F801DC0: dAPF1, dAPF2, vIIR, vCOMB1-4, vWALL, vAPF1, vAPF2, mLSAME, mRSAME,
 * mLCOMB1, mRCOMB1, mLCOMB2, mRCOMB2, dLSAME, dRSAME, mLDIFF, mRDIFF, mLCOMB3, mRCOMB3, mLCOMB4, mRCOMB4, dLDIFF,
 * dRDIFF, mLAPF1, mRAPF1, mLAPF2, mRAPF2, vLIN, vRIN; the m and d ones in 8-byte units from where it is. */
#define RV(k) (s->reg[0xe0u + (k)])
static s32 clamp16(s32 v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
static s32 times(s32 a, u32 volume) { return (a * (s32)(s16)volume) >> 15; }

static u32 rv_at(const struct ps1_spu *s, u32 offset) {        /* `offset` bytes on from where it is, in its area. */
    u32 base = (u32)s->reg[0xd1] * 8u, size = PS1_SOUND_BYTES - base;
    return base + (s->rv_place - base + offset) % size;
}
static s32 rv_get(const struct ps1_spu *s, u32 offset) { return (s32)(s16)le16(s->ram + (rv_at(s, offset) & ~1u)); }
static void rv_put(struct ps1_spu *s, u32 offset, s32 value) {
    if (s->reg[CONTROL] & 0x80u) put16(s->ram + (rv_at(s, offset) & ~1u), (u16)clamp16(value));
}

static void echo(struct ps1_spu *s, s32 in_left, s32 in_right) {
    u32 base = (u32)s->reg[0xd1] * 8u;
    s32 lin, rin, l, r;
    if (base >= PS1_SOUND_BYTES) {
        s->rv_out[0] = s->rv_out[1] = 0;
        return;
    }
    if (s->rv_place < base || s->rv_place >= PS1_SOUND_BYTES) s->rv_place = base;
    lin = times(in_left, RV(30));
    rin = times(in_right, RV(31));
#define M(k) ((u32)RV(k) * 8u)
    rv_put(s, M(10), times(lin + times(rv_get(s, M(16)), RV(7)) - rv_get(s, M(10) - 2u), RV(2)) + rv_get(s, M(10) - 2u));
    rv_put(s, M(11), times(rin + times(rv_get(s, M(17)), RV(7)) - rv_get(s, M(11) - 2u), RV(2)) + rv_get(s, M(11) - 2u));
    rv_put(s, M(18), times(lin + times(rv_get(s, M(25)), RV(7)) - rv_get(s, M(18) - 2u), RV(2)) + rv_get(s, M(18) - 2u));
    rv_put(s, M(19), times(rin + times(rv_get(s, M(24)), RV(7)) - rv_get(s, M(19) - 2u), RV(2)) + rv_get(s, M(19) - 2u));
    l = times(rv_get(s, M(12)), RV(3)) + times(rv_get(s, M(14)), RV(4)) + times(rv_get(s, M(20)), RV(5))
      + times(rv_get(s, M(22)), RV(6));
    r = times(rv_get(s, M(13)), RV(3)) + times(rv_get(s, M(15)), RV(4)) + times(rv_get(s, M(21)), RV(5))
      + times(rv_get(s, M(23)), RV(6));
    l = clamp16(l - times(rv_get(s, M(26) - M(0)), RV(8)));
    rv_put(s, M(26), l);
    l = clamp16(times(l, RV(8)) + rv_get(s, M(26) - M(0)));
    r = clamp16(r - times(rv_get(s, M(27) - M(0)), RV(8)));
    rv_put(s, M(27), r);
    r = clamp16(times(r, RV(8)) + rv_get(s, M(27) - M(0)));
    l = clamp16(l - times(rv_get(s, M(28) - M(1)), RV(9)));
    rv_put(s, M(28), l);
    l = clamp16(times(l, RV(9)) + rv_get(s, M(28) - M(1)));
    r = clamp16(r - times(rv_get(s, M(29) - M(1)), RV(9)));
    rv_put(s, M(29), r);
    r = clamp16(times(r, RV(9)) + rv_get(s, M(29) - M(1)));
#undef M
    s->rv_out[0] = times(l, s->reg[0xc2]);
    s->rv_out[1] = times(r, s->reg[0xc3]);
    s->rv_place += 2u;
    if (s->rv_place >= PS1_SOUND_BYTES) s->rv_place = base;
}

/* `samples` of the voice `n`; what it sounds added to `mix` (left, right), and to `wet` when it goes to the echo. */
static void run_voice(struct ps1 *p, u32 n, u32 samples, s32 *mix, s32 *wet) {
    struct ps1_voice *v = &p->spu.voice[n];
    s32 left = volume_of(p->spu.reg[n * 8u], &p->spu.kept[n * 2u]);
    s32 right = volume_of(p->spu.reg[n * 8u + 1u], &p->spu.kept[n * 2u + 1u]);
    u32 to_echo = ((((u32)p->spu.reg[0xcd] << 16) | p->spu.reg[0xcc]) >> n) & 1u;     /* EON. */
    while (samples) {
        u32 k = samples, e, step = pitch(p, n);
        if (!v->read) read_block(p, v, n);
        if (v->left < k) k = v->left;
        e = env_wait(v);
        if (e && e < k) k = e;
        if (v->level && (left || right)) {              /* It sounds: its samples, smoothed between two. */
            u32 counter = v->counter;
            for (u32 j = 0; j < k; ++j) {
                u32 i = counter >> 12;
                s32 a = v->decoded[i + 2u], b = v->decoded[i + 3u];
                s32 s = a + (((b - a) * (s32)((counter >> 4) & 0xffu)) >> 8);
                s = (s * v->level) >> 15;
                s32 sl = (s * left) >> 15, sr = (s * right) >> 15;
                mix[2u * j] += sl;
                mix[2u * j + 1u] += sr;
                if (to_echo) {
                    wet[2u * j] += sl;
                    wet[2u * j + 1u] += sr;
                }
                counter += step;
            }
        }
        mix += 2u * k;
        wet += 2u * k;
        v->counter += k * step;
        v->left -= k;
        env_run(p, v, n, k);
        samples -= k;
        if (v->left) continue;
        v->counter -= BLOCK;                            /* The block is done. */
        v->read = 0;
        if (v->flags & 1u) {
            p->spu.endx |= 1u << n;
            v->address = v->repeat & ~1u;
            if (!(v->flags & 2u)) {                     /* Its sound is over. */
                v->level = 0;
                envelope(p, v, n, OFF);
            }
        } else {
            v->address = (v->address + 2u) & 0xffffu;
        }
    }
}

static void cd_frame(struct ps1 *p, s32 *l, s32 *r);      /* Below. */

void ps1_spu_advance(struct ps1 *p, u32 cycles) {
    struct ps1_spu *s = &p->spu;
    u32 samples, armed;
#ifdef PS1_SPU_OFF
    (void)s; (void)samples; (void)armed; (void)cycles;
    return;                             /* For the trials on the PC only: what the clock costs. */
#endif
    s->units += cycles;
    if (s->units < SAMPLE_CYCLES) return;
    samples = s->units / SAMPLE_CYCLES;
    s->units -= samples * SAMPLE_CYCLES;
    while (samples) {                                   /* By 64 frames at most. */
        s32 mix[128], wet[128];
        u32 now = samples < 64u ? samples : 64u, on = s->reg[CONTROL] & 0x8000u;
        s32 main_left = volume_of(s->reg[0xc0], &s->kept[48]), main_right = volume_of(s->reg[0xc1], &s->kept[49]);
        for (u32 i = 0; i < 2u * now; ++i) mix[i] = wet[i] = 0;
        if (on) {
            armed = irq_armed(p);
            for (u32 n = 0; n < PS1_VOICES; ++n)
                if (s->voice[n].phase != OFF || armed) run_voice(p, n, now, mix, wet);
        }
        if (!on || !(s->reg[CONTROL] & 0x4000u)) main_left = main_right = 0;     /* Off, or muted. */
        for (u32 i = 0; i < now; ++i) {
            s32 l = mix[2u * i], r = mix[2u * i + 1u], wl = wet[2u * i], wr = wet[2u * i + 1u];
            if (on && (s->reg[CONTROL] & 1u)) {         /* The disc's sound, by its own volume (0x1F801DB0). */
                s32 cl, cr;
                cd_frame(p, &cl, &cr);
                cl = (cl * (s32)(s16)s->reg[0xd8]) >> 15;
                cr = (cr * (s32)(s16)s->reg[0xd9]) >> 15;
                l += cl;
                r += cr;
                if (s->reg[CONTROL] & 4u) {             /* Bit 2: the disc's sound to the echo too. */
                    wl += cl;
                    wr += cr;
                }
            }
            if (on) {                                   /* The echo, every other frame, of the two frames' mean. */
                if (s->rv_odd) echo(s, (s->rv_in[0] + wl) >> 1, (s->rv_in[1] + wr) >> 1);
                s->rv_odd ^= 1u;
                s->rv_in[0] = wl;
                s->rv_in[1] = wr;
                l += s->rv_out[0];
                r += s->rv_out[1];
            }
            l = (clamp16(l) * main_left) >> 15;
            r = (clamp16(r) * main_right) >> 15;
            u32 at = (s->made++ & (PS1_SPU_OUT - 1u)) * 2u;
            s->out[at] = (s16)(l < -32768 ? -32768 : l > 32767 ? 32767 : l);
            s->out[at + 1u] = (s16)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
        }
        samples -= now;
    }
}

/* The disc's next frame at 44 100 a second: its XA sound taken at its own rate, smoothed between two frames; none
 * (silence) when it has none waiting. Then how loud each side goes into each side (the drive's volumes). */
static void cd_frame(struct ps1 *p, s32 *l, s32 *r) {
    struct ps1_spu *s = &p->spu;
    struct ps1_cdrom *d = &p->cdrom;
    s32 a, b;
    if (d->xa_made - d->xa_taken > PS1_XA_MOST) d->xa_taken = d->xa_made - PS1_XA_MOST;
    s->cd_phase += d->xa_rate * 4096u / 44100u;
    while (s->cd_phase >= 4096u) {
        s->cd_phase -= 4096u;
        s->cd_a[0] = s->cd_b[0];
        s->cd_a[1] = s->cd_b[1];
        if (d->xa_taken != d->xa_made) {
            u32 at = (d->xa_taken++ & (PS1_XA_MOST - 1u)) * 2u;
            s->cd_b[0] = d->xa[at];
            s->cd_b[1] = d->xa[at + 1u];
        } else {
            s->cd_b[0] = s->cd_b[1] = 0;
        }
    }
    a = s->cd_a[0] + (((s->cd_b[0] - s->cd_a[0]) * (s32)s->cd_phase) >> 12);
    b = s->cd_a[1] + (((s->cd_b[1] - s->cd_a[1]) * (s32)s->cd_phase) >> 12);
    if (d->xa_muted || d->muted) a = b = 0;
    *l = (a * d->volume[0] + b * d->volume[3]) >> 7;
    *r = (b * d->volume[2] + a * d->volume[1]) >> 7;
}

u32 ps1_spu_take(struct ps1 *p, s16 *out, u32 most) {
    struct ps1_spu *s = &p->spu;
    u32 given = 0;
    if (s->made - s->taken > PS1_SPU_OUT) s->taken = s->made - PS1_SPU_OUT;   /* The oldest lost. */
    while (s->taken != s->made && given < most) {
        u32 at = (s->taken++ & (PS1_SPU_OUT - 1u)) * 2u;
        out[2u * given] = s->out[at];
        out[2u * given + 1u] = s->out[at + 1u];
        given++;
    }
    return given;
}

static void key_on(struct ps1 *p, u32 n) {
    struct ps1_voice *v = &p->spu.voice[n];
    v->address = p->spu.reg[n * 8u + 3u] & ~1u;
    v->counter = 0;
    v->read = 0;
    v->ignore_loop = 0;
    v->level = 0;
    v->older = v->old = 0;
    for (u32 i = 0; i < 31u; ++i) v->decoded[i] = 0;
    envelope(p, v, n, ATTACK);
    p->spu.endx &= ~(1u << n);
}

static void key_off(struct ps1 *p, u32 n) {
    struct ps1_voice *v = &p->spu.voice[n];
    if (v->phase != OFF && v->phase != RELEASE) envelope(p, v, n, RELEASE);
}

/* What the transfers write or read moves on; the interrupt, if it is there. */
static void moved(struct ps1 *p, u32 bytes) {
    p->spu.address = (p->spu.address + bytes) & (PS1_SOUND_BYTES - 1u);
    if (irq_armed(p) && p->spu.address == ((p->spu.reg[IRQ_ADDRESS] * 8u) & (PS1_SOUND_BYTES - 1u))) irq(p);
}

void ps1_spu_transfer(struct ps1 *p, u8 *ram_word, u32 to_sound) {
    u8 *sound = p->spu.ram + (p->spu.address & (PS1_SOUND_BYTES - 4u));
    if (to_sound) put32(sound, le32(ram_word));
    else put32(ram_word, le32(sound));
    moved(p, 4u);
}

static u32 spu_read(struct ps1 *p, u32 a);
u32 ps1_spu_read(struct ps1 *p, u32 a) { return SPU_TRACED(a, 0u, spu_read(p, a)); }

static u32 spu_read(struct ps1 *p, u32 a) {
    struct ps1_spu *s = &p->spu;
    u32 n = ((a - 0x1f801c00u) >> 1) & 0x1ffu;
#ifdef PS1_PROFILE
    ps1_sound_reads[n]++;
#endif
    ps1_sync(p);
    if (a == 0x1f801daeu) return (s->reg[CONTROL] & 0x3fu) | (s->irq_flag ? 0x40u : 0u);
    if (a == 0x1f801d9cu) return s->endx & 0xffffu;
    if (a == 0x1f801d9eu) return s->endx >> 16;
    if (a < 0x1f801d80u) {
        if ((a & 0xfu) == 0xcu) return (u32)s->voice[n >> 3].level & 0xffffu;
        if ((a & 0xfu) == 0xeu) return s->voice[n >> 3].repeat;
    }
    return s->reg[n];
}

void ps1_spu_write(struct ps1 *p, u32 a, u32 value) {
    struct ps1_spu *s = &p->spu;
    u32 n = ((a - 0x1f801c00u) >> 1) & 0x1ffu;
#ifdef PS1_PROFILE
    ps1_sound_writes[n]++;
#endif
    ps1_sync(p);
    value &= 0xffffu;
    (void)SPU_TRACED(a, 1u, value);
    s->reg[n] = (u16)value;
    if (a < 0x1f801d80u) {
        struct ps1_voice *v = &s->voice[n >> 3];
        switch (a & 0xfu) {
        case 0x4: if (v->read) reckon(p, v, n >> 3); break;            /* A new pitch, from now. */
        case 0x8: case 0xa: if (v->phase != OFF) envelope(p, v, n >> 3, v->phase); break;
        case 0xc: v->level = (s32)(s16)value; break;
        case 0xe:
            v->repeat = value;
            if (v->phase != OFF) v->ignore_loop = 1;
            break;
        default: break;
        }
        return;
    }
    switch (a) {
    case 0x1f801d88u: for (u32 k = 0; k < 16u; ++k) if (value & (1u << k)) key_on(p, k); break;
    case 0x1f801d8au: for (u32 k = 0; k < 8u; ++k) if (value & (1u << k)) key_on(p, 16u + k); break;
    case 0x1f801d8cu: for (u32 k = 0; k < 16u; ++k) if (value & (1u << k)) key_off(p, k); break;
    case 0x1f801d8eu: for (u32 k = 0; k < 8u; ++k) if (value & (1u << k)) key_off(p, 16u + k); break;
    case 0x1f801da6u: s->address = value * 8u; break;
    case 0x1f801da8u:
        put16(s->ram + (s->address & (PS1_SOUND_BYTES - 2u)), (u16)value);
        moved(p, 2u);
        break;
    case 0x1f801daau: if (!(value & 0x40u)) s->irq_flag = 0; break;         /* Bit 6 cleared: the interrupt taken. */
    default: break;
    }
}
