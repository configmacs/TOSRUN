/* opts.c --- the command line: tos [COMMAND] [options] [arguments].
 *
 * table says which commands take an option; help.c has what tos help prints.
 * An option's value is the next argument, or follows a '=': --mount DIR,
 * --mount=DIR.  Programs run in the order they are given, and so do the
 * steps (--type, --wait, --shot ...).  With tos send, all that is for a TOS
 * that runs already. */
#include "../tos.h"
#include "host.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

#define DRAW_START {.scale = 1, .bg = TRANSPARENT, .label_color = LTGREEN, .time = 0.35, .rates = {3, 2, 1}, .max_size = 2048, .max_work = 128 << 20}
Opts opts = {.boot = 'C', .b_blks = B_BLKS, .draw = DRAW_START};

static const char *const cmd_names[CMD_NUM] = {
    [CMD_RUN] = "run",         [CMD_BUILD] = "build",     [CMD_START] = "start", [CMD_SEND] = "send",       [CMD_LIST] = "list", [CMD_STOP] = "stop",
    [CMD_LINT] = "lint",       [CMD_EXTRACT] = "extract", [CMD_INSTALL] = "install", [CMD_RESET] = "reset", [CMD_PATCHES] = "patches", [CMD_HELP] = "help"};

enum {
  O_CODE, O_OUTPUT, O_EMBED, O_NO_EMBED, O_MOUNT, O_BOOT, O_B_SIZE, O_ROOT, O_LIGHT, O_NO_PATCH, O_PATCH, O_SKIP_PATCH, O_VIEW, O_WINDOW,
  O_SCALE, O_HEADLESS, O_EMACS, O_WAV, O_TYPE, O_WAIT, O_SHOT, O_SCREEN, O_READ, O_SHOW, O_HIDE, O_ID, O_CPUS, O_QUIT, O_TEE, O_DUMP,
  O_VERBOSE, O_FORMAT, O_BG, O_COLOR, O_LABEL, O_LABEL_COLOR, O_LABEL_START, O_GRID, O_MARGIN, O_FRAMES, O_DELAY, O_TIME, O_RATES,
  O_DITHER, O_HEADER, O_MAX_SIZE, O_MAX_WORK, O_MANY, O_ALL, O_TREE, O_NO_TREE, O_AOT, O_WERROR, O_QUIET, O_DISABLE, O_ENABLE, O_LIST_RULES,
  O_EXPLAIN, O_DEBUG_INDEX, O_HELP, O_VERSION
};

#define RUN (1 << CMD_RUN)
#define BUILD (1 << CMD_BUILD)
#define START (1 << CMD_START)
#define SEND (1 << CMD_SEND)
#define LINT (1 << CMD_LINT)
#define EXTRACT (1 << CMD_EXTRACT)
#define SETUP (1 << CMD_INSTALL | 1 << CMD_RESET)
#define ALL ((1 << CMD_NUM) - 1)
#define ONCE (1 << CMD_NUM)        /* not done again after Reboot() */
#define DRAWS (EXTRACT | 2 << CMD_NUM)                                  /* about a picture that tos extract draws */

