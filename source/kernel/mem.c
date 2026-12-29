/* mem.c --- the TempleOS heap, reimplemented.
 *
 * As on a computer with much memory, TempleOS's memory is two pools.  The
 * one below 2 GiB is for code heaps, because HolyC code assumes that code
 * and globals can be reached with 32-bit displacements.  The other one,
 * far above, is for data heaps, and can have all that the host has.  Both
 * are read/write/execute.  (Where the host has no room for the second,
 * there is only the first, as on a small computer.)
 *
 * Every allocation has the TempleOS CMemUsed header in front of it:
 * {CHeapCtrl *hc; I64 size;} where size includes the header.  Free()
 * and MSize() only need that header, so memory can be freed from any
 * task.  A heap has whole pages, and gives them back in one go when its
 * task dies (HeapCtrlDel).
 *
 * Every CPU is a host thread, and tasks on other CPUs allocate from and
 * free into each other's heaps (MP code such as Talons CAllocs on the
 * master task's heap from every core), so each heap has a lock: the
 * HClf_LOCKED bit of its locked_flags, as in TempleOS.  The page
 * allocator under the heaps has one lock for each pool; it is taken inside
 * a heap's lock, never the other way round.  Scheduling is cooperative,
 * so a task is never switched out while it holds either.
 */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/obj.h"
#include "../host/host.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

#define PAGE 4096UL
#define ARENA_MIN (1UL << 16)        /* arenas for small blocks: a heap's first one ... */
#define ARENA_MAX (1UL << 20)        /* ... and each further one is twice as big, up to here */
#define SMALL_MAX 0x10000            /* allocations up to 64 KiB use free lists */

extern CBlkPool sys_code_bp_s, sys_data_bp_s;     /* exports.c: the numbers that TempleOS shows (WallPaper, MemRep) */

/* ------------------------------------------------------------ how much there is
 *
 * TempleOS has all of the computer's memory.  Here that is what the host
 * can give without taking it from others: a program that wants more gets
 * 'OutMem', as in TempleOS, before the host has none left, begins to swap,
 * and ends whom it likes.  So now and then the host is asked. */

#define RAM_FLOOR (96L << 20)        /* so much is always there: nobody asks before */
#define RAM_STEP (32L << 20)         /* and after so much more somebody asks again */
#define SYS_RESERVE (32L << 20)      /* programs don't get the last of it, for the system must go on when they have run out */
#define HEAP_LITTLE (4L << 20)       /* but a heap that has less gets half of that too: one program that takes all there
                                      * is doesn't end the others, or keep a new task from starting */
static I64 keep_of(int what) { return what & MEM_SYS ? 0 : what & MEM_LITTLE ? SYS_RESERVE / 2 : SYS_RESERVE; }

MemRegion mem_code, mem_data;
static I64 pool_used;                /* all that was handed out */
static I32 kept;                     /* pages that were given back, but not to the host */
static I64 ram_ok = RAM_FLOOR;       /* that may grow to here: so much was there */
static I64 ram_all;                  /* and in the end it could have been so much, for programs */
static I64 ram_spare;                /* what is left to the others on this computer */

/* The number behind key in a file of the host's.  It is kept open. */
static I64 host_number(int fd, const char *key, int which) {
  char b[2048], *s = b;
  const ssize_t n = fd < 0 ? -1 : pread(fd, b, sizeof b - 1, 0);
  if (n <= 0) return -1;
  b[n] = 0;
  if (key && !(s = strstr(b, key))) return -1;
  if (key) s += strlen(key);
  I64 res = -1;
  for (char *end; which >= 0; which--, s = end) {
    res = strtol(s, &end, 10);
    if (end == s) return -1;                     /* "max" */
  }
  return res;
}

/* A limit of this process's (ulimit), or I64_MAX. */
static I64 limit_of(int what) {
  struct rlimit l;
  return getrlimit(what, &l) || l.rlim_cur > I64_MAX ? I64_MAX : (I64)l.rlim_cur;
}

/* The files that say it, opened once: not in the place of a stdin or stdout that is closed. */
static int host_open(const char *dir, const char *name) {
  char path[4200];
  snprintf(path, sizeof path, "%s/%s", dir, name);
  const int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd >= 3 || fd < 0) return fd;
  const int res = fcntl(fd, F_DUPFD_CLOEXEC, 3);
  close(fd);
  return res;
}

static int fd_meminfo, fd_statm;
#define GROUPS 8
static struct { int max, now, stat; } groups[GROUPS];
static int groups_num;

/* The group of processes, a container's for one, that may have no more
 * than so much, and those that it is in. */
static void groups_find(char *path, const char *root, const char *const *names) {
  char dir[4200];
  const size_t top = strlen(root);
  if (!path) return;
  path = strchr(path, '/');
  path[strcspn(path, "\n")] = 0;
  snprintf(dir, sizeof dir, "%s%s", root, path);
  for (char *end = dir + strlen(dir); groups_num < GROUPS;) {
    const int max = host_open(dir, names[0]);
    if (host_number(max, NULL, 0) >= 0) {
      groups[groups_num].max = max;
      groups[groups_num].now = host_open(dir, names[1]);
      groups[groups_num++].stat = host_open(dir, "memory.stat");
    } else if (max >= 0)
      close(max);
    if (end <= dir + top) break;
    while (*--end != '/') {}
    *end = 0;
  }
}

static void ram_files(void) {
  static const char *const v2[] = {"memory.max", "memory.current"}, *const v1[] = {"memory.limit_in_bytes", "memory.usage_in_bytes"};
  char b[4000], *v1_path;
  fd_meminfo = host_open("/proc", "meminfo");
  fd_statm = host_open("/proc/self", "statm");
  const int fd = host_open("/proc/self", "cgroup");
  const ssize_t n = fd < 0 ? -1 : read(fd, b, sizeof b - 1);
  if (fd >= 0) close(fd);
  if (n <= 0) return;
  b[n] = 0;
  if ((v1_path = strstr(b, ":memory:/"))) groups_find(v1_path, "/sys/fs/cgroup/memory", v1);
  else groups_find(strstr(b, "0::/"), "/sys/fs/cgroup", v2);
}

static I64 guards_on;                /* so many of the pools' pages can't be read and written, for now: page_guard() */
static Bool limited;                 /* this process may have only so much open: then it opens nothing that nobody asked for */

static void ram_files_open(void) {
  static U8 lock;
  spin_lock_bit(&lock, 0);
  if (!fd_meminfo) ram_files();
  spin_unlock_bit(&lock, 0);
}

/* What this process may still have open, by its limit, if it has one.  The guards are to be opened again. */
static I64 limit_left(void) {
  const I64 most = limit_of(RLIMIT_DATA);
  __atomic_store_n(&limited, most < I64_MAX, __ATOMIC_RELAXED);
  if (most == I64_MAX) return most;
  ram_files_open();
  return most - (host_number(fd_statm, NULL, 5) + __atomic_load_n(&guards_on, __ATOMIC_RELAXED)) * (I64)PAGE;
}

/* How much more can be handed out, when all that has been is written to in
 * the end?  Of region m, where some may be open, and free.  NULL: of any. */
static I64 ram_left(const MemRegion *m) {
  ram_files_open();
  I64 left = host_number(fd_meminfo, "MemAvailable:", 0);
  left = left < 0 ? (I64)sysconf(_SC_AVPHYS_PAGES) * (I64)PAGE : left << 10;
  for (int i = 0; i < groups_num; i++) {
    const I64 max = host_number(groups[i].max, NULL, 0), now = host_number(groups[i].now, NULL, 0),
              files = host_number(groups[i].stat, "inactive_file ", 0);
    if (max >= 0 && now >= 0) left = MinI64(left, max - now + MaxI64(files, 0));
  }
  const I64 used = __atomic_load_n(&pool_used, __ATOMIC_RELAXED), most = limit_left();
  const I64 there = (host_number(fd_statm, NULL, 1) - host_number(fd_statm, NULL, 2) - kept) * (I64)PAGE;
  left -= MaxI64(used - there, 0) + ram_spare;
  if (most == I64_MAX) return left;
  return MinI64(left, most + (m ? (I64)(m->low_end - m->base + m->limit - m->high_base) - m->used : 0));
}

static void ram_show(void);

static void ram_note(I64 used, I64 left) {
  __atomic_store_n(&ram_all, used + MaxI64(left, 0), __ATOMIC_RELAXED);
  __atomic_store_n(&ram_ok, MaxI64(used + ClampI64(left, 0, RAM_STEP), RAM_FLOOR), __ATOMIC_RELAXED);
  ram_show();
}

