/* PS1.XOA: a PlayStation emulator for XenonOS, written from nothing (GPL-2.0, as XNES and XSNES).
 * 16 December 2026, the user's "commence à écrire un émulateur de PlayStation 1".
 *
 * This file: the machine as the pieces see it. The processor (cpu.c: a MIPS R3000A, interpreted), its geometry
 * engine (gte.c), its memory and the ports of its devices (bus.c), the interrupts' clock, the scanlines and the
 * three timers (machine.c), the transfers (dma.c), the picture's chip (gpu.c), the disc drive (cdrom.c), the pads
 * (sio.c), the film decoder (mdec.c). The PlayStation is little-endian and the Xbox 360 is not: every word of the
 * machine's memory is kept as its bytes, low byte first, and read through the helpers below. The picture's memory is
 * the host's own words.
 *
 * No game and no BIOS is part of this program: the BIOS is the user's own file, read from the key. */
#ifndef PS1_H
#define PS1_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed char s8;
typedef short s16;
typedef int s32;
typedef unsigned long long u64;
typedef long long s64;

#define PS1_RAM_BYTES 0x200000u         /* 2 MiB, seen four times in its 8 MiB. */
#define PS1_BIOS_BYTES 0x80000u         /* 512 KiB. */
#define PS1_SCRATCH_BYTES 0x400u
#define PS1_IO_BYTES 0x2000u            /* 0x1F801000 to 0x1F802FFF. */
#define PS1_VRAM_WORDS (1024u * 512u)   /* The picture's memory: 1024 by 512 points of 16 bits. */
#define PS1_SOUND_BYTES 0x80000u        /* The sound chip's memory: 512 KiB. */
#define PS1_CARD_BYTES 0x20000u         /* A memory card: 1024 sectors of 128 bytes (16 blocks of 8 KiB). */
#define PS1_CARD_SECTOR 128u

/* A word of the machine at p, low byte first, whatever the processor this runs on. */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
static inline u32 le32(const u8 *p) { u32 v; __builtin_memcpy(&v, p, 4); return __builtin_bswap32(v); }
static inline u16 le16(const u8 *p) { u16 v; __builtin_memcpy(&v, p, 2); return __builtin_bswap16(v); }
static inline void put32(u8 *p, u32 v) { v = __builtin_bswap32(v); __builtin_memcpy(p, &v, 4); }
static inline void put16(u8 *p, u16 v) { v = __builtin_bswap16(v); __builtin_memcpy(p, &v, 2); }
#else
static inline u32 le32(const u8 *p) { u32 v; __builtin_memcpy(&v, p, 4); return v; }
static inline u16 le16(const u8 *p) { u16 v; __builtin_memcpy(&v, p, 2); return v; }
static inline void put32(u8 *p, u32 v) { __builtin_memcpy(p, &v, 4); }
static inline void put16(u8 *p, u16 v) { __builtin_memcpy(p, &v, 2); }
#endif

/* The processor's exceptions (the code its register CAUSE says). */
enum { PS1_INT = 0, PS1_ADEL = 4, PS1_ADES = 5, PS1_IBE = 6, PS1_DBE = 7, PS1_SYSCALL = 8, PS1_BREAK = 9, PS1_RI = 10,
       PS1_CPU = 11, PS1_OVERFLOW = 12 };
/* Coprocessor 0's registers used here. */
enum { COP0_BPC = 3, COP0_BDA = 5, COP0_JUMPDEST = 6, COP0_DCIC = 7, COP0_BADVADDR = 8, COP0_BDAM = 9, COP0_BPCM = 11,
       COP0_SR = 12, COP0_CAUSE = 13, COP0_EPC = 14, COP0_PRID = 15 };
/* The interrupts' lines (bits of I_STAT). */
enum { PS1_IRQ_VBLANK = 0, PS1_IRQ_GPU = 1, PS1_IRQ_CDROM = 2, PS1_IRQ_DMA = 3, PS1_IRQ_TIMER0 = 4, PS1_IRQ_TIMER1 = 5,
       PS1_IRQ_TIMER2 = 6, PS1_IRQ_PAD = 7, PS1_IRQ_SIO = 8, PS1_IRQ_SPU = 9 };