static const struct Opt {
  int id;
  char ch;                         /* its one-letter form, or 0 */
  const char *name, *val;          /* name: NULL if it has only that; val: what its value is called, or NULL if it has none */
  int cmds;                        /* the commands that take it */
} table[] = {
    {O_CODE, 'e', "exec", "CODE", RUN | BUILD | START | SEND},
    {O_OUTPUT, 'o', "output", "PROG", BUILD},
    {O_OUTPUT, 'o', NULL, "FILE", EXTRACT},
    {O_EMBED, 0, "embed", "FILE", BUILD},
    {O_NO_EMBED, 0, "no-embed", NULL, BUILD},
    {O_MOUNT, 'm', "mount", "DIR", RUN | BUILD | START | SEND},
    {O_BOOT, 'b', "boot", "L", RUN | BUILD | START},
    {O_B_SIZE, 0, "b-size", "SIZE", RUN | BUILD | START},
    {O_ROOT, 0, "root", "DIR", RUN | BUILD | START | SETUP},
    {O_LIGHT, 0, "light", NULL, RUN | START | SETUP},
    {O_NO_PATCH, 0, "no-patch", NULL, RUN | BUILD | START | SETUP},
    {O_PATCH, 0, "patch", "A,B", RUN | BUILD | START | SETUP},
    {O_SKIP_PATCH, 0, "skip-patch", "A,B", RUN | BUILD | START | SETUP},
    {O_VIEW, 0, "view", "X,Y,W,H", RUN | BUILD | START | SEND},
    {O_WINDOW, 0, "window", "X,Y,W,H", RUN | BUILD | START | SEND},
    {O_SCALE, 0, "scale", "N", RUN | BUILD | START},
    {O_HEADLESS, 0, "headless", NULL, RUN},
    {O_EMACS, 0, "emacs-socket", "PATH", RUN | START | SEND},
    {O_WAV, 0, "wav", "FILE", RUN | START},
    {O_TYPE, 0, "type", "TEXT", RUN | START | SEND | ONCE},
    {O_WAIT, 0, "wait", "SECS", RUN | START | SEND | ONCE},
    {O_SHOT, 0, "shot", "FILE", RUN | START | SEND | ONCE},
    {O_SCREEN, 0, "screen", NULL, RUN | SEND | ONCE},
    {O_READ, 0, "read", NULL, RUN | SEND | ONCE},
    {O_SHOW, 0, "show", NULL, RUN | START | SEND | ONCE},
    {O_HIDE, 0, "hide", NULL, RUN | START | SEND | ONCE},
    {O_ID, 0, "id", "NAME", START | ONCE},
    {O_CPUS, 0, "cpus", "N", RUN | BUILD | START},
    {O_QUIT, 0, "quit", "SECS", RUN | START},
    {O_TEE, 0, "tee", NULL, RUN | START},
    {O_DUMP, 0, "dump", NULL, RUN | START},
    {O_VERBOSE, 'v', "verbose", NULL, RUN | BUILD | START | SEND},
    {O_ALL, 0, "all", NULL, LINT},
    {O_TREE, 0, "tree", "DIR", LINT},
    {O_NO_TREE, 0, "no-tree", NULL, LINT},
    {O_AOT, 0, "aot", NULL, LINT},
    {O_WERROR, 0, "werror", NULL, LINT},
    {O_QUIET, 0, "quiet", NULL, LINT},
    {O_DISABLE, 0, "disable", "TLnnn", LINT},
    {O_ENABLE, 0, "enable", "TLnnn", LINT},
    {O_LIST_RULES, 0, "list-rules", NULL, LINT},
    {O_EXPLAIN, 0, "explain", "TLnnn", LINT},
    {O_DEBUG_INDEX, 0, "debug-index", NULL, LINT},
    {O_FORMAT, 0, "format", "KIND", DRAWS},
    {O_SCALE, 0, "scale", "N", DRAWS},
    {O_BG, 0, "bg", "COLOR", DRAWS},
    {O_COLOR, 0, "color", "COLOR", DRAWS},
    {O_LABEL, 0, "label", "TEXT", DRAWS},
    {O_LABEL_COLOR, 0, "label-color", "C", DRAWS},
    {O_LABEL_START, 0, "label-from-start", NULL, DRAWS},
    {O_GRID, 0, "grid", NULL, DRAWS},
    {O_MARGIN, 0, "margin", "N", DRAWS},
    {O_FRAMES, 0, "frames", "N", DRAWS},
    {O_DELAY, 0, "delay", "CS", DRAWS},
    {O_TIME, 0, "time", "T", DRAWS},
    {O_RATES, 0, "rates", "Z,Y,X", DRAWS},
    {O_DITHER, 0, "dither", "KIND", DRAWS},
    {O_HEADER, 0, "header", NULL, DRAWS},
    {O_MAX_SIZE, 0, "max-size", "N", DRAWS},
    {O_MAX_WORK, 0, "max-work", "N", DRAWS},
    {O_MANY, 0, "many", NULL, EXTRACT},
    {O_HELP, 'h', "help", NULL, ALL},
    {O_VERSION, 0, "version", NULL, ALL},
};