/* All that is handed out. */
I64 mem_in_use(void) { return __atomic_load_n(&pool_used, __ATOMIC_RELAXED); }

/* So much more is handed out, of region m.  FALSE: there isn't so much. */
static Bool ram_take(const MemRegion *m, I64 size, int what) {
  const I64 used = __atomic_add_fetch(&pool_used, size, __ATOMIC_RELAXED);
  if (used <= __atomic_load_n(&ram_ok, __ATOMIC_RELAXED)) return TRUE;
  const I64 left = ram_left(m), all = __atomic_load_n(&limited, __ATOMIC_RELAXED) ? ram_left(NULL) : left;
  if (left < keep_of(what)) {
    ram_note(__atomic_sub_fetch(&pool_used, size, __ATOMIC_RELAXED), all + size - SYS_RESERVE);
    return FALSE;
  }
  ram_note(used, all - SYS_RESERVE);
  return TRUE;
}

/* By the time that somebody wants it again others may have it. */
static void ram_give(I64 size) {
  const I64 ok = MaxI64(__atomic_sub_fetch(&pool_used, size, __ATOMIC_RELAXED) + RAM_STEP, RAM_FLOOR);
  if (ok < __atomic_load_n(&ram_ok, __ATOMIC_RELAXED)) __atomic_store_n(&ram_ok, ok, __ATOMIC_RELAXED);
}

/* Can C code have so many more bytes?  (Of the host's memory, with malloc().) */
Bool host_mem_left(I64 size) { return ram_left(NULL) - SYS_RESERVE >= size; }

static I64 ram_size(void) { return (I64)sysconf(_SC_PHYS_PAGES) * (I64)PAGE; }

static void ram_init(void) {
  ram_spare = ClampI64(ram_size() / 64, 64L << 20, 512L << 20);
#ifdef TOSRUN_RT                     /* most programs need little, and start at once */
  ram_note(0, ram_size() - ram_spare - SYS_RESERVE);
#else
  ram_note(0, ram_left(NULL) - SYS_RESERVE);
#endif
}

/* ------------------------------------------------------------ pages
 *
 * Each region is given out from both ends: programs' memory from the
 * bottom, and the system's from the top.  What nobody has had yet, in
 * between, can't be read or written: a program that writes on and on past
 * its own memory faults before it gets to the system's.
 *
 * Pages go in runs.  What is known about them is in tables of TOSRUN's own,
 * by the number of the page: a program can write over all that is in
 * TempleOS's memory.  The first page of a run has its length, and is in a
 * list: of the runs of its heap, or of the free ones of about its size.
 * Between two free runs there always is one that isn't. */

int mem_prot = PROT_READ | PROT_WRITE | PROT_EXEC;     /* TempleOS's memory */
#define OPEN_STEP (4UL << 20)        /* what can be used grows in steps */

static U32 *page_heap;               /* what has the page: a heap, by the number of the page with its control block ... */
#define NOBODY 0xFFFFFFFFU           /* ... or it is free; 0: something else */
static U32 *page_len;                /* of a run, at its start; at the end of a free one too */
#define RUN_USED 0x80000000U         /* it isn't free */
#define RUN_BIG  0x40000000U         /* it is one big block, not an arena */
#define RUN_THIN 0x20000000U         /* MEM_THIN */
#define RUN_LEN  0x1FFFFFFFU
static U32 *page_next, *page_last;   /* the other runs in its list; 0: there is none */
static U64 *page_dirty;              /* a bit for each page: free, and still as somebody left it */
U64 *page_guards;                    /* a bit for each page: page_guard() */

#define BINS 240
typedef struct Runs {
  U64 some[BINS / 64 + 1];           /* a bit for each list that is not empty */
  U32 first[BINS];
} Runs;

typedef struct Region {
  MemRegion *m;
  CBlkPool *bp;
  U32 low, high;                     /* given out: the pages below the one, and those from the other on */
  U8 lock;
  Runs free[2];                      /* on programs' side, and on the system's */
} Region;
static Region code = {.m = &mem_code, .bp = &sys_code_bp_s}, data = {.m = &mem_data, .bp = &sys_data_bp_s};

static U32 page_num(U64 a) { return (U32)mem_page(a); }
static U64 page_at(U32 n) {
  const MemRegion *m = n < mem_data.page0 ? &mem_code : &mem_data;
  return m->base + (n - m->page0) * PAGE;
}

static Bool region_map(MemRegion *m, U64 base, U64 limit, U64 page0) {
  void *p = mmap((void *)base, limit - base, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) return FALSE;
  if ((U64)p != base) {              /* a kernel that doesn't know NOREPLACE */
    munmap(p, limit - base);
    return FALSE;
  }
  *m = (MemRegion){base, limit, base, limit, page0};
  return TRUE;
}

/* The tables for n pages: they take memory only where there is something in them. */
static Bool tables_map(U64 n) {
  const U64 bits = (n / 64 + 1) * 8, size = n * 4 * sizeof(U32) + 2 * bits;
  U8 *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) return FALSE;
  page_guards = (U64 *)p;
  page_dirty = (U64 *)(p + bits);
  page_heap = (U32 *)(p + 2 * bits);
  page_len = page_heap + n;
  page_next = page_len + n;
  page_last = page_next + n;
  return TRUE;
}

/* Where code heaps are: all that is free below 2 GiB.  A NULL pointer with
 * an offset leads to what is below that, and the host's libraries look for
 * room above. */
static Bool code_map(U64 most) {
#ifdef TOSRUN_RT
  extern U8 rt_data_end[];           /* the linker's: the program's variables end there */
  const U64 lo = ((U64)rt_data_end + (2UL << 20)) & ~((1UL << 20) - 1), hi = 0x7FF00000;
#else
  extern char __executable_start[];  /* build.sh puts TOSRUN near 2 GiB */
  const U64 exe = (U64)__executable_start;
  const U64 lo = exe > 0x60000000 ? 0x1000000 : 0x50000000, hi = exe > 0x60000000 ? exe : 0x7FF00000;
#endif
  for (U64 size = MinI64(hi - lo, most & ~(OPEN_STEP - 1)); size >= 64UL << 20; size = (size / 2) & ~(OPEN_STEP - 1))
    if (region_map(&mem_code, hi - size, hi, 1)) return TRUE;
  return FALSE;
}

/* ... and data heaps.  Holes between blocks must not matter, so there is
 * room for many times the computer's memory.  A pointer that has lost its
 * upper half leads to where nothing is, for the first 2 GiB of them. */
#define DATA_BASE 0x180000000UL

static void data_map(U64 most) {
  const U64 pages = (mem_code.limit - mem_code.base) / PAGE + 2, ram = MinI64(ram_size(), limit_of(RLIMIT_DATA));
  U64 size = 1UL << 30;
  while (size < 8 * ram && size < 1UL << 43) size *= 2;
  while (size > most) size /= 2;
  for (; size >= 1UL << 30; size /= 2)
    if (region_map(&mem_data, DATA_BASE, DATA_BASE + size, pages)) {
      if (tables_map(pages + size / PAGE)) return;
      munmap((void *)DATA_BASE, size);
    }
  mem_data = (MemRegion){.page0 = ~0UL};
  if (!tables_map(pages)) host_die("no memory");
}

extern U8 *mem_heap_base, *mem_heap_limit, *mem_mapped_space, *mem_physical_space;

void mem_init(void) {
  const U64 most = limit_of(RLIMIT_AS) / 2;                       /* the rest is for the host's libraries */
  Bool ok = code_map(most);
  if (ok && mprotect((void *)mem_code.base, OPEN_STEP, mem_prot)) {
#ifdef TOSRUN_RT                   /* where the system wants no such memory, a program does without running it */
    mem_prot = PROT_READ | PROT_WRITE;
    ok = !mprotect((void *)mem_code.base, OPEN_STEP, mem_prot);
#else
    if (errno == EACCES || errno == EPERM)
      host_die("this system allows no memory that is both writable and executable, which TempleOS needs");
    ok = FALSE;
#endif
  }
  if (!ok) {
#ifdef TOSRUN_RT
    Panic("no memory");
#else
    const Bool none = errno == ENOMEM;             /* else something else is there: what? */
    fprintf(stderr, "tosrun: cannot map low memory: %s\n", strerror(errno));
    FILE *f = none ? NULL : fopen("/proc/self/maps", "r");
    char line[512];
    while (f && fgets(line, sizeof line, f)) fputs(line, stderr);
    if (f) fclose(f);
    tosrun_exit(1);
#endif
  }
  mem_code.low_end += OPEN_STEP;
  data_map(most - (mem_code.limit - mem_code.base));
  code.low = 1;
  code.high = (U32)(1 + (mem_code.limit - mem_code.base) / PAGE);
  data.low = (U32)mem_data.page0;
  data.high = (U32)(mem_data.page0 + (mem_data.limit - mem_data.base) / PAGE);
  mem_heap_base = (U8 *)mem_code.base;
  mem_heap_limit = (U8 *)mem_code.limit - 1;
  mem_mapped_space = mem_physical_space = (U8 *)(mem_data.base ? mem_data.limit : mem_code.limit);
  sys_bps_right();
  ram_init();
}

