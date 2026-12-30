/* lint.c --- tos lint: are there errors in HolyC files?
 *
 * The compiler looks for them (hc/check.c), as TempleOS would come to compile
 * the files.  C: is the TempleOS tree, and D: the host's /, so that each file
 * has a name in TempleOS.  First comes what a TempleOS has compiled when it is
 * up: C:/StartOS.HC, with all of Adam.  A file that others #include is checked
 * as the part of a program that it is: the topmost of them is compiled, but
 * findings are only told from the files that were asked for, and errors from
 * those that they #include.
 *
 * .tos-lint~NAME stands for NAME beside it: there an editor puts the text that
 * isn't saved yet.  An #include of NAME reads that, too.  NAME can be a link to
 * the file, so that the editor needs no place in the file's folder, and the
 * file need not be there yet. */
#include "../hc/hc.h"
#include "host.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

Bool Silent(Bool val);

#define COPY ".tos-lint~"

typedef struct File {
  LintFile f;                      /* what the compiler knows of it: first in here */
  char *path;                      /* the host's name, with no links in it */
  struct File *stands_for;         /* a COPY: of this file, or NULL */
  struct File **by;                /* the files that #include it */
  int nby, cap;
  I64 num;                         /* its place in the report; 0 in one that was not asked for: none yet */
  Bool indexed, compiled, reached; /* its #includes are known; it was compiled for itself; roots() was here */
} File;

static File *files;                /* all that anything was said about */
static File **targets;             /* the files to check */
static I64 ntargets, cap_targets, nfiles;
static char *tree, *over;          /* C:, and a folder laid over it, or NULL */
static Bool own_tree;              /* C: is the one that comes with tos */
static Bool failed;                /* something couldn't be read */
static signed char *asked;         /* of each rule: 1 --enable, -1 --disable */

static char *str(const char *s) { return host_need(strdup(s)); }

/* ------------------------------------------------------------ rules */

static const LintRule *rule_named(const char *opt, const char *s) {
  const char *num = strncasecmp(s, "TL", 2) ? s : s + 2;
  for (int i = 0; i < lint_nrules; i++) {
    char n[8];
    snprintf(n, sizeof n, "%d", lint_rules[i].num);
    if (!strcmp(n, num) || !strcmp(lint_rules[i].name, s)) return &lint_rules[i];
  }
  host_die("--%s %s: there is no such rule; tos lint --list-rules shows them", opt, s);
}

void lint_select(const char *opt, const char *rule, Bool on) {
  if (!asked) asked = host_need(calloc(lint_nrules, 1));
  asked[rule_named(opt, rule) - lint_rules] = on ? 1 : -1;
}

static int choice(int rule) { return asked ? asked[lint_rule(rule) - lint_rules] : 0; }

static const char *const severities[] = {"error", "warning", "note"};

/* A line for each: its number, how bad it is, its name, and the first
 * sentence about it. */
static void rules_list(void) {
  for (const LintRule *r = lint_rules; r < lint_rules + lint_nrules; r++) {
    const char *end = strstr(r->text, ".  ");
    printf("TL%d  %-7s  %-23s  %.*s%s\n", r->num, severities[r->severity], r->name, end ? (int)(end + 1 - r->text) : (int)strlen(r->text), r->text,
           r->off ? "  (off by default: --enable)" : "");
  }
}

static void rule_explain(const char *name) {
  const LintRule *r = rule_named("explain", name);
  printf("TL%d (%s) %s\n\n", r->num, severities[r->severity], r->name);
  int col = 0;
  for (const char *s = r->text; *s;) {             /* lines of up to 78 characters */
    const int blanks = (int)strspn(s, " "), n = (int)strcspn(s + blanks, " ");
    if (col && col + blanks + n > 78) col = 0, putchar('\n');
    printf("%.*s", col ? blanks + n : n, col ? s : s + blanks);
    col += col ? blanks + n : n;
    s += blanks + n;
  }
  puts(r->off ? "\n\nIt is off by default: --enable turns it on." : "");
}

/* ------------------------------------------------------------ files */

