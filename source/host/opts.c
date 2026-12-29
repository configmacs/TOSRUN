/* opts.c --- the command line.
 *
 * One table describes the options, for the parser and for --help.  An
 * option's value is the next argument, or follows a '=': --mount DIR,
 * --mount=DIR.  Programs run in the order they are given, and so do the
 * steps (--type, --wait, --shot ...).  With --to ID, all that is for a TOSRUN
 * that runs already. */
#include "../tosrun.h"
#include "host.h"
#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

Opts opts = {.boot = 'C', .b_blks = B_BLKS};

enum {
  O_CODE, O_OUTPUT, O_EMBED, O_NO_EMBED, O_MOUNT, O_BOOT, O_B_SIZE, O_INSTALL, O_RESET, O_LIGHT, O_FULL, O_ROOT, O_NO_PATCH, O_PATCH,
  O_SKIP_PATCH, O_LIST_PATCHES, O_VIEW, O_WINDOW, O_SCALE, O_HEADLESS, O_EMACS, O_TYPE, O_WAIT, O_SHOT, O_SCREEN, O_READ, O_SHOW, O_HIDE,
  O_BACKGROUND, O_ID, O_LIST, O_TO, O_CLOSE, O_QUIT, O_WAV, O_CPUS, O_TEE, O_DUMP, O_VERBOSE, O_HELP
};
#define TO 1                       /* goes with --to */

static const struct Opt {
  int id;                          /* -1: a heading */
  char ch;                         /* its one-letter form, or 0 */
  const char *name, *val, *help;
  int flags;
} table[] = {
    {-1, 0, "Programs", NULL, NULL},
    {O_CODE, 'e', "exec", "CODE", "run HolyC code", TO},
    {O_OUTPUT, 'o', "output", "FILE", "don't run the program: make it an executable, FILE, that\nruns without TOSRUN"},
    {O_EMBED, 0, "embed", "FILE", "with -o: put a file, or a folder, in the program, besides\nthose that it names"},
    {O_NO_EMBED, 0, "no-embed", NULL, "with -o: no files in the program but those of --embed"},
    {-1, 0, "Drives: C: is TempleOS, D: to L: are your folders, and A: and B: are in memory", NULL, NULL},
    {O_MOUNT, 'm', "mount", "DIR", "mount a folder as the next free drive from D:, or\nwith a letter: --mount E:DIR", TO},
    {O_BOOT, 'b', "boot", "L", "boot from drive L, not C"},
    {O_B_SIZE, 0, "b-size", "SIZE", "the size of B:, such as 512M or 2G (default: 64M).  It is\nempty at each start; Mount makes an A:"},
    {O_INSTALL, 0, "install", "DIR", "install TempleOS in the folder DIR, not as C:"},
    {O_RESET, 0, "factory-reset", NULL, "install TempleOS as C: again, and keep the old C: beside\nthe new one"},
    {O_LIGHT, 0, "light", NULL, "install the light TempleOS, without demos, games and apps:\nwith --install, --factory-reset, or if there is no C: yet"},
    {O_FULL, 0, "full", NULL, "the same for the full TempleOS, which is the default"},
    {O_ROOT, 0, "root", "DIR", "the folder with C: (default: ~/.local/share/tosrun)"},
    {-1, 0, "Patches: fixes for bugs in TempleOS", NULL, NULL},
    {O_NO_PATCH, 0, "no-patch", NULL, "none of them"},
    {O_PATCH, 0, "patch", "A,B", "only these"},
    {O_SKIP_PATCH, 0, "skip-patch", "A,B", "all but these"},
    {O_LIST_PATCHES, 0, "list-patches", NULL, "what there is"},
    {-1, 0, "Screen and sound", NULL, NULL},
    {O_VIEW, 0, "view", "X,Y,W,H", "show these pixels: the screen goes on past 640x480, to\nnegative X and Y too.  Or \"fit\": as much as the window has\nroom for", TO},
    {O_WINDOW, 0, "window", "X,Y,W,H", "the window's place and size on your desktop", TO},
    {O_SCALE, 0, "scale", "N", "or its size: N times the view"},
    {O_HEADLESS, 0, "headless", NULL, "no window"},
    {O_EMACS, 0, "emacs-socket", "PATH", "show the screen in Emacs (see lisp/tosrun-screen.el)", TO},
    {O_WAV, 0, "wav", "FILE", "record the PC speaker to a WAV file"},
    {-1, 0, "Steps, done in this order once TempleOS or the program is up", NULL, NULL},
    {O_TYPE, 0, "type", "TEXT", "type on the keyboard: text, {ENTER} {ESC} {CTRL+x}\n{F1} {WAIT:ms} {MS:x,y} {CLICK} ...", TO},
    {O_WAIT, 0, "wait", "SECS", "wait", TO},
    {O_SHOT, 0, "shot", "FILE", "write a PNG of the screen: now, or with no --type or\n--wait before it, at exit", TO},
    {O_SCREEN, 0, "screen", NULL, "print the text on the screen", TO},
    {O_READ, 0, "read", NULL, "print what programs and command lines printed since the\nlast --read", TO},
    {O_SHOW, 0, "show", NULL, "open the window, or bring it to the front", TO},
    {O_HIDE, 0, "hide", NULL, "close the window, and go on without it", TO},
    {-1, 0, "Running in the background", NULL, NULL},
    {O_BACKGROUND, 0, "background", NULL, "no window: print the ID of this TOSRUN when it is up and\nthe steps are done, and leave it running"},
    {O_ID, 0, "id", "NAME", "an ID of your choice (default: four random characters)"},
    {O_LIST, 0, "list", NULL, "show the ones that run, by ID", TO},
    {O_TO, 0, "to", "ID", "do the rest of this command in that one: programs, steps\nand --mount.  With nothing else: HolyC from stdin, line\nby line", TO},
    {O_CLOSE, 0, "close", "ID", "end it; \"all\" ends all of them", TO},
    {-1, 0, "Running", NULL, NULL},
    {O_QUIT, 0, "quit", "SECS", "exit after SECS seconds"},
    {O_CPUS, 0, "cpus", "N", "TempleOS CPUs (default: one per host CPU)"},
    {O_TEE, 0, "tee", NULL, "copy the text of every task to stdout"},
    {O_DUMP, 0, "dump", NULL, "at --quit, show where every CPU is"},
    {O_VERBOSE, 'v', "verbose", NULL, "say more", TO},
    {O_HELP, 'h', "help", NULL, "this text", TO},
};