static Bool in_request;           /* these are words of a request, not of the command line */
static const char *draws;         /* an option about a picture that was given */

/* The status to end with: that of an error if stdout didn't take all that was printed. */
int host_out(int status) {
  if (!fflush(stdout) && !ferror(stdout)) return status;
  fputs("tos: can't write to stdout\n", stderr);
  return host_failed;
}

/* What is wrong, and how the command goes. */
__attribute__((noreturn)) static void usage_die(const char *why) {
  const char *h = cmd_help[opts.cmd];
  host_die("%s; %.*s", why, (int)strcspn(h, "\n"), h);
}

/* The command's option that a is, --view as well as --view=fit, and the
 * value after the '='. */
static const struct Opt *opt_find(const char *a, const char **_v) {
  const Bool full = a[1] == '-';
  const int n = (int)(full ? strcspn(a, "=") : strlen(a));
  int cmds = 0;
  for (const struct Opt *o = table; o < table + ARRAY_LEN(table); o++) {
    if (full ? !o->name || (int)strlen(o->name) != n - 2 || strncmp(o->name, a + 2, n - 2) : n != 2 || o->ch != a[1]) continue;
    if (o->cmds >> opts.cmd & 1 && (!in_request || o->cmds & DRAWS & ~ALL)) {
      *_v = a[n] ? a + n + 1 : NULL;
      return o;
    }
    cmds |= o->cmds & ALL;
  }
  if (in_request && cmds & EXTRACT) host_die("a request takes no %.*s", n, a);
  if (!cmds) host_die("no option %.*s; tos help%s%s shows them", n, a, opts.cmd == CMD_HELP ? "" : " ", opts.cmd == CMD_HELP ? "" : cmd_names[opts.cmd]);
  char list[200] = "";
  for (int c = 0; c < CMD_NUM; c++)
    if (cmds >> c & 1) {
      cmds &= ~(1 << c);
      strcat(list, cmd_names[c]);
      if (cmds) strcat(list, cmds & (cmds - 1) ? ", " : " and ");
    }
  host_die("%.*s belongs to tos %s", n, a, list);
}

static double number(const struct Opt *o, const char *v, double lo, double hi) {
  char *e;
  double d = strtod(v, &e);
  if (e == v || *e || !(d >= lo && d <= hi)) host_die("--%s %s: not a number from %g to %g", o->name, v, lo, hi);
  return d;
}

static int whole(const struct Opt *o, const char *v, int lo, int hi) {
  char *e;
  errno = 0;
  const long n = strtol(v, &e, 10);
  if (e == v || *e || errno || n < lo || n > hi) host_die("--%s %s: not a whole number from %d to %d", o->name, v, lo, hi);
  return (int)n;
}

/* One of the words in list, which has a blank after each: its number. */
static int word_of(const struct Opt *o, const char *v, const char *list) {
  const size_t len = strlen(v);
  int n = 0;
  for (const char *p = list; *p; p = strchr(p, ' ') + 1, n++)
    if (strcspn(p, " ") == len && !strncasecmp(p, v, len)) return n;
  host_die("--%s %s: it takes one of %.*s", o->name, v, (int)strlen(list) - 1, list);
}

#define COLORS "BLACK BLUE GREEN CYAN RED PURPLE BROWN LTGRAY DKGRAY LTBLUE LTGREEN LTCYAN LTRED LTPURPLE YELLOW WHITE "

