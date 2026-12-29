/* install.c --- TempleOS's files in a host folder: installed from those that
 * come with TOSRUN, and patched.
 *
 * A patch fixes one bug of TempleOS.  It is a folder patches/NAME: a
 * patch.txt, whose first line says what it fixes, and the fixed files, as
 * plain (not compressed) files at the places they have on a TempleOS
 * drive: patches/titanium/Apps/Titanium/Titanium.HC.  A patch only
 * replaces files the drive has.  patch.txt can also say which text a
 * file must have for the patch to replace it:
 *     original: Apps/Titanium/Titanium.HC 5c4ababe15fb3a01
 * (the 64-bit FNV-1a hash of the text, not compressed).
 *
 * Bugs of TempleOS's kernel and compiler, which are C here, are patches
 * too, built in: the code asks tosrun_fix[].
 *
 * A patched drive has a folder .tosrun (TempleOS does not see it) with the
 * list of what is patched, and the files that were replaced.  So patches
 * can go on and off from one start to the next.  A file that was edited
 * after it was patched is left as it is. */
#include "../tosrun.h"
#include "host.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void host_die(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  fputs("tosrun: ", stderr);
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
  va_end(ap);
  exit(1);
}

void *host_need(void *p) {
  if (!p) host_die("out of memory");
  return p;
}

static void *xmalloc(size_t n) { return host_need(malloc(n)); }

static char *xstrdup(const char *s) { return strcpy(xmalloc(strlen(s) + 1), s); }

/* ------------------------------------------------------------ files */

/* The folder NAME that came with tosrun: next to the program; in share, as
 * /usr/bin/tosrun has it in /usr/share/tosrun; or one up. */
char *host_data_dir(const char *name) {
  static const char *const at[] = {"", "/../share/tosrun", "/.."};
  char buf[4096], t[4200], *p;
  struct stat st;
  ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n <= 0) return NULL;
  buf[n] = 0;
  if ((p = strrchr(buf, '/'))) *p = 0;
  for (size_t i = 0; i < ARRAY_LEN(at); i++) {
    snprintf(t, sizeof t, "%s%s/%s", buf, at[i], name);
    if (!stat(t, &st) && S_ISDIR(st.st_mode)) return host_need(realpath(t, NULL));
  }
  return NULL;
}

/* Where the user's C: is, if --root doesn't say it: the folder that the XDG
 * Base Directory Specification has for the data of a program.  It says, too,
 * that an XDG_DATA_HOME which doesn't begin with a / counts for nothing.
 * NULL: the user has no home.  The folder need not be there. */
char *host_user_dir(void) {
  const char *top = getenv("XDG_DATA_HOME"), *more = "";
  if (!top || *top != '/') {
    top = getenv("HOME");
    more = "/.local/share";
    if (!top || *top != '/') {
      const struct passwd *pw = getpwuid(getuid());
      top = pw ? pw->pw_dir : NULL;
    }
    if (!top || *top != '/') return NULL;
  }
  char *dir = xmalloc(strlen(top) + strlen(more) + sizeof "/tosrun");
  sprintf(dir, "%s%s/tosrun", top, more);
  return dir;
}

U8 *host_file_get(const char *path, I64 *_size) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  struct stat st;
  if (fd < 0) return NULL;
  if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
    close(fd);
    errno = S_ISDIR(st.st_mode) ? EISDIR : EINVAL;
    return NULL;
  }
  I64 size = 0, cap = st.st_size + 1;
  U8 *buf = malloc(cap + 1);
  ssize_t r;
  if (!buf) {
    close(fd);
    errno = ENOMEM;
    return NULL;
  }
  while ((r = read(fd, buf + size, cap - size)) > 0 || (r < 0 && errno == EINTR)) {
    if (r > 0) size += r;
    if (size == cap) {
      U8 *b = realloc(buf, 2 * cap + 1);
      if (!b) {
        close(fd);
        free(buf);
        errno = ENOMEM;
        return NULL;
      }
      buf = b;
      cap *= 2;
    }
  }
  close(fd);
  if (r < 0) {
    free(buf);
    return NULL;
  }
  buf[size] = 0;
  *_size = size;
  return buf;
}