/* What the pools have, for TempleOS's reports, and for programs that ask how much there is. */
static void ram_show(void) {
  const I64 room = (I64)(mem_code.limit - mem_code.base) - SYS_RESERVE, all = __atomic_load_n(&ram_all, __ATOMIC_RELAXED);
  sys_code_bp_s.alloced_u8s = MinI64(room, all - mem_data.used);
  if (mem_data.base) sys_data_bp_s.alloced_u8s = all - mem_code.used;
}

/* What programs can still get, of the pool that has less. */
I64 mem_left(void) {
  return MinI64(__atomic_load_n(&ram_all, __ATOMIC_RELAXED) - __atomic_load_n(&pool_used, __ATOMIC_RELAXED),
                (I64)(mem_code.limit - mem_code.base) - SYS_RESERVE - __atomic_load_n(&mem_code.used, __ATOMIC_RELAXED));
}

static void region_count(Region *r, I64 more) { r->bp->used_u8s = __atomic_add_fetch(&r->m->used, more, __ATOMIC_RELAXED); }

/* ---------------- runs */

/* The list for runs of n pages: up to 7 have their own, and then there are eight for each power of 2. */
static int bin_of(U32 n) {
  if (n < 8) return (int)n;
  const int e = 31 - __builtin_clz(n);
  return (e - 2) * 8 + (n >> (e - 3) & 7);
}

/* A free run.  Its region's lock is held here, and below. */
static void run_in(Runs *f, U32 n, U32 len) {
  const int b = bin_of(len);
  page_heap[n] = page_heap[n + len - 1] = NOBODY;
  page_len[n] = page_len[n + len - 1] = len;
  page_last[n] = 0;
  if ((page_next[n] = f->first[b])) page_last[f->first[b]] = n;
  f->first[b] = n;
  f->some[b / 64] |= 1UL << (b & 63);
}

static void run_out(Runs *f, U32 n) {
  const int b = bin_of(page_len[n]);
  if (page_next[n]) page_last[page_next[n]] = page_last[n];
  if (page_last[n]) page_next[page_last[n]] = page_next[n];
  else if (!(f->first[b] = page_next[n])) f->some[b / 64] &= ~(1UL << (b & 63));
}

/* cnt pages from the free runs.  Those of about that size come first, but not more than tries of them. */
static U32 run_take(Runs *f, Bool sys, U32 cnt, I64 tries) {
  const int b = bin_of(cnt);
  U32 n = f->first[b];
  while (n && page_len[n] < cnt) n = --tries > 0 ? page_next[n] : 0;
  for (int i = b + 1; !n && i < BINS; i = (i | 63) + 1) {
    const U64 some = f->some[i / 64] >> (i & 63);
    if (some) n = f->first[i + __builtin_ctzll(some)];
  }
  if (!n) return 0;
  const U32 rest = page_len[n] - cnt;
  run_out(f, n);
  if (rest && sys) run_in(f, n, rest), n += rest;
  else if (rest) run_in(f, n + cnt, rest);
  return n;
}

static Bool gaps_close(void);

/* mprotect() that opens memory: the host can refuse it. */
static Bool pages_open(U64 a, U64 size) {
  return !mprotect((void *)a, size, mem_prot) || (errno == ENOMEM && gaps_close() && !mprotect((void *)a, size, mem_prot));
}

/* The same for memory that nobody has had, when keep more could be opened after that. */
static Bool gap_open(U64 a, U64 size, I64 keep) {
  const I64 need = (I64)size + keep;
  return (limit_left() >= need || (gaps_close() && limit_left() >= need)) && pages_open(a, size);
}

/* ... and from what nobody has had. */
static U32 gap_take(Region *r, int what, U32 cnt) {
  MemRegion *m = r->m;
  const Bool sys = !!(what & MEM_SYS);
  const I64 keep = keep_of(what);
  if ((I64)(r->high - r->low - cnt) * (I64)PAGE < keep || cnt > r->high - r->low) return 0;
  if (sys) {
    const U64 a = page_at(r->high - cnt), to = MaxI64(a & ~(OPEN_STEP - 1), m->low_end);
    if (a < m->high_base) {
      U64 from = to;                 /* near a limit no more than that */
      if (!gap_open(from, m->high_base - from, keep) && !gap_open(from = a, m->high_base - a, keep)) return 0;
      m->high_base = from;
    }
    return r->high -= cnt;
  }
  const U64 end = page_at(r->low) + cnt * PAGE;
  if (end > m->low_end) {
    U64 to = MinI64((end + OPEN_STEP - 1) & ~(OPEN_STEP - 1), m->high_base);
    if (!gap_open(m->low_end, to - m->low_end, keep) && !gap_open(m->low_end, (to = end) - m->low_end, keep)) return 0;
    m->low_end = to;
  }
  r->low += cnt;
  return r->low - cnt;
}

/* What is open counts against a limit of the host's (ulimit -d, or strict
 * overcommit), though nobody has it any more: close that.  FALSE: there is
 * none.  This can be on the way of a fault, and in gap_take(): a region
 * that is locked stays as it is. */
static Bool gaps_close(void) {
  Region *const all[] = {&code, &data};
  Bool res = FALSE;
  for (int i = 0; i < 2; i++) {
    Region *r = all[i];
    MemRegion *m = r->m;
    if (!m->base || LBts(&r->lock, 0)) continue;
    const U64 lo = (page_at(r->low) + OPEN_STEP - 1) & ~(OPEN_STEP - 1),
              hi = (m->base + (r->high - m->page0) * PAGE) & ~(OPEN_STEP - 1);
    if (lo < m->low_end && !mprotect((void *)lo, m->low_end - lo, PROT_NONE)) m->low_end = lo, res = TRUE;
    if (hi > m->high_base && !mprotect((void *)m->high_base, hi - m->high_base, PROT_NONE)) m->high_base = hi, res = TRUE;
    spin_unlock_bit(&r->lock, 0);
  }
  return res;
}

/* ---------------- what is in free pages
 *
 * The host gets back what was in a run that is freed, and gives new pages,
 * all zero, when somebody writes there again.  That takes a while: so
 * smaller runs, up to so much in all, are kept, and cleared when they go
 * out again. */
#define KEEP_RUN 1025                /* pages: as TempleOS rounds up to 4 MiB */
#define KEEP_MAX (64 << 8)           /* 64 MiB */

/* Set the bits of cnt pages, or clear them, and call fn for those that were set. */
static U32 dirty_bits(U32 n, U32 cnt, Bool on, void (*fn)(U32 n, U32 cnt)) {
  U32 res = 0;
  for (U32 k; cnt; n += k, cnt -= k) {
    k = MinI64(64 - (n & 63), cnt);
    U64 *w = &page_dirty[n / 64], mask = ~0UL >> (64 - k) << (n & 63);
    if (on) {
      __atomic_fetch_or(w, mask, __ATOMIC_RELAXED);
      continue;
    }
    if (!(__atomic_load_n(w, __ATOMIC_RELAXED) & mask)) continue;
    for (U64 was = __atomic_fetch_and(w, ~mask, __ATOMIC_RELAXED) & mask; was;) {
      const int at = __builtin_ctzll(was), len = ~(was >> at) ? __builtin_ctzll(~(was >> at)) : 64;
      if (fn) fn((n & ~63U) + at, len);
      res += len;
      was = at + len < 64 ? was >> (at + len) << (at + len) : 0;
    }
  }
  return res;
}

static void pages_zero(U32 n, U32 cnt) { memset((void *)page_at(n), 0, cnt * PAGE); }