/* A path in the current folder, or below it, is short. */
static char *short_name(const char *path) {
  static char cwd[4096];
  if (!*cwd && !getcwd(cwd, sizeof cwd)) strcpy(cwd, "/");
  const size_t n = strlen(cwd);
  return str(n > 1 && !strncmp(path, cwd, n) && path[n] == '/' ? path + n + 1 : path);
}

/* The one at path, with a name if it is a new one; NULL: there is none. */
static File *file_at(const char *path, const char *name) {
  struct stat st;
  File *f, *end = NULL;
  if (stat(path, &st) || !S_ISREG(st.st_mode)) return NULL;
  for (f = files; f; end = f, f = (File *)f->f.next)
    if (f->f.dev == (I64)st.st_dev && f->f.ino == (I64)st.st_ino) return f;
  f = host_need(calloc(1, sizeof *f));
  f->f.dev = st.st_dev;
  f->f.ino = st.st_ino;
  f->path = host_need(realpath(path, NULL));
  f->f.name = name ? str(name) : short_name(f->path);
  if (end) end->f.next = &f->f;
  else files = f;
  return f;
}

/* The path of what the COPY at path stands for, or NULL if that is no COPY. */
static char *original(const char *path) {
  const char *const slash = strrchr(path, '/'), *const base = slash ? slash + 1 : path;
  char link[4200], to[8400];
  if (strncmp(base, COPY, strlen(COPY))) return NULL;
  snprintf(link, sizeof link, "%.*s%s", (int)(base - path), path, base + strlen(COPY));
  char *res = realpath(link, NULL);
  if (res) return res;
  /* It isn't there yet: its folder is. */
  char *end = to;
  if (strchr(link, '/')) end += sprintf(to, "%.*s", (int)(strrchr(link, '/') + 1 - link), link);
  const ssize_t n = readlink(link, end, 4096);
  if (n > 0 && *end == '/') memmove(to, end, n), to[n] = 0;
  else if (n > 0) end[n] = 0;
  else snprintf(to, sizeof to, "%s", link);
  end = strrchr(to, '/');
  if (end) *end = 0;
  char *const dir = realpath(!end ? "." : end == to ? "/" : to, NULL);
  if (!dir) return NULL;
  const char *const name = end ? end + 1 : to;
  res = host_need(malloc(strlen(dir) + strlen(name) + 2));
  sprintf(res, "%s/%s", dir[1] ? dir : "", name);
  free(dir);
  return res;
}

/* Where it is, or for a COPY, where the file is that it stands for. */
static const char *place(const File *f) { return f->stands_for ? f->stands_for->path : f->path; }

/* What stands for it, or itself. */
static File *now(File *f) {
  for (I64 i = 0; i < ntargets; i++)
    if (targets[i]->stands_for == f) return targets[i];
  return f;
}

static void target_add(File *f, const char *name);
static Bool booting;               /* C:/StartOS.HC is being compiled */

/* The compiler asks for the file that TempleOS calls abs: NAME or NAME.Z, or
 * one of a folder above.  Its text gets a block of TempleOS's heap. */
U8 *lint_file_read(const U8 *abs, I64 *_size, LintFile **_file) {
  CDirEntry de;
  if (!FileFind(abs, &de, FUF_JUST_FILES | FUF_Z_OR_NOT_Z | FUF_SCAN_PARENTS)) return NULL;
  U8 *path = host_path(de.full_name);
  File *f = path ? file_at((char *)path, NULL) : NULL;
  Free(path);
  Free(de.full_name);
  if (!f) return NULL;
  f = now(f);
  if (booting && opts.lint.debug && !f->f.wanted) target_add(f, f->f.name);
  U8 *text = host_text_get(f->path, _size);
  if (!text) return NULL;
  U8 *res = MAlloc(*_size + 1, NULL);
  memcpy(res, text, *_size);
  res[*_size] = 0;
  free(text);
  *_file = &f->f;
  return res;
}