/* The same as TOSRUN starts.  A patch or a file that there is no memory for
 * is not one that is missing: the drive would be changed for that. */
static U8 *file_get(const char *path, I64 *_size) {
  errno = 0;
  U8 *b = host_file_get(path, _size);
  if (!b && errno == ENOMEM) host_need(NULL);
  return b;
}

/* Write a file whole: a new one beside it takes its place, so that nobody
 * sees half of it.  mtime 0: now. */
static Bool file_put(const char *path, const U8 *data, I64 size, I64 mtime) {
  char tmp[4200];
  snprintf(tmp, sizeof tmp, "%s.tosrun-new", path);
  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
  if (fd < 0) return FALSE;
  I64 done = 0;
  while (done < size) {
    ssize_t w = write(fd, data + done, size - done);
    if (w < 0 && errno == EINTR) continue;
    if (w <= 0) break;
    done += w;
  }
  if (mtime) {
    struct timespec ts[2] = {{.tv_sec = mtime}, {.tv_sec = mtime}};
    futimens(fd, ts);
  }
  if (close(fd) || done != size || rename(tmp, path)) {
    int e = errno;
    unlink(tmp);
    errno = e;
    return FALSE;
  }
  return TRUE;
}

/* The folders of path up to its last '/', as far as they are missing.  0, or
 * the errno of the first that can't be made. */
static int make_parents(const char *path, mode_t mode) {
  char p[4300];
  int why = 0;
  snprintf(p, sizeof p, "%s", path);
  for (char *s = p + 1; (s = strchr(s, '/')); s++) {
    *s = 0;
    if (mkdir(p, mode) && errno != EEXIST && !why) why = errno;
    *s = '/';
  }
  return why;
}

/* In a folder that came with tosrun, not one of its files: hidden, or an
 * editor's copy. */
static Bool is_extra(const char *name) { return *name == '.' || name[strlen(name) - 1] == '~'; }

static U64 fnv(const U8 *p, I64 n) {
  U64 h = 0xCBF29CE484222325ULL;
  for (I64 i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ULL;
  return h;
}

static Bool is_z(const char *path) {
  size_t n = strlen(path);
  return n > 2 && !strcmp(path + n - 2, ".Z");
}

/* What a file holds, a .Z file expanded; NULL if it can't be read. */
U8 *host_text_get(const char *path, I64 *_size) {
  U8 *b = host_file_get(path, _size), *t;
  if (!b || !is_z(path)) return b;
  if (!(t = host_expand(b, *_size, _size)) && errno != ENOMEM) return b;      /* it is plain text */
  free(b);
  return t;
}

static U8 *text_get(const char *path, I64 *_size) {       /* as file_get() */
  errno = 0;
  U8 *b = host_text_get(path, _size);
  if (!b && errno == ENOMEM) host_need(NULL);
  return b;
}

static Bool text_put(const char *path, const U8 *text, I64 size) {
  if (!is_z(path)) return file_put(path, text, size, 0);
  I64 n;
  U8 *z = host_compress(text, size, &n);
  if (!z) {
    errno = ENOMEM;
    return FALSE;
  }
  Bool ok = file_put(path, z, n, 0);
  free(z);
  return ok;
}

static Bool is_dots(const char *name) { return !strcmp(name, ".") || !strcmp(name, ".."); }

static Bool rm_at(int dir, const char *name) { return !unlinkat(dir, name, 0) || !unlinkat(dir, name, AT_REMOVEDIR); }

/* Take away path: a file, a link, or a folder with all that is in it.
 * What is in a folder there moves up, and goes next.  So it doesn't matter
 * how deep it all is: no path gets longer than the host allows, and no more
 * than two folders are open. */
static void tree_rm(const char *path) {
  const int flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
  if (rm_at(AT_FDCWD, path)) return;
  const int top = open(path, flags);
  DIR *d = top < 0 ? NULL : fdopendir(top);
  I64 num = 0;
  for (Bool some = d != NULL; some;) {
    some = FALSE;
    rewinddir(d);
    for (struct dirent *e; (e = readdir(d));) {
      if (is_dots(e->d_name)) continue;
      if (rm_at(top, e->d_name)) {
        some = TRUE;
        continue;
      }
      const int in = openat(top, e->d_name, flags);
      DIR *s = in < 0 ? NULL : fdopendir(in);
      for (struct dirent *f; s && (f = readdir(s));) {
        char to[32];
        if (is_dots(f->d_name) || rm_at(in, f->d_name)) continue;
        snprintf(to, sizeof to, ".tosrun-rm-%lld", (long long)num++);
        if (!renameat(in, f->d_name, top, to)) some = TRUE;
      }
      if (s) closedir(s);
      else if (in >= 0) close(in);
      if (!unlinkat(top, e->d_name, AT_REMOVEDIR)) some = TRUE;
    }
  }
  if (d) closedir(d);
  else if (top >= 0) close(top);
  rmdir(path);
}

/* One TOSRUN at a time changes a folder: the lock is on the folder itself,
 * and goes with the descriptor. */
static int dir_lock(const char *dir) {
  int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd >= 0) flock(fd, LOCK_EX);
  return fd;
}