struct ps1_cpu {
    u32 r[32];                          /* r[0] is always 0. */
    u32 hi, lo;
    u32 pc, next_pc;                    /* The instruction to run, and the one after it (a branch changes the second). */
    u32 at;                             /* The instruction being run: where it is. */
    u32 cop0[32];
    /* A load reaches its register one instruction late: the one loaded by the instruction before, to put in place
     * once this one has read its registers. */
    u32 load_reg, load_value;
    u32 branch, slot;                   /* This instruction is a jump or a branch; it runs in the slot after one. */
    u32 cop2d[32], cop2c[32];           /* Coprocessor 2 (gte.c): its data, its settings. */
    u32 gte_flag, gte_commands;
    u32 cycles;                         /* Run so far, two for an instruction. */
    u32 end;                            /* Where this run stops; a device brings it nearer when the schedule changes. */
    u32 stopped;                        /* A test's end (a write to the POST port), or 0. */
    /* The translated processor (rec.c, 17 December 2026): a device brought the run's end to now (ps1_soon), and
     * what the translated code reads after reaching a device: it must give the hand back after this instruction
     * (an interrupt asked and let through, the run's end reached, a test's end, its own code written over). */
    u32 soon, rec_exit;
    /* The user's "La vitesse d'abord" (18 December 2026): a loop that waits without changing anything is not turned
     * until the next event (cpu.c, ps1_spin_loop and ps1_spin): the branch of the last such turn, a port read since
     * (it may change something), the run's real end while the translated processor lets cpu.c run one instruction
     * (`stepping`), and what was skipped: turns, and cycles (for the journal). */
    u32 spin_b, io_seen, stepping, step_end;
    u32 spins, spun;
};

struct ps1_timer {
    u32 value, mode, target;
    u32 fraction;                       /* Of its clock, not yet a count. */
    u32 fired;                          /* Asked once already (a mode that asks once). */
    u32 held;                           /* Waiting for a blank, or stopped. */
};

struct ps1_dma {
    struct { u32 madr, bcr, chcr; } channel[7];
    u32 dpcr, dicr;
};

/* The picture's chip. Its memory is the caller's (PS1_VRAM_WORDS words, the host's own byte order). */
struct ps1_gpu {
    u16 *vram;
    u32 status;                         /* GPUSTAT's kept bits. */
    u32 read;                           /* What GPUREAD says outside a transfer. */
    u32 fifo[16], fifo_used, fifo_need; /* A command's words, as they come. */
    u32 poly, poly_color, poly_xy;      /* Inside a line of several points (1 flat, 2 shaded): its last point. */
    u32 loading, storing;               /* A picture coming from the processor; one going to it. */
    u32 image_x, image_y, image_w, image_h, image_col, image_row;
    s32 draw_x1, draw_y1, draw_x2, draw_y2;     /* The drawing area, its last point included. */
    s32 offset_x, offset_y;
    u32 window_and_x, window_or_x, window_and_y, window_or_y;   /* The texture window, as two masks a way. */
    u32 e2, e3, e4, e5;                 /* The settings as written, for GP1(10h). */
    u32 flip_x, flip_y;
    u32 mask_set, mask_check;           /* 0x8000 or 0. */
    u32 display_x, display_y, range_h1, range_h2, range_v1, range_v2;
    u32 field;                          /* Interlaced: which lines are being shown. */
    u32 drawn;                          /* Primitives drawn (for the trials and the journal). */
    /* The texture being read: its page, its colours' table, their depth. */
    u32 page_x, page_y, depth, clut;
    /* The picture drawn by several threads (port/PS1): a copy of this state draws only the lines y with
     * y % bands == band (bands 0: every line). The machine's own, `defer` on, draws nothing: it keeps the words
     * that draw in `queue` (`queued` of `queue_most`), and what they may draw (`dirty`); copies replay them
     * (ps1_gpu_replay). Before what reads the picture or must see it whole (a copy inside it, a picture to or from
     * the processor, a texture read where kept words draw), `flush(host)` has them drawn. */
    u32 band, bands;
    u32 defer, *queue, queued, queue_most;
    u32 dirty;
    s32 dirty_x1, dirty_y1, dirty_x2, dirty_y2;
    void (*flush)(void *host);
    void *host;
};