static Bool is_source(const char *name) {
  size_t n = strlen(name);
  if (*name == '.') return FALSE;
  if (n > 2 && !strcasecmp(name + n - 2, ".Z")) n -= 2;
  return (n > 3 && (!strncasecmp(name + n - 3, ".HC", 3) || !strncasecmp(name + n - 3, ".HH", 3))) ||
         (n > 4 && !strncasecmp(name + n - 4, ".PRJ", 4));
}

static int name_cmp(const void *a, const void *b) {
  const char *s = *(char *const *)a, *t = *(char *const *)b;
  const int c = strcasecmp(s, t);
  return c ? c : strcmp(s, t);
}

/* What is in a folder, sorted; NULL at its end.  The names that begin with a
 * dot are not for others. */
static char **names_in(const char *dir) {
  size_t n = 0, cap = 64;
  char **res = host_need(malloc(cap * sizeof *res));
  DIR *d = opendir(dir);
  if (d) {
    for (struct dirent *e; (e = readdir(d));) {
      if (*e->d_name == '.') continue;
      if (n + 1 == cap) res = host_need(realloc(res, (cap *= 2) * sizeof *res));
      res[n++] = str(e->d_name);
    }
    closedir(d);
  }
  res[n] = NULL;
  qsort(res, n, sizeof *res, name_cmp);
  return res;
}

/* fn(PATH, NAME) for each HolyC file in the folder, and with deep in those
 * in it.  Those of a folder laid over it (or) come in place of its own. */
static I64 each_source(const char *dir, const char *or, const char *name, Bool deep, void (*fn)(const char *path, const char *name)) {
  I64 num = 0;
  char **const l = names_in(dir), **const m = or ? names_in(or) : NULL;
  for (char **p = l, **q = m; *p || (q && *q);) {
    const int c = !q || !*q ? -1 : !*p ? 1 : name_cmp(p, q);
    char *const e = c <= 0 ? *p : *q, path[4200], path2[4200], full[4200];
    struct stat st;
    if (c <= 0) p++;
    if (c >= 0) q++;
    snprintf(path, sizeof path, "%s/%s", dir, e);
    snprintf(path2, sizeof path2, "%s/%s", or ? or : "", e);
    snprintf(full, sizeof full, "%s%s%s", name, name[0] && name[strlen(name) - 1] != '/' ? "/" : "", e);
    if (c >= 0 && lstat(path2, &st)) continue;
    if (c < 0 && lstat(path, &st)) continue;
    if (S_ISDIR(st.st_mode)) {             /* no links to folders: they can go round */
      if (deep) num += each_source(c <= 0 ? path : path2, c == 0 ? path2 : NULL, full, TRUE, fn);
    } else if (is_source(e)) {
      fn(c >= 0 ? path2 : path, full);
      num++;
    }
  }
  for (char **p = l; *p; p++) free(*p);
  for (char **q = m; q && *q; q++) free(*q);
  free(l);
  free(m);
  return num;
}

/* ------------------------------------------------------------ what to check */

static void target_add(File *f, const char *name) {
  if (f->f.wanted) return;
  if (ntargets == cap_targets) targets = host_need(realloc(targets, (cap_targets = 2 * cap_targets + 64) * sizeof *targets));
  targets[ntargets++] = f;
  f->f.wanted = TRUE;
  f->num = nfiles++;
  char *const was = f->f.name;                   /* name can be that */
  f->f.name = str(name);
  free(was);
}

static void cant_read(const char *name) {
  fflush(stdout);
  fprintf(stderr, "tos: can't read %s: %s\n", name, strerror(errno));
  failed = TRUE;
}

static void target(const char *path, const char *name) {
  if (access(path, R_OK)) {
    cant_read(name);
    return;
  }
  File *f = file_at(path, name);
  if (!f) {
    errno = EINVAL;
    cant_read(name);
    return;
  }
  char *const orig = original(path);
  if (orig && !(f->stands_for = file_at(orig, NULL))) {
    f->stands_for = host_need(calloc(1, sizeof *f));
    f->stands_for->path = str(orig);
    f->stands_for->f.name = str(name);
  }
  free(orig);
  target_add(f, name);
}

