/* prog.c --- programs from the host, and the terminals they run in.
 *
 * A job is what one command gives TOSRUN to run, HolyC files and code:
 * tosrun FILE.HC, or tosrun --to ID -e CODE for a TOSRUN that runs already.  It
 * runs in the main terminal: that of the programs TOSRUN started with, or
 * else the one that has the focus when the first job comes.  So a job
 * finds what the ones before it defined.  When the main terminal is busy
 * (a program runs there, or somebody types), a job gets a terminal of
 * its own, which goes away with it. */
#include "kernel.h"
#include "../hc/hc.h"
#include "../host/host.h"
#include <errno.h>
#include <time.h>

typedef struct Term {
  CTask *task;                     /* NULL: a free place */
  HostJob *job;                    /* what it runs, or is to run; NULL: its command line */
  Bool begun;                      /* what it prints now is the job's text */
  Bool deaf;                       /* it didn't begin a job that was there for it */
  I64 show_at;                     /* its window is hidden until then (jiffies), or 0 */
} Term;

#define TERMS 65536                 /* more than there is memory for: the stacks alone need 256 GB */
static Term terms[TERMS];
static int terms_num;              /* places used so far */
static U8 terms_lock;
static CTask *main_term;

#define USER_STK (4 << 20)

static Term *term_of(CTask *task) {
  for (int i = 0; task && i < terms_num; i++)
    if (__atomic_load_n(&terms[i].task, __ATOMIC_ACQUIRE) == task) return &terms[i];
  return NULL;
}

static Term *term_new(CTask *task, HostJob *job) {
  Term *t = NULL;
  spin_lock_bit(&terms_lock, 0);
  for (int i = 0; i < TERMS && !t; i++)
    if (!terms[i].task) {
      t = &terms[i];
      t->job = job;
      t->begun = t->deaf = FALSE;
      t->show_at = 0;
      __atomic_store_n(&t->task, task, __ATOMIC_RELEASE);
      if (i >= terms_num) terms_num = i + 1;
    }
  spin_unlock_bit(&terms_lock, 0);
  return t;
}

/* CmdLinePmt(): the task has a command line. */
void prog_cmd_line(void) {
  if (!term_of(Fs)) term_new(Fs, NULL);
}

/* What was typed at the prompt: the log has it as the screen does. */
void prog_typed(const U8 *st) {
  Term *t = term_of(Fs);
  if (!t || t->job || IsRaw()) return;
  out_plain(&out_log, st, (I64)strlen((const char *)st));
  if (!*st || st[strlen((const char *)st) - 1] != '\n') out_plain(&out_log, (U8 *)"\n", 1);
}

/* Where the text of the task goes besides the screen, or NULL. */
TextOut *prog_out(CTask *task) {
  Term *t = term_of(task);
  return !t ? NULL : t->job && t->begun ? t->job->out : &out_log;
}

/* The host file the task runs, if that is on no drive. */
U8 *prog_host_file(void) {
  Term *t = term_of(Fs);
  return t && t->job ? t->job->host_file : NULL;
}

/* The job that the running task belongs to, by itself or as a child, or NULL. */
static HostJob *my_job(void) {
  for (CTask *k = Fs; TaskValidate(k) && k != adam_task; k = k->parent_task) {
    Term *t = term_of(k);
    if (t && t->job) return t->job;
  }
  return NULL;
}

/* Is it a program of the command line that runs here, or a task of it? */
Bool prog_first(void) {
  const HostJob *j = my_job();
  return j && j->first;
}

/* Is there nobody who could help the running task in the debugger?  Then
 * it does not stop there: with no window, that is so but for the time that
 * the command line, or a client, types.  Its program may be the one of a
 * task above it; tasks that programs Spawn are Adam's. */
Bool prog_unattended(void) {
  if (host_watched()) return FALSE;
  const HostJob *j = my_job();
  if (j) return !__atomic_load_n(&j->attended, __ATOMIC_RELAXED);
  for (int i = 0; i < opts.nsteps && !steps_over; i++)
    if (opts.steps[i].kind == STEP_TYPE) return FALSE;
  return !client_types();
}

/* Nor will anybody be: the command line's steps are over, and the clients
 * that type are gone.  What they typed ahead is still there to be read. */