struct ps1_disc {
    u32 present;
    u32 sectors;                        /* Its length. */
    u32 tracks;                         /* 1 to 99. */
    u32 track_start[100];               /* Where each begins (sectors from the start of the data); [0]: unused. */
    u8 track_audio[100];
    u8 region;                          /* 'A' America, 'E' Europe, 'I' Japan; 0: not a PlayStation disc. */
    void *host;
    /* One whole sector (2352 bytes, with its header) at `lba`, counted from the start of the first track. */
    u32 (*read)(void *host, u32 lba, u8 *sector);
};

#define PS1_CD_QUEUE 4
struct ps1_cd_answer { u8 kind, count, byte[8]; };       /* An interrupt's number (1 to 5) and what it says. */
#define PS1_XA_MOST 16384u                      /* Frames of the disc's sound kept: 0.43 s at 37 800 a second. */
struct ps1_cdrom {
    u32 index;
    u8 param[16];
    u32 params;
    u8 response[16];
    u32 responses, response_at;
    u32 irq_enable, irq_flag;
    u32 stat, mode, file, channel;
    u32 target, target_set;             /* SetLoc's sector, not yet gone to. */
    u32 head;                           /* The sector to read next. */
    u32 command, command_wait;          /* The command waiting for its first answer (0x100: none). */
    struct ps1_cd_answer second;        /* Its second answer to come, */
    u32 second_wait;                    /* and when (0: none). */
    u32 reading, read_wait;
    u32 deliver_wait;                   /* A pause between an acknowledgement and the next answer. */
    struct ps1_cd_answer queue[PS1_CD_QUEUE];
    u32 queued;
    u8 sector[2352];                    /* The last one read; */
    u8 last_header[8];
    u32 sector_fresh;
    u8 data[2352];                      /* the one the processor is taking. */
    u32 data_size, data_at;
    u32 muted;
    /* The sound of the disc's XA sectors (cdrom.c): decoded at their own rate (37 800 or 18 900 frames a second),
     * left then right, round, for the sound chip (spu.c); the decoder's two samples before, each side; how loud
     * each side of the disc goes into each side of the chip (0x80: whole; then those written, until applied). */
    s16 xa[PS1_XA_MOST * 2u];
    u32 xa_made, xa_taken, xa_rate, xa_sectors;
    s16 xa_old[2], xa_older[2];
    u8 volume[4], volume_next[4];       /* Left to left, left to right, right to right, right to left. */
    u32 xa_muted;
    u32 sectors_read, commands;         /* For the trials and the journal: counts, */
    u8 trail[32];                       /* and the last commands done (the newest at trail[(commands - 1) & 31]). */
};

struct ps1_sio {
    u32 mode, ctrl, baud, stat;
    u32 rx, rx_ready;
    u32 step, device;                   /* Where the exchange is; with what (1: a pad, 2: a memory card). */
    u32 ack_wait;
    u32 buttons[2];                     /* Each pad's sixteen buttons, 1 when held. */
    u32 plugged[2];
    /* The memory cards (sio.c; the user's "il faut créer le système de carte mémoire", 18 December 2026): each
     * socket's PS1_CARD_BYTES, the caller's (0: no card there); the flag a card answers first (bit 3: not written to
     * since the machine started); the exchange's command ('R', 'W' or 'S'), its sector, the byte that came before,
     * the checksum so far; a sector being written, kept until the exchange's end says it came whole; the sectors
     * written since the start (the port keeps a card written to). */
    u8 *card[2];
    u32 card_flag[2];
    u32 command, sector, previous, sum;
    u8 incoming[PS1_CARD_SECTOR];
    u32 written;
};

#define PS1_VOICES 24u
#define PS1_SPU_OUT 4096u                       /* Frames of sound kept until taken: 93 ms. */
struct ps1_voice {                      /* (spu.c) */
    u32 address;                        /* The block it reads, in 8-byte units. */
    u32 repeat;                         /* Where its loop goes back, in 8-byte units. */
    u32 counter;                        /* How far in its block: 4096 a sample. */
    u32 left;                           /* Samples until its block is done. */
    u8 flags;                           /* Its block's second byte. */
    u8 read;                            /* Its block started. */
    u8 ignore_loop;                     /* Its repeat address written since the key on. */
    u8 phase;                           /* Its envelope's: off, attack, decay, sustain, release. */
    u8 env_down, env_exp, env_rate;     /* The phase's way, whether exponential, its rate. */
    s32 level, target;                  /* Its volume now (0 to 0x7FFF), and where the phase ends. */
    u32 env_counter, env_inc;           /* A step when the counter reaches 0x8000. */
    s32 env_step;
    s16 decoded[31];                    /* Its block's 28 samples, after the 3 last of the block before. */
    s16 older, old;                     /* The two samples before, for the decoder's filter. */
};