static void target_in_tree(const char *path, const char *name) {
  char *s = short_name(path);
  (void)name;
  target(path, s);
  free(s);
}

/* A PATH of the command line. */
static void targets_at(const char *path) {
  struct stat st;
  if (stat(path, &st)) {
    cant_read(path);
    return;
  }
  if (!S_ISDIR(st.st_mode)) {
    target(path, path);
    return;
  }
  if (each_source(path, NULL, path, TRUE, target)) return;
  if (access(path, R_OK | X_OK)) cant_read(path);
  else {
    fflush(stdout);
    fprintf(stderr, "tos: there are no HolyC files in %s\n", path);
    failed = TRUE;
  }
}

/* ------------------------------------------------------------ the tree */

static Bool in_folder(const char *path, const char *dir) {
  const size_t n = dir ? strlen(dir) : 0;
  return n && !strncmp(path, dir, n) && (!path[n] || path[n] == '/' || dir[n - 1] == '/');
}

static Bool is_tree(const char *dir) {
  char p[4200];
  snprintf(p, sizeof p, "%s/Kernel/KernelA.HH.Z", dir);
  if (!access(p, R_OK)) return TRUE;
  p[strlen(p) - 2] = 0;
  return !access(p, R_OK);
}

/* C: is the folder dir, or one above it.  The tree that comes with tos is
 * two folders: disk/lite, with disk/full laid over it. */
static Bool tree_at(const char *dir, Bool above) {
  char *p = realpath(dir, NULL), *lite = host_data_dir("disk/lite"), *full = host_data_dir("disk/full");
  Bool found = FALSE;
  if (p && (in_folder(p, lite) || in_folder(p, full))) {
    tree = lite;
    over = full;
    own_tree = found = TRUE;
  } else {
    while (p && !(found = is_tree(p)) && above && p[1]) {
      char *slash = strrchr(p, '/');
      slash[slash == p] = 0;
    }
    if (found) tree = p;
    free(lite);
    free(full);
  }
  if (tree != p) free(p);
  return found;
}

static void tree_find(void) {
  const char *const given = opts.lint.tree;
  if (given) {
    if (!tree_at(given, FALSE)) host_die("--tree %s: that is no TempleOS; there is no Kernel/KernelA.HH in it", given);
    return;
  }
  char *const orig = opts.nwords ? original(opts.words[0]) : NULL;
  if (orig) *strrchr(orig, '/') = 0;             /* it need not be there itself */
  if (!(opts.nwords && tree_at(orig ? orig : opts.words[0], TRUE)) && !tree_at(".", TRUE)) {
    tree = host_data_dir("disk/lite");
    over = host_data_dir("disk/full");
    own_tree = TRUE;
    if (!tree) host_die("there is no folder disk/lite beside tos, nor in ../share/tos; --tree DIR says where a TempleOS is");
  }
  free(orig);
}

/* The file's name in TempleOS, "C:/Demo/X.HC" or "D:/Src/X.HC".  D: may have
 * to be another folder than the host's /, if a name on the way is one that
 * TempleOS can't have. */
static U8 *tos_name(const char *path) {
  static char *d_dir;
  for (int i = 0; i < 2; i++) {
    const char *const dir = i ? tree : over;
    if (!in_folder(path, dir)) continue;
    U8 *res = MStrPrint((U8 *)"C:/%s", (I64)(path + strlen(dir) + (dir[1] != 0)));
    if (host_names_ok(res)) return res;
    Free(res);
  }
  char *const root = str(path);
  char *const end = strrchr(root, '/');            /* the name of the file may be any */
  *end = 0;
  char *from = root + strlen(root);
  for (char *p = from; p > root;) {
    while (p[-1] != '/') p--;
    U8 *part = MStrPrint((U8 *)"D:/%s", (I64)--p + 1);
    const Bool ok = host_names_ok(part);
    Free(part);
    if (!ok) break;
    from = p;
  }
  *from = 0;
  if (!*root) strcpy(root, "/");
  if (!d_dir || strcmp(d_dir, root)) {
    free(d_dir);
    HostDrvMount('D', (U8 *)(d_dir = str(root)));
  }
  U8 *const res = MStrPrint((U8 *)"D:/%s", (I64)(path + strlen(root) + (root[1] != 0)));
  free(root);
  return res;
}