/* ------------------------------------------------------------ patches */

U8 tosrun_fix[FIX_NUM];

typedef struct PatchFile {
  struct PatchFile *next;
  char *path;                      /* on the drive, without .Z */
  U64 original;                    /* the hash the file must have, 0: any */
} PatchFile;

typedef struct Patch {
  struct Patch *next;
  char *name, *title;
  int fix;                         /* built in: a FIX_ number; else -1 */
  PatchFile *files;
  Bool on;
} Patch;

static Patch *patches;
static char *patches_dir;

static const struct { int fix; const char *name, *title; } built_in[] = {
    {FIX_FLOAT_LITERALS, "float-literals",
     "1e2 and 3.14 are the nearest F64, and 1e+5 is a number"},
    {FIX_FLOAT_COMPARE, "float-compare",
     "F64 == != ! and if() go by value: -0.0 is 0, a NaN equals nothing; and ~(f<g) is ~0 or ~1"},
    {FIX_LARGE_ANGLES, "large-angles", "Sin, Cos and Tan of 2^63 and more"},
    {FIX_POW, "pow", "Pow: the root of a negative number, 0 to a negative power, and infinity"},
    {FIX_DECEMBER, "december", "LastDayOfMon of a December"},
    {FIX_ROOT_DIR, "root-dir", "__DIR__, and so Cd(__DIR__);;, in a file in a drive's root"},
    {FIX_EXCEPT_CODE, "except-code", "the message of throw(1): it opened a Save As form, as Ctrl-A does"},
};

static Patch *patch_new(const char *name, const char *title, int fix) {
  Patch *p = xmalloc(sizeof *p), **q = &patches;
  *p = (Patch){.name = xstrdup(name), .title = xstrdup(title), .fix = fix, .on = TRUE};
  while (*q && strcmp((*q)->name, name) < 0) q = &(*q)->next;
  p->next = *q;
  *q = p;
  return p;
}

static void patch_files(Patch *p, const char *dir, const char *rel) {
  DIR *d = opendir(dir);
  struct dirent *e;
  while (d && (e = readdir(d))) {
    char full[4200], r[2048];
    struct stat st;
    if (is_extra(e->d_name) || (!*rel && !strcmp(e->d_name, "patch.txt"))) continue;
    snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
    snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
    if (stat(full, &st)) continue;
    if (S_ISDIR(st.st_mode))
      patch_files(p, full, r);
    else {
      if (is_z(r)) r[strlen(r) - 2] = 0;
      PatchFile *f = xmalloc(sizeof *f);
      *f = (PatchFile){.next = p->files, .path = xstrdup(r)};
      p->files = f;
    }
  }
  if (d) closedir(d);
}

static void patch_load(const char *name) {
  char dir[4200], txt[4300], title[256] = "";
  I64 size;
  snprintf(dir, sizeof dir, "%s/%s", patches_dir, name);
  snprintf(txt, sizeof txt, "%s/patch.txt", dir);
  char *t = (char *)file_get(txt, &size);
  if (!t) return;                  /* not a patch */
  snprintf(title, sizeof title, "%.*s", (int)strcspn(t, "\n"), t);
  Patch *p = patch_new(name, title, -1);
  patch_files(p, dir, "");
  for (char *l = t; l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
    char path[1024];
    unsigned long long h;
    if (sscanf(l, "original: %1023s %llx", path, &h) == 2)
      for (PatchFile *f = p->files; f; f = f->next)
        if (!strcmp(f->path, path)) f->original = h;
  }
  free(t);
}