struct ps1_spu {
    u8 *ram;                            /* PS1_SOUND_BYTES, the caller's. */
    u16 reg[0x200];
    u32 address;                        /* Where the next word of a transfer goes. */
    struct ps1_voice voice[PS1_VOICES];
    u32 endx;                           /* The voices that went past a loop's end since their key on. */
    u32 irq_flag;
    u32 units;                          /* Cycles not yet a sample. */
    s16 out[PS1_SPU_OUT * 2u];          /* The sound made: 44 100 frames a second, left then right, round. */
    u16 kept[50];                       /* Each volume's last fixed value (24 voices, then the main volume). */
    u32 cd_phase;                       /* The disc's sound brought to 44 100 a second: how far between two of its */
    s32 cd_a[2], cd_b[2];               /* frames, the one before and the one after (spu.c). */
    u32 rv_place, rv_odd;               /* The echo (spu.c): where it is in its work area; every other frame, */
    s32 rv_in[2], rv_out[2];            /* what came in the frame before, what it gives (left, right). */
    u32 made, taken;                    /* Frames made and taken since the start (ps1_spu_take). */
};

/* The film decoder (mdec.c; 18 December 2026, the user's "continue le travail sur l'émulateur PS1 (la vidéo etc)"):
 * all it holds, kept with the machine (state.c), no pointer. */
#define PS1_MDEC_IN 32u                         /* Its FIFO in, words (a power of two). */
#define PS1_MDEC_OUT 1024u                      /* Decoded words waiting (a power of two; 4 macroblocks of 24 bits). */
struct ps1_mdec {
    u32 control;                        /* Bits 30 and 29 as last written: transfers 0 (in) and 1 (out) let run. */
    u32 command;                        /* The last command's word. */
    u32 remaining;                      /* Its parameter words not yet taken by the decoder. */
    u32 count;                          /* The status' bits 15-0: set by a command, one less a parameter word. */
    u32 in[PS1_MDEC_IN], in_head, in_count;     /* Words come, not yet taken. */
    u32 table_at;                       /* Commands 2 and 3: the table's next byte or halfword. */
    u8 quant[128];                      /* The luminance's quantisation table, then the colour's (in zigzag order). */
    s16 scale[64];                      /* The scale table's values, their upper 13 bits (each / 8, rounded down). */
    u32 fast;                           /* That table is the standard one: the transform's shorter sums (mdec.c). */
    /* The macroblock being decoded: its next block (the status' numbers: 4 Cr, 5 Cb, 0-3 Y1-Y4; in monochrome 4);
     * in a block: the place of its last value (zigzag order), its scale, its first halfword come; its values at
     * v + 8 u (v the frequency across, u down), and for each column v a bit for each row with a value. */
    u32 block, k, q_scale, inside;
    s16 coef[64];
    u8 rows[8];
    s16 cr[64];                         /* Cr transformed, until Cb comes; then what each of their 64 points adds to */
    s16 add_r[64], add_g[64], add_b[64];        /* red, green and blue. */
    /* Decoded words, macroblock after macroblock, each in the order of its rows of points (the one being made written
     * after them); each one's depth; the words taken from the first. */
    u32 out[PS1_MDEC_OUT], out_head, out_count;
    u8 kinds[256];
    u32 kind_head, kind_count, taken;
    /* Transfers 0 and 1 under way: on, words left, where they are; where the last transfer in started, its words (the
     * trials' way to find a film's data); blocks decoded since the start (the trials, the journal). */
    u32 dma_on[2], dma_left[2], dma_at[2];
    u32 in_from, in_words;
    u32 blocks;
};

