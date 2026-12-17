/* MD.XOA: the Mega Drive's sound, in the place of Mednafen's md/sound.cpp (whose YM2612, PSG and sound buffers are
 * LGPL-2.1+): the YM2612 by ymfm (Aaron Giles, BSD-3-Clause), the SN76489 by CrabEmu (Lawrence Sebald, GPL-2.0).
 *
 * Time is the module's: master cycles (53.69 MHz NTSC, 53.20 MHz PAL) since the start of the picture
 * (md_timestamp), which starts again at 0 each picture. The YM2612 makes a sample every 1 008 master cycles (7 for
 * its clock, 144 its own); each output frame (every master clock / 48 000 cycles) takes the line between the two
 * YM2612 samples around it. The PSG is made at 48 000 frames directly, up to as many frames as the YM2612 has given
 * before each of its writes.
 *
 * Since MD.XOA 3: the YM2612 twice. The one the game talks to (ym) takes its writes, keeps its timers and its busy
 * flag and answers its status, at once, but never makes a sample (it counts them: catch_up): what it was written,
 * and when its timers ran out, goes to the picture's log (a Job). Once the picture is done, the log is played to the other one (ym_audio), which
 * makes the samples, mixed then with the PSG's (MDAudio_Work): on another processor thread (a task of XenonOS)
 * while the next picture is computed. The sound is the same, a picture later. Its samples were the dearest part of
 * a picture after the 68000 (3.5 to 4 ms of 20 on the Xenon, the journal of 11 December 2026).
 *
 * Written for XenonOS, GPL-2.0. */
#include <mednafen/md/shared.h>
#include <vector>
#include "ymfm_opn.h"
extern "C" {
#include "sn76489.h"
}

namespace MDFN_IEN_MD
{

enum { OUT_RATE = 48000, FM_STEP = 7 * 144, OUT_MOST = 2048, LOG_MOST = 32768 };
enum { EV_TIMER0 = 4, EV_TIMER1 = 5, EV_RESET_ON = 6, EV_RESET_OFF = 7 };	/* 0 to 3: a write to that port. */

struct Event
{
 int32 time;
 uint8 kind, data;
};

/* A picture's sound, from its log: played by MDAudio_Work, possibly on another thread. */
struct Job
{
 Event ev[LOG_MOST];
 uint32 events;
 int64 fm_first;	/* When its first YM2612 sample is (master cycles from the picture's start). */
 int64 out_first;	/* When its first output frame is, times OUT_RATE. */
 uint32 fm_count;	/* YM2612 samples made in it. */
 uint32 out_count;	/* Output frames. */
 int16 psg[2][OUT_MOST];
};

static Job jobs[2];
static uint32 job_now;		/* The picture being emulated writes jobs[job_now]. */
static int job_ready = -1;	/* A picture done, its sound not yet made. */

/* ---- the YM2612 the game talks to */
static void log_event(int64 time, uint8 kind, uint8 data)
{
 Job &j = jobs[job_now];
 if(j.events < LOG_MOST)
 {
  j.ev[j.events].time = (int32)time;
  j.ev[j.events].kind = kind;
  j.ev[j.events].data = data;
  j.events++;
 }
}

class MDYmInterface : public ymfm::ymfm_interface
{
 public:
 int64 now = 0;
 int64 timer_end[2] = { -1, -1 };
 int64 busy_end = 0;

 void ymfm_set_timer(uint32_t tnum, int32_t duration_in_clocks) override
 {
  timer_end[tnum & 1] = duration_in_clocks < 0 ? -1 : now + (int64)duration_in_clocks * 7;
 }
 void ymfm_set_busy_end(uint32_t clocks) override { busy_end = now + (int64)clocks * 7; }
 bool ymfm_is_busy() override { return now < busy_end; }