/* By name or number; or with none, no color at all. */
static int color(const struct Opt *o, const char *v, Bool none) {
  if (*v >= '0' && *v <= '9') return whole(o, v, 0, 15);
  const int c = word_of(o, v, none ? COLORS "TRANSPARENT " : COLORS);
  return c < 16 ? c : TRANSPARENT;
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

/* All that comes on stdin, and a zero byte. */
char *stdin_get(size_t *_n) {
  size_t n = 0, cap = 0, got;
  char *s = NULL;
  do {
    if (n + 4096 > cap && !(s = realloc(s, cap = 2 * cap + 8192))) host_die("too much text on stdin");
    n += got = fread(s + n, 1, 4095, stdin);
  } while (got);
  if (ferror(stdin)) host_die("can't read stdin: %s", strerror(errno));
  s[n] = 0;
  if (_n) *_n = n;
  return s;
}

static void program(const char *s, Bool code) {
  struct stat st;
  if (!code && !stat(s, &st) && S_ISDIR(st.st_mode)) host_die("%s is a folder; --mount %s makes it a drive", s, s);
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
    opts.drives[let - 'A'] = folder("--mount", v + 2);
  } else {
    if (opts.nmounts == ARRAY_LEN(opts.mounts)) host_die("--mount %s: no free drive letter", v);
    opts.mounts[opts.nmounts++] = folder("--mount", v);
  }
}

/* The folders without a letter get the free ones, from D: on.  With tos
 * send they are for the TOS there to give. */
static void mounts_place(void) {
  for (int i = 0; i < opts.nmounts; i++) {
    int l = 'D';
    while (l <= 'L' && opts.drives[l - 'A']) l++;
    if (l > 'L') host_die("--mount %s: no free drive letter", opts.mounts[i]);
    opts.drives[l - 'A'] = opts.mounts[i];
  }
}

/* The steps before the first --type or --wait are about how TOS starts, and
 * a picture at its end. */
static void steps_first(void) {
  int n = 0;
  for (; n < opts.nsteps; n++) {
    const Step *s = &opts.steps[n];
    if (s->kind == STEP_SHOT)
      opts.exit_shot = s->str;
    else if (s->kind == STEP_WINDOW) {
      host_win = s->view;
      opts.window_given = TRUE;
    } else if (s->kind == STEP_VIEW) {
      view_fit = !s->view.w;
      opts.window_given = TRUE;
      if (!view_fit) view_set(s->view.x, s->view.y, s->view.w, s->view.h);
    } else
      break;
  }
  opts.nsteps -= n;
  memmove(opts.steps, opts.steps + n, opts.nsteps * sizeof *opts.steps);
}

static void check_frames(void) {
  const Draw *const d = &opts.draw;
  if (d->frames > 1 && d->format && !strcmp(d->format, "png")) host_die("a PNG has one frame, not %d; --format gif has as many", d->frames);
}

/* tos extract WHAT: is there such a one, and does it get what it takes? */
static void check_extract(void) {
  static const struct What { const char *name, *args; int min, max; Bool draws; } whats[] = {
      {"list", " FILE", 1, 1, FALSE}, {"sprite", " FILE [NUM]", 1, 2, TRUE}, {"gr", " FILE", 1, 1, TRUE},          {"all", " FILE DIR", 2, 2, TRUE},
      {"batch", "", 0, 0, FALSE},     {"raw", " FILE NUM", 2, 2, FALSE},     {"expand", " FILE", 1, 1, FALSE},     {"expand", " --many", 0, 0, FALSE}};
  const struct What *w = whats, *const end = whats + ARRAY_LEN(whats);
  const int n = opts.nwords - 1;
  if (n < 0) usage_die("WHAT is missing");
  while (w < end && strcmp(w->name, opts.words[0])) w++;
  if (w == end) host_die("there is no tos extract %s; tos help extract shows what there is", opts.words[0]);
  if (opts.many) {
    if (strcmp(w->name, "expand")) host_die("--many belongs to tos extract expand");
    w++;
  }
  if (opts.output && !draws) draws = "-o";
  if (draws && !w->draws) host_die("%s is for a picture: tos extract sprite, gr and all", draws);
  if (opts.output && !strcmp(w->name, "all")) host_die("tos extract all writes to a folder, not to -o %s", opts.output);
  if (n < w->min || n > w->max)
    host_die("%s; usage: tos extract %s%s", n < w->min ? "an argument is missing" : "one argument too many", w->name, w->args);
  check_frames();
}

static void check_lint(void) {
  const Lint *const l = &opts.lint;
  if (l->no_tree && l->tree) usage_die("--no-tree and --tree don't go together");
  if (l->no_tree && l->all) usage_die("--all is about the tree, and --no-tree does without it");
  if (!opts.nwords && !l->all && !l->list && !l->explain) usage_die("PATH is missing");
}