Bool prog_left(void) { return !host_watched() && (!opts.nsteps || steps_over) && !client_types(); }

/* The debugger has waited for somebody long enough: the program's next
 * fault is only a report. */
void prog_alone(void) {
  HostJob *j = my_job();
  if (j) __atomic_store_n(&j->attended, FALSE, __ATOMIC_RELAXED);
}

/* ------------------------------------------------------------ files */

/* A host file as a file of a mounted folder: "D:/Src/Main.HC", or NULL. */
U8 *drive_name(const char *file) {
  char *real = realpath(file, NULL);
  U8 *res = NULL;
  for (int i = 0; real && i < 26; i++) {
    const char *d = opts.drives[i];
    size_t n = d ? strlen(d) : 0;
    if (n && !strncmp(real, d, n) && (real[n] == '/' || d[n - 1] == '/')) {
      res = MStrPrint((U8 *)"%C:/%s", (I64)('A' + i), (I64)(real + n + (real[n] == '/')));
      break;
    }
  }
  free(real);
  return res;
}

/* TempleOS's file of that name in the root of a mounted folder, or on the
 * boot drive. */
static U8 *find_on_drives(const char *file) {
  static const char order[] = "DEFGHIJKL:";
  if (file[0] && file[1] == ':') return StrNew((U8 *)file, NULL);
  for (const char *l = order; *l; l++) {
    if (*l != ':' && !opts.drives[*l - 'A']) continue;
    U8 *name = MStrPrint((U8 *)"%C:%s%s", (I64)(U8)*l, (I64)(*file == '/' ? "" : "/"), (I64)file);
    U8 *full = ExtDft(name, (U8 *)"HC.Z");
    Free(name);
    if (FileFind(full, NULL, FUF_JUST_FILES | FUF_Z_OR_NOT_Z)) return full;
    Free(full);
  }
  return NULL;
}

/* Something about a program that TempleOS has no words for. */
static void job_say(HostJob *j, const char *fmt, const char *a, const char *b) {
  char s[4300];
  snprintf(s, sizeof s, fmt, a, b);
  if (j->out == &out_std)
    host_log("%s", s);
  else {
    strncat(s, "\n", sizeof s - strlen(s) - 1);
    j->out->put(j->out, s, strlen(s));
  }
}

/* Run a host file, in its own folder if that is mounted; or, if the host
 * has none by that name, TempleOS's. */
static Bool run_file(HostJob *j, const char *file) {
  I64 size;
  Bool err = FALSE;
  U8 *name = NULL, *text = host_text_get(file, &size);
  if (!text && errno != ENOENT && errno != ENOTDIR) {
    job_say(j, errno == EISDIR ? "tosrun: can't read %s: %s; to use a folder, --mount it" : "tosrun: can't read %s: %s", file,
            strerror(errno));
    return FALSE;
  }
  if (text) name = drive_name(file);
  if (!text && !(name = find_on_drives(file))) {
    job_say(j, "tosrun: no file %s%s", file, "");
    return FALSE;
  }
  U8 *dir = StrNew(name ? name : (U8 *)"", NULL), *buf = NULL;
  StrLastRem(dir, (U8 *)"/", NULL);
  const Bool seen = name && (!text || host_names_ok(name));
  if (name && !seen && !host_names_ok(dir)) {     /* TempleOS doesn't see its folder either */
    Free(name);
    name = NULL;
  }
  if (!seen) {
    buf = MAlloc(size + 1, NULL);
    memcpy(buf, text, size + 1);
  }
  if (name) {
    U8 *old = DirCur(NULL, NULL);
    if (!dir[2]) CatPrint(dir, (U8 *)"/");     /* "D:": the '/' that was there fits */
    Cd(dir, FALSE);
    if (obj_program && !link_dir) link_dir = DirCur(NULL, NULL);
    if (buf)
      ExePutFile_err(buf, size, name, &err);
    else {
      U8 *st = MStrPrint((U8 *)"#include \"%s\";", (I64)name);
      ExePutS_err(st, name, 0, &err);
      Free(st);
    }
    if (obj_program && !link_cd) link_cd = DirCur(NULL, NULL);
    Cd(old, FALSE);
    Free(old);
    Free(name);
  } else {
    j->host_file = (U8 *)file;
    ExePutFile_err(buf, size, (U8 *)file, &err);
    j->host_file = NULL;
  }
  Free(buf);
  Free(dir);
  free(text);
  return !err;
}

