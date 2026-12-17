/* PS1.XOA (GPL-2.0): the disc drive's controller (ps1.h).
 *
 * Four byte ports at 0x1F801800; the first chooses, by its two low bits, what the other three mean:
 *   0x1F801800 read: the state (bits 0-1 the choice, 3 no parameter waiting, 4 room for parameters, 5 an answer to
 *                    read, 6 data to read, 7 a command under way); write: the choice.
 *   0x1F801801 read: an answer's next byte; write, choice 0: a command.
 *   0x1F801802 read: the data's next byte; write, choice 0: a parameter; choice 1: which interrupts are let through.
 *   0x1F801803 read: the interrupts let through (choices 0, 2) or the one asked (1, 3);
 *              write, choice 0: bit 7 "give me the sector's data"; choice 1: acknowledge the interrupt.
 *
 * A command is answered a little later by interrupt 3 (taken) or 5 (refused), with a few bytes; many are answered a
 * second time by interrupt 2 (done). While reading, each sector comes with interrupt 1. A new interrupt waits for
 * the one before it to be acknowledged. The disc itself is the host's: a function that gives one whole sector.
 *
 * Times are in the processor's cycles: 33 868 800 a second, 75 sectors a second at single speed. */
#include "ps1.h"

#define NONE 0x100u
#define SECTOR_CYCLES 451584u           /* A sector at single speed. */
#define FIRST_ANSWER 25000u
#define STAT_ERROR 0x01u
#define STAT_MOTOR 0x02u
#define STAT_READING 0x20u
#define STAT_SEEKING 0x40u
#define STAT_PLAYING 0x80u

static u32 bcd(u32 v) { return ((v / 10u) << 4) | (v % 10u); }
static u32 plain(u32 v) { return (v >> 4) * 10u + (v & 15u); }

void ps1_cdrom_reset(struct ps1 *p) {
    struct ps1_cdrom *d = &p->cdrom;
    u8 *bytes = (u8 *)d;
    for (u32 i = 0; i < sizeof(*d); ++i) bytes[i] = 0;
    d->command = NONE;
    d->stat = p->disc.present ? STAT_MOTOR : 0u;
    d->mode = 0x20u;
    d->volume[0] = d->volume[2] = d->volume_next[0] = d->volume_next[2] = 0x80u;
    d->xa_rate = 37800u;
}

/* A sector of XA sound (mode 2, form 2; its sub-header's coding byte: bits 0-1 stereo, bit 2 18 900 a second, bits
 * 4-5 8 bits a sample): 18 groups of 128 bytes, each 16 bytes of headers (a unit's shift and filter at 4 + its
 * number) then 28 rows of 4 bytes; 8 units of 4 bits a sample (4 of 8 bits), stereo ones left then right in turn.
 * Decoded as the sound chip's samples (spu.c), each side its own filter's history. */
static void xa_decode(struct ps1_cdrom *d) {
    static const s32 pos[4] = {0, 60, 115, 98}, neg[4] = {0, 0, -52, -55};
    u32 coding = d->sector[19], stereo = (coding & 3u) == 1u, eight = ((coding >> 4) & 3u) == 1u;
    u32 units = eight ? 4u : 8u, per_group = (stereo ? units / 2u : units) * 28u;
    d->xa_rate = (coding & 4u) ? 18900u : 37800u;
    for (u32 g = 0; g < 18u; ++g) {
        const u8 *group = d->sector + 24u + g * 128u;
        for (u32 u = 0; u < units; ++u) {
            u32 head = group[4u + u], shift = head & 15u, filter = (head >> 4) & 3u, side = stereo ? (u & 1u) : 0u;
            u32 first = d->xa_made + g * per_group + (stereo ? u / 2u : u) * 28u;
            s32 old = d->xa_old[side], older = d->xa_older[side];
            if (shift > 12u) shift = 9u;
            for (u32 j = 0; j < 28u; ++j) {
                u32 code = eight ? (u32)group[16u + j * 4u + u] << 8
                                 : ((u32)(group[16u + j * 4u + u / 2u] >> ((u & 1u) * 4u)) & 15u) << 12;
                s32 sample = ((s32)(s16)(u16)code >> shift) + ((old * pos[filter] + older * neg[filter] + 32) >> 6);
                u32 at = ((first + j) & (PS1_XA_MOST - 1u)) * 2u;
                sample = sample < -32768 ? -32768 : sample > 32767 ? 32767 : sample;
                older = old;
                old = sample;
                if (stereo) d->xa[at + side] = (s16)sample;
                else d->xa[at] = d->xa[at + 1u] = (s16)sample;
            }
            d->xa_old[side] = (s16)old;
            d->xa_older[side] = (s16)older;
        }
    }
    d->xa_made += 18u * per_group;
    d->xa_sectors++;
}