static void patches_load(void) {
  if (patches) return;
  for (size_t i = 0; i < ARRAY_LEN(built_in); i++) patch_new(built_in[i].name, built_in[i].title, built_in[i].fix);
  if (!(patches_dir = host_data_dir("patches"))) return;
  DIR *d = opendir(patches_dir);
  struct dirent *e;
  while (d && (e = readdir(d)))
    if (*e->d_name != '.') patch_load(e->d_name);
  if (d) closedir(d);
}

void patches_list(void) {
  patches_load();
  for (Patch *p = patches; p; p = p->next) {
    printf("%-18s %s\n", p->name, p->title);
    for (PatchFile *f = p->files; f; f = f->next) printf("%-18s   %s\n", "", f->path);
  }
}

/* Which patches to use: all, or with list only those (only), or all but
 * those.  The names are separated by commas. */
void patches_select(const char *list, Bool only) {
  patches_load();
  if (list) {
    char *l = xstrdup(list), *save = NULL;
    if (only)
      for (Patch *p = patches; p; p = p->next) p->on = FALSE;
    for (char *n = strtok_r(l, ", ", &save); n; n = strtok_r(NULL, ", ", &save)) {
      Patch *p = patches;
      while (p && strcmp(p->name, n)) p = p->next;
      if (!p) host_die("no patch %s; tosrun --list-patches shows them", n);
      p->on = only;
    }
    free(l);
  }
  for (Patch *p = patches; p; p = p->next)
    if (p->fix >= 0) tosrun_fix[p->fix] = p->on;
}

/* The list of patched files, .tosrun/patches: a line "NAME HASH PATH" for
 * each, HASH being that of the text that was written. */
typedef struct Done {
  struct Done *next;
  char *name, *path;
  U64 hash;
  Bool wanted;
} Done;

static Done *done_load(const char *dir) {
  char p[4200], name[256], path[1024];
  unsigned long long h;
  Done *res = NULL;
  snprintf(p, sizeof p, "%s/.tosrun/patches", dir);
  FILE *f = fopen(p, "r");
  while (f && fscanf(f, "%255s %llx %1023[^\n]", name, &h, path) == 3) {
    Done *d = xmalloc(sizeof *d);
    *d = (Done){.next = res, .name = xstrdup(name), .path = xstrdup(path), .hash = h};
    res = d;
  }
  if (f) fclose(f);
  return res;
}

static void done_save(const char *dir, Done *d) {
  char p[4200], *buf = NULL;
  size_t n = 0;
  FILE *f = open_memstream(&buf, &n);
  for (; d; d = d->next)
    if (d->name) fprintf(f, "%s %016llx %s\n", d->name, (unsigned long long)d->hash, d->path);
  fclose(f);
  snprintf(p, sizeof p, "%s/.tosrun/patches", dir);
  make_parents(p, 0777);
  if (!file_put(p, (U8 *)buf, (I64)n, 0)) fprintf(stderr, "tosrun: can't write %s: %s\n", p, strerror(errno));
  free(buf);
}

static Done *done_find(Done *d, const char *path) {
  while (d && (!d->name || strcmp(d->path, path))) d = d->next;
  return d;
}

/* The drive's file for a patch's: as it is named there, or with .Z. */
static Bool drive_file(const char *dir, const char *path, char *rel, size_t n) {
  static const char *ext[] = {".Z", ""};
  for (int i = 0; i < 2; i++) {
    char full[4200];
    struct stat st;
    snprintf(rel, n, "%s%s", path, ext[i]);
    snprintf(full, sizeof full, "%s/%s", dir, rel);
    if (!stat(full, &st) && S_ISREG(st.st_mode)) return TRUE;
  }
  return FALSE;
}

/* Is the file still the text TOSRUN wrote? */
static Bool untouched(const char *full, U64 hash) {
  I64 n;
  U8 *t = text_get(full, &n);
  Bool res = t && fnv(t, n) == hash;
  free(t);
  return res;
}