static void help(FILE *f) {
  fprintf(f, "usage: tosrun [options] [FILE.HC ...]\n\n"
             "With no program: the TempleOS desktop.  With files or -e, TempleOS boots and\n"
             "runs them in a terminal of their own, with their text on stdout too; TOSRUN exits\n"
             "when they end, with status 1 after an exception.  A file named - is stdin.\n");
  for (size_t i = 0; i < ARRAY_LEN(table); i++) {
    const struct Opt *o = &table[i];
    char left[64];
    if (o->id < 0) {
      fprintf(f, "\n%s\n", o->name);
      continue;
    }
    snprintf(left, sizeof left, "%c%c%c --%s%s%s", o->ch ? '-' : ' ', o->ch ? o->ch : ' ', o->ch ? ',' : ' ', o->name,
             o->val ? " " : "", o->val ? o->val : "");
    for (const char *h = o->help; h; h = strchr(h, '\n') ? strchr(h, '\n') + 1 : NULL) {
      fprintf(f, "  %-24s %.*s\n", left, (int)strcspn(h, "\n"), h);
      *left = 0;
    }
  }
}

static void step(int kind, const char *str, double num);

static double number(const struct Opt *o, const char *v, double lo, double hi) {
  char *e;
  double d = strtod(v, &e);
  if (e == v || *e || !(d >= lo && d <= hi)) host_die("--%s %s: not a number from %g to %g", o->name, v, lo, hi);
  return d;
}

/* "X,Y,W,H" */
static HostView rect(const struct Opt *o, const char *v, I64 max) {
  long n[4];
  int used = 0;
  if (sscanf(v, "%ld,%ld,%ld,%ld%n", n, n + 1, n + 2, n + 3, &used) != 4 || v[used])
    host_die("--%s %s: it takes X,Y,WIDTH,HEIGHT", o->name, v);
  if (n[2] < VIEW_MIN || n[3] < VIEW_MIN || n[2] > max || n[3] > max)
    host_die("--%s %s: the size is from %dx%d to %ldx%ld", o->name, v, VIEW_MIN, VIEW_MIN, (long)max, (long)max);
  return (HostView){n[0], n[1], n[2], n[3]};
}

/* --view: a width of 0 is "fit". */
static HostView view_opt(const struct Opt *o, const char *v) {
  if (!strcmp(v, "fit")) return (HostView){0};
  HostView r = rect(o, v, VIEW_MAX);
  if (r.x < -CANVAS_LIM || r.y < -CANVAS_LIM || r.x > CANVAS_LIM - r.w || r.y > CANVAS_LIM - r.h)
    host_die("--view %s: X and Y go from %d to %d", v, -CANVAS_LIM, CANVAS_LIM - 1);
  return r;
}