/* The current folder is that of the file that TempleOS calls name. */
static void folder_of(const U8 *name) {
  U8 *dir = StrNew(name, NULL);
  StrLastRem(dir, (U8 *)"/", NULL);
  if (!dir[2]) CatPrint(dir, (U8 *)"/");
  Cd(dir, FALSE);
  Free(dir);
}

/* ------------------------------------------------------------ which files #include it */

/* f has the line #include "name". */
static void index_one(File *f, const char *name) {
  CDirEntry de;
  U8 *full = ExtDft((U8 *)name, (U8 *)"HC"), *abs = FileNameAbs(full, 0);
  if (FileFind(abs, &de, FUF_JUST_FILES | FUF_Z_OR_NOT_Z | FUF_SCAN_PARENTS)) {
    U8 *path = host_path(de.full_name);
    File *g = path ? file_at((char *)path, NULL) : NULL;
    if (g) g = now(g);
    for (int i = 0; g && i < g->nby; i++)
      if (g->by[i] == f) g = NULL;
    if (g && g != f) {
      if (g->nby == g->cap) g->by = host_need(realloc(g->by, (g->cap = 2 * g->cap + 4) * sizeof *g->by));
      g->by[g->nby++] = f;
    }
    Free(path);
    Free(de.full_name);
  }
  Free(abs);
  Free(full);
}

static void index_file(File *f) {
  I64 size;
  if (f->indexed) return;
  f->indexed = TRUE;
  char *text = (char *)host_text_get(f->path, &size);
  if (!text) return;
  U8 *name = tos_name(place(f));
  folder_of(name);
  Free(name);
  for (char *s = text, *e; *s; s = e + (*e == '\n')) {
    e = s + strcspn(s, "\n");
    s += strspn(s, " \t");
    if (*s++ != '#') continue;
    s += strspn(s, " \t");
    if (strncmp(s, "include", 7)) continue;
    s += 7 + strspn(s + 7, " \t");
    char *const q = *s == '"' ? strchr(s + 1, '"') : NULL;
    if (!q || q > e) continue;
    *q = 0;
    index_one(f, s + 1);
    *q = '"';
  }
  free(text);
}

static void index_path(const char *path, const char *name) {
  File *f = file_at(path, NULL);
  (void)name;
  if (f) index_file(now(f));
}

/* Of f's own folder, and a few above it; of the tree all. */
static void index_around(File *f) {
  static Bool tree_done;
  if (in_folder(place(f), tree) || in_folder(place(f), over)) {
    if (!tree_done) each_source(tree, over, "", TRUE, index_path);
    tree_done = TRUE;
    return;
  }
  static char **done;
  static size_t ndone;
  char *dir = str(place(f));
  for (int up = 0; up < 4; up++) {
    *strrchr(dir, '/') = 0;
    if (!*dir) break;
    size_t i = 0;
    while (i < ndone && strcmp(done[i], dir)) i++;
    if (i < ndone) continue;
    done = host_need(realloc(done, (ndone + 1) * sizeof *done));
    done[ndone++] = str(dir);
    each_source(dir, NULL, "", FALSE, index_path);
  }
  free(dir);
}

/* The files that f is a part of, and which are part of none. */
static void roots(File *f, File **res, int *n, int max) {
  if (f->reached) return;
  f->reached = TRUE;
  if (!f->nby && *n < max) res[(*n)++] = f;
  for (int i = 0; i < f->nby; i++) roots(f->by[i], res, n, max);
}

/* ------------------------------------------------------------ compiling them */