static void pages_back(U32 n, U32 cnt) {
  if (madvise((void *)page_at(n), cnt * PAGE, MADV_DONTNEED)) pages_zero(n, cnt);
}

/* A run goes out.  Large ones are zero for certain in any case, others in their first so many pages. */
static void run_clear(U32 n, U32 cnt, U32 certain) {
  const Bool large = cnt > KEEP_RUN;
  U32 was = dirty_bits(n, certain, FALSE, NULL);
  was += dirty_bits(n + certain, cnt - certain, FALSE, large ? NULL : pages_zero);
  if (was) __atomic_sub_fetch(&kept, was, __ATOMIC_RELAXED);
  if (large) pages_back(n, cnt);
  else if (certain) pages_zero(n, certain);
}

/* cnt: as many of its pages as may have been written to. */
static void run_leave(U32 n, U32 cnt, Bool thin) {
  if (cnt <= KEEP_RUN && !thin) {
    if (__atomic_add_fetch(&kept, cnt, __ATOMIC_RELAXED) <= KEEP_MAX) {
      dirty_bits(n, cnt, TRUE, NULL);
      return;
    }
    __atomic_sub_fetch(&kept, cnt, __ATOMIC_RELAXED);
  }
  pages_back(n, cnt);
}

/* ---------------- in and out */

static U32 run_get(Region *r, int what, U32 cnt) {
  const Bool sys = !!(what & MEM_SYS);
  U32 n;
  if ((n = run_take(&r->free[sys], sys, cnt, 16)) || (n = gap_take(r, what, cnt)) || (n = run_take(&r->free[sys], sys, cnt, 1 << 20)))
    return n;
  return sys ? run_take(&r->free[0], FALSE, cnt, 1 << 20) : 0;
}

/* want: so much of it is asked for, the rest is only room, for which there may be none. */
void *pages_alloc(I64 size, I64 want, int what) {
  Region *r = what & MEM_CODE || !mem_data.base ? &code : &data;
  const I64 pages = (size + (I64)PAGE - 1) / (I64)PAGE, asked = ClampI64((want + (I64)PAGE - 1) / (I64)PAGE, 1, pages);
  if (size <= 0 || pages > RUN_LEN) return NULL;
  U32 cnt = (U32)(__atomic_load_n(&limited, __ATOMIC_RELAXED) ? asked : pages), n = 0;
  if (ram_take(r->m, asked * PAGE, what)) {
    spin_lock_bit(&r->lock, 0);
    if (!(n = run_get(r, what, cnt)) && asked < cnt) n = run_get(r, what, cnt = (U32)asked);
    if (n) page_heap[n] = page_heap[n + cnt - 1] = 0;      /* not free: now nobody joins it to theirs */
    spin_unlock_bit(&r->lock, 0);
    if (!n) ram_give(asked * PAGE);
  }
  if (!n) return NULL;
  for (U32 i = n; i < n + cnt; i++) page_heap[i] = 0;
  if (cnt > 1) page_len[n + 1] = (U32)asked;
  page_len[n] = cnt | RUN_USED | (what & MEM_THIN ? RUN_THIN : 0);
  region_count(r, asked * (I64)PAGE);
  run_clear(n, cnt, what & MEM_ZERO ? asked : 0);
  /* A write to a stack must not make the host clear a huge page, which it splits for the guard. */
  if (what & MEM_THIN) madvise((void *)page_at(n), cnt * PAGE, MADV_NOHUGEPAGE);
  return (void *)page_at(n);
}

static void run_free(Region *r, U32 n, U32 cnt) {
  page_heap[n] = page_heap[n + cnt - 1] = 0;
  for (U32 i = n + 1; i + 1 < n + cnt; i++) page_heap[i] = NOBODY;
  spin_lock_bit(&r->lock, 0);
  const Bool sys = n >= r->high;
  Runs *f = &r->free[sys];
  U32 at = n, end = n + cnt;
  page_heap[at] = page_heap[end - 1] = NOBODY;
  if (at > (sys ? r->high : r->m->page0) && page_heap[at - 1] == NOBODY) run_out(f, at -= page_len[at - 1]);
  if (end < (sys ? (U32)(r->m->page0 + (r->m->limit - r->m->base) / PAGE) : r->low) && page_heap[end] == NOBODY) {
    run_out(f, end);
    end += page_len[end];
  }
  if (!sys && end == r->low) r->low = at;                 /* next to what nobody has: part of it */
  else if (sys && at == r->high) r->high = end;
  else run_in(f, at, end - at);
  spin_unlock_bit(&r->lock, 0);
}

/* The first guard from page n on, or end. */
static U32 guard_next(U32 n, U32 end) {
  for (U64 w; n < end; n = (n | 63) + 1)
    if ((w = page_guards[n / 64] >> (n & 63))) return MinI64(n + __builtin_ctzll(w), end);
  return end;
}

/* FALSE: nobody has got pages there. */
Bool pages_free(void *p, I64 used) {
  if ((U64)p & (PAGE - 1) || !mem_addr((U64)p)) return FALSE;
  Region *r = (U64)p >> 32 ? &data : &code;
  const U32 n = page_num((U64)p), run = __atomic_fetch_and(&page_len[n], RUN_LEN, __ATOMIC_ACQ_REL), cnt = run & RUN_LEN;
  if (!(run & RUN_USED)) return FALSE;
  const I64 asked = cnt > 1 ? page_len[n + 1] : 1;
  if (used > 0) run_leave(n, MinI64((used - 1) / (I64)PAGE + 1, asked), !!(run & RUN_THIN));
  /* A guard is closed memory, which doesn't count for the host.  To open
   * it is to ask for a page, and where there is a limit for a process's
   * data, or for all that is promised, the host can refuse that.  Such a
   * page stays as it is, and nobody gets it: there is nothing behind it. */
  for (U32 at = n, end = n + cnt, g; at < end; at = g + 1) {
    if ((g = guard_next(at, end)) < end) page_heap[g] = 0;
    if (g > at) run_free(r, at, g - at);
  }
  region_count(r, -asked * (I64)PAGE);
  ram_give(asked * PAGE);
  return TRUE;
}

Bool page_guard(U8 *page, Bool on) {
  const U64 n = page_num((U64)page), bit = 1UL << (n & 63);
  if (on) __atomic_fetch_or(&page_guards[n / 64], bit, __ATOMIC_SEQ_CST);
  const Bool ok = on ? !mprotect(page, PAGE, PROT_NONE) : pages_open((U64)page, PAGE);
  if (on != ok) __atomic_fetch_and(&page_guards[n / 64], ~bit, __ATOMIC_SEQ_CST);
  if (ok) __atomic_add_fetch(&guards_on, on ? 1 : -1, __ATOMIC_RELAXED);
  return ok;                         /* FALSE when it is to go: see pages_free() */
}

Bool in_mem_long(U64 a, U64 n) {
  const U32 end = page_num(a + n - 1) + 1;
  return guard_next(page_num(a), end) == end;
}

/* Does nobody have the memory at a? */
Bool mem_is_free(U64 a) {
  if (!mem_addr(a)) return FALSE;
  const Region *r = a >> 32 ? &data : &code;
  const U32 n = page_num(a);
  return page_heap[n] == NOBODY || (n >= r->low && n < r->high);
}

/* A program's, or the system's? */
Bool mem_of_program(U64 a) { return mem_addr(a) && a < mem_region(a)->low_end; }
Bool mem_of_system(U64 a) { return mem_addr(a) && a >= mem_region(a)->high_base; }

/* ------------------------------------------------------------ heaps */

/* A block over SMALL_MAX has pages of its own, and is that far behind
 * their start.  The others are cut from arenas, and those that are freed
 * wait in lists: one for each size that there is, see tosrun_block_size(). */
#define BIG_OFF 24
#define FINE_MAX 1024                /* up to here the sizes go in steps of 16, and then of 512 */
#define FINE (FINE_MAX / 16)
#define LISTS (FINE + SMALL_MAX / 512 + 1)

static int list_of(U64 total) { return total <= FINE_MAX ? (int)(total >> 4) : FINE + (int)((total + 16) >> 9); }
static U64 list_size(int l) { return l <= FINE ? (U64)l << 4 : ((U64)(l - FINE) << 9) - 16; }
/* The biggest that fits into n bytes. */
static int list_within(U64 n) { return n >= 1536 - 16 ? list_of(MinI64(n, SMALL_MAX - 16)) : list_of(MinI64(n, FINE_MAX)); }