/* Make the drive in the host folder dir have the selected patches, and no
 * others.  TRUE: something changed, or, without PUT_DO, would. */
enum { PUT_SAY = 1, PUT_DO = 2 };          /* say which files stay as they are; do it */
static Bool patches_put(const char *dir, const char *drive_name, int how) {
  char full[4200], orig[4300], rel[1100], src[4400];
  Bool changed = FALSE;
  Done *done = done_load(dir);
  char applied[1024] = "";
  for (Patch *p = patches; p; p = p->next)
    for (PatchFile *f = p->files; p->on && f; f = f->next) {
      if (!drive_file(dir, f->path, rel, sizeof rel)) continue;
      Done *d = done_find(done, rel);
      if (d && d->wanted) {
        if (how & PUT_SAY) fprintf(stderr, "tosrun: patch %s also replaces %s: using %s's\n", p->name, f->path, d->name);
        continue;
      }
      if (d) d->wanted = TRUE;
      snprintf(full, sizeof full, "%s/%s", dir, rel);
      snprintf(orig, sizeof orig, "%s/.tosrun/orig/%s", dir, rel);
      snprintf(src, sizeof src, "%s/%s/%s", patches_dir, p->name, f->path);
      I64 n, on;
      U8 *text = text_get(src, &n);
      if (!text) {
        snprintf(src, sizeof src, "%s/%s/%s.Z", patches_dir, p->name, f->path);
        if (!(text = text_get(src, &n))) continue;
      }
      U64 hash = fnv(text, n);
      if (d && d->hash == hash && !strcmp(d->name, p->name)) {
        free(text);
        continue;                  /* done before (or edited since) */
      }
      if (d ? !untouched(full, d->hash) : f->original && !untouched(full, f->original)) {
        if (how & PUT_SAY && (d || !untouched(full, hash)))
          fprintf(stderr, "tosrun: %s/%s has been edited: patch %s leaves it as it is\n", drive_name, rel, p->name);
        free(text);
        continue;
      }
      if (!(how & PUT_DO)) {
        changed = TRUE;
        free(text);
        continue;
      }
      if (!d) {                    /* keep what it replaces */
        U8 *old = file_get(full, &on);
        struct stat st;
        make_parents(orig, 0777);
        if (!old || stat(full, &st) || !file_put(orig, old, on, st.st_mtim.tv_sec)) {
          fprintf(stderr, "tosrun: can't write %s: %s\n", orig, strerror(errno));
          free(old);
          free(text);
          continue;
        }
        free(old);
      }
      if (text_put(full, text, n)) {
        if (!d) {
          d = xmalloc(sizeof *d);
          *d = (Done){.next = done, .path = xstrdup(rel), .wanted = TRUE};
          done = d;
        }
        free(d->name);
        d->name = xstrdup(p->name);
        d->hash = hash;
        changed = TRUE;
        size_t l = strlen(applied);
        if (!strstr(applied, p->name)) snprintf(applied + l, sizeof applied - l, "%s%s", l ? ", " : "", p->name);
      } else
        fprintf(stderr, "tosrun: can't write %s: %s\n", full, strerror(errno));
      free(text);
    }
  char undone[1024] = "";
  for (Done *d = done; d; d = d->next) {
    if (d->wanted) continue;       /* a patch that is no longer wanted */
    if (!(how & PUT_DO)) {
      changed = TRUE;
      continue;
    }
    snprintf(full, sizeof full, "%s/%s", dir, d->path);
    snprintf(orig, sizeof orig, "%s/.tosrun/orig/%s", dir, d->path);
    struct stat st;
    I64 n;
    U8 *old = NULL;
    if (access(full, F_OK))
      unlink(orig);                /* the file has been deleted */
    else if (!untouched(full, d->hash))
      fprintf(stderr, "tosrun: %s/%s has been edited: it stays, without patch %s\n", drive_name, d->path, d->name);
    else if (stat(orig, &st) || !(old = file_get(orig, &n)) || !file_put(full, old, n, st.st_mtim.tv_sec)) {
      fprintf(stderr, "tosrun: can't put back %s: %s\n", full, strerror(errno));
      free(old);
      continue;
    } else {
      unlink(orig);
      size_t l = strlen(undone);
      if (!strstr(undone, d->name)) snprintf(undone + l, sizeof undone - l, "%s%s", l ? ", " : "", d->name);
    }
    free(old);
    free(d->name);
    d->name = NULL;                /* off the list */
    changed = TRUE;
  }
  if (changed && how & PUT_DO) done_save(dir, done);
  if (*applied) fprintf(stderr, "tosrun: %s patched: %s\n", drive_name, applied);
  if (*undone) fprintf(stderr, "tosrun: %s without patch: %s\n", drive_name, undone);
  while (done) {
    Done *d = done;
    done = d->next;
    free(d->name);
    free(d->path);
    free(d);
  }
  return changed;
}