/* f as a program of its own, or (into Adam's names) as C:/StartOS.HC. */
static void compile(File *f, Bool start) {
  const char *const base = place(f);
  const size_t n = strlen(base);
  const Bool prj = (n > 4 && !strcasecmp(base + n - 4, ".PRJ")) || (n > 6 && !strcasecmp(base + n - 6, ".PRJ.Z"));
  const Bool aot = !start && (opts.lint.aot || prj);
  I64 size;
  f->compiled = TRUE;
  U8 *text = host_text_get(f->path, &size);
  if (!text) {
    cant_read(f->f.name);
    return;
  }
  U8 *buf = MAlloc(size + 1, NULL), *name = tos_name(base);
  memcpy(buf, text, size);
  buf[size] = 0;
  free(text);
  folder_of(name);
  CTask *const t = Fs;
  CHashTable *const was = t->hash_table;
  CCmpCtrl *volatile cc = NULL;
  if (!start) {
    CHashTable *const names = HashTableNew(1024, NULL);
    names->next = aot ? cmp.asm_hash : was;
    if (!aot) t->hash_table = names;
    cc = CmpCtrlNew(buf, aot ? CCF_AOT_COMPILE : 0, name);
    cc->htc.define_hash_table = cc->htc.hash_table_lst = cc->htc.glbl_hash_table = cc->htc.local_hash_table = names;
  } else
    cc = CmpCtrlNew(buf, 0, name);
  if (choice(314) > 0) cc->opts |= 1 << OPTf_WARN_DUP_TYPES;
  if (choice(427) > 0) cc->opts |= 1 << OPTf_WARN_PAREN;
  lex_doc_attach(cc, size);
  KTRY {
    lint_compile(cc, &f->f);
  } KCATCH {
    char ch[9] = {0};
    memcpy(ch, &t->except_ch, 8);
    fflush(stdout);
    fprintf(stderr, "tos: %s: the linter gave up, with the exception '%s'\n", f->f.name, ch);
    failed = TRUE;
    t->catch_except = TRUE;
  } KEND
  CmpCtrlDel(cc);
  t->hash_table = was;
  t->last_fun = NULL;
  Free(name);
}

/* Compiles the declarations in text.  Nobody hears what is wrong with them:
 * the file that they seem to be in isn't one that is checked. */
static void declare(U8 *text, const char *name) {
  static LintFile file;
  CCmpCtrl *cc = CmpCtrlNew(text, 0, (U8 *)name);
  file.name = (char *)name;
  lint_pos = (LintPos){&file, 1, 1};
  lint_compile(cc, &file);
  CmpCtrlDel(cc);
}

/* What each program can count on, even if it is looked at alone (--no-tree):
 * KernelA.HH begins with it. */