struct ps1 {
    struct ps1_cpu cpu;
    u8 *ram, *bios;                     /* PS1_RAM_BYTES, PS1_BIOS_BYTES: the caller's. */
    u8 scratch[PS1_SCRATCH_BYTES];
    u8 io[PS1_IO_BYTES];                /* What was last written to each port (those without a device yet). */
    u32 i_stat, i_mask;                 /* The interrupts asked for; those let through. */
    u32 cache_control, ram_size;
    u32 post;                           /* The last byte written to the POST port (0x1F802041). */
    u32 post_stops;                     /* A write there ends the run (the trials' way to say they are done). */
    u32 unknown_reads, unknown_writes;  /* Ports nothing answers yet: counted, for the work to come. */
    u32 unknown_last;                   /* The last such port. */
    char tty[512];                      /* What the BIOS or a program printed, for the trials and the journal. */
    u32 tty_used, tty_total;
    /* Time: the devices are brought up to the processor's cycles when one is read, and when one's moment comes. */
    u32 synced;
    u32 line_units, line, frame, in_vblank;
    struct ps1_timer timer[3];
    struct ps1_dma dma;
    struct ps1_gpu gpu;
    struct ps1_cdrom cdrom;
    struct ps1_disc disc;
    struct ps1_sio sio;
    struct ps1_spu spu;
    struct ps1_mdec mdec;
    /* rec.c: the processor translated to the host's (0: interpreted, cpu.c); the main memory's words that are
     * translated code (a byte each), for the transfers that write the memory (PS1_WROTE). */
    struct ps1_rec *rec;
    u8 *code_words;
    u32 spin_off;                       /* 1: every loop turned, as before (the trials compare both). */
};

/* machine.c: the whole machine. */
void ps1_start(struct ps1 *p, u8 *ram, u8 *bios, u16 *vram, u8 *sound);
void ps1_reset(struct ps1 *p);
/* Runs until the picture's next vertical blank (one frame), or a test's end. Returns 0 when a test ended. */
u32 ps1_run_frame(struct ps1 *p);
/* Runs about `cycles` (for the trials). */
void ps1_run(struct ps1 *p, u32 cycles);
/* Brings the devices up to the processor's cycles. */
void ps1_sync(struct ps1 *p);
/* A device's schedule changed: the processor's run ends after this instruction, and the schedule is read again. */
static inline void ps1_soon(struct ps1 *p) { p->cpu.end = p->cpu.cycles; p->cpu.soon = 1; }
/* A device asks for an interrupt. */
void ps1_interrupt(struct ps1 *p, u32 line);
void ps1_interrupt_lines(struct ps1 *p);
u32 ps1_timer_read(struct ps1 *p, u32 address);
void ps1_timer_write(struct ps1 *p, u32 address, u32 value);
/* Called by the BIOS's printing routine: a character. */
void ps1_tty(struct ps1 *p, u32 character);
/* A program put straight in memory (a PS-EXE file, 2048 bytes of header then its code). Returns 1 when taken. */
u32 ps1_load_exe(struct ps1 *p, const u8 *file, u32 bytes);

/* rec.c: the processor translated to the host's own (the console's PowerPC; on the PC, a model of it, ppc_sim.c),
 * doing exactly what cpu.c does, cycle for cycle. `memory`: what it may use (its code, the table of its blocks),
 * 4 MiB at least, 128-byte aligned. Returns 1 when it is ready; ps1_run_frame and ps1_run then use it. */
struct ps1_rec;
u32 ps1_rec_start(struct ps1 *p, u8 *memory, u32 bytes);
void ps1_rec_run(struct ps1 *p, u32 cycles);
/* A word of the main memory written by something else than the processor (a transfer): its translated code goes. */
void ps1_rec_written(struct ps1 *p, u32 address);
#define PS1_WROTE(p, address) \
    do { if ((p)->code_words && (p)->code_words[((address) & (PS1_RAM_BYTES - 1u)) >> 2]) ps1_rec_written((p), (address)); } while (0)
/* What it did, for the journal: blocks translated, words of code made, times all was let go, instructions run
 * by the interpreter instead (cpu.c), entries into the translated code, pages whose code was written over. */
void ps1_rec_counts(const struct ps1 *p, u32 out[6]);
/* Every translation forgotten (a machine taken up from a state: its memory is another one). */
void ps1_rec_forget(struct ps1 *p);

/* For the program's measures (PS1.XOA, on the console): its clock (0: none, as in the trials on the PC), and what
 * was spent where, in its ticks: the translated code, the interpreter, translating, the devices brought up to date
 * between two runs of the processor, the sound chip (within those, or within the processor's runs), the geometry
 * engine (within the translated code), the film decoder (within the processor's runs: its ports, its transfers). */