static void say(struct ps1_cdrom *d, u32 kind, const u8 *bytes, u32 count) {
    struct ps1_cd_answer *a;
    if (d->queued >= PS1_CD_QUEUE) return;
    a = &d->queue[d->queued++];
    a->kind = (u8)kind;
    a->count = (u8)count;
    for (u32 i = 0; i < count; ++i) a->byte[i] = bytes[i];
}

static void say1(struct ps1_cdrom *d, u32 kind, u32 byte) {
    u8 b = (u8)byte;
    say(d, kind, &b, 1);
}

static void refuse(struct ps1_cdrom *d, u32 why) {
    u8 b[2] = {(u8)(d->stat | STAT_ERROR), (u8)why};
    say(d, 5, b, 2);
}

static void later(struct ps1_cdrom *d, u32 kind, const u8 *bytes, u32 count, u32 wait) {
    d->second.kind = (u8)kind;
    d->second.count = (u8)count;
    for (u32 i = 0; i < count; ++i) d->second.byte[i] = bytes[i];
    d->second_wait = wait;
}

static void later1(struct ps1_cdrom *d, u32 kind, u32 byte, u32 wait) {
    u8 b = (u8)byte;
    later(d, kind, &b, 1, wait);
}

/* The oldest answer waiting becomes the one the processor reads, when the one before is acknowledged. */
static void deliver(struct ps1 *p) {
    struct ps1_cdrom *d = &p->cdrom;
    if (d->irq_flag || !d->queued || d->deliver_wait) return;
    for (u32 i = 0; i < d->queue[0].count; ++i) d->response[i] = d->queue[0].byte[i];
    d->responses = d->queue[0].count;
    d->response_at = 0;
    d->irq_flag = d->queue[0].kind;
    for (u32 i = 1; i < d->queued; ++i) d->queue[i - 1u] = d->queue[i];
    d->queued--;
    if (d->irq_enable & d->irq_flag) ps1_interrupt(p, PS1_IRQ_CDROM);
}

static void time_of(u32 sector, u8 *out) {             /* Minutes, seconds, frames, as the disc writes them. */
    out[0] = (u8)bcd(sector / (60u * 75u));
    out[1] = (u8)bcd((sector / 75u) % 60u);
    out[2] = (u8)bcd(sector % 75u);
}