static void step(int kind, const char *str, double num) {
  if (opts.nsteps == ARRAY_LEN(opts.steps)) host_die("too many steps");
  opts.steps[opts.nsteps++] = (Step){.kind = kind, .str = str, .num = num};
}

static char *read_stdin(void) {
  size_t n = 0, cap = 0;
  char *s = NULL;
  for (;;) {
    if (n + 4096 > cap && !(s = realloc(s, cap = 2 * cap + 8192))) host_die("too much text on stdin");
    size_t got = fread(s + n, 1, 4095, stdin);
    if (!got) break;
    n += got;
  }
  s[n] = 0;
  return s;
}

static void program(const char *s, Bool code) {
  if (opts.nprogs == ARRAY_LEN(opts.progs)) host_die("too many programs");
  opts.progs[opts.nprogs++] = (Prog){s, code};
}

static char *folder(const char *what, const char *dir) {
  struct stat st;
  char *r = realpath(dir, NULL);
  if (!r) host_die("%s %s: %s", what, dir, strerror(errno));
  if (stat(r, &st) || !S_ISDIR(st.st_mode)) host_die("%s %s: it is not a folder", what, dir);
  return r;
}

static int drive_letter(int ch) { return ch >= 'a' && ch <= 'z' ? ch - 32 : ch; }

/* "64M", "2G", in blocks */
static I64 blks_opt(const struct Opt *o, const char *v) {
  static const char units[] = "KMG";
  char *e;
  const double d = strtod(v, &e);
  const char *u = e > v && *e && (!e[1] || (drive_letter((U8)e[1]) == 'B' && !e[2])) ? strchr(units, drive_letter((U8)*e)) : NULL;
  const double blks = u ? d * (double)(2LL << 10 * (u - units)) : 0;
  if (!(blks >= 128 && blks <= (double)(1LL << 35))) host_die("--%s %s: it takes a size from 64K to 16384G, such as 512M", o->name, v);
  return (I64)blks;
}

/* --mount DIR, --mount E:DIR */
static void mount(const char *v) {
  if (v[0] && v[1] == ':') {
    int let = drive_letter((U8)v[0]);
    if (let < 'D' || let > 'L') host_die("--mount %s: the letters are D to L", v);
    if (opts.drives[let - 'A']) host_die("--mount %s: %c: is %s already", v, let, opts.drives[let - 'A']);
    opts.drives[let - 'A'] = (char *)v + 2;
  } else {
    if (opts.nmounts == ARRAY_LEN(opts.mounts)) host_die("--mount %s: no free drive letter", v);
    opts.mounts[opts.nmounts++] = v;
  }
}

/* The host folders of the mounted drives.  After --install, which may make
 * one of them. */
void opts_drives(void) {
  for (int i = 0; i < 26; i++)
    if (opts.drives[i]) opts.drives[i] = folder("--mount", opts.drives[i]);
}

