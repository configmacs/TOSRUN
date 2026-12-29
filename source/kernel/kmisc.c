/* kmisc.c --- Kernel/KMisc.HC, Kernel/KMathB.HC and Kernel/QSort.HC.
 *
 * Time comes from the host: the HPET is CLOCK_MONOTONIC in nanoseconds,
 * the system timer is derived from it at the PIT's 1.193182 MHz, and the
 * PC speaker is reached through the emulated ports in io.c, as Snd()
 * does in TempleOS. */
#include "../tosrun.h"
#include "kernel.h"
#include "../host/host.h"
#include "../hc/hc.h"
#include <time.h>
#include <math.h>
#include <unistd.h>

void port_out(I64 port, I64 val, I64 size);
I64 port_in(I64 port, I64 size);

void PortNop(void) { port_in(0x21, 1); }

U16 EndianU16(U16 d) { return __builtin_bswap16(d); }
U32 EndianU32(U32 d) { return __builtin_bswap32(d); }
I64 EndianI64(I64 d) { return (I64)__builtin_bswap64((U64)d); }

I64 BCnt(I64 d) { return __builtin_popcountll((U64)d); }

I64 HPET(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

I64 HPET_start;                    /* cnts.HPET_initial, which every program can write to */

I64 SysTimerRead(void) {
  return (I64)((__int128)(HPET() - HPET_start) * SYS_TIMER_FREQ / HPET_FREQ);
}

/* Both clocks at the same moment: the host can take the CPU away between the
 * two, so it is the best of a few tries. */
static void clocks_read(I64 *_ns, I64 *_tsc) {
  I64 best = I64_MAX;
  for (I64 i = 0; i < 8 && best > 200; i++) {
    const I64 a = HPET(), tsc = GetTSC(), b = HPET();
    if (b - a < best) {
      best = b - a;
      *_ns = a + best / 2;
      *_tsc = tsc;
    }
  }
}

/* The time stamp counter's rate since the last call, measured against the
 * host's clock.  An invariant TSC is the rule on hardware that runs Linux today. */
I64 TimeCal(void) {
  static I64 ns0, tsc0;
  static U8 lock;
  I64 ns = 0, tsc = 0;
  clocks_read(&ns, &tsc);
  spin_lock_bit(&lock, 0);
  if (tsc0 && ns > ns0 && tsc > tsc0) {
    cnts.time_stamp_freq = (I64)((__int128)HPET_FREQ * (tsc - tsc0) / (ns - ns0));
    cnts.time_stamp_kHz_freq = cnts.time_stamp_freq / 1000;
    cnts.time_stamp_calibrated = TRUE;
  }
  ns0 = ns;
  tsc0 = tsc;
  spin_unlock_bit(&lock, 0);
  return cnts.time_stamp_freq;
}

F64 tS(void) {
  return (F64)(HPET() - HPET_start) / HPET_FREQ;
}

I64 GetTSC(void) { return (I64)__builtin_ia32_rdtsc(); }

Bool Blink(F64 Hz) {
  if (!f2i(Hz)) return 0;          /* !Hz tests the bits */
  return x87_i64_mul_div_trunc(cnts.jiffies * 2, Hz, JIFFY_FREQ) & 1;   /* ToI64() truncates */
}

/* Nothing else runs on this CPU.  The host can have it for most of the time. */
void Busy(I64 uS) {
  I64 end = uS < (I64)(I64_MAX / 4000000) ? HPET() + HPET_FREQ / 1000 * uS / 1000 : I64_MAX, left;
  while ((left = end - HPET()) > 0) {
    if (left > HPET_FREQ / 500) {
      struct timespec ts = {0, 1000000};
      nanosleep(&ts, NULL);
    } else
      cpu_pause();
    IRQ_POLL();
  }
}

void SleepUntil(I64 wake_jiffy) {
  Bool old_idle = LBts(&Fs->task_flags, TASKf_IDLE);
  Fs->wake_jiffy = wake_jiffy;
  Yield();
  LBEqu(&Fs->task_flags, TASKf_IDLE, old_idle);
}

void Sleep(I64 mS) {
  if (!mS)
    Yield();
  else {
    jiffies_update();
    SleepUntil(cnts.jiffies + mS * JIFFY_FREQ / 1000);
  }
}

/* 440.0/32*2.0`(ona/12.0), each step rounded where TempleOS's is */
F64 Ona2Freq(I8 ona) {
  if (!ona) return 0;
  return x87_mul(440.0 / 32, x87_pow(2.0, x87_div(ona, 12.0)));
}

/* ClampI64(12*Log2(32.0/440.0*freq),1,I8_MAX): the product is truncated
 * (FISTTP) straight from the x87, so an ona a hair under n is n-1. */
I8 Freq2Ona(F64 freq) {
  if (freq > 0) {
    I64 o = x87_mul_trunc(12.0, x87_log2(x87_mul(x87_div(32.0, 440.0), freq)));
    return o < 1 ? 1 : o > I8_MAX ? I8_MAX : o;
  }
  return 0;
}

Bool IsDbgMode(void) { return Bt(&sys_semas[SEMA_DBG_MODE], 0); }

void Snd(I8 ona) {
  if (!Bt(&sys_semas[SEMA_MUTE], 0) && !LBts(&sys_semas[SEMA_SND], 0)) {   /* just throw out if in use */
    if (!ona) {
      scrncast.ona = ona;
      port_out(0x61, port_in(0x61, 1) & ~3, 1);
    } else if (ona != scrncast.ona) {
      scrncast.ona = ona;
      I64 period = x87_div_trunc(SYS_TIMER_FREQ, Ona2Freq(ona));   /* ClampI64(): FISTTP truncates */
      if (period < 1) period = 1;
      if (period > U16_MAX) period = U16_MAX;
      port_out(0x43, 0xB6, 1);
      port_out(0x42, period & 0xFF, 1);
      port_out(0x42, period >> 8 & 0xFF, 1);
      port_out(0x61, 3 | port_in(0x61, 1), 1);
    }
    if (!IsDbgMode() && scrncast.record) {
      CSndData *d = ACAlloc(sizeof(CSndData));
      d->ona = ona;
      d->tS = tS();
      QueIns(d, scrncast.snd_head.last);
    }
    LBtr(&sys_semas[SEMA_SND], 0);
  }
}

Bool ScrnCast(Bool val, Bool just_audio, U8 *print_fmt) {
  Bool old_val;
  scrncast.just_audio = just_audio;
  if (val) {
    if (!(old_val = LBtr(&scrncast.record, 0))) {
      renew(&scrncast.print_fmt, AStrNew(print_fmt ? print_fmt : (U8 *)"B:/Tmp/%X.GR"));
      scrncast.t0_now = Now();
      scrncast.snd_head.tS = scrncast.t0_tS = tS();
      scrncast.snd_head.ona = scrncast.ona;
      LBts(&scrncast.record, 0);
    }
  } else
    old_val = LBtr(&scrncast.record, 0);
  Snd(0);
  return old_val;
}

void SndRst(void) {
  if (Bt(&sys_semas[SEMA_SND], 0)) {
    Sleep(1);
    if (Bt(&sys_semas[SEMA_SND], 0)) {
      Sleep(1);
      LBtr(&sys_semas[SEMA_SND], 0);
    }
  }
  Snd(0);
}

void Beep(I8 ona, Bool busy) {
  Snd(ona);
  if (busy)
    Busy(500000);
  else
    Sleep(500);
  Snd(0);
  if (busy)
    Busy(200000);
  else
    Sleep(200);
}

Bool Mute(Bool val) {
  if (val) {
    Snd(0);
    return LBts(&sys_semas[SEMA_MUTE], 0);
  }
  return LBtr(&sys_semas[SEMA_MUTE], 0);
}

Bool IsMute(void) { return Bt(&sys_semas[SEMA_MUTE], 0); }
Bool Silent(Bool val) { return LBEqu(&Fs->display_flags, DISPLAYf_SILENT, val); }
Bool IsSilent(void) { return Bt(&Fs->display_flags, DISPLAYf_SILENT); }
Bool SysDbg(Bool val) { return LBEqu(&sys_semas[SEMA_DEBUG], 0, val); }
Bool IsSysDbg(void) { return Bt(&sys_semas[SEMA_DEBUG], 0); }

void VGAFlush(void);

Bool Raw(Bool val) {
  if (!val) VGAFlush();
  return !LBEqu(&Fs->display_flags, DISPLAYf_NOT_RAW, !val);
}

Bool IsRaw(void) { return !Bt(&Fs->display_flags, DISPLAYf_NOT_RAW); }

/* These two are for the whole system.  They end with the task that turned
 * them on: in TempleOS nobody else could turn them off again. */
static struct { CTask *task; I64 num; } single_by, dbg_by;

Bool SingleUser(Bool val) {
  const Bool old = LBEqu(&sys_semas[SEMA_SINGLE_USER], 0, val);
  if (val && !old) single_by.task = Fs, single_by.num = Fs->task_num;
  return old;
}
Bool IsSingleUser(void) { return Bt(&sys_semas[SEMA_SINGLE_USER], 0); }

Bool DbgMode(Bool val) {
  const Bool old = LBEqu(&sys_semas[SEMA_DBG_MODE], 0, val);
  if (val && !old) dbg_by.task = Fs, dbg_by.num = Fs->task_num;
  return old;
}

/* Did this task turn them on?  The keys are for it, and it reads them itself. */
Bool modes_mine(void) {
  return IsDbgMode() && IsSingleUser() && ((single_by.task == Fs && single_by.num == Fs->task_num) ||
                                           (dbg_by.task == Fs && dbg_by.num == Fs->task_num));
}

/* sched.c: the task ends. */
void modes_end(CTask *task) {
  if (single_by.task == task && single_by.num == task->task_num) SingleUser(FALSE);
  if (dbg_by.task == task && dbg_by.num == task->task_num) DbgMode(FALSE);
}

void ProgressBarsRst(U8 *path) {
  I64 a = (I64)path;
  k_call_ext_str((U8 *)"ProgressBarsRegTf", 1, &a);
  memset(sys_progresses, 0, PROGRESS_BARS_NUM * sizeof(CProgress));
}

#ifndef TOSRUN_RT                  /* rt/term.c, or DocGetStr2() */
U8 *SysGetStr2(I64 flags) {
  (void)flags;
  U8 buf[512];
  void GetS(U8 *buf, I64 size, Bool allow_ext);
  GetS(buf, 512, FALSE);
  return StrNew(buf, NULL);
}

/* Ctrl-Alt-Del.  The machine reset becomes starting TOSRUN over, with the
 * same arguments, but for what is done once. */
void reboot(Bool progs) {
  std_wait(2);
  char **argv = remote_reboot(reboot_args(progs));
  tosrun_cleanup();
  std_end();
  signals_undo();
  execv("/proc/self/exe", argv);
  host_log("tosrun: reboot failed");
  _exit(1);
}

/* A program of the command line would do it again and again: it is over
 * with the machine, and TOSRUN is too, or goes on in the background. */
void Reboot(void) {
  const Bool first = prog_first();
  if (first && !opts.background) tosrun_exit(0);
  reboot(!first);
}
#endif

/* ------------------------------------------------------------ KMathB.HC */

/* As TempleOS compiles these: FCOMIP and a jump around the return, so
 * `if (d>hi)` and `if (n1>=n2)` are taken when there is a NaN:
 * Clamp(NaN,lo,hi) is hi, Max(NaN,x) is NaN. */
F64 Clamp(F64 d, F64 lo, F64 hi) {
  if (d < lo) return lo;
  if (!(hi >= d)) return hi;
  return d;
}
F64 Min(F64 n1, F64 n2) { return n1 <= n2 ? n1 : n2; }
F64 Max(F64 n1, F64 n2) { return !(n2 > n1) ? n1 : n2; }
U64 FloorU64(U64 num, U64 to) { return num - num % to; }
U64 CeilU64(U64 num, U64 to) {
  num += to - 1;
  return num - num % to;
}
I64 RoundI64(I64 num, I64 to) { return num - num % to; }
I64 CeilI64(I64 num, I64 to) {
  if (num >= 0) {
    num += to - 1;
    return num - num % to;
  }
  num += to - 1;
  return num - num % to - to;
}

#define LIN_CONGRUE_A 6364136223846793005ULL
#define LIN_CONGRUE_C 1442695040888963407ULL

static I64 rand_next(void) {
  U64 res = (U64)Fs->rand_seed;
  res = ((LIN_CONGRUE_A * res) ^ ((res & 0xFFFFFFFF0000ULL) >> 16)) + LIN_CONGRUE_C;
  if (!Bt(&Fs->task_flags, TASKf_NONTIMER_RAND)) res ^= (U64)GetTSC();
  Fs->rand_seed = (I64)res;
  return (I64)res;
}

I16 RandI16(void) { return (I16)rand_next(); }
U16 RandU16(void) { return (U16)rand_next(); }
I32 RandI32(void) { return (I32)rand_next(); }
U32 RandU32(void) { return (U32)rand_next(); }
I64 RandI64(void) { return rand_next(); }
U64 RandU64(void) { return (U64)rand_next(); }
F64 Rand(void) { return (rand_next() & 0x3FFFFFFFFFFFFFFFLL) / (F64)0x4000000000000000LL; }

I64 Seed(I64 seed, CTask *task) {
  if (!task) task = Fs;
  if (seed) {
    LBts(&task->task_flags, TASKf_NONTIMER_RAND);
    return task->rand_seed = seed;
  }
  LBtr(&task->task_flags, TASKf_NONTIMER_RAND);
  return task->rand_seed ^= GetTSC();
}

/* ------------------------------------------------------------ QSort.HC
 * fp_compare is a HolyC function. */

/* The larger part of what is left is next in the loop, and only the other
 * one is a call: so the stack does, whatever the numbers are.  And a
 * fp_compare() that contradicts itself doesn't lead out of the array. */
void QSortI64(I64 *base, I64 num, void *fp_compare) {
  while (num > 1) {
    I64 *left = base, *const end = base + num, *right = end - 1, pivot = base[num / 2];
    do {
      while (left < end && hc_call2(fp_compare, *left, pivot) < 0) left++;
      while (right >= base && hc_call2(fp_compare, *right, pivot) > 0) right--;
      if (left <= right) {
        I64 t = *left;
        *left++ = *right;
        *right-- = t;
      }
    } while (left <= right);
    I64 i = right + 1 - base, j = end - left;
    if (i >= num) i = 0;
    if (j >= num) j = 0;
    if (i < j) {
      QSortI64(base, i, fp_compare);
      base = left, num = j;
    } else {
      QSortI64(left, j, fp_compare);
      num = i;
    }
  }
}

static void QSort2a(U8 **base, I64 num, void *fp_compare) {
  while (num > 1) {
    U8 **left = base, **const end = base + num, **right = end - 1, *pivot = base[num / 2];
    do {
      while (left < end && hc_call2(fp_compare, (I64)left, (I64)&pivot) < 0) left++;
      while (right >= base && hc_call2(fp_compare, (I64)right, (I64)&pivot) > 0) right--;
      if (left <= right) {
        U8 *t = *left;
        *left++ = *right;
        *right-- = t;
      }
    } while (left <= right);
    I64 i = right + 1 - base, j = end - left;
    if (i >= num) i = 0;
    if (j >= num) j = 0;
    if (i < j) {
      QSort2a(base, i, fp_compare);
      base = left, num = j;
    } else {
      QSort2a(left, j, fp_compare);
      num = i;
    }
  }
}

static void QSort2b(U8 *base, I64 num, I64 width, void *fp_compare, U8 *tmp) {
  while (num > 1) {
    U8 *left = base, *const end = base + num * width, *right = end - width, *pivot = tmp + width;
    memcpy(pivot, base + num / 2 * width, width);
    do {
      while (left < end && hc_call2(fp_compare, (I64)left, (I64)pivot) < 0) left += width;
      while (right >= base && hc_call2(fp_compare, (I64)right, (I64)pivot) > 0) right -= width;
      if (left <= right) {
        if (left != right) {
          memcpy(tmp, right, width);
          memcpy(right, left, width);
          memcpy(left, tmp, width);
        }
        left += width;
        right -= width;
      }
    } while (left <= right);
    I64 i = (right + width - base) / width, j = (end - left) / width;
    if (i >= num) i = 0;
    if (j >= num) j = 0;
    if (i < j) {
      QSort2b(base, i, width, fp_compare, tmp);
      base = left, num = j;
    } else {
      QSort2b(left, j, width, fp_compare, tmp);
      num = i;
    }
  }
}

void QSort(U8 *base, I64 num, I64 width, void *fp_compare) {
  if (width && num > 1) {
    if (width == sizeof(U8 *))
      QSort2a((U8 **)base, num, fp_compare);
    else {
      U8 *tmp = MAlloc(width * 2, NULL);
      QSort2b(base, num, width, fp_compare, tmp);
      Free(tmp);
    }
  }
}