static void execute(struct ps1 *p) {
    struct ps1_cdrom *d = &p->cdrom;
    u32 command = d->command, disc = p->disc.present, period = (d->mode & 0x80u) ? SECTOR_CYCLES / 2u : SECTOR_CYCLES;
    u8 b[8];
    d->command = NONE;
    d->trail[d->commands++ & 31u] = (u8)command;
    switch (command) {
    case 0x01: say1(d, 3, d->stat); break;                                  /* GetStat */
    case 0x02:                                                              /* SetLoc: minutes, seconds, frames */
        d->target = (plain(d->param[0]) * 60u + plain(d->param[1])) * 75u + plain(d->param[2]);
        d->target = d->target >= 150u ? d->target - 150u : 0u;
        d->target_set = 1;
        say1(d, 3, d->stat);
        break;
    case 0x03:                                                              /* Play (the music's sound: to come) */
        if (!disc) { refuse(d, 0x80); break; }
        if (d->target_set) { d->head = d->target; d->target_set = 0; }
        d->reading = 0;
        d->stat = STAT_MOTOR | STAT_PLAYING;
        say1(d, 3, d->stat);
        break;
    case 0x06: case 0x1b:                                                   /* ReadN, ReadS */
        if (!disc) { refuse(d, 0x80); break; }
        if (d->target_set) { d->head = d->target; d->target_set = 0; }
        d->stat = STAT_MOTOR | STAT_READING;
        d->reading = 1;
        d->read_wait = period + 20000u;
        say1(d, 3, d->stat);
        break;
    case 0x07:                                                              /* MotorOn */
        d->stat |= STAT_MOTOR;
        say1(d, 3, d->stat);
        later1(d, 2, d->stat, 100000u);
        break;
    case 0x08:                                                              /* Stop */
        d->reading = 0;
        say1(d, 3, d->stat);
        d->stat = 0;
        later1(d, 2, d->stat, 400000u);
        break;
    case 0x09: {                                                            /* Pause */
        u32 was = d->reading;
        say1(d, 3, d->stat);
        d->reading = 0;
        d->stat &= ~(STAT_READING | STAT_PLAYING | STAT_SEEKING);
        later1(d, 2, d->stat, was ? period * 2u : 7000u);
        break;
    }
    case 0x0a:                                                              /* Init */
        say1(d, 3, d->stat);
        d->reading = 0;
        d->mode = 0x20u;
        d->stat = disc ? STAT_MOTOR : 0u;
        later1(d, 2, d->stat, 400000u);
        break;
    case 0x0b: d->muted = 1; say1(d, 3, d->stat); break;                   /* Mute */
    case 0x0c: d->muted = 0; say1(d, 3, d->stat); break;                   /* Demute */
    case 0x0d:                                                              /* SetFilter */
        d->file = d->param[0];
        d->channel = d->param[1];
        say1(d, 3, d->stat);
        break;
    case 0x0e: d->mode = d->param[0]; say1(d, 3, d->stat); break;          /* SetMode */
    case 0x0f:                                                              /* GetParam */
        b[0] = (u8)d->stat; b[1] = (u8)d->mode; b[2] = 0; b[3] = (u8)d->file; b[4] = (u8)d->channel;
        say(d, 3, b, 5);
        break;
    case 0x10:                                                              /* GetLocL: the last sector's header */
        if (!d->sectors_read) { refuse(d, 0x80); break; }
        say(d, 3, d->last_header, 8);
        break;
    case 0x11: {                                                            /* GetLocP: where the head is */
        u32 track = 1;
        for (u32 n = 2; n <= p->disc.tracks && n < 100u; ++n) if (d->head >= p->disc.track_start[n]) track = n;
        b[0] = (u8)bcd(track);
        b[1] = 1;
        time_of(d->head - p->disc.track_start[track], b + 2);
        time_of(d->head + 150u, b + 5);
        say(d, 3, b, 8);
        break;
    }
    case 0x12:                                                              /* SetSession */
        say1(d, 3, d->stat);
        later1(d, 2, d->stat, 400000u);
        break;
    case 0x13:                                                              /* GetTN: the first and last tracks */
        if (!disc) { refuse(d, 0x80); break; }
        b[0] = (u8)d->stat; b[1] = 1; b[2] = (u8)bcd(p->disc.tracks);
        say(d, 3, b, 3);
        break;
    case 0x14: {                                                            /* GetTD: where a track begins (0: the end) */
        u32 track = plain(d->param[0]), at;
        if (!disc) { refuse(d, 0x80); break; }
        if (track > p->disc.tracks) { refuse(d, 0x10); break; }
        at = (track ? p->disc.track_start[track] : p->disc.sectors) + 150u;
        b[0] = (u8)d->stat;
        b[1] = (u8)bcd(at / (60u * 75u));
        b[2] = (u8)bcd((at / 75u) % 60u);
        say(d, 3, b, 3);
        break;
    }
    case 0x15: case 0x16:                                                   /* SeekL, SeekP */
        if (!disc) { refuse(d, 0x80); break; }
        d->reading = 0;
        d->stat = STAT_MOTOR | STAT_SEEKING;
        say1(d, 3, d->stat);
        if (d->target_set) { d->head = d->target; d->target_set = 0; }
        d->stat = STAT_MOTOR;
        later1(d, 2, d->stat, 60000u);
        break;
    case 0x19:                                                              /* Test: 0x20 the controller's date */
        if (d->param[0] == 0x20u) {
            b[0] = 0x94; b[1] = 0x09; b[2] = 0x19; b[3] = 0xc0;
            say(d, 3, b, 4);
        } else {
            say1(d, 3, d->stat);
        }
        break;
    case 0x1a:                                                              /* GetID: what disc this is */
        say1(d, 3, d->stat);
        if (!disc) {
            b[0] = 0x08; b[1] = 0x40; b[2] = b[3] = b[4] = b[5] = b[6] = b[7] = 0;
            later(d, 5, b, 8, 60000u);
        } else {
            b[0] = (u8)d->stat; b[1] = 0x00; b[2] = 0x20; b[3] = 0x00;
            b[4] = 'S'; b[5] = 'C'; b[6] = 'E'; b[7] = p->disc.region ? p->disc.region : (u8)'A';
            later(d, 2, b, 8, 60000u);
        }
        break;
    case 0x1e:                                                              /* ReadTOC */
        if (!disc) { refuse(d, 0x80); break; }
        say1(d, 3, d->stat);
        later1(d, 2, d->stat, 400000u);
        break;
    default: refuse(d, 0x40); break;
    }
    d->params = 0;
}