/* What only makes sense together. */
static void check(const char *not_to) {
  const Bool client = opts.to || opts.list || opts.ncloses;
  if (client && not_to)
    host_die("--%s is for a TOSRUN that starts, not with --%s", not_to, opts.to ? "to" : opts.list ? "list" : "close");
  if (opts.to) {
    /* Here TOSRUN runs already: a folder without a letter gets the next free
     * drive there, and the steps all come now. */
    for (int i = 0; i < 26; i++)
      if (opts.drives[i]) opts.drives[i] = folder("--mount", opts.drives[i]);
    for (int i = 0; i < opts.nmounts; i++) opts.mounts[i] = folder("--mount", opts.mounts[i]);
    if (host_emacs_socket) step(STEP_FRONT, host_emacs_socket, 0);
    return;
  }
  if (opts.output) {
    const char *slash = strrchr(opts.output, '/');
    if (!opts.nprogs) host_die("--output %s: of which program?", opts.output);
    if (!strcmp(slash ? slash + 1 : opts.output, "tosrun"))
      host_die("--output %s: choose another name; the program would have its files in ~/.local/share/tosrun, as TOSRUN has its C:", opts.output);
    host_headless = TRUE;
  }
  if (opts.light && opts.full) host_die("--light and --full: it is one or the other");
  if (client && (opts.nprogs || opts.nsteps || opts.nmounts)) host_die("in which TOSRUN?  Say --to ID; tosrun --list shows them");
  for (int i = 0; i < opts.nmounts; i++) {
    int l = 'D';
    while (l <= 'L' && opts.drives[l - 'A']) l++;
    if (l > 'L') host_die("--mount %s: no free drive letter", opts.mounts[i]);
    opts.drives[l - 'A'] = (char *)opts.mounts[i];
  }
  /* The steps before the first --type or --wait: how it starts, and a
   * picture at its end. */
  int n = 0;
  for (; n < opts.nsteps; n++) {
    const Step *s = &opts.steps[n];
    if (s->kind == STEP_SHOT)
      opts.exit_shot = s->str;
    else if (s->kind == STEP_WINDOW) {
      host_win = s->view;
      opts.window_given = TRUE;
    }
    else if (s->kind == STEP_VIEW && !s->view.w)
      view_fit = opts.window_given = TRUE;
    else if (s->kind == STEP_VIEW) {
      view_fit = FALSE;
      opts.window_given = TRUE;
      view_set(s->view.x, s->view.y, s->view.w, s->view.h);
    } else
      break;
  }
  opts.nsteps -= n;
  memmove(opts.steps, opts.steps + n, opts.nsteps * sizeof *opts.steps);
  if (opts.output && (opts.nsteps || opts.exit_shot || opts.background))
    host_die("--output only makes the program: no steps, and not in the background");
  if (opts.background) {
    host_headless = TRUE;
    for (int i = 0; i < opts.nsteps; i++)
      if (opts.steps[i].kind == STEP_SCREEN || opts.steps[i].kind == STEP_READ)
        host_die("--%s: with --background, ask for it afterwards: tosrun --to ID --%s",
                 opts.steps[i].kind == STEP_READ ? "read" : "screen", opts.steps[i].kind == STEP_READ ? "read" : "screen");
  }
}

static int arg_n;
static char **arg_v;
static Bool *arg_prog;             /* a program, or its -e */

/* The arguments to start over with: without those done once, and maybe
 * without the programs. */
char **reboot_args(Bool progs) {
  int argc = arg_n, n = 0;
  char **argv = arg_v, **res = host_need(calloc(argc + 1, sizeof(char *)));
  for (int i = 0; i < argc; i++) {
    if (arg_prog[i] && !progs) continue;
    static const char *once[] = {"--install", "--type", "--wait", "--shot", "--id", "--factory-reset", "--screen", "--read",
                                 "--show", "--hide", "--background", "--light", "--full"};
    Bool skip = FALSE;
    for (size_t k = 0; i && !skip && k < ARRAY_LEN(once); k++) {
      size_t l = strlen(once[k]);
      if (strncmp(argv[i], once[k], l) || (argv[i][l] && argv[i][l] != '=')) continue;
      skip = TRUE;
      if (k < 5 && !argv[i][l]) i++;     /* and its value */
    }
    if (!skip) res[n++] = argv[i];
  }
  return res;
}