/* ------------------------------------------------------------ a job
 *
 * It waits in jobs until job_place() has found it a terminal, then in
 * placed until the terminal's task begins it, and runs as the terminal's
 * job until it is over.  What lies in a task's memory for it is only a
 * number: a program can write over it, and then it may come never, or
 * twice. */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static HostJob *jobs, *placed;     /* the first one waiting */

/* Its number, a new one each time. */
static I64 job_placed(HostJob *j) {
  static I64 nums;
  mu_lock(&mu);
  j->num = ++nums;
  j->looks = 0;
  j->next = placed;
  placed = j;
  mu_unlock(&mu);
  return j->num;
}

/* It is the first one waiting again. */
static void job_again(HostJob *j) {
  mu_lock(&mu);
  j->next = jobs;
  __atomic_store_n(&jobs, j, __ATOMIC_RELEASE);
  mu_unlock(&mu);
}

/* The job with that number, or NULL: somebody has begun it. */
static HostJob *job_begin(I64 num) {
  mu_lock(&mu);
  HostJob **p = &placed, *j;
  while ((j = *p) && j->num != num) p = &j->next;
  if (j) *p = j->next;
  mu_unlock(&mu);
  return j;
}

/* From any thread: why does it not begin? */
Bool job_waits(HostJob *j, char *why, size_t max) {
  if (__atomic_load_n(&j->begun, __ATOMIC_ACQUIRE)) return FALSE;
  char name[TASK_NAME_LEN + 1] = "a program";
  const double secs = cpu0_stuck();
  CTask *const d = dbg_task(), *t = d ? d : tosrun_cpu_task[0];
  if ((secs > 1 || d) && t && in_mem((U64)t, sizeof *t)) {
    int n = 0;
    for (; n < TASK_NAME_LEN && t->task_name[n] > ' ' - 1 && t->task_name[n] < 0x7F; n++) name[n] = (char)t->task_name[n];
    name[n] = 0;
  }
  if (d)
    snprintf(why, max, "%s is in the debugger, and all others wait; G; ends that: tosrun --to %s --type '{CTRL+ALT+c}G;{ENTER}'", name, remote_id());
  else if (secs > 1) {
    const char key = break_time(t) > tS() - secs ? 'x' : 'c';     /* it has caught that, and goes on */
    snprintf(why, max, "%s keeps TempleOS to itself; <CTRL-ALT-%c> ends that: tosrun --to %s --type '{CTRL+ALT+%c}'", name, key, remote_id(), key);
  } else
    snprintf(why, max, "TempleOS is busy");
  return TRUE;
}

/* The terminal's job is over; j: if that is it.  One that has not begun
 * is for another terminal. */