/* Private per-heap state follows the CHeapCtrl in the same page.  The
 * list of its runs is in TOSRUN's tables: page_next[] of that page leads to
 * the first one. */
typedef struct HeapPriv {
  U8 what;                            /* for pages_alloc() */
  Bool code;                          /* there is compiled code in it */
  void *start;                        /* the task's: the function it started in */
  HeldDoc docs[HEAP_DOCS];            /* the task's: documents it has locked (left.c) */
  HeldDir dirs[HEAP_DIRS];            /* and the folders it will go back to (file.c) */
  I64 swept;                          /* so much it had when it was swept last */
  U32 arena;                          /* the size of its last one */
  U8 *bump, *bump_end;                /* what is left of that */
  void *free_lists[LISTS];
} HeapPriv;
#define PRIV(hc) ((HeapPriv *)((U8 *)(hc) + sizeof(CHeapCtrl)))
#define HEAP_SIZE (sizeof(CMemUsed) + sizeof(CHeapCtrl) + sizeof(HeapPriv))
_Static_assert(HEAP_SIZE <= PAGE, "a heap's page");

/* A program can write over everything in its heap, and between the blocks
 * there are pointers of ours: none of them is good for more than the
 * heap's own pages.  Else its damage would get into other heaps, when they
 * go on with its memory or it with theirs. */
#define IS_HEAP 0xFFFFFFFEU          /* page_heap[] of a page with a control block */

#define HEAP_LOCK(hc) spin_lock_bit(&(hc)->locked_flags, HClf_LOCKED)
#define HEAP_UNLOCK(hc) spin_unlock_only(&(hc)->locked_flags, HClf_LOCKED)

/* A heap's number: that of its page.  0: there is no such heap. */
U32 heap_num(CHeapCtrl *hc) {
  const U64 a = (U64)hc - sizeof(CMemUsed);
  if (a & (PAGE - 1) || !mem_addr(a)) return 0;
  const U32 n = page_num(a);
  return page_heap[n] == IS_HEAP ? n : 0;
}

/* That of the heap which has the memory at a. */
U32 heap_num_at(U64 a) {
  const U32 id = mem_addr(a) ? page_heap[page_num(a)] : 0;
  return id < IS_HEAP ? id : 0;
}

/* ... which can have ended since somebody looked. */
static U32 heap_lock(CHeapCtrl *hc) {
  const U32 id = heap_num(hc);
  if (!id) return 0;
  HEAP_LOCK(hc);
  if (page_heap[id] == IS_HEAP) return id;
  HEAP_UNLOCK(hc);
  return 0;
}

Bool heap_ok(CHeapCtrl *hc) { return !!heap_num(hc); }

/* The heap's lock is held here, and below. */
static void heap_run_in(CHeapCtrl *hc, U32 id, U32 n) {
  const U32 next = page_next[id];
  page_next[n] = next;
  page_last[n] = id;
  if (next) page_last[next] = n;
  page_next[id] = n;
  hc->alloced_u8s += (page_len[n] & RUN_LEN) * PAGE;
}

static void heap_run_out(CHeapCtrl *hc, U32 n) {
  const U32 next = page_next[n], last = page_last[n];
  if (next) page_last[next] = last;
  page_next[last] = next;
  hc->alloced_u8s -= (page_len[n] & RUN_LEN) * PAGE;
}

static void run_owner(U32 n, U32 id) {
  for (U32 i = n, end = n + (page_len[n] & RUN_LEN); i < end; i++) page_heap[i] = id;
}

static Bool free_ok(U32 id, void *m, U64 total) {
  return !((U64)m & 15) && heap_num_at((U64)m) == id && heap_num_at((U64)m + total - 1) == id &&
         !((CMemUsed *)m)->hc;       /* Free() leaves it NULL */
}

static void free_in(HeapPriv *p, void *m, int list) {
  ((CMemUsed *)m)->hc = NULL;        /* catches double frees */
  ((void **)m)[1] = p->free_lists[list];
  p->free_lists[list] = m;
}

/* The arena that has the free block at m: page_last[] of all but its first page leads there. */
static U32 arena_of(void *m) {
  const U32 n = page_num((U64)m);
  return page_len[n] & RUN_USED ? n : page_last[n];
}

/* Give back the arenas in which every block is free, for else their
 * memory is good only for blocks of the same sizes.  FALSE: there is none. */
static Bool heap_sweep(CHeapCtrl *hc, U32 id) {
  HeapPriv *p = PRIV(hc);
  Bool res = FALSE, bad = FALSE;
  p->swept = hc->alloced_u8s;
  for (U32 n = page_next[id]; n; n = page_next[n])
    if (!(page_len[n] & RUN_BIG)) {
      for (U32 i = n + 1, end = n + (page_len[n] & RUN_LEN); i < end; i++) page_last[i] = n;
      page_next[n + 1] = 0;           /* so many free bytes are in it */
    }
  for (int l = 1; l < LISTS; l++) {
    const U64 size = list_size(l);
    I64 most = hc->alloced_u8s / (I64)size;                /* else it goes round and round */
    for (void **at = &p->free_lists[l]; *at; at = &((void **)*at)[1])
      if (!free_ok(id, *at, size) || !most--) {
        *at = NULL;
        bad = TRUE;
        break;
      } else
        page_next[arena_of(*at) + 1] += size;
  }
  if (bad) return FALSE;              /* something wrote over them: nothing is certain now */
#define ALL_FREE(n) (page_next[(n) + 1] == (page_len[n] & RUN_LEN) * PAGE - 16)
  for (int l = 1; l < LISTS; l++)
    for (void **at = &p->free_lists[l]; *at;)
      if (ALL_FREE(arena_of(*at))) *at = ((void **)*at)[1];
      else at = &((void **)*at)[1];
  for (U32 n = page_next[id], next; n; n = next) {
    next = page_next[n];
    if (page_len[n] & RUN_BIG || !ALL_FREE(n)) continue;
    heap_run_out(hc, n);
    pages_free((void *)page_at(n), ALL_USED);
    res = TRUE;
  }
  p->swept = hc->alloced_u8s;
  return res;
}
#define SWEEP_MIN (32L << 20)

/* For pages_alloc(), when the heap gets so many more bytes. */
static int heap_what(CHeapCtrl *hc, I64 more) {
  return PRIV(hc)->what | (hc->alloced_u8s + more <= HEAP_LITTLE ? MEM_LITTLE : 0);
}

/* An arena for a block of so many bytes, and maybe more. */
static Bool arena_new(CHeapCtrl *hc, U32 id, U64 total) {
  HeapPriv *p = PRIV(hc);
  for (int l; p->bump < p->bump_end; p->bump += list_size(l)) {  /* none of the last one is lost */
    l = list_within(p->bump_end - p->bump);
    free_in(p, p->bump, l);
  }
  p->bump = p->bump_end = NULL;
  if (hc->alloced_u8s - p->swept > SWEEP_MIN && hc->used_u8s < hc->alloced_u8s / 2) heap_sweep(hc, id);
  U64 n = p->arena = p->arena ? MinI64(2 * p->arena, ARENA_MAX) : ARENA_MIN;
  while (n < total + 16) n *= 2;
  U8 *a = pages_alloc(n, n, heap_what(hc, n));
  if (!a) {                          /* the least that will do */
    n = MaxI64((total + 16 + PAGE - 1) & ~(PAGE - 1), 4 * PAGE);
    a = pages_alloc(n, n, heap_what(hc, n));
    if (!a && heap_sweep(hc, id)) a = pages_alloc(n, n, heap_what(hc, n));
    if (!a) return FALSE;
  }
  run_owner(page_num((U64)a), id);
  heap_run_in(hc, id, page_num((U64)a));
  p->bump = a + 16;
  p->bump_end = a + n;
  return TRUE;
}

/* What tasks had that have ended can still come back. */
#ifdef TOSRUN_RT
RT_WEAK(mem_hurry);
#define mem_hurry() (mem_hurry && mem_hurry())
#endif
#define HURRIES 50

/* A program can catch that and try again and again, on all CPUs: some
 * lines in a second tell enough. */