 /* The timers that have run out by `until`, the earliest first; each goes to the log too (the CSM mode keys
  * notes on when timer A runs out). */
 void timers_up_to(int64 until)
 {
  for(;;)
  {
   int t = -1;
   for(int i = 0; i < 2; i++)
    if(timer_end[i] >= 0 && timer_end[i] <= until && (t < 0 || timer_end[i] < timer_end[t]))
     t = i;
   if(t < 0)
    break;
   now = timer_end[t];
   timer_end[t] = -1;
   m_engine->engine_timer_expired(t);
   log_event(now, (uint8)(EV_TIMER0 + t), 0);
  }
  now = until;
 }
};

/* ---- the YM2612 that makes the samples: no timers (the log says when they ran out), never busy */
class MDYmAudio : public ymfm::ymfm_interface
{
 public:
 void expire(uint32 t) { m_engine->engine_timer_expired(t); }
};

static MDYmInterface ym_link;
static ymfm::ym2612 ym(ym_link);
static MDYmAudio audio_link;
static ymfm::ym2612 ym_audio(audio_link);
static sn76489_t psg;

static int64 master_clock = CLOCK_NTSC;
static bool fm_reset;		/* The game's side. */
static int64 fm_first;		/* This picture's first YM2612 sample (from its start). */
static int64 out_first;		/* This picture's first output frame, times OUT_RATE. */
static uint32 psg_count;	/* Output frames of this picture the PSG has made. */
/* ym counts the samples it would have made (ymfm starts timer B from their count): the next one not yet counted,
 * and when it was last brought up, as the samples were made at once before MD.XOA 3 (at each write, read, reset and
 * the picture's end, and only those: a reset let go counts from there). */
static int64 main_next;
static int64 last_update;

static void catch_up(int64 t)
{
 ym_link.timers_up_to(t);
 if(t >= main_next)
 {
  const int64 n = (t - main_next) / FM_STEP + 1;
  if(!fm_reset)
   ym.skip_clocks((uint32)n);
  main_next += n * FM_STEP;
 }
 last_update = t;
}

/* The sound side's own (MDAudio_Work only). */
static bool audio_reset;
static int32 fm_prev[2];
static int32 dc_in[2], dc_out[2];
static int16 out[OUT_MOST * 2];
static uint32 out_frames;

/* Output frames of this picture up to `t`: those up to the last YM2612 sample at `t` or before (the frames that
 * fall between two samples are made once the later one is). */
static uint32 outputs_upto(int64 t)
{
 if(t < fm_first)
  return 0;
 const int64 last_fm = fm_first + (t - fm_first) / FM_STEP * FM_STEP;
 if(last_fm * OUT_RATE < out_first)
  return 0;
 const int64 n = (last_fm * OUT_RATE - out_first) / master_clock + 1;
 return n > OUT_MOST ? OUT_MOST : (uint32)n;
}

static void UpdatePSG(int64 t)
{
 const uint32 upto = outputs_upto(t);
 if(upto > psg_count)
 {
  Job &j = jobs[job_now];
  XENONOS_PROF_BEGIN(psg);
  sn76489_execute_samples(&psg, &j.psg[0][psg_count], &j.psg[1][psg_count], upto - psg_count);
  XENONOS_PROF_END(psg, 5);
  psg_count = upto;
 }
}

void fm_write(int address, int data)
{
 if(fm_reset)
  return;
 catch_up(md_timestamp);
 ym.write(address & 3, (uint8)data);
 log_event(md_timestamp, (uint8)(address & 3), (uint8)data);
}

int MDSound_ReadFM(int address)
{
 (void)address;
 if(fm_reset)
  return 0x00;
 catch_up(md_timestamp);
 return ym.read_status();
}

void MDSound_SetYM2612Reset(bool new_reset)
{
 if(new_reset && !fm_reset)
 {
  catch_up(md_timestamp);
  ym.reset();
  log_event(md_timestamp, EV_RESET_ON, 0);
 }
 else if(!new_reset && fm_reset)
  log_event(last_update, EV_RESET_OFF, 0);	/* The samples after the last bringing up are made again. */
 fm_reset = new_reset;
}

void psg_write(int data)
{
 catch_up(md_timestamp);		/* The PSG's writes brought the YM2612 up too, before. */
 UpdatePSG(md_timestamp);
 sn76489_write(&psg, (uint8)data);
}

void MDSound_SetSoundMultiplier(double multiplier) { (void)multiplier; }

bool MDSound_SetSoundRate(uint32 rate)
{
 (void)rate;	/* Always 48 000 (MD.XOA's). */
 return true;
}

/* The picture is done: its log closed as a job (MDAudio_Take, MDAudio_Work make its sound), and every time kept
 * here brought back by the picture's length. Returns its sound's frames (made later). */
int32 MDSound_Flush(int16 *SoundBuf, const int32 MaxSoundFrames)
{
 (void)SoundBuf;
 (void)MaxSoundFrames;
 const int64 end = md_timestamp;
 catch_up(end);
 UpdatePSG(end);
 Job &j = jobs[job_now];
 j.fm_first = fm_first;
 j.out_first = out_first;
 j.fm_count = end >= fm_first ? (uint32)((end - fm_first) / FM_STEP + 1) : 0;
 j.out_count = psg_count;
 fm_first += (int64)j.fm_count * FM_STEP - end;
 out_first += (int64)j.out_count * master_clock - end * OUT_RATE;
 for(int i = 0; i < 2; i++)
  if(ym_link.timer_end[i] >= 0)
   ym_link.timer_end[i] -= end;
 ym_link.busy_end -= end;
 ym_link.now = 0;
 main_next -= end;
 last_update -= end;
 job_ready = (int)job_now;
 job_now ^= 1;
 jobs[job_now].events = 0;
 psg_count = 0;
 return (int32)j.out_count;
}

/* ---- the sound side: a job played to ym_audio, mixed with the PSG, filtered. Calls no service (a task runs it). */
static void ApplyEvent(const Event &e)
{
 switch(e.kind)
 {
  case EV_TIMER0: case EV_TIMER1:
	audio_link.expire(e.kind - EV_TIMER0);
	break;
  case EV_RESET_ON:
	ym_audio.reset();
	audio_reset = true;
	break;
  case EV_RESET_OFF:
	audio_reset = false;
	break;
  default:
	ym_audio.write(e.kind, e.data);
	break;
 }
}

void MDAudio_Work(int which)
{
 const Job &j = jobs[which & 1];
 static int32 fm_out[2][OUT_MOST];
 uint32 e = 0, k = 0;
 int64 out_t = j.out_first;
 for(uint32 i = 0; i < j.fm_count; i++)
 {
  const int64 s = j.fm_first + (int64)i * FM_STEP;
  /* As when the samples were made at once: a write at a sample's very time comes after it, a timer that runs
   * out then comes before it. */
  while(e < j.events && (j.ev[e].kind == EV_TIMER0 || j.ev[e].kind == EV_TIMER1 ? j.ev[e].time <= s : j.ev[e].time < s))
   ApplyEvent(j.ev[e++]);
  ymfm::ym2612::output_data o;
  if(audio_reset)
   o.data[0] = o.data[1] = 0;
  else
   ym_audio.generate(&o, 1);
  const int64 from = (s - FM_STEP) * OUT_RATE;
  while(k < j.out_count && out_t <= s * OUT_RATE)
  {
   const int32 f = (int32)(((out_t - from) << 12) / (FM_STEP * OUT_RATE));	/* 0 to 4096 */
   fm_out[0][k] = fm_prev[0] + (((o.data[0] - fm_prev[0]) * f) >> 12);
   fm_out[1][k] = fm_prev[1] + (((o.data[1] - fm_prev[1]) * f) >> 12);
   k++;
   out_t += master_clock;
  }
  fm_prev[0] = o.data[0];
  fm_prev[1] = o.data[1];
 }
 while(e < j.events)			/* After the picture's last sample: before the next picture's first. */
  ApplyEvent(j.ev[e++]);
 for(; k < j.out_count; k++)		/* Never, unless the counts disagree: the last value held. */
 {
  fm_out[0][k] = fm_prev[0];
  fm_out[1][k] = fm_prev[1];
 }
 for(uint32 i = 0; i < j.out_count; i++)
 {
  for(int c = 0; c < 2; c++)
  {
   const int32 x = fm_out[c][i] + j.psg[c][i];
   const int32 v = x - dc_in[c] + (int32)(((int64)dc_out[c] * 65372) >> 16);	/* 65372 / 65536: 0.9975 */
   dc_in[c] = x;
   dc_out[c] = v;
   out[i * 2 + c] = (int16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
  }
 }
 out_frames = j.out_count;
}

/* The picture done last, whose sound is not yet made (-1: none); taken once. */
int MDAudio_Take(void)
{
 const int which = job_ready;
 job_ready = -1;
 return which;
}

const int16 *MDAudio_Output(uint32 *frames)
{
 *frames = out_frames;
 return out;
}

void MDSound_Init(void)
{
}

void MDSound_Kill(void)
{
}

void MDSound_Power(void)
{
 /* The region is known by now (system.cpp sets the clock before system_reset). */
 master_clock = MDFNGameInfo && MDFNGameInfo->MasterClock ? (MDFNGameInfo->MasterClock >> 32) : CLOCK_NTSC;
 fm_reset = audio_reset = false;
 ym_link.timer_end[0] = ym_link.timer_end[1] = -1;
 ym_link.busy_end = 0;
 ym_link.now = md_timestamp;
 ym.reset();
 ym_audio.reset();
 sn76489_init(&psg, (float)master_clock / 15.0f, (float)OUT_RATE, SN76489_NOISE_BITS_SMS, SN76489_NOISE_TAPPED_SMS);
 fm_first = md_timestamp + FM_STEP;
 main_next = fm_first;
 last_update = md_timestamp;
 fm_prev[0] = fm_prev[1] = 0;
 out_first = (int64)md_timestamp * OUT_RATE + master_clock;
 psg_count = 0;
 jobs[0].events = jobs[1].events = 0;
 job_now = 0;
 job_ready = -1;
}

void MDSound_StateAction(StateMem *sm, const unsigned load, const bool data_only)
{
 /* The last picture's sound made first: ym_audio then stands where ym does (both are kept). */
 const int which = MDAudio_Take();
 if(which >= 0)
  MDAudio_Work(which);

 std::vector<uint8_t> fm_state, audio_state;
 {
  ymfm::ymfm_saved_state saver(fm_state, true);
  ym.save_restore(saver);
  ymfm::ymfm_saved_state audio_saver(audio_state, true);
  ym_audio.save_restore(audio_saver);
 }
 int64 timers[2] = { ym_link.timer_end[0], ym_link.timer_end[1] };
 int64 busy = ym_link.busy_end;

 SFORMAT StateRegs[] =
 {
  SFVAR(fm_reset),
  SFVAR(audio_reset),
  SFVAR(fm_first),
  SFPTR32N(fm_prev, 2, "fm_prev"),
  SFVAR(out_first),
  SFPTR64N(timers, 2, "timers"),
  SFVAR(busy),
  SFPTR8N(&fm_state[0], (uint32)fm_state.size(), "FMState"),
  SFPTR8N(&audio_state[0], (uint32)audio_state.size(), "FMAudio"),
  SFPTR8N((uint8 *)&psg, (uint32)sizeof(psg), "PSG"),
  SFEND
 };

 MDFNSS_StateAction(sm, load, data_only, StateRegs, "SND");

 if(load)
 {
  ymfm::ymfm_saved_state loader(fm_state, false);
  ym.save_restore(loader);
  ymfm::ymfm_saved_state audio_loader(audio_state, false);
  ym_audio.save_restore(audio_loader);
  ym_link.timer_end[0] = timers[0];
  ym_link.timer_end[1] = timers[1];
  ym_link.busy_end = busy;
  ym_link.now = 0;
  psg_count = 0;
  jobs[0].events = jobs[1].events = 0;
  job_ready = -1;
  if(fm_first < 1 || fm_first > FM_STEP)
   fm_first = FM_STEP;
  main_next = fm_first;
  last_update = 0;
 }
}

}