void patches_apply(const char *dir, const char *drive_name) {
  patches_load();
  int lock = dir_lock(dir);
  patches_put(dir, drive_name, PUT_SAY | PUT_DO);
  if (lock >= 0) close(lock);
}

/* Not for ever: a TOSRUN that hangs as it starts keeps its lock. */
static void lock_wait(int fd, int how) {
  for (int i = 0; i < 200 && fd >= 0 && flock(fd, how | LOCK_NB); i++) {
    if (errno != EWOULDBLOCK && errno != EINTR) return;
    if (i == 20) fprintf(stderr, "tosrun: waiting for another TOSRUN that is starting\n");
    usleep(50000);
  }
}

/* The same for the drive that this TOSRUN starts from.  It reads the system
 * from there, so until patches_release() others don't change the patches:
 * a file as one patch has it need not fit another's. */
static int patches_lock = -1;
void patches_hold(const char *dir, const char *drive_name) {
  patches_load();
  patches_lock = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  for (int i = 0; i < 10; i++) {
    lock_wait(patches_lock, LOCK_SH);
    if (!patches_put(dir, drive_name, i ? 0 : PUT_SAY)) return;
    lock_wait(patches_lock, LOCK_EX);
    if (!patches_put(dir, drive_name, PUT_DO)) break;      /* it could not */
  }
  lock_wait(patches_lock, LOCK_SH);
}

void patches_release(void) {
  if (patches_lock >= 0) close(patches_lock);
  patches_lock = -1;
}

/* Is it a drive that TOSRUN made, whose patches it looks after? */
Bool host_is_installed(const char *dir) {
  char p[4200];
  struct stat st;
  snprintf(p, sizeof p, "%s/.tosrun", dir);
  return !stat(p, &st) && S_ISDIR(st.st_mode);
}

/* ------------------------------------------------------------ installing */

/* TempleOS comes as files: disk/lite is the light edition, and the full one
 * is that with disk/full laid over it.  This is what an edition puts on a
 * drive: each file with the one it is a copy of, and each folder, which has
 * none, before what is in it. */
typedef struct Item { char *path, *from; } Item;
typedef struct Edition { Item *v; I64 n, cap; } Edition;

/* What is in the list stays: the files of disk/full come first. */
static void edition_add(Edition *l, const char *path, const char *from) {
  for (I64 i = 0; i < l->n; i++)
    if (!strcmp(l->v[i].path, path)) return;
  if (l->n == l->cap) {
    l->cap = l->cap ? 2 * l->cap : 1024;
    l->v = host_need(realloc(l->v, l->cap * sizeof *l->v));
  }
  l->v[l->n++] = (Item){xstrdup(path), from ? xstrdup(from) : NULL};
}

/* All that is in dir, and in the folders there: how many files that is.
 * Their paths on the drive begin after the first top characters. */
static I64 edition_read(Edition *l, const char *dir, size_t top) {
  I64 num = 0;
  DIR *d = opendir(dir);
  if (!d) host_die("can't read %s: %s", dir, strerror(errno));
  for (struct dirent *e; (errno = 0, e = readdir(d));) {
    char from[4200];
    struct stat st;
    if (is_extra(e->d_name)) continue;
    snprintf(from, sizeof from, "%s/%s", dir, e->d_name);
    if (stat(from, &st)) host_die("can't read %s: %s", from, strerror(errno));
    if (S_ISDIR(st.st_mode)) {
      edition_add(l, from + top, NULL);
      num += edition_read(l, from, top);
    } else if (S_ISREG(st.st_mode)) {
      edition_add(l, from + top, from);
      num++;
    }
  }
  if (errno) host_die("can't read %s: %s", dir, strerror(errno));
  closedir(d);
  return num;
}