static void basics(void) {
  static const char text[] =
      "#define NULL 0\n#define TRUE 1\n#define FALSE 0\n#define ON 1\n#define OFF 0\n"
      "#define I8_MIN (-0x80)\n#define I8_MAX 0x7F\n#define U8_MIN 0\n#define U8_MAX 0xFF\n"
      "#define I16_MIN (-0x8000)\n#define I16_MAX 0x7FFF\n#define U16_MIN 0\n#define U16_MAX 0xFFFF\n"
      "#define I32_MIN (-0x80000000)\n#define I32_MAX 0x7FFFFFFF\n#define U32_MIN 0\n#define U32_MAX 0xFFFFFFFF\n"
      "#define I64_MIN (-0x8000000000000000)\n#define I64_MAX 0x7FFFFFFFFFFFFFFF\n"
      "#define U64_MIN 0\n#define U64_MAX 0xFFFFFFFFFFFFFFFF\n#define INVALID_PTR I64_MAX\n#define STR_LEN 144\n"
      "#define U64_F64_MAX (0x43F0000000000000(F64))\n#define F64_MAX (0x7FEFFFFFFFFFFFFF(F64))\n"
      "#define F64_MIN (0xFFEFFFFFFFFFFFFF(F64))\n#define inf (0x7FF0000000000000(F64))\n"
      "#define pi (0x400921FB54442D18(F64))\n#define exp_1 (0x4005BF0A8B145769(F64))\n"
      "#define log2_10 (0x400A934F0979A371(F64))\n#define log2_e (0x3FF71547652B82FE(F64))\n"
      "#define log10_2 (0x3FD34413509F79FF(F64))\n#define loge_2 (0x3FE62E42FEFA39EF(F64))\n"
      "#define sqrt2 (0x3FF6A09E667F3BCD(F64))\n#define eps (0x3CB0000000000000(F64))\n"
      "U16i union U16 {I8i i8[2]; U8i u8[2];};\nI16i union I16 {I8i i8[2]; U8i u8[2];};\n"
      "U32i union U32 {I8i i8[4]; U8i u8[4]; I16 i16[2]; U16 u16[2];};\n"
      "I32i union I32 {I8i i8[4]; U8i u8[4]; I16 i16[2]; U16 u16[2];};\n"
      "U64i union U64 {I8i i8[8]; U8i u8[8]; I16 i16[4]; U16 u16[4]; I32 i32[2]; U32 u32[2];};\n"
      "I64i union I64 {I8i i8[8]; U8i u8[8]; I16 i16[4]; U16 u16[4]; I32 i32[2]; U32 u32[2];};\n"
      "extern U0 Print(U8 *fmt,...);\nextern U0 PutChars(U64 ch);\n"               /* for strings as statements */
      "extern Bool Cd(U8 *dirname=NULL,Bool make_dirs=FALSE);\nextern Bool Option(I64 num,Bool val);\n"      /* see lint_ran() */
      "#define OPTf_ECHO 0\n#define OPTf_TRACE 1\n#define OPTf_WARN_UNUSED_VAR 0x10\n#define OPTf_WARN_PAREN 0x11\n"
      "#define OPTf_WARN_DUP_TYPES 0x12\n#define OPTf_WARN_HEADER_MISMATCH 0x13\n"
      "#define __LINE__ 0\n#define __CMD_LINE__ 0\n#define __FILE__ \"\"\n#define __DIR__ \"\"\n"                 /* see lint_define() */
      "#define __DATE__ \"01/01/00\"\n#define __TIME__ \"00:00:00\"\n";
  declare(StrNew((U8 *)text, NULL), "C:/Kernel/KernelA.HH");
  /* The kernel's names are no functions as long as nothing declares them. */
  for (I64 i = 0; i <= sys_hash_root->mask; i++)
    for (CHash **pp = &sys_hash_root->body[i]; *pp;)
      if ((*pp)->type & HTT_EXPORT_SYS_SYM) *pp = (*pp)->next;
      else pp = &(*pp)->next;
  lint_alone = TRUE;
}

static void check_all(void) {
  if (opts.lint.no_tree && !opts.lint.aot) basics();
  if (!opts.lint.no_tree && !opts.lint.aot) {
    U8 *path = host_path((U8 *)"C:/StartOS.HC");
    File *start = NULL;
    if (path) start = file_at((char *)path, NULL);
    if (!start) {
      char z[4200];
      snprintf(z, sizeof z, "%s.Z", (char *)path);
      start = file_at(z, NULL);
    }
    if (start) {
      booting = TRUE;
      if (opts.lint.debug && !start->f.wanted) target_add(start, start->f.name);
      compile(now(start), TRUE);
      booting = FALSE;
      declare(adam_patch_decls(), "C:/StartOS.HC");             /* what TOS adds to Adam */
    } else {
      fprintf(stderr, "tos: %s has no StartOS.HC: the names it defines are unknown\n", tree);
      failed = TRUE;
    }
    Free(path);
  }
  if (!opts.lint.no_tree)
    for (I64 i = 0; i < ntargets; i++)
      if (!targets[i]->f.seen) index_file(targets[i]);
  for (I64 i = 0; i < ntargets; i++) {
    File *const f = targets[i], *r[16];
    int n = 0;
    if (f->f.seen) continue;
    if (!opts.lint.no_tree) {
      index_around(f);
      for (File *g = files; g; g = (File *)g->f.next) g->reached = FALSE;
      roots(f, r, &n, ARRAY_LEN(r));
    }
    for (int j = 0; j < n && !f->f.seen; j++)
      if (!r[j]->compiled) compile(r[j], FALSE);
    if (!f->f.seen) compile(f, FALSE);
  }
}