static void job_over(Term *t, HostJob *j) {
  if (!j || !__atomic_compare_exchange_n(&t->job, &j, NULL, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
  t->begun = FALSE;
  if (!job_begin(j->num))
    j->over(j);
  else if (++j->moves < 5)
    job_again(j);
  else {
    j->status = 1;
    j->over(j);
  }
}

void DocUnlock_hook(CDoc *doc);
void cmd_line_answer(void);        /* exe.c */
void cmd_line_pmt_print(void);

/* Runs j in the task's terminal. */
static void job_run_it(HostJob *j) {
  if (opts.output && j->first) obj_task = Fs;    /* its statements are kept, and don't run */
  KTRY {
    Fs->new_answer = FALSE;
    for (volatile int i = 0; i < j->n; i++) {
      Bool err = FALSE;
      if (!j->progs[i].code)
        err = !run_file(j, j->progs[i].str);
      else
        ExePutS_err((U8 *)j->progs[i].str, NULL, 0, &err);
      if (err) j->status = 1;
    }
  } KCATCH {
    CDoc *doc = Fs->put_doc;
    j->status = 1;
    if (doc && doc->doc_signature == DOC_SIGNATURE_VAL) DocUnlock_hook(doc);
    except_report();
  } KEND
  j->host_file = NULL;
  if (obj_program) {
    obj_task = NULL;
    if (!j->status) link_program(opts.output);
  }
  if (j->answers) cmd_line_answer();
}

static void job_run(Term *t, HostJob *j) {
  KTRY {
    job_run_it(j);
  } KCATCH {                       /* its terminal is broken */
    j->status = 1;
    Fs->catch_except = TRUE;
  } KEND
  job_over(t, j);
}

/* TaskEnd(): the program ended with its task (Exit, Ctrl-Alt-X, its
 * window closed). */
void prog_task_end(CTask *task) {
  Term *t = term_of(task);
  if (!t) return;
  job_over(t, t->job);
  if (main_term == task) main_term = NULL;
  __atomic_store_n(&t->task, NULL, __ATOMIC_RELEASE);
}

/* Nobody caught it, not even job_run(): its stack is gone. */
void prog_task_threw(CTask *task) {
  Term *t = term_of(task);
  if (t && t->job) t->job->status = 1;
}

/* A new terminal, for the job. */
static void term_main(I64 num) {
  Term *t = term_of(Fs);
  HostJob *j = t ? job_begin(num) : NULL;
  if (!j) return;                  /* it got another one */
  t->begun = j->begun = TRUE;
  const Bool alone = j->alone = main_term && !j->first;
  Fs->win_inhibit = WIG_USER_TASK_DFT;
  j->status = 1;                   /* if there won't be one */
  k_call_ext_str0("DocTermNew");
  if (alone) {                     /* a quick job is over before anybody sees a window */
    I64 h[3] = {1, RAW_COLS - 2, (I64)Fs}, v[3] = {2, RAW_ROWS - 2, (I64)Fs};
    k_call_ext_str((U8 *)"WinHorz", 3, h);
    k_call_ext_str((U8 *)"WinVert", 3, v);
    t->show_at = cnts.jiffies + 150;
  } else {
    main_term = Fs;
    LBts(&Fs->display_flags, DISPLAYf_SHOW);
    k_call_ext_str0("WinMax");     /* the whole screen, and on top */
    k_call_ext_str0("WinZBufUpdate");
  }
  for (U8 let = 'D'; let <= 'L'; let++)          /* it starts in the first mounted folder */
    if (opts.drives[let - 'A']) {
      U8 dir[4] = {let, ':', '/', 0};
      Cd(dir, FALSE);
      break;
    }
  if (j->first) steps_go();
  j->status = 0;
  job_run(t, j);
  if (!alone) UserTaskCont();      /* a command line from now on */
}

/* The job's code, on the command line that runs it. */
static void echo_code(HostJob *j) {
  for (int i = 0; i < j->n; i++) {
    const char *s = j->progs[i].str;
    U8 b[256];
    int n = 0;
    if (!j->progs[i].code) n = snprintf((char *)b, 100, "#include \"%.80s\";", s);
    for (const char *p = s; j->progs[i].code && *p && *p != '\n' && n < 100; p++) {
      if (*p == '$') b[n++] = '$';
      b[n++] = (U8)*p;
    }
    b[n] = 0;
    Print((U8 *)"%s\n", (I64)b);
  }
}

/* The same in a terminal that waits at its prompt: called there by
 * JobsHndlr(), and another prompt comes after it. */
static I64 term_job(I64 num) {
  Term *t = term_of(Fs);
  HostJob *j = t && t->job ? job_begin(num) : NULL;
  if (!j) return 0;
  task_mend(Fs, TRUE);             /* what a program before this one wrote over is not this one's fault */
  KTRY {
    echo_code(j);
  } KCATCH {
    Fs->catch_except = TRUE;
  } KEND
  t->begun = j->begun = TRUE;
  LBtr(&Fs->task_flags, TASKf_CMD_LINE_PMT);
  job_run(t, j);
  LBts(&Fs->task_flags, TASKf_CMD_LINE_PMT);
  cmd_line_pmt_print();
  Print((U8 *)"$PT$");             /* DocGetStr2() takes what comes after the last of these */
  return 0;
}

/* ------------------------------------------------------------ jobs come in */

typedef struct Call { struct Call *next; void (*fn)(void *arg); void *arg; Bool taken, done; } Call;
static Call *calls;
static pthread_cond_t called = PTHREAD_COND_INITIALIZER;

/* From any thread: j->over() is called when it has run. */
void job_start(HostJob *j) {
  j->next = NULL;
  j->since = 0;
  mu_lock(&mu);
  HostJob **p = &jobs;
  while (*p) p = &(*p)->next;
  __atomic_store_n(p, j, __ATOMIC_RELEASE);
  mu_unlock(&mu);
  core_wake(&cpu_structs[0]);
}

/* Call fn(arg) on CPU 0 between two tasks, where nothing else touches
 * TempleOS's data, and wait for it.  FALSE: CPU 0 has been busy for secs
 * seconds; it was not called. */
Bool on_cpu0(void (*fn)(void *arg), void *arg, double secs) {
  Call c = {.fn = fn, .arg = arg};
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  ts.tv_sec += (time_t)secs;
  mu_lock(&mu);
  Call **p = &calls;
  while (*p) p = &(*p)->next;
  __atomic_store_n(p, &c, __ATOMIC_RELEASE);
  core_wake(&cpu_structs[0]);
  while (!c.done)
    if (c.taken)
      pthread_cond_wait(&called, &mu);
    else if (pthread_cond_timedwait(&called, &mu, &ts) == ETIMEDOUT && !c.taken) {
      for (p = &calls; *p != &c;) p = &(*p)->next;
      *p = c.next;
      break;
    }
  mu_unlock(&mu);
  return c.done;
}

/* A terminal that waits at its prompt, with nothing typed there. */
static Bool term_free(Term *t) {
  CTask *k = t ? t->task : NULL;
  if (!k || t->job || t->deaf || !TaskValidate(k) || Bt(&k->task_flags, TASKf_KILL_TASK) || k->gs != &cpu_structs[0] || k->popup_task ||
      !Bt(&k->task_flags, TASKf_CMD_LINE_PMT) || !Bt(&k->task_flags, TASKf_AWAITING_MSG))
    return FALSE;
  CDoc *doc = k->put_doc;
  if (!in_mem((U64)doc, sizeof *doc) || doc->doc_signature != DOC_SIGNATURE_VAL) return FALSE;
  CDocEntry *last = (CDocEntry *)doc->head.last;
  return last != (CDocEntry *)doc && in_mem((U64)last, sizeof(CDocEntryBase)) && last->type_u8 == DOCT_PMT;
}

/* Have the task call fn(arg) while it waits for a message. */
static void task_call(CTask *task, void *fn, I64 arg) {
  CJob *c = ACAlloc(sizeof(CJob));
  c->job_code = JOBT_CALL;
  c->flags = 1 << JOBf_FREE_ON_COMPLETE;
  c->addr = fn;
  c->fun_arg = (void *)arg;
  c->ctrl = &task->srv_ctrl;
  task_lock(&task->srv_ctrl.flags, JOBCf_LOCKED);
  LBtr(&task->task_flags, TASKf_IDLE);
  QueIns(c, task->srv_ctrl.last_waiting);
  spin_unlock_bit(&task->srv_ctrl.flags, JOBCf_LOCKED);
  TaskRstAwaitingMsg(task);
}

static U8 *job_name(HostJob *j) {
  static char buf[TASK_NAME_LEN];
  const char *n = !j->n || j->progs[0].code ? "Program" : j->progs[0].str, *s = strrchr(n, '/');
  snprintf(buf, sizeof buf, "%s", s ? s + 1 : n);
  return (U8 *)buf;
}

/* Find the job a terminal.  FALSE: the one for it may be free in a moment. */
static Bool job_place(HostJob *j) {
  Term *t = NULL;
  if (!j->since) j->since = cnts.jiffies;
  if (!j->first) {
    if (main_term && !TaskValidate(main_term)) main_term = NULL;
    if (main_term)
      t = term_of(main_term);
    else {
      t = term_of(sys_focus_task);
      for (int i = 0; i < terms_num && !term_free(t); i++) t = &terms[i];
    }
    if (!term_free(t)) {
      if (cnts.jiffies < j->since + 60) return FALSE;
      t = NULL;
    }
  }
  const I64 num = job_placed(j);
  if (t) {
    main_term = t->task;
    t->job = j;
    task_call(t->task, c2hc(term_job, "i", 'i'), num);
  } else {                         /* it runs when this CPU goes on to it */
    CTask *k = Spawn(c2hc(term_main, "i", 'v'), (U8 *)num, job_name(j), -1, NULL, USER_STK, 1 << JOBf_ADD_TO_QUE);
    if (!term_new(k, j)) throw_(CH8("OutMem"));
  }
  return TRUE;
}

/* It has no place after all.  FALSE: it has begun. */
static Bool job_unplace(HostJob *j) {
  if (!job_begin(j->num)) return FALSE;
  for (int i = 0; i < terms_num; i++)
    if (terms[i].job == j) {
      terms[i].deaf = TRUE;
      terms[i].job = NULL;
    }
  main_term = NULL;                /* another one, then */
  return TRUE;
}

/* Now and then, as the tasks run in turn: is there a job that its terminal
 * doesn't begin, as a program has written over what it waits with? */
static void jobs_look(void) {
  HostJob *late = NULL;
  mu_lock(&mu);
  for (HostJob *j = placed; j; j = j->next) {
    j->looks++;
    for (int i = 0; i < terms_num; i++)
      if (terms[i].job == j && (!TaskValidate(terms[i].task) || Bt(&terms[i].task->task_flags, TASKf_KILL_TASK))) j->looks = 99;
    if (j->looks > 40) late = j;
  }
  mu_unlock(&mu);
  if (late && job_unplace(late)) job_again(late);
}

/* In each frame the window manager comes by all windows, and does what is
 * in them.  When it waits in one for good, for a slave task of an ODE that
 * has ended, say, no other one is drawn either.  Then a Break takes it out
 * of there, and its catch does without what it was at. */
static void winmgr_late(void) {
  static U32 frames;
  static I64 since, seen, throws;
  const U32 now = __atomic_load_n(&vga_frames, __ATOMIC_ACQUIRE);
  if (cnts.jiffies > seen + JIFFY_FREQ / 2) since += cnts.jiffies - seen;       /* this CPU was busy: nobody waited */
  seen = cnts.jiffies;
  CTask *w = sys_winmgr_task, *at = winmgr_at();
  if (now != frames || throws != winmgr_throws || !at || IsDbgMode() || hw_faulting(w) ||
      Bt(&w->task_flags, TASKf_SUSPENDED)) {
    frames = now;
    throws = winmgr_throws;
    since = cnts.jiffies;
    return;
  }
  if (cnts.jiffies < since + 5 * JIFFY_FREQ) return;
  since = cnts.jiffies;
  host_log("tosrun: %s: the window manager waits for something in its window: it goes on without", at->task_name);
  ctrls_threw();
  w->rip = (I64)C2HC(Break, "", 'v');
  w->wake_jiffy = 0;
  TaskRstAwaitingMsg(w);
}

/* The window manager ends when an exception in it finds no catch, as a
 * program has written over it.  A new one, as StartOS.HC makes it. */
static void winmgr_check(void) {
  if (!Bt(&sys_run_level, RLf_WINMGR)) return;
  if (sys_winmgr_task != adam_task && TaskValidate(sys_winmgr_task)) {
    winmgr_late();
    return;
  }
  CHashFun *f = (CHashFun *)HashFind((U8 *)"WinMgrTask", adam_task->hash_table, HTT_FUN, 1);
  if (!f) return;
  sys_task_being_scrn_updated = NULL;
  sys_winmgr_task = Spawn(f->exe_addr, NULL, (U8 *)"Window Mgr", -1, adam_task, 0, 1 << JOBf_ADD_TO_QUE);
  host_log("tosrun: the window manager ended: there is a new one");
}

/* No memory for a terminal, say.  When TOSRUN has just started no program is there that could give some back. */
#define JOB_PATIENCE(j) (((j)->first ? 3 : 30) * JIFFY_FREQ)

static CTask *busy;                /* who is in prog_poll(), and where on its stack */
static U64 busy_sp;

/* The task ends, wherever it is: it doesn't come back there.  Its children
 * can take a while to end first. */
void prog_task_ends(CTask *task) {
  if (busy == task) busy = NULL;
}

/* For kill -QUIT: what the jobs do. */
int prog_dump(char *d, int max) {
  int n = snprintf(d, (size_t)max, "poll: task %p sp %#lx rsp %#lx; waiting:", (void *)busy, (unsigned long)busy_sp,
                   busy && in_mem((U64)busy, sizeof *busy) ? (unsigned long)busy->rsp : 0);
  for (HostJob *j = jobs; j && n < max; j = j->next) n += snprintf(d + n, (size_t)(max - n), " %ld", j->num);
  if (n < max) n += snprintf(d + n, (size_t)(max - n), "; placed:");
  for (HostJob *j = placed; j && n < max; j = j->next) n += snprintf(d + n, (size_t)(max - n), " %ld/%d", j->num, j->looks);
  if (n < max) n += snprintf(d + n, (size_t)(max - n), "; terminals:");
  for (int i = 0; i < terms_num && n < max; i++)
    if (terms[i].task)
      n += snprintf(d + n, (size_t)(max - n), " %p%s%s%s:%ld", (void *)terms[i].task, terms[i].task == main_term ? "*" : "",
                    terms[i].begun ? "+" : "", terms[i].deaf ? "-" : "", terms[i].job ? terms[i].job->num : 0);
  if (n < max) n += snprintf(d + n, (size_t)(max - n), "\n");
  return n < max ? n : max;
}

/* CPU 0, between two tasks. */
void prog_poll(void) {
  const U64 sp = (U64)__builtin_frame_address(0);
  static I64 show_next;            /* when to look at hidden terminals */
  static I64 place_next;           /* ... and to try again with a job that got no memory */
  if ((!__atomic_load_n(&jobs, __ATOMIC_ACQUIRE) || cnts.jiffies < place_next) && !__atomic_load_n(&calls, __ATOMIC_ACQUIRE) &&
      cnts.jiffies < show_next)
    return;
  if (!Bt(&sys_run_level, RLf_ADAM_SERVER)) return;
  if (Bt(&Fs->task_flags, TASKf_KILL_TASK) && Fs != adam_task) return;
  /* Still in there?  An exception can have taken it out, or it is to end. */
  if (busy && TaskValidate(busy) && !Bt(&busy->task_flags, TASKf_KILL_TASK) && (busy == Fs ? sp : (U64)busy->rsp) < busy_sp) return;
  busy = Fs;
  busy_sp = sp;
  mu_lock(&mu);
  for (Call *c; (c = calls);) {
    calls = c->next;
    c->taken = TRUE;
    mu_unlock(&mu);
    KTRY {
      c->fn(c->arg);
    } KCATCH {                     /* somebody wrote over what it goes by; the task that runs has nothing to do with it */
    } KEND
    mu_lock(&mu);
    c->done = TRUE;
    pthread_cond_broadcast(&called);
  }
  for (HostJob *j; cnts.jiffies >= place_next && (j = jobs);) {
    jobs = j->next;
    mu_unlock(&mu);
    volatile Bool ok = FALSE;
    volatile I64 threw = 0;
    KTRY {
      ok = job_place(j);
    } KCATCH {
      threw = Fs->except_ch;
      job_unplace(j);
      main_term = NULL;
      place_next = cnts.jiffies + JIFFY_FREQ / 5;
    } KEND
    if (!ok && cnts.jiffies > j->since + JOB_PATIENCE(j)) {
      host_log("tosrun: %s did not begin: %s", (char *)job_name(j), threw == CH8("OutMem") ? "there is not enough memory" : "it found no terminal");
      j->status = 1;
      j->over(j);
      ok = TRUE;
    }
    if (!ok) job_again(j);
    mu_lock(&mu);
    if (!ok) break;
  }
  mu_unlock(&mu);
  if (cnts.jiffies >= show_next) {
    show_next = cnts.jiffies + 50;
    jobs_look();
    KTRY {
      winmgr_check();
      for (int i = 0; i < terms_num; i++) {
        Term *t = &terms[i];
        if (!t->task || !t->show_at || cnts.jiffies < t->show_at || !TaskValidate(t->task)) continue;
        t->show_at = 0;
        LBts(&t->task->display_flags, DISPLAYf_SHOW);
        I64 a[2] = {(I64)t->task, TRUE};
        k_call_ext_str((U8 *)"WinToTop", 2, a);
      }
    } KCATCH {
    } KEND
  }
  busy = NULL;
}