static Edition edition(Bool light) {
  /* Folders that are empty, which git doesn't keep; and TOSRUN's own: host_is_installed(). */
  static const char *const empty[] = {"Downloads", "Downloads/Songs", "Tmp", "Tmp/ScrnShots", ".tosrun"};
  Edition l = {0};
  for (int i = light ? 1 : 0; i < 2; i++) {
    const char *name = i ? "disk/lite" : "disk/full";
    char *dir = host_data_dir(name);
    if (!dir) host_die("can't install TempleOS: there is no folder %s beside tosrun, nor in ../share/tosrun", name);
    if (!edition_read(&l, dir, strlen(dir) + 1)) host_die("can't install TempleOS: there are no files in %s", dir);
    free(dir);
  }
  for (size_t i = 0; i < ARRAY_LEN(empty); i++) edition_add(&l, empty[i], NULL);
  return l;
}

static void edition_free(Edition *l) {
  for (I64 i = 0; i < l->n; i++) {
    free(l->v[i].path);
    free(l->v[i].from);
  }
  free(l->v);
}

/* What stands in the folder out where the edition's files go, and is not the
 * same: how many, and the first of them. */
static I64 edition_in_the_way(const Edition *l, const char *out, const char **_first) {
  I64 num = 0;
  for (I64 i = 0; i < l->n; i++) {
    const Item *it = &l->v[i];
    char full[4200];
    struct stat st;
    snprintf(full, sizeof full, "%s/%s", out, it->path);
    if (lstat(full, &st)) continue;
    Bool same = S_ISDIR(st.st_mode);
    if (it->from) {
      I64 n, size;
      U8 *b = file_get(it->from, &size), *old = file_get(full, &n);
      if (!b) host_die("can't read %s: %s", it->from, strerror(errno));
      same = old && n == size && !memcmp(old, b, n);
      free(old);
      free(b);
    }
    if (!same && !num++) *_first = it->path;
  }
  return num;
}

/* The edition's files in the folder out, which exists.  They are new ones:
 * whoever may write in out may change them, whatever the originals allow.
 * NULL, or why they aren't all there. */
static const char *edition_write(const Edition *l, const char *out) {
  static char why[4400];
  for (I64 i = 0; i < l->n; i++) {
    const Item *it = &l->v[i];
    char full[4200];
    I64 n;
    snprintf(full, sizeof full, "%s/%s", out, it->path);
    U8 *b = it->from ? file_get(it->from, &n) : NULL;
    if (it->from && !b)
      snprintf(why, sizeof why, "can't read %s: %s", it->from, strerror(errno));
    else if (b ? !file_put(full, b, n, 0) : mkdir(full, 0777) && errno != EEXIST)
      snprintf(why, sizeof why, "can't write %s: %s", full, strerror(errno));
    free(b);
    if (*why) return why;
  }
  return NULL;
}

/* Is a folder, whose last parts need not exist yet, one of those that the
 * editions come from?  They stay as they are: no drive is made there. */
static Bool in_originals(const char *dir) {
  static const char *const names[] = {"disk/full", "disk/lite"};
  char p[4200], *real, *s;
  Bool res = FALSE;
  snprintf(p, sizeof p, "%s%s", *dir == '/' ? "" : "./", dir);
  while (!(real = realpath(p, NULL))) {
    if (errno == ENOMEM) host_need(NULL);
    if ((s = strrchr(p, '/')) == p || !s) return FALSE;
    *s = 0;
  }
  for (size_t i = 0; i < ARRAY_LEN(names); i++) {
    char *own = host_data_dir(names[i]);
    const size_t n = own ? strlen(own) : 0;
    res |= n && !strncmp(real, own, n) && (!real[n] || real[n] == '/');
    free(own);
  }
  free(real);
  return res;
}

