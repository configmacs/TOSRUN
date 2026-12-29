/* main.c --- TOSRUN boot.
 *
 * Like TempleOS's boot: set up memory and the Adam task, register the
 * kernel's symbols, then compile and run HolyC. */
#include "tosrun.h"
#include "kernel/kernel.h"
#include "hc/hc.h"
#include "host/host.h"
#include <malloc.h>
#include <sys/mman.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void adam_task_create(void);
void adam_run(void (*fn)(void));
void exports_init(void);
void sys_syms_load(void);
void SysDefinesLoad(void);
void KbdMsInit(void);
void MsInit(void);
Bool MsHardDrvrInstall(I64 dummy);
Bool DbgMode(Bool val);
I64 TimeCal(void);
Bool Raw(Bool val);
Bool Silent(Bool val);

static HostJob first_job;          /* the programs given */

/* --quit: end the run after a while, as if the user had closed it. */
static void *quit_thread(void *arg) {
  (void)arg;
  struct timespec ts = {(time_t)opts.quit, (long)((opts.quit - (time_t)opts.quit) * 1e9)};
  while (nanosleep(&ts, &ts) && errno == EINTR)
    ;
  if (opts.dump) crash_dump_all();
  if (opts.nprogs && (opts.output || !__atomic_load_n(&first_job.begun, __ATOMIC_ACQUIRE))) {
    host_log("tosrun: --quit %g: time was up before the program %s", opts.quit, opts.output ? "was made" : "began");
    tosrun_exit(1);
  }
  tosrun_exit(steps_failed);
}

/* ------------------------------------------------------------ the drives */

static Bool in_dir(const char *dir, const char *name) {
  char p[4200];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  return !access(p, R_OK);
}

static Bool bootable(const char *dir) {
  return (in_dir(dir, "StartOS.HC.Z") || in_dir(dir, "StartOS.HC")) &&
         (in_dir(dir, "Kernel/KernelA.HH.Z") || in_dir(dir, "Kernel/KernelA.HH"));
}

static void drives_init(void) {
  const Bool own = opts.boot == 'C';             /* not one of the user's folders */
  char **const drive = &opts.drives[opts.boot - 'A'];
  if (!opts.root) {
    char *e = getenv("TOSRUN_ROOT");
    if (e && !(opts.root = realpath(e, NULL))) host_die("TOSRUN_ROOT %s: %s", e, strerror(errno));
    if (!e) opts.root = host_user_dir();
  }
  if (opts.install) install_to(opts.install, opts.light);
  opts_drives();
  if (opts.boot < 'C') host_die("--boot %c: %c: is in memory, and empty at the start", opts.boot, opts.boot);
  if (opts.boot > 'L') host_die("--boot %c: the letters are C to L", opts.boot);
  if (!own && !*drive) host_die("--boot %c: nothing is mounted as %c:; use --mount %c:DIR", opts.boot, opts.boot, opts.boot);
  if (!own && !bootable(*drive)) host_die("no TempleOS on %c: (%s); tosrun --install DIR puts it in a folder", opts.boot, *drive);

  if (opts.reset) install_c(opts.root, opts.light, C_RESET);
  Bool run = opts.nprogs || opts.nsteps || opts.boot_given || opts.exit_shot || opts.quit > 0;
  for (int i = 0; i < 26; i++) run |= opts.drives[i] != NULL;
  if ((opts.install || opts.reset) && !run) exit(0);

  /* The first start makes C:, unless TOSRUN boots from another drive: then
   * only if --light or --full asks for it.  With --install and
   * --factory-reset, those are about what these make. */
  const Bool asked = (opts.light || opts.full) && !opts.install && !opts.reset;
  if (own || asked) install_c(opts.root, asked && opts.light, asked ? C_NEW : C_KEEP);
  if (opts.root) {
    char c[4200];
    snprintf(c, sizeof c, "%s/C", opts.root);
    opts.drives['C' - 'A'] = realpath(c, NULL);
    if (own && !*drive) host_die("can't open C: (%s): %s", c, strerror(errno));
  }
  if (own && !bootable(*drive)) host_die("no TempleOS on C: (%s); tosrun --factory-reset installs it again", *drive);
  if (own || host_is_installed(*drive)) {
    char name[3] = {opts.boot, ':', 0};
    patches_hold(*drive, name);
  }
}

/* ------------------------------------------------------------ programs */

/* tosrun file.HC: once TempleOS is up, the programs run in a terminal of
 * their own (kernel/prog.c), and TOSRUN ends when they do. */
static void first_over(HostJob *j) {
  if (!opts.background) tosrun_exit(j->status | steps_failed);
}

static void first_start(void) {
  HostJob *j = &first_job;
  *j = (HostJob){.progs = opts.progs, .n = opts.nprogs, .first = TRUE, .out = &out_std, .over = first_over};
  for (int i = 0; i < opts.nsteps; i++) j->attended |= opts.steps[i].kind == STEP_TYPE;
  if (j->n) job_start(j);
}

/* ------------------------------------------------------------ boot */