/* Is the command line complete, and nothing too much? */
static void check(void) {
  if (opts.cmd == CMD_EXTRACT) {
    check_extract();
    return;
  }
  if (opts.cmd == CMD_LINT) {
    check_lint();
    return;
  }
  const int max = opts.cmd == CMD_STOP ? INT_MAX : opts.cmd == CMD_SEND || opts.cmd == CMD_INSTALL || opts.cmd == CMD_HELP ? 1 : 0;
  if (opts.nwords > max) {
    char why[200];
    snprintf(why, sizeof why, "one argument too many: %.100s", opts.words[max]);
    usage_die(why);
  }
  switch (opts.cmd) {
    case CMD_SEND:
    case CMD_STOP:
      if (!opts.nwords) usage_die("which one?  tos list shows them");
      for (int i = 0; i < opts.nwords; i++)
        if (!id_ok(opts.words[i])) host_die("%s: that is no ID; tos list shows them", opts.words[i]);
      return;
    case CMD_INSTALL:
      if (opts.nwords && opts.root) usage_die("--root is for C:, and DIR for another folder");
      return;
    case CMD_BUILD: {
      if (!opts.output) usage_die("-o PROG is missing");
      if (!opts.nprogs) usage_die("there is no program to make it of");
      const char *slash = strrchr(opts.output, '/');
      if (!strcmp(slash ? slash + 1 : opts.output, "tos"))
        host_die("-o %s: choose another name; the program would have its files in ~/.local/share/tos, as TOS has its C:", opts.output);
      break;
    }
    case CMD_START: opts.background = TRUE; break;
    case CMD_RUN: break;
    default: return;
  }
  if (opts.cmd != CMD_RUN) host_headless = TRUE;
  mounts_place();
  steps_first();
}

static char **arg_v;
static enum ArgKind { ARG_KEEP, ARG_ONCE, ARG_PROG } *arg_kind;

/* The arguments to start over with, after the command: without those done
 * once, and maybe without the programs. */
char **reboot_args(Bool progs) {
  int argc = 0, n = 0;
  while (arg_v[argc]) argc++;
  char **res = host_need(calloc(argc + 1, sizeof(char *)));
  for (int i = 1; i < argc; i++)
    if (arg_kind[i] == ARG_KEEP || (arg_kind[i] == ARG_PROG && progs)) res[n++] = arg_v[i];
  return res;
}