#define TOLD_A_SEC 5
static void tell_no_memory(U64 size) {
  static I64 sec, told, untold;
  const I64 now = cnts.jiffies / JIFFY_FREQ + 1;
  if (__atomic_exchange_n(&sec, now, __ATOMIC_RELAXED) != now) __atomic_store_n(&told, 0, __ATOMIC_RELAXED);
  if (__atomic_add_fetch(&told, 1, __ATOMIC_RELAXED) > TOLD_A_SEC) {
    __atomic_add_fetch(&untold, 1, __ATOMIC_RELAXED);
    return;
  }
  const I64 more = __atomic_exchange_n(&untold, 0, __ATOMIC_RELAXED);
  if (more)
    host_log("tosrun: out of memory (wanted %ld bytes; %ld times more before that)", (long)size, (long)more);
  else
    host_log("tosrun: out of memory (wanted %ld bytes)", (long)size);
}

__attribute__((noreturn)) static void out_of_memory(U64 size) {
  tell_no_memory(size);
  if (!Fs || !Fs->stk) Panic("not enough memory to start");     /* nobody is there to catch it */
  throw_ex(CH8("OutMem"), TRUE);
}

/* what: MEM_SYS, for the system (out of the way of what a program writes past its end), and MEM_CODE. */
CHeapCtrl *heap_new(CTask *task, int what) {
  const int how = MEM_SYS | MEM_ZERO | (what & MEM_CODE);
  CMemUsed *m = pages_alloc(HEAP_SIZE, HEAP_SIZE, how);
  for (int i = 0; !m && i < HURRIES && mem_hurry(); i++) m = pages_alloc(HEAP_SIZE, HEAP_SIZE, how);
  if (!m) out_of_memory(HEAP_SIZE);
  m->size = sizeof(CMemUsed) + sizeof(CHeapCtrl);       /* for MSize(); TempleOS has it on Adam's heap */
  CHeapCtrl *hc = (CHeapCtrl *)(m + 1);
  hc->bp = what & MEM_CODE || !mem_data.base ? &sys_code_bp_s : &sys_data_bp_s;
  hc->hc_signature = HEAP_CTRL_SIGNATURE_VAL;
  hc->mem_task = task;
  PRIV(hc)->what = (U8)what;
  const U32 id = page_num((U64)m);
  page_next[id] = 0;
  __atomic_store_n(&page_heap[id], IS_HEAP, __ATOMIC_RELEASE);
  return hc;
}

void heap_del(CHeapCtrl *hc) {
  const U32 id = heap_lock(hc);
  if (!id) return;
  __atomic_store_n(&page_heap[id], 0, __ATOMIC_RELEASE);         /* nobody else comes in now */
  hc->hc_signature = 0;
  HEAP_UNLOCK(hc);
  const U64 bump = (U64)PRIV(hc)->bump, bump_end = (U64)PRIV(hc)->bump_end;
  for (U32 n = page_next[id], next; n; n = next) {
    next = page_next[n];
    const U64 a = page_at(n), end = a + (page_len[n] & RUN_LEN) * PAGE;
    pages_free((void *)a, end == bump_end && bump > a && bump < end ? (I64)(bump - a) : ALL_USED);
  }
  pages_free((CMemUsed *)hc - 1, ALL_USED);
}

/* What TOSRUN keeps for a task lies in its code heap. */
void heap_set_start(CHeapCtrl *hc, void *f) { PRIV(hc)->start = f; }
void heap_code_here(void *code) { PRIV(((CMemUsed *)code - 1)->hc)->code = TRUE; }
Bool heap_code_in(CHeapCtrl *hc) { return heap_ok(hc) && PRIV(hc)->code; }
void *heap_start_of(CHeapCtrl *hc) { return heap_ok(hc) ? PRIV(hc)->start : NULL; }
HeldDoc *heap_docs(CHeapCtrl *hc) { return heap_ok(hc) ? PRIV(hc)->docs : NULL; }
HeldDir *heap_dirs(CHeapCtrl *hc) { return heap_ok(hc) ? PRIV(hc)->dirs : NULL; }

/* Has the heap the memory at a? */
Bool heap_has(CHeapCtrl *hc, U64 a) {
  const U32 id = heap_num(hc);
  return id && heap_num_at(a) == id;
}

/* For IsInHeapCtrl(), HeapCtrlWalk() and HeapRep() (Adam/AMem.HC), which
 * go through the lists of TempleOS's heap. */
Bool HostHeapHas(CHeapCtrl *hc, U8 *a) { return heap_has(hc, (U64)a); }

Bool HostHeapOk(CHeapCtrl *hc) {
  const U32 id = heap_lock(hc);
  if (!id) return FALSE;
  Bool ok = TRUE;
  for (U32 n = page_next[id]; n && ok; n = page_next[n])
    if (page_len[n] & RUN_BIG) {
      CMemUsed *m = (CMemUsed *)(page_at(n) + BIG_OFF);
      ok = m->hc == hc && (U64)m->size <= (page_len[n] & RUN_LEN) * PAGE - BIG_OFF;
    }
  for (int l = 1; l < LISTS; l++) {
    I64 most = hc->alloced_u8s / (I64)list_size(l);
    for (void **f = PRIV(hc)->free_lists[l]; f && ok; f = f[1]) ok = free_ok(id, f, list_size(l)) && most--;
  }
  HEAP_UNLOCK(hc);
  return ok;
}

/* The free bytes in blocks of that size, or for -1 what no block has had yet. */
I64 HostHeapFree(CHeapCtrl *hc, I64 size) {
  const int l = size >= 16 && size <= SMALL_MAX ? list_of(size) : 0;
  if (size >= 0 && (!l || list_size(l) != (U64)size)) return 0;
  const U32 id = heap_lock(hc);
  if (!id) return 0;
  HeapPriv *p = PRIV(hc);
  I64 res = 0;
  if (size < 0)
    res = p->bump_end - p->bump;
  else
    for (void **f = p->free_lists[l]; f && free_ok(id, f, size) && res < hc->alloced_u8s; f = f[1]) res += size;
  HEAP_UNLOCK(hc);
  return res;
}

/* Is there a block of the heap at a?  (There is memory of its.) */
Bool heap_block_at(CHeapCtrl *hc, U64 a) {
  return heap_has(hc, a - sizeof(CMemUsed)) && ((CMemUsed *)a - 1)->hc == hc;
}

Bool is_block(void *p) {
  return in_mem((U64)p - sizeof(CMemUsed), 2 * sizeof(CMemUsed)) && heap_block_at(((CMemUsed *)p - 1)->hc, (U64)p);
}

/* Is a in the block that starts at p? */
Bool in_block_of(void *p, U64 a) {
  if (!in_mem((U64)p - sizeof(CMemUsed), sizeof(CMemUsed))) return FALSE;
  CMemUsed *m = (CMemUsed *)p - 1;
  return a - (U64)p < (heap_ok(m->hc) ? m->size - sizeof(CMemUsed) : 0x1000);      /* else in an asm block */
}

CHeapCtrl *heap_of(void *task_or_heap) {
  if (!task_or_heap) {
    if (Fs) return Fs->data_heap;
    return NULL;
  }
  CTask *t = task_or_heap;
  if (t->task_signature == TASK_SIGNATURE_VAL) return t->data_heap;
  CHeapCtrl *hc = task_or_heap;
  if (hc->hc_signature == HEAP_CTRL_SIGNATURE_VAL) return hc;
  /* A dying task or a bad pointer: fall back to Adam. */
  return adam_task ? adam_task->data_heap : NULL;
}

/* ------------------------------------------------------------ RAM disks (redsea.c)
 *
 * In TempleOS a RAM disk is a block of Adam's heap.  Here each is a mapping of
 * its own, and the host has memory for it only where somebody has written.  A
 * block's header is in front of it, for MSize().  None gets addresses that
 * another one had: what still points to a disk that has gone does no harm. */
#define DISKS 0x200000000000UL
#define DISKS_HOLE (1L << 30)
#define DISK_MAX (1L << 44)

static I64 disk_all(I64 size) { return (I64)PAGE + ((size + (I64)PAGE - 1) & -(I64)PAGE); }
static Bool disk_at(U64 a) { return a - DISKS < DISKS; }

/* All of it is zero.  Without memory for all of it, it throws. */
U8 *disk_mem_new(I64 size) {
  static U64 next = DISKS;
  const I64 all = disk_all(ClampI64(size, 1, DISK_MAX));
  U8 *res = NULL;
  if (size <= DISK_MAX && ram_take(NULL, all, 0)) {
    U8 *p = mmap((void *)__atomic_fetch_add(&next, all + DISKS_HOLE, __ATOMIC_RELAXED), all, PROT_NONE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p != MAP_FAILED) {
      madvise(p, all, MADV_NOHUGEPAGE);          /* a page here and there is the point */
      if (gap_open((U64)p, all, SYS_RESERVE)) res = p + PAGE;
      else munmap(p, all);
    }
    if (!res) ram_give(all);
  }
  if (!res) out_of_memory(size);
  *((CMemUsed *)res - 1) = (CMemUsed){.hc = adam_task->data_heap, .size = size + (I64)sizeof(CMemUsed)};
  return res;
}