/* The next sector under the head. */
static void sector(struct ps1 *p) {
    struct ps1_cdrom *d = &p->cdrom;
    u32 period = (d->mode & 0x80u) ? SECTOR_CYCLES / 2u : SECTOR_CYCLES;
    if (d->irq_flag || d->queued) {                     /* The one before is not taken yet: a little later. */
        d->read_wait = 4000u;
        return;
    }
    d->read_wait = period;
    if (!p->disc.read || d->head >= p->disc.sectors || !p->disc.read(p->disc.host, d->head, d->sector)) {
        d->reading = 0;
        d->stat &= ~STAT_READING;
        refuse(d, 0x04);
        return;
    }
    d->head++;
    d->sectors_read++;
    for (u32 i = 0; i < 8u; ++i) d->last_header[i] = d->sector[12u + i];
    /* A sound sector of a film or of streamed music: taken by the drive itself, not given to the game, and played. */
    if ((d->mode & 0x40u) && d->sector[15] == 2u && (d->sector[18] & 0x44u) == 0x44u) {
        if (!(d->mode & 0x08u) || (d->sector[16] == d->file && d->sector[17] == d->channel)) xa_decode(d);
        return;
    }
    d->sector_fresh = 1;
    say1(d, 1, d->stat);
}

void ps1_cdrom_advance(struct ps1 *p, u32 cycles) {
    struct ps1_cdrom *d = &p->cdrom;
    if (d->deliver_wait) d->deliver_wait = d->deliver_wait > cycles ? d->deliver_wait - cycles : 0u;
    if (d->command != NONE) {
        if (d->command_wait > cycles) d->command_wait -= cycles;
        else execute(p);
    }
    if (d->second_wait) {
        if (d->second_wait > cycles) d->second_wait -= cycles;
        else {
            d->second_wait = 0;
            say(d, d->second.kind, d->second.byte, d->second.count);
        }
    }
    if (d->reading) {
        if (d->read_wait > cycles) d->read_wait -= cycles;
        else sector(p);
    }
    deliver(p);
}

u32 ps1_cdrom_next(const struct ps1 *p) {
    const struct ps1_cdrom *d = &p->cdrom;
    u32 best = 0xffffffffu;
    if (d->command != NONE && d->command_wait < best) best = d->command_wait;
    if (d->second_wait && d->second_wait < best) best = d->second_wait;
    if (d->reading && d->read_wait < best) best = d->read_wait;
    if (d->deliver_wait && d->queued && d->deliver_wait < best) best = d->deliver_wait;
    return best ? best : 1u;
}

u32 ps1_cdrom_data(struct ps1 *p) {
    struct ps1_cdrom *d = &p->cdrom;
    return d->data_at < d->data_size ? d->data[d->data_at++] : 0u;
}