static void option(const struct Opt *o, const char *v) {
  static const char *const kinds[] = {"png", "gif", "txt"};
  Draw *const d = &opts.draw;
  switch (o->id) {
    case O_CODE: program(strcmp(v, "-") ? v : stdin_get(NULL), TRUE); break;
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
      break;
    case O_B_SIZE: opts.b_blks = blks_opt(o, v); break;
    case O_ROOT: opts.root = folder("--root", v); break;
    case O_LIGHT: opts.light = TRUE; break;
    case O_NO_PATCH: patches_select("", TRUE); break;
    case O_PATCH: patches_select(v, TRUE); break;
    case O_SKIP_PATCH: patches_select(v, FALSE); break;
    case O_VIEW:
      step(STEP_VIEW, v, 0);
      opts.steps[opts.nsteps - 1].view = view_opt(o, v);
      break;
    case O_WINDOW:
      step(STEP_WINDOW, v, 0);
      opts.steps[opts.nsteps - 1].view = rect(o, v, 32767);
      break;
    case O_SCALE:
      if (opts.cmd == CMD_EXTRACT) {
        d->scale = whole(o, v, 1, 64);
        break;
      }
      host_scale = whole(o, v, 1, 16);
      opts.window_given = TRUE;
      break;
    case O_HEADLESS: host_headless = TRUE; break;
    case O_EMACS: {
      char *dir = v[0] != '/' ? getcwd(NULL, 0) : NULL;     /* the TOS that connects may run in another folder */
      if (dir) {
        char *p = host_need(malloc(strlen(dir) + strlen(v) + 2));
        sprintf(p, "%s/%s", dir, v);
        v = p;
      }
      free(dir);
      if (opts.cmd == CMD_SEND)
        step(STEP_FRONT, v, 0);
      else
        host_emacs_socket = v;
      break;
    }
    case O_WAV: snd_wav_filename = (U8 *)v; break;
    case O_TYPE: step(STEP_TYPE, strcmp(v, "-") ? v : stdin_get(NULL), 0); break;
    case O_WAIT: step(STEP_WAIT, NULL, number(o, v, 0, 1e6)); break;
    case O_SHOT: step(STEP_SHOT, v, 0); break;
    case O_SCREEN: step(STEP_SCREEN, NULL, 0); break;
    case O_READ: step(STEP_READ, NULL, 0); break;
    case O_SHOW: step(STEP_SHOW, NULL, 0); break;
    case O_HIDE: step(STEP_HIDE, NULL, 0); break;
    case O_ID:
      if (!id_ok(v) || !strcmp(v, "all")) host_die("--id %s: it takes up to 32 letters, digits, - and _", v);
      opts.id = v;
      break;
    case O_CPUS:
      opts.cpus = whole(o, v, 1, MP_PROCESSORS_NUM);
      opts.cpus_given = TRUE;
      break;
    case O_QUIT: opts.quit = number(o, v, 0.001, 1e9); break;
    case O_TEE: tos_tee = TRUE; break;
    case O_DUMP: opts.dump = TRUE; break;
    case O_VERBOSE: tos_verbose++; break;
    case O_FORMAT: d->format = kinds[word_of(o, v, "png gif txt ")]; break;
    case O_BG: d->bg = color(o, v, TRUE); break;
    case O_COLOR: d->color = color(o, v, FALSE); break;
    case O_LABEL: d->label = v; break;
    case O_LABEL_COLOR: d->label_color = color(o, v, FALSE); break;
    case O_LABEL_START: d->label_from_start = TRUE; break;
    case O_GRID: d->grid = TRUE; break;
    case O_MARGIN: d->margin = whole(o, v, 0, 1024); break;
    case O_FRAMES: d->frames = whole(o, v, 1, 1000); break;
    case O_DELAY: d->delay = whole(o, v, 1, 10000); break;
    case O_TIME: d->time = number(o, v, -1e9, 1e9); break;
    case O_RATES: {
      F64 *const r = d->rates;
      int used = 0;
      if (sscanf(v, "%lf,%lf,%lf%n", r, r + 1, r + 2, &used) != 3 || v[used] || !isfinite(r[0] + r[1] + r[2])) host_die("--rates %s: it takes Z,Y,X", v);
      break;
    }
    case O_DITHER: d->dither = word_of(o, v, "ordered random none "); break;
    case O_HEADER: d->header = TRUE; break;
    case O_MAX_SIZE: d->max_size = whole(o, v, 8, 65536); break;
    case O_MAX_WORK: d->max_work = (I64)whole(o, v, 1, 2000) << 20; break;
    case O_MANY: opts.many = TRUE; break;
    case O_ALL: opts.lint.all = TRUE; break;
    case O_TREE: opts.lint.tree = v; break;
    case O_NO_TREE: opts.lint.no_tree = TRUE; break;
    case O_AOT: opts.lint.aot = TRUE; break;
    case O_WERROR: opts.lint.werror = TRUE; break;
    case O_QUIET: opts.lint.quiet = TRUE; break;
    case O_DISABLE: lint_select(o->name, v, FALSE); break;
    case O_ENABLE: lint_select(o->name, v, TRUE); break;
    case O_LIST_RULES: opts.lint.list = TRUE; break;
    case O_EXPLAIN: opts.lint.explain = v; break;
    case O_DEBUG_INDEX: opts.lint.debug = TRUE; break;
  }
}

static int cmd_named(const char *s) {
  int c = 0;
  while (c < CMD_NUM && strcmp(cmd_names[c], s)) c++;
  return c < CMD_NUM ? c : -1;
}

/* tos help [COMMAND], and --help: with no command, the overview. */
__attribute__((noreturn)) static void help(const char *name) {
  const int c = name ? cmd_named(name) : CMD_HELP;
  if (c < 0) host_die("no command %s; tos help shows them", name);
  fputs(cmd_help[c], stdout);
  exit(host_out(0));
}