enum { PS1_SPENT_REC, PS1_SPENT_INTERP, PS1_SPENT_COMPILE, PS1_SPENT_DEVICES, PS1_SPENT_SOUND, PS1_SPENT_GTE, PS1_SPENT_MDEC,
       PS1_SPENT_N };
extern u32 (*ps1_clock)(void);
extern u32 ps1_spent[PS1_SPENT_N];
#define PS1_TIMED(k, stmt) \
    do { if (ps1_clock) { u32 spent_from_ = ps1_clock(); stmt; ps1_spent[k] += ps1_clock() - spent_from_; } else { stmt; } } while (0)

/* bus.c: the machine's memory and ports. `address` is the processor's. */
void ps1_bus_start(struct ps1 *p, u8 *ram, u8 *bios);
u32 ps1_read8(struct ps1 *p, u32 address);
u32 ps1_read16(struct ps1 *p, u32 address);
u32 ps1_read32(struct ps1 *p, u32 address);
void ps1_write8(struct ps1 *p, u32 address, u32 value);
void ps1_write16(struct ps1 *p, u32 address, u32 value);
void ps1_write32(struct ps1 *p, u32 address, u32 value);

/* cpu.c */
void ps1_cpu_reset(struct ps1 *p);
/* Runs until `cycles` more have passed (two an instruction), a device ended the run, or a test ended. */
void ps1_cpu_run(struct ps1 *p, u32 cycles);
/* A program put straight in memory: where it starts, its global pointer, its stack. */
void ps1_cpu_start_at(struct ps1 *p, u32 pc, u32 gp, u32 sp);
/* Whether the instructions from `t` to the branch `b` (back to t) and its slot only wait (cpu.c explains); and, at
 * the end of one of their turns (the branch taken, its slot run, at `now` cycles), the cycles where the processor
 * goes on: `limit` when the turn may be the last until the next event, else `now`. */
u32 ps1_spin_loop(const struct ps1 *p, u32 b, u32 t);
u32 ps1_spin(struct ps1 *p, u32 b, u32 now, u32 limit);

/* gte.c: the geometry engine (coprocessor 2). */
void ps1_gte_start(void);
void ps1_gte_command(struct ps1_cpu *c, u32 instruction);
u32 ps1_gte_data(struct ps1_cpu *c, u32 reg);
void ps1_gte_set_data(struct ps1_cpu *c, u32 reg, u32 value);
u32 ps1_gte_control(struct ps1_cpu *c, u32 reg);
void ps1_gte_set_control(struct ps1_cpu *c, u32 reg, u32 value);

/* dma.c: the transfers between the memory and the devices. */
void ps1_dma_reset(struct ps1 *p);
u32 ps1_dma_read(struct ps1 *p, u32 address);
void ps1_dma_write(struct ps1 *p, u32 address, u32 value, u32 mask);
/* A transfer's words all moved: its control and count as the chip leaves them, its interrupt's flag. */
void ps1_dma_end(struct ps1 *p, u32 n);

/* mdec.c: the film decoder. */
void ps1_mdec_reset(struct ps1 *p);
u32 ps1_mdec_read(struct ps1 *p);                       /* 0x1F801820 read: a decoded word (0 when none). */
void ps1_mdec_write(struct ps1 *p, u32 word);           /* 0x1F801820 written: a command or a parameter. */
u32 ps1_mdec_status(const struct ps1 *p);               /* 0x1F801824 read. */
void ps1_mdec_control(struct ps1 *p, u32 value);        /* 0x1F801824 written. */
void ps1_mdec_dma(struct ps1 *p, u32 n);                /* Transfer 0 (in) or 1 (out) started (dma.c). */
/* Its address (`reg` 0) or count (`reg` 4) written while it is under way (dma.c): by blocks, it goes on from them. */
void ps1_mdec_dma_set(struct ps1 *p, u32 n, u32 reg);
/* For the trials: the inverse transform alone, with the scale table given: 64 values (across + 8 down), 64 points. */
void ps1_mdec_idct(const struct ps1 *p, const s32 *in, s32 *out);