/* KMain, on Adam's stack. */
static void boot(void) {
  sys_hash_root = adam_task->hash_table;
  types_init(asm_hash);
  hc_init();
  exports_init();
  klabels_init();
  glbls_init();
  DbgMode(TRUE);
  file_init();
  Fs->cur_dv = Let2Drv(':', TRUE);
  Fs->cur_dir = StrNew((U8 *)"/", NULL);
  SysDefinesLoad();
  sys_syms_load();     /* the names of TempleOS's kernel and compiler symbols */
  asm_init();          /* the assembler's opcodes, from ::/Compiler/OpCodes.DD */
  UAsmHashLoad();      /* ... sorted for the unassembler */
  LBts(&sys_run_level, RLf_RAW);
  LBts(&sys_run_level, RLf_INTERRUPTS);
  LBts(&sys_run_level, RLf_BLKDEV);

  std_start();
  irq_init();          /* interrupts for CPUs that do not yield */
  mp_start(opts.cpus); /* last of all threads: it does with fewer */
  LBts(&sys_run_level, RLf_MP);

  KbdMsInit();
  MsInit();
  MsHardDrvrInstall(0);

  LBts(&sys_run_level, RLf_COMPILER);
  DbgMode(FALSE);
  cnts.time_stamp_freq_initial = TimeCal();

  KTRY {
    ExeFile((U8 *)"StartOS", 0);     /* continues /StartOS.HC */
  } KCATCH {           /* KMain: the boot failed; say why, in the debugger */
    Raw(TRUE);
    Silent(FALSE);
    GetOutOfDollar();
    PutExcept(TRUE);
    if (!host_watched()) no_start(Fs->except_ch == CH8("OutMem") ? "there is not enough memory" : "an exception");
    Dbg_hc(NULL, 0);
  } KEND
  /* Boot is over: the program's compile errors are not the boot phase's
   * (LexExcept() stops in the debugger for those). */
  LBts(&sys_run_level, RLf_ADAM_SERVER);
  if (!opts.output) patches_release();          /* the linker reads more files */
  first_start();
  SrvTaskCont();     /* never returns */
}

static void exit_shot(void) {
  if (opts.exit_shot && !HostScrnShot((U8 *)opts.exit_shot))
    host_log("tosrun: can't write %s: %s", opts.exit_shot, strerror(errno));
}

/* There is a stdin, a stdout and a stderr: a file that TOSRUN opens would
 * take the place of one that is closed, and get the text meant for it.
 * And as many files can be open as the host has for whoever asks: it
 * begins with 1024. */
static void fds_init(void) {
  int fd;
  struct rlimit l;
  while ((fd = open("/dev/null", O_RDWR)) >= 0 && fd < 3) {}
  if (fd > 2) close(fd);
  if (getrlimit(RLIMIT_NOFILE, &l)) return;
  l.rlim_cur = l.rlim_max;
  setrlimit(RLIMIT_NOFILE, &l);
}

/* The host's heap begins right behind TOSRUN, where a program's pointer that
 * has lost its upper byte can lead.  Where it can't grow malloc() takes its
 * memory elsewhere: high up, out of their reach.  From there nothing goes
 * back to the host, but for large blocks, which are mappings of their own:
 * malloc() isn't to raise the size from which on they are. */
static void heap_away(void) {
  mallopt(M_MMAP_THRESHOLD, 1 << 20);
  mallopt(M_TRIM_THRESHOLD, 4 << 20);
  U64 end = ((U64)sbrk(0) + 0xFFF) & ~0xFFFULL;
  (void)!mmap((void *)end, 0x1000, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
}

/* The CPUs that TOSRUN may run on: taskset or a container can allow fewer than there are. */
static int cpus_allowed(void) {
  static cpu_set_t sets[8];
  const I64 n = sched_getaffinity(0, sizeof sets, sets) ? sysconf(_SC_NPROCESSORS_ONLN) : CPU_COUNT_S(sizeof sets, sets);
  return (int)ClampI64(n, 1, MP_PROCESSORS_NUM);
}

int main(int argc, char **argv) {
  TimeCal();
  heap_away();
  fds_init();
  signals_no_limit();
  opts.cpus = cpus_allowed();
  opts_parse(argc, argv);
  if (opts.list || opts.ncloses || opts.to) {
    int res = client_main();
    if (!fflush(stdout) && !ferror(stdout)) return res;
    fputs("tosrun: can't write to stdout\n", stderr);
    return 1;
  }
  drives_init();
  if (opts.output) obj_on = TRUE;               /* hc/obj.h: keep notes of what is compiled */
  remote_claim();
  if (opts.background) background();             /* this process ends there, and its child goes on */

  signals_init();
  vga_init();
  if (host_emacs_socket) {
    const char *why = front_connect(host_emacs_socket, TRUE);
    if (why) host_die("%s", why);
  } else if (!host_headless && video_possible()) {
    const char *why = video_show(NULL);
    if (why) host_log("tosrun: %s; running without it", why);
  }
  snd_start();
  tosrun_at_exit(snd_stop);
  tosrun_at_exit(exit_shot);

  host_syms_init();     /* before crash_init: crash reports name C code */
  crash_init();
  steps_start();
  if (opts.quit > 0) {
    pthread_t th;
    if (pthread_create(&th, NULL, quit_thread, NULL)) host_die("can't start a thread");
    pthread_detach(th);
  }
  mem_init();
  adam_task_create();
  remote_start();
  adam_run(boot);      /* does not return */
  return 0;
}