/* Is there a C:?  Then C_NEW ends here.  A link that leads nowhere is one,
 * too: what it stands for may only be away. */
static Bool c_exists(const char *c, Bool light, int how) {
  struct stat st;
  if (lstat(c, &st)) return FALSE;
  if (how == C_NEW)
    host_die("--%s: there is a C: already (%s), and it stays as it is; with --factory-reset a new one takes its place",
             light ? "light" : "full", c);
  return TRUE;
}

/* C: in root, which is made if need be.  C_KEEP: if there is none yet.
 * C_NEW: the same, but it is an error if there is one.  C_RESET: a new one,
 * with the old one kept beside it. */
void install_c(const char *root, Bool light, int how) {
  char c[4200], tmp[4300], old[4400], when[32];
  if (!root) host_die("there is no home folder for C: to go in; --root DIR puts it elsewhere");
  snprintf(c, sizeof c, "%s/C", root);
  if (c_exists(c, light, how) && how == C_KEEP) return;
  Edition l = edition(light);
  if (in_originals(root)) host_die("can't make a C: in %s: that is where TOSRUN has the originals", root);
  const int why = make_parents(c, 0700);
  int lock = dir_lock(root);
  if (lock < 0)
    host_die("can't %s the folder %s for C: (%s); --root DIR puts it elsewhere", why ? "make" : "open", root, strerror(why ? why : errno));
  const Bool have = c_exists(c, light, how);       /* another TOSRUN may have made it meanwhile */
  if (!have || how == C_RESET) {
    fprintf(stderr, "tosrun: installing the %s TempleOS as C: (%s)\n", light ? "light" : "full", c);
    snprintf(tmp, sizeof tmp, "%s/C.new", root);
    tree_rm(tmp);                       /* what a failed start left */
    if (mkdir(tmp, 0777)) host_die("can't make %s: %s", tmp, strerror(errno));
    const char *failed = edition_write(&l, tmp);
    if (failed) {
      tree_rm(tmp);                     /* a disk that is full isn't to stay so */
      host_die("%s", failed);
    }
    patches_apply(tmp, "C:");
    if (have) {
      time_t t = time(NULL);
      struct tm tm;
      struct stat st;
      strftime(when, sizeof when, "%Y%m%d-%H%M%S", localtime_r(&t, &tm));
      int n = snprintf(old, sizeof old, "%s.old-%s", c, when);
      for (int i = 2; !lstat(old, &st); i++) snprintf(old + n, sizeof old - n, "-%d", i);
      if (rename(c, old)) host_die("can't rename %s: %s", c, strerror(errno));
      fprintf(stderr, "tosrun: the old C: is in %s; its Home was not carried over.\n"
                      "tosrun: Copy what you want to keep from there, and delete it when you no longer need it.\n", old);
    }
    if (rename(tmp, c)) host_die("can't rename %s: %s", tmp, strerror(errno));
  }
  close(lock);
  edition_free(&l);
}

/* tosrun --install DIR */
void install_to(const char *dir, Bool light) {
  char p[4300];
  const char *first = NULL;
  struct stat st;
  Edition l = edition(light);
  if (in_originals(dir)) host_die("--install %s: that is where TOSRUN has the originals; choose another folder", dir);
  snprintf(p, sizeof p, "%s/", dir);
  const int why = make_parents(p, 0777);
  char *out = realpath(dir, NULL);
  if (!out || stat(out, &st) || !S_ISDIR(st.st_mode))
    host_die("can't make the folder %s: %s", dir, strerror(why ? why : out ? ENOTDIR : errno));
  int lock = dir_lock(out);
  const I64 num = edition_in_the_way(&l, out, &first);
  if (num)
    host_die("%s already has other files where TempleOS's go (%lld: %s%s).\n"
             "tosrun: Nothing was written. Choose an empty folder, or move them away.",
             dir, (long long)num, first, num > 1 ? ", ..." : "");
  const char *failed = edition_write(&l, out);
  if (failed) host_die("%s", failed);
  if (lock >= 0) close(lock);
  patches_apply(out, dir);
  fprintf(stderr, "tosrun: TempleOS is in %s; to boot it: tosrun --mount %s --boot D\n", dir, dir);
  free(out);
  edition_free(&l);
}