/* gpu.c */
void ps1_gpu_reset(struct ps1 *p);
void ps1_gpu_gp0(struct ps1 *p, u32 word);
void ps1_gpu_gp1(struct ps1 *p, u32 word);
u32 ps1_gpu_read(struct ps1 *p);
/* The picture drawn by several threads (struct ps1_gpu): words kept, drawn now by a copy of the state. */
void ps1_gpu_replay(struct ps1_gpu *g, const u32 *words, u32 count);
void ps1_gpu_flush(struct ps1 *p);       /* What is kept, drawn now (the picture is about to be shown). */
/* The machine's state as it is now, for a copy that draws the lines `band` of `bands`. */
void ps1_gpu_band(const struct ps1 *p, struct ps1_gpu *copy, u32 band, u32 bands);
u32 ps1_gpu_status(struct ps1 *p);
/* What the screen shows: where in the picture's memory, how large, whether as 24-bit colours. */
void ps1_gpu_display(const struct ps1 *p, u32 *x, u32 *y, u32 *w, u32 *h, u32 *deep);

/* cdrom.c */
void ps1_spu_reset(struct ps1 *p);
void ps1_spu_advance(struct ps1 *p, u32 cycles);
u32 ps1_spu_read(struct ps1 *p, u32 address);
void ps1_spu_write(struct ps1 *p, u32 address, u32 value);
void ps1_spu_transfer(struct ps1 *p, u8 *ram_word, u32 to_sound);
/* The sound made since the last call, `most` frames at most (left, right, 16 bits each), the oldest first; when more
 * than PS1_SPU_OUT frames waited, the oldest are lost. The frames given. */
u32 ps1_spu_take(struct ps1 *p, s16 *out, u32 most);
void ps1_cdrom_reset(struct ps1 *p);
u32 ps1_cdrom_read(struct ps1 *p, u32 port);
void ps1_cdrom_write(struct ps1 *p, u32 port, u32 value);
void ps1_cdrom_advance(struct ps1 *p, u32 cycles);
u32 ps1_cdrom_next(const struct ps1 *p);
u32 ps1_cdrom_data(struct ps1 *p);              /* A byte of the sector being taken. */

/* sio.c: the pads' port. */
void ps1_sio_reset(struct ps1 *p);
/* A card as the machine's own formatting leaves it: no file on it. */
void ps1_card_format(u8 *card);
u32 ps1_sio_read(struct ps1 *p, u32 address);
void ps1_sio_write(struct ps1 *p, u32 address, u32 value);
void ps1_sio_advance(struct ps1 *p, u32 cycles);
u32 ps1_sio_next(const struct ps1 *p);

/* state.c: the whole machine kept, to be taken up later where it was (the user's "le système de reprise comme pour
 * NES et SNES", 18 December 2026): its state, its main memory, its picture's and its sound's, packed. What is kept
 * must be whole: the picture's words kept for later drawn first (ps1_gpu_flush, and their drawing waited for). The
 * memory cards are not in it: they are kept apart, as a cartridge's battery memory. `table`: PS1_STATE_TABLE words
 * of the caller's, for the packing. The bytes written in `out`, or 0 when they do not fit in `room`. */
#define PS1_STATE_TABLE 65536u
u32 ps1_state_save(const struct ps1 *p, u8 *out, u32 room, u32 *table);
/* Taken up from `in` (`bytes`): 1; or 0 when it is not a state of this machine, of this version and of this disc,
 * whole (then the machine's memories may be written over in part: the caller starts it again, ps1_reset). What the
 * caller gave the machine stays as it is (its memories, the disc, the pads, the cards, the recompiler, the picture's
 * queue); every translation is forgotten. */
u32 ps1_state_load(struct ps1 *p, const u8 *in, u32 bytes);
/* The packing alone (for the trials): `n` bytes of `in` into `out`; the bytes written, or 0 when over `room`. */
u32 ps1_pack(const u8 *in, u32 n, u8 *out, u32 room, u32 *table);
/* And back: the bytes made (at most `room`), or 0xFFFFFFFF when `in` is not a packing. */
u32 ps1_unpack(const u8 *in, u32 n, u8 *out, u32 room);

/* The pad's buttons, in its own order (bit n of ps1.sio.buttons[]). */
enum { PS1_PAD_SELECT = 0, PS1_PAD_L3, PS1_PAD_R3, PS1_PAD_START, PS1_PAD_UP, PS1_PAD_RIGHT, PS1_PAD_DOWN, PS1_PAD_LEFT,
       PS1_PAD_L2, PS1_PAD_R2, PS1_PAD_L1, PS1_PAD_R1, PS1_PAD_TRIANGLE, PS1_PAD_CIRCLE, PS1_PAD_CROSS, PS1_PAD_SQUARE };

#endif