/* ------------------------------------------------------------ the report */

static int finding_cmp(const void *a, const void *b) {
  const LintFinding *x = a, *y = b;
  const I64 nx = ((File *)x->at.file)->num, ny = ((File *)y->at.file)->num;
#define BY(p, q) if ((p) != (q)) return (p) < (q) ? -1 : 1;
  BY(nx, ny)
  BY(x->at.line, y->at.line)
  BY(x->at.col, y->at.col)
  BY(x->order, y->order)
#undef BY
  return 0;
}

static Bool same_place(const LintPos *a, const LintPos *b) { return a->file == b->file && a->line == b->line && a->col == b->col; }

/* Is it to be told?  Two rules begin with an option of the compiler: a source
 * that turns that on wants to know. */
static Bool told(const LintFinding *f) {
  const int c = choice(f->rule->num);
  if (!f->msg || c < 0 || (f->rule->severity == LINT_NOTE && opts.lint.quiet)) return FALSE;
  return c > 0 || !f->rule->off || f->rule->num == 314 || f->rule->num == 427;
}

/* Of errors at one place the first counts: the others come from it. */
static int report(void) {
  I64 num[3] = {0}, read = 0;
  for (LintFinding *f = lint_finds; f < lint_finds + lint_nfinds; f++) {         /* the #included files come after the others */
    File *const g = (File *)f->at.file;
    if (!g->f.wanted && !g->num) g->num = nfiles++;
  }
  if (lint_nfinds) qsort(lint_finds, lint_nfinds, sizeof *lint_finds, finding_cmp);
  for (LintFinding *f = lint_finds, *end = f + lint_nfinds, *at = f; f < end; f++) {
    if (!same_place(&at->at, &f->at)) at = f;
    if (!told(f)) continue;
    Bool again = FALSE;
    for (LintFinding *g = at; g < end && same_place(&g->at, &f->at) && !again; g++)
      if (g < f) again = g->rule == f->rule || (g->rule->severity == LINT_ERROR && f->rule->severity == LINT_ERROR && told(g));
      else if (f->rule->num == 110) again = g->rule->num == 113;
    if (again) continue;
    const int s = opts.lint.werror && f->rule->severity == LINT_WARNING ? LINT_ERROR : f->rule->severity;
    num[s]++;
    printf("%s:%ld:%ld: %s: %s [TL%d %s]\n", f->at.file->name, (long)f->at.line, (long)f->at.col, severities[s], f->msg, f->rule->num, f->rule->name);
  }
  for (I64 i = 0; i < ntargets; i++) read += targets[i]->f.seen;
#define S(n) (long)(n), (n) == 1 ? "" : "s"
  printf("tos: %ld error%s, %ld warning%s, %ld note%s in %ld file%s\n", S(num[0]), S(num[1]), S(num[2]), S(read));
#undef S
  return failed ? 2 : num[0] ? 1 : 0;
}

/* On Adam's stack. */
static void lint_boot(void) {
  Silent(TRUE);
  compiler_init();
  lint_on = TRUE;
  lint_init();
  LBts(&sys_run_level, RLf_ADAM_SERVER);
  check_all();
  tos_exit(host_out(report()));
}

int lint_main(void) {
  if (opts.lint.list) {
    rules_list();
    return host_out(0);
  }
  if (opts.lint.explain) {
    rule_explain(opts.lint.explain);
    return host_out(0);
  }
  tree_find();
  for (int i = 0; i < opts.nwords; i++) targets_at(opts.words[i]);
  if (opts.lint.all) each_source(tree, over, "", TRUE, target_in_tree);
  if (!ntargets) return host_out(2);
  opts.drives['C' - 'A'] = tree;
  host_over = over;
  signals_init();
  host_syms_init();
  crash_init();
  mem_init();
  adam_task_create();
  adam_run(lint_boot);             /* does not return */
  return 0;
}