#ifdef PS1_TRACE_CD
/* For the trials on the PC only (essais/essai_lecteur.py): the last 8192 reads and writes of the ports, each as four
 * words: the cycle, (written << 8) | (choice << 4) | port, the value, the instruction. */
u32 ps1_cd_trace[8192u * 4u], ps1_cd_traced;
extern u32 ps1_trace_pc;
static u32 traced(struct ps1 *p, u32 port, u32 written, u32 value) {
    u32 *at = &ps1_cd_trace[(ps1_cd_traced++ & 8191u) * 4u];
    at[0] = p->cpu.cycles;
    at[1] = (written << 8) | (p->cdrom.index << 4) | (port & 3u);
    at[2] = value;
    at[3] = ps1_trace_pc;
    return value;
}
#define TRACED(port, written, value) traced(p, (port), (written), (value))
#else
#define TRACED(port, written, value) (value)
#endif

static u32 cd_read(struct ps1 *p, u32 port);
u32 ps1_cdrom_read(struct ps1 *p, u32 port) { return TRACED(port, 0u, cd_read(p, port)); }

static u32 cd_read(struct ps1 *p, u32 port) {
    struct ps1_cdrom *d = &p->cdrom;
    ps1_sync(p);
    switch (port & 3u) {
    case 0:
        return d->index | (d->params ? 0u : 0x08u) | (d->params < 16u ? 0x10u : 0u) | (d->response_at < d->responses ? 0x20u : 0u)
             | (d->data_at < d->data_size ? 0x40u : 0u) | (d->command != NONE ? 0x80u : 0u);
    case 1: return d->response_at < d->responses ? d->response[d->response_at++] : 0u;
    case 2: return ps1_cdrom_data(p);
    default: return ((d->index & 1u) ? d->irq_flag : d->irq_enable) | 0xe0u;
    }
}

void ps1_cdrom_write(struct ps1 *p, u32 port, u32 value) {
    struct ps1_cdrom *d = &p->cdrom;
    ps1_sync(p);
    value &= 0xffu;
    (void)TRACED(port, 1u, value);
    switch (port & 3u) {
    case 0: d->index = value & 3u; return;
    case 1:
        if (d->index == 0u) {
            d->command = value;
            d->command_wait = FIRST_ANSWER;
            ps1_soon(p);
        } else if (d->index == 3u) {
            d->volume_next[2] = (u8)value;              /* Right to right. */
        }
        return;
    case 2:
        if (d->index == 0u) {
            if (d->params < 16u) d->param[d->params++] = (u8)value;
        } else if (d->index == 1u) {
            d->irq_enable = value & 0x1fu;
        } else {
            d->volume_next[d->index == 2u ? 0u : 3u] = (u8)value;     /* Left to left; right to left. */
        }
        return;
    default:
        if (d->index == 0u) {                           /* Bit 7: the sector's data, for the processor to take. */
            if (!(value & 0x80u)) {
                d->data_size = d->data_at = 0;
            } else if (d->data_at >= d->data_size && d->sector_fresh) {
                u32 whole = d->mode & 0x20u, from = whole ? 12u : 24u;
                d->data_size = whole ? 2340u : 2048u;
                for (u32 i = 0; i < d->data_size; ++i) d->data[i] = d->sector[from + i];
                d->data_at = 0;
                d->sector_fresh = 0;
            }
        } else if (d->index == 2u) {
            d->volume_next[1] = (u8)value;              /* Left to right. */
        } else if (d->index == 3u) {                    /* The volumes applied; bit 0: the XA sound silent. */
            if (value & 0x20u) for (u32 k = 0; k < 4u; ++k) d->volume[k] = d->volume_next[k];
            d->xa_muted = value & 1u;
        } else if (d->index == 1u) {                    /* The interrupt is acknowledged: the next may come. */
            if (value & 0x40u) d->params = 0;
            if (d->irq_flag && (value & 7u)) {
                d->irq_flag &= ~(value & 0x1fu);
                if (!d->irq_flag) {
                    d->deliver_wait = 2000u;
                    ps1_soon(p);
                }
            }
        }
        return;
    }
}