static void option(const struct Opt *o, const char *v) {
  switch (o->id) {
    case O_CODE: program(strcmp(v, "-") ? v : read_stdin(), TRUE); break;
    case O_OUTPUT: opts.output = v; break;
    case O_EMBED:
      if (opts.nembeds == ARRAY_LEN(opts.embeds)) host_die("--embed %s: too many; use a folder", v);
      opts.embeds[opts.nembeds++] = v;
      break;
    case O_NO_EMBED: opts.no_embed = TRUE; break;
    case O_MOUNT: mount(v); break;
    case O_BOOT:
      opts.boot = (char)drive_letter((U8)v[0]);
      if (opts.boot < 'A' || opts.boot > 'Z' || (v[1] && (v[1] != ':' || v[2])))
        host_die("--boot %s: not a drive letter", v);
      opts.boot_given = TRUE;
      break;
    case O_B_SIZE: opts.b_blks = blks_opt(o, v); break;
    case O_INSTALL: opts.install = v; break;
    case O_RESET: opts.reset = TRUE; break;
    case O_LIGHT: opts.light = TRUE; break;
    case O_FULL: opts.full = TRUE; break;
    case O_ROOT: opts.root = folder("--root", v); break;
    case O_NO_PATCH: patches_select("", TRUE); break;
    case O_PATCH: patches_select(v, TRUE); break;
    case O_SKIP_PATCH: patches_select(v, FALSE); break;
    case O_LIST_PATCHES: patches_list(); exit(0);
    case O_VIEW:
      step(STEP_VIEW, v, 0);
      opts.steps[opts.nsteps - 1].view = view_opt(o, v);
      break;
    case O_WINDOW:
      step(STEP_WINDOW, v, 0);
      opts.steps[opts.nsteps - 1].view = rect(o, v, 32767);
      break;
    case O_SCALE:
      host_scale = (I64)number(o, v, 1, 16);
      opts.window_given = TRUE;
      break;
    case O_HEADLESS: host_headless = TRUE; break;
    case O_EMACS: {
      char *full = NULL;               /* for --to: the other TOSRUN runs in another folder */
      if (v[0] != '/' && (full = getcwd(NULL, 0))) {
        char *p = host_need(malloc(strlen(full) + strlen(v) + 2));
        sprintf(p, "%s/%s", full, v);
        v = p;
      }
      free(full);
      host_emacs_socket = v;
      break;
    }
    case O_WAV: snd_wav_filename = (U8 *)v; break;
    case O_TYPE: step(STEP_TYPE, strcmp(v, "-") ? v : read_stdin(), 0); break;
    case O_WAIT: step(STEP_WAIT, NULL, number(o, v, 0, 1e6)); break;
    case O_SHOT: step(STEP_SHOT, v, 0); break;
    case O_SCREEN: step(STEP_SCREEN, NULL, 0); break;
    case O_READ: step(STEP_READ, NULL, 0); break;
    case O_SHOW: step(STEP_SHOW, NULL, 0); break;
    case O_HIDE: step(STEP_HIDE, NULL, 0); break;
    case O_BACKGROUND: opts.background = TRUE; break;
    case O_ID:
      if (!id_ok(v) || !strcmp(v, "all")) host_die("--id %s: it takes up to 32 letters, digits, - and _", v);
      opts.id = v;
      break;
    case O_LIST: opts.list = TRUE; break;
    case O_TO:
      if (!id_ok(v)) host_die("--to %s: that is no ID; tosrun --list shows them", v);
      opts.to = v;
      break;
    case O_CLOSE:
      if (!id_ok(v)) host_die("--close %s: that is no ID; tosrun --list shows them", v);
      if (opts.ncloses == ARRAY_LEN(opts.closes)) host_die("too many of --close");
      opts.closes[opts.ncloses++] = v;
      break;
    case O_QUIT: opts.quit = number(o, v, 0.001, 1e9); break;
    case O_CPUS:
      opts.cpus = (int)number(o, v, 1, MP_PROCESSORS_NUM);
      opts.cpus_given = TRUE;
      break;
    case O_TEE: tosrun_tee = TRUE; break;
    case O_DUMP: opts.dump = TRUE; break;
    case O_VERBOSE: tosrun_verbose++; break;
    case O_HELP: help(stdout); exit(0);
  }
}

void opts_parse(int argc, char **argv) {
  const char *not_to = NULL;       /* the first option that does not go with --to */
  arg_n = argc;
  arg_v = argv;
  arg_prog = host_need(calloc(argc + 1, sizeof(Bool)));
  patches_select(NULL, FALSE);
  for (int i = 1; i < argc; i++) {
    const char *a = argv[i], *v = NULL;
    const struct Opt *o = NULL;
    if (!strcmp(a, "--")) {
      for (arg_prog[i] = TRUE; ++i < argc; arg_prog[i] = TRUE) program(argv[i], FALSE);
      break;
    }
    if (a[0] != '-' || !a[1]) {
      arg_prog[i] = TRUE;
      if (*a == '-')
        program(read_stdin(), TRUE);
      else
        program(a, FALSE);
      continue;
    }
    if (a[1] == '-') {
      size_t n = strcspn(a + 2, "=");
      for (size_t k = 0; k < ARRAY_LEN(table); k++)
        if (table[k].id >= 0 && strlen(table[k].name) == n && !strncmp(table[k].name, a + 2, n)) o = &table[k];
      if (a[2 + n]) v = a + 3 + n;
    } else
      for (size_t k = 0; k < ARRAY_LEN(table); k++)
        if (table[k].id >= 0 && table[k].ch == a[1] && !a[2]) o = &table[k];
    if (!o) host_die("no option %s; tosrun --help shows them", a);
    arg_prog[i] = o->id == O_CODE;
    if (o->val && !v) {
      if (++i == argc) host_die("--%s needs a value: %s", o->name, o->val);
      v = argv[i];
      arg_prog[i] = o->id == O_CODE;
    } else if (!o->val && v)
      host_die("--%s takes no value", o->name);
    if (!(o->flags & TO) && !not_to) not_to = o->name;
    option(o, v);
  }
  if (getenv("TOSRUN_BACKGROUND")) opts.background = TRUE;   /* it rebooted: background() */
  check(not_to);
}