/* A word that is no option: a program, or one of opts.words.  named: the
 * command was given. */
static void word(const char *s, Bool named) {
  if (!(1 << opts.cmd & (RUN | BUILD | START | SEND)) || (opts.cmd == CMD_SEND && !opts.nwords))
    opts.words[opts.nwords++] = s;
  else if (!strcmp(s, "-"))
    program(stdin_get(NULL), TRUE);
  else if (!named && cmd_named(s) >= 0 && access(s, F_OK))
    host_die("no file %s; a command goes first: tos %s", s, s);
  else
    program(s, FALSE);
}

/* The options and the arguments of a command, from argv[i] on. */
static void arguments(int argc, char **argv, int i, Bool named) {
  for (; i < argc; i++) {
    const char *a = argv[i], *v = NULL;
    if (!strcmp(a, "--")) {
      arg_kind[i] = ARG_PROG;
      while (++i < argc) {
        arg_kind[i] = ARG_PROG;
        if (1 << opts.cmd & (RUN | BUILD | START)) program(argv[i], FALSE);
        else word(argv[i], TRUE);
      }
      break;
    }
    if (a[0] != '-' || !a[1]) {
      arg_kind[i] = ARG_PROG;
      word(a, named);
      continue;
    }
    const struct Opt *o = opt_find(a, &v);
    if (o->id == O_HELP) help(named && opts.cmd != CMD_HELP ? cmd_names[opts.cmd] : NULL);
    if (o->id == O_VERSION) {
      puts("tos " TOS_VERSION " (TempleOS 5.03)");
      exit(host_out(0));
    }
    arg_kind[i] = o->id == O_CODE ? ARG_PROG : o->cmds & ONCE ? ARG_ONCE : ARG_KEEP;
    if (o->cmds & DRAWS & ~ALL && !draws) draws = a;
    if (o->val && !v) {
      if (++i == argc) host_die("%s needs a value: %s", a, o->val);
      v = argv[i];
      arg_kind[i] = arg_kind[i - 1];
    } else if (!o->val && v)
      host_die("--%s takes no value", o->name);
    option(o, v);
  }
}

/* A request of tos extract batch: how to draw, and in opts.words[0] what. */
void opts_request(int n, char **words) {
  static const char *w[256];
  static enum ArgKind kinds[256];
  if (n >= ARRAY_LEN(w)) host_die("too many words");
  in_request = TRUE;
  opts.draw = (Draw)DRAW_START;
  opts.words = w;
  opts.nwords = 0;
  arg_kind = kinds;
  arguments(n, words, 0, TRUE);
  if (opts.nwords != 1 || (strcmp(w[0], "sprite") && strcmp(w[0], "gr"))) host_die("a request is for sprite or gr, and options");
  check_frames();
}

void opts_parse(int argc, char **argv) {
  int i = 1;
  struct stat st;
  Bool named = FALSE;
  arg_v = argv;
  arg_kind = host_need(calloc(argc + 1, sizeof *arg_kind));
  opts.words = host_need(calloc(argc + 1, sizeof *opts.words));
  patches_select(NULL, FALSE);
  if ((opts.rebooted = getenv("TOS_REBOOT"))) {
    opts.rebooted = host_need(strdup(opts.rebooted));
    unsetenv("TOS_REBOOT");
  }
  opts.cmd = CMD_RUN;
  if (argc > 1 && argv[1][0] != '-') {
    const int c = cmd_named(argv[1]);
    if (c < 0 && stat(argv[1], &st)) host_die("no command or file %s", argv[1]);
    if (c >= 0) {
      opts.cmd = c;
      named = TRUE;
      arg_kind[i++] = ARG_ONCE;
      if (c == CMD_LINT || c == CMD_EXTRACT) host_failed = 2;       /* 1: errors were found; there is nothing to draw */
    }
  }
  arguments(argc, argv, i, named);
  if (opts.cmd == CMD_HELP && opts.nwords < 2) help(opts.nwords ? opts.words[0] : NULL);
  check();
}