void disk_mem_del(U8 *p, I64 size) {
  munmap(p - PAGE, disk_all(size));
  ram_give(disk_all(size));
}

/* A disk can also be where somebody has memory for it already.
 *
 * In TempleOS low memory is nobody's from the kernel's end on, up to the boot
 * loader's stack, and a debug disk goes there (Demo/AcctExample/TOS).  Here
 * nothing is there, so that a NULL pointer with an offset faults, until such a
 * disk is.  The host has nobody put anything below LOW, and the first page from
 * there on is for the kernel's header (klabels.c). */
#define LOW 0x10000UL

static Bool low_map(U64 from, U64 to) {
  void *p = mmap((void *)from, to - from, mem_prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
  if (p != MAP_FAILED && (U64)p != from) munmap(p, to - from);
  return (U64)p == from;
}

void *low_mem_first(void) { return low_map(LOW, LOW + PAGE) ? (void *)LOW : NULL; }

static Bool low_mem_open(void) {
  static U8 lock;
  static I8 there;                   /* -1: the host doesn't have this put anything there either */
  spin_lock_bit(&lock, 0);
  if (!there) there = low_map(LOW + PAGE, BOOT_RAM_LIMIT) ? 1 : -1;
  spin_unlock_bit(&lock, 0);
  return there > 0;
}

/* Are the n bytes at a in one block of a heap's? */
static Bool in_one_block(U64 a, U64 n) {
  if (is_block((void *)a) && n <= (U64)MSize((void *)a)) return TRUE;
  const U32 id = heap_num_at(a), page = page_num(a);
  CHeapCtrl *hc = (CHeapCtrl *)(page_at(id) + sizeof(CMemUsed));
  Bool res = FALSE;
  if (!id || !heap_lock(hc)) return FALSE;
  for (U32 r = page_next[id]; r; r = page_next[r])
    if (page - r < (page_len[r] & RUN_LEN)) {              /* a big one: a is somewhere in it */
      const CMemUsed *m = (CMemUsed *)(page_at(r) + BIG_OFF);
      res = page_len[r] & RUN_BIG && a >= (U64)(m + 1) && a + n <= (U64)m + m->size;
      break;
    }
  HEAP_UNLOCK(hc);
  return res;
}

/* Can a program have its data in the n bytes at a?  That is in low memory, in
 * one of the heaps (not in what that goes by), and in the variables of a program
 * that tosrun -o made.  one: it is all in one block. */
Bool mem_for_data(U64 a, U64 n, Bool one) {
  if (!n || a + n < a) return FALSE;
#ifdef TOSRUN_RT
  extern U8 rt_data[], rt_data_end[];            /* the linker's */
  if (a >= (U64)rt_data && a + n <= (U64)rt_data_end) return TRUE;
#endif
  if (a >= LOW + PAGE && a + n <= BOOT_RAM_LIMIT) return low_mem_open();
  const U32 id = in_mem(a, n) ? heap_num_at(a) : 0;
  if (!id) return FALSE;
  for (U32 i = page_num(a), last = page_num(a + n - 1); i <= last; i++)
    if (page_heap[i] != id) return FALSE;
  return !one || in_one_block(a, n);
}

/* ------------------------------------------------------------ blocks */

/* The size TempleOS gives a block (MAllocFree.HC _MALLOC), header
 * included: the request and the 16-byte CMemUsed round up to 8 bytes.
 * From MEM_HEAP_HASH_SIZE (1024) up a block is whole 512-byte pages less
 * the 24-byte CMemBlk in front, and from MEM_FREE_PAG_HASH_SIZE (256)
 * pages up MemPagAlloc() rounds the pages up to a power of two plus
 * MEM_EXTRA_HASH2_PAGS.  The arithmetic is unsigned, as in the asm, so
 * MAlloc(-1) is an empty block and a more negative size is out of memory.
 * 0 means no block (TempleOS asks MemPagAlloc() for no pages there and
 * corrupts its free list). */
static U64 tosrun_block_size(I64 size) {
  U64 r = ((U64)size + sizeof(CMemUsed) + 7) & ~7UL;
  if (r < sizeof(CMemUsed)) r = sizeof(CMemUsed);
  if (r < 1024) return r;
  U64 pags = (r + 24 + 511) >> 9;
  if (!pags || pags > 1UL << 40) return 0;
  if (pags >= 256) {
    pags -= 2;
    pags = (1UL << (64 - __builtin_clzll(pags))) + 2;
  }
  return pags * 512 - 24;
}

/* The page above a stack (sched.c) must not make it one that is twice as big. */
static U64 block_size(I64 size, Bool stk) {
  const U64 above = stk && size > SMALL_MAX + (I64)PAGE ? PAGE : 0, s = tosrun_block_size(size - (I64)above);
  return s ? s + above : 0;
}

/* The block behind a pointer: MAllocAligned() leaves the negative offset
 * back to it where the size would be. */
static CMemUsed *mem_used(void *src) {
  I64 off = ((I64 *)src)[-1];
  if (off < 0) src = (U8 *)src + off;
  return (CMemUsed *)src - 1;
}

/* One with pages of its own.  Of what TempleOS adds to its size nobody
 * knows, so memory is there for the size that is asked for; and where
 * there is no room for the rest the block is only that big. */
static CMemUsed *big_new(CHeapCtrl *hc, U64 tsize, I64 size, int how) {
  const I64 want = size + (I64)sizeof(CMemUsed) + BIG_OFF;
  const int what = heap_what(hc, want) | how;
  U8 *b = pages_alloc(tsize + BIG_OFF, want, what);
  U32 id = b ? 0 : heap_lock(hc);
  if (id) {
    const Bool more = heap_sweep(hc, id);
    HEAP_UNLOCK(hc);
    if (more) b = pages_alloc(tsize + BIG_OFF, want, what);
  }
  for (int i = 0; !b && i < HURRIES && mem_hurry(); i++) b = pages_alloc(tsize + BIG_OFF, want, what);
  if (!b) out_of_memory(want);
  const U32 n = page_num((U64)b);
  CMemUsed *m = (CMemUsed *)(b + BIG_OFF);
  if (!(id = heap_lock(hc))) {       /* its task has ended meanwhile */
    pages_free(b, 0);
    out_of_memory(want);
  }
  run_owner(n, id);
  page_len[n] |= RUN_BIG;
  heap_run_in(hc, id, n);
  m->size = MinI64(tsize, (page_len[n] & RUN_LEN) * PAGE - BIG_OFF);
  m->hc = hc;
  hc->used_u8s += m->size;
  HEAP_UNLOCK(hc);
  return m;
}

/* The size field is TempleOS's, so MSize() is too, and the block really
 * is that big: programs and DolDoc fill a block up to its MSize().  TOSRUN
 * keeps blocks in 16-byte steps; what is spare is never handed out.
 * how: MEM_ZERO or MEM_THIN, for a big one.  NULL: there is no such heap. */
static CMemUsed *block_new(CHeapCtrl *hc, I64 size, int how) {
  const U64 tsize = block_size(size, !!(how & MEM_THIN)), total = (tsize + 15) & ~15UL;
  if (!tsize) out_of_memory(size);
  if (total > SMALL_MAX) return heap_ok(hc) ? big_new(hc, tsize, size, how) : NULL;
  const int l = list_of(total);
  int tries = 0;
again:;
  const U32 id = heap_lock(hc);
  if (!id) return NULL;
  HeapPriv *p = PRIV(hc);
  void **f = p->free_lists[l];
  const Bool bad = f && !free_ok(id, f, total);
  if (bad) p->free_lists[l] = f = NULL;                    /* do without the rest of them */
  if (f)
    p->free_lists[l] = f[1];
  else {
    if (p->bump_end - p->bump < (I64)total && !arena_new(hc, id, total)) {
      HEAP_UNLOCK(hc);
      if (tries++ < HURRIES && mem_hurry()) goto again;
      out_of_memory(size);
    }
    f = (void **)p->bump;
    p->bump += total;
  }
  CMemUsed *m = (CMemUsed *)f;
  m->hc = hc;
  m->size = tsize;
  hc->used_u8s += tsize;
  HEAP_UNLOCK(hc);
  if (bad) Panic_hc((U8 *)"Bad MAlloc:", (I64)hc, TRUE);
  return m;
}

/* _MALLOC's end: HeapLog's hook (Adam/Opt/Utils/HeapLog.HC) sees each
 * new block, and with sys_heap_init_flag the block is filled. */
static void *mem_new(I64 size, CTask *mem_task, int how) {
  CMemUsed *m = block_new(heap_of(mem_task), size, how);
  if (!m && tasks_mend()) m = block_new(heap_of(mem_task), size, how);
  if (!m && adam_task) m = block_new(adam_task->data_heap, size, how);
  if (!m) Panic("MAlloc with no heap");
  U8 *res = (U8 *)(m + 1);
  if (Bt(&sys_semas[SEMA_HEAPLOG_ACTIVE], 0) && Fs) {
    void *hook = (void *)sys_extern_table[EXT_HEAPLOG_MALLOC];
    if (hook) hc_call1(hook, (I64)res);
  }
  if (sys_heap_init_flag) memset(res, sys_heap_init_val, m->size - sizeof(CMemUsed));
  return res;
}

void *MAlloc(I64 size, CTask *mem_task) { return mem_new(size, mem_task, 0); }
void *stk_alloc(I64 size, CTask *task) { return mem_new(size, task, MEM_THIN); }

void *CAlloc(I64 size, CTask *mem_task) {
  U8 *r = mem_new(size, mem_task, MEM_ZERO);
  if (size > SMALL_MAX && !sys_heap_init_flag) return r;          /* a big one: it is */
  if (size > 0) memset(r, 0, size);
  return r;
}

static Bool heap_ptr_ok(void *addr) {
  return in_mem((U64)addr - sizeof(CMemUsed), sizeof(CMemUsed));
}

/* FALSE: there is no such block. */
static Bool block_free(CMemUsed *m) {
  const Bool first = ((U64)m & (PAGE - 1)) == BIG_OFF;
  if ((!first && (U64)m & 15) || !heap_num_at((U64)m) || page_guarded((U64)m)) return FALSE;
  const U32 n = page_num((U64)m), id = page_heap[n];
  CHeapCtrl *hc = m->hc;
  if (heap_num(hc) != id || !heap_lock(hc)) return FALSE;
  const U64 tsize = m->size, total = (tsize + 15) & ~15UL;
  const Bool big = first && (page_len[n] & (RUN_USED | RUN_BIG)) == (RUN_USED | RUN_BIG);
  const int l = big || tsize < 16 || total > SMALL_MAX ? 0 : list_of(total);
  Bool ok = page_heap[n] == id && tsize >= sizeof(CMemUsed);
  if (big) ok = ok && total <= (page_len[n] & RUN_LEN) * PAGE - BIG_OFF + 8;
  else ok = ok && l && !((U64)m & 15) && list_size(l) == total && heap_num_at((U64)m + total - 1) == id;
  if (ok) {
    hc->used_u8s -= tsize;
    if (big) {
      m->hc = NULL;
      heap_run_out(hc, n);
    } else
      free_in(PRIV(hc), m, l);
  }
  HEAP_UNLOCK(hc);
  if (ok && big) pages_free((U8 *)m - BIG_OFF, ALL_USED);
  return ok;
}

/* A big block leaves its heap, as it is; nobody has it until it gets into
 * another one.  FALSE: it is none, or something is wrong with it. */
Bool block_leave(void *p) {
  CMemUsed *m = (CMemUsed *)p - 1;
  if (!in_mem((U64)m, sizeof *m) || ((U64)m & (PAGE - 1)) != BIG_OFF) return FALSE;
  const U32 n = page_num((U64)m), id = heap_num_at((U64)m);
  CHeapCtrl *hc = m->hc;
  if (!id || heap_num(hc) != id || !heap_lock(hc)) return FALSE;
  const Bool ok = page_heap[n] == id && (page_len[n] & (RUN_USED | RUN_BIG)) == (RUN_USED | RUN_BIG);
  if (ok) {
    hc->used_u8s -= m->size;
    m->hc = NULL;
    heap_run_out(hc, n);
    run_owner(n, 0);
  }
  HEAP_UNLOCK(hc);
  return ok;
}

/* Nobody has it, and nobody is to have it again. */
void block_drop(void *p) { pages_free((U8 *)((CMemUsed *)p - 1) - BIG_OFF, 0); }

/* size: as for MAlloc(). */
Bool block_join(void *p, I64 size, CHeapCtrl *hc) {
  CMemUsed *m = (CMemUsed *)p - 1;
  const U32 n = page_num((U64)m), id = heap_lock(hc);
  if (!id) return FALSE;
  run_owner(n, id);
  heap_run_in(hc, id, n);
  m->size = MinI64(block_size(size, !!(page_len[n] & RUN_THIN)), (page_len[n] & RUN_LEN) * PAGE - BIG_OFF);
  m->hc = hc;
  hc->used_u8s += m->size;
  HEAP_UNLOCK(hc);
  return TRUE;
}

void Free(void *addr) {
  if (Bt(&sys_semas[SEMA_HEAPLOG_ACTIVE], 0) && Fs) {
    void *hook = (void *)sys_extern_table[EXT_HEAPLOG_FREE];
    U8 *a = addr;
    if (a && heap_ptr_ok(a) && ((I64 *)a)[-1] < 0) a += ((I64 *)a)[-1];   /* MAllocAligned's */
    if (hook) hc_call1(hook, (I64)a);
  }
  if (!addr) return;
  if (obj_on) obj_freed(addr);
  CMemUsed *m = heap_ptr_ok(addr) ? mem_used(addr) : NULL;
  if (!m && disk_at((U64)addr)) return;          /* bd->RAM_dsk: that goes with the disk */
  /* SysBadFree.  TempleOS halts the CPU after the debugger; here G goes on. */
  if (!m || !block_free(m)) Panic_hc((U8 *)"Bad Free:", (I64)addr, TRUE);
}

I64 MSize(void *src) {
  if (!src) return 0;
  return mem_used(src)->size - sizeof(CMemUsed);
}

I64 MSize2(void *src) {
  if (!src) return 0;
  return mem_used(src)->size;
}

CHeapCtrl *MHeapCtrl(void *src) {
  if (!src) return NULL;
  return mem_used(src)->hc;
}

void *MAllocIdent(void *src, CTask *mem_task) {
  if (!src) return NULL;
  I64 n = MSize(src);
  U8 *r = MAlloc(n, mem_task);
  memcpy(r, src, n);
  return r;
}

/* As TempleOS: an ordinary block with room to align in, and the offset
 * back to its start in the I64 before the result, where MSize(), Free()
 * and MHeapCtrl() look for a size.  "Only powers of two alignment." */
/* As in TempleOS; but there a negative misalignment leads into the block's
 * header, so it is made the positive one with the same effect, and an
 * alignment of 0 leads out of the block. */
void *MAllocAligned(I64 size, I64 alignment, CTask *mem_task, I64 misalignment) {
  const U64 mask = MaxI64(alignment, 1) - 1;
  if (misalignment < 0) misalignment &= mask;
  if (mask >> 47 || misalignment >> 47) out_of_memory(size);
  U8 *ptr = MAlloc(size + mask + sizeof(I64) + misalignment, mem_task);
  U8 *res = (U8 *)((((U64)ptr + sizeof(I64) + mask) & ~mask) + misalignment);
  ((I64 *)res)[-1] = ptr - res;
  return res;
}

void *CAllocAligned(I64 size, I64 alignment, CTask *mem_task, I64 misalignment) {
  U8 *r = MAllocAligned(size, alignment, mem_task, misalignment);
  if (size > 0) memset(r, 0, size);
  return r;
}

U8 *StrNew(const U8 *buf, CTask *mem_task) {
  if (!buf) buf = (const U8 *)"";
  I64 n = strlen((const char *)buf) + 1;
  U8 *r = MAlloc(n, mem_task);
  memcpy(r, buf, n);
  return r;
}

U8 *AStrNew(const U8 *buf) { return StrNew(buf, adam_task); }
void *ACAlloc(I64 size) { return CAlloc(size, adam_task); }
void *AMAlloc(I64 size) { return MAlloc(size, adam_task); }
void *AMAllocIdent(void *src) { return MAllocIdent(src, adam_task); }
