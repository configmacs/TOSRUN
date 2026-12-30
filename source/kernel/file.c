/* file.c --- Kernel/BlkDev: drives, directories and files.
 *
 * The drive-independent half of TempleOS's disk code (DskStrA, DskStrB,
 * DskDirContext, DskDirA, DskDirB, DskFind, DskCopy, DskFile, DskCFile,
 * DskDrv, DskBlkDev) is ported as it is.  Where TempleOS switches on the
 * file system to call RedSea or FAT32 code, there are two kinds of drives here.
 * A: and B: are RAM disks, and drives can be ISO.C files: both have
 * TempleOS's RedSea, the rs_* functions in redsea.c.  C: and up are host folders
 * (opts.drives), and the host_* functions below play the part of a file system.
 * There names are looked up exactly first, then without regard to case.  A
 * folder looks like a RedSea directory: it lists "." and "..", and its "cluster"
 * is the host's inode number.
 *
 * Files keep their TempleOS bytes: "Foo.HC.Z" holds TempleOS compression
 * (it is expanded when read, unless it turns out to be plain text).
 *
 * A program that tos build made has the same drives.  D: is the folder that it
 * is started in.  C:, and with it ~, is a folder that the program has for
 * itself among the user's data, and which it makes when it first writes
 * something there.  On both, files that are in the program itself show
 * where the host has none of the same name. */
#include "../tos.h"
#include "kernel.h"
#include "../host/host.h"
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

CBlkDevGlbls blkdev;
static CBlkDev blkdev_tab[BLKDEVS_NUM];
static CDrv drv_tab[DRVS_NUM];
/* Which drive slot dv is, or -1.  A letter has one, and with DrvMap() it can lead to another. */
I64 drv_slot(const CDrv *dv) {
  const U64 off = (U64)dv - (U64)drv_tab;
  return off < sizeof drv_tab && !(off % sizeof(CDrv)) ? (I64)(off / sizeof(CDrv)) : -1;
}
CDrv *drv_in_slot(U8 drv_let) {
  const I64 i = ToUpper(drv_let) - 'A';
  return 0 <= i && i < DRVS_NUM ? &drv_tab[i] : NULL;
}
/* Which block device bd is, or -1. */
I64 blkdev_slot(const CBlkDev *bd) {
  const U64 off = (U64)bd - (U64)blkdev_tab;
  return off < sizeof blkdev_tab && !(off % sizeof(CBlkDev)) ? (I64)(off / sizeof(CBlkDev)) : -1;
}
/* The block device of a drive slot that is not in use.  TempleOS code
 * reads dv->bd->type of every slot (FileMgr's FMRebuildDoc); on
 * TempleOS a NULL bd reads low memory, here it would fault.  All zero:
 * BDT_NULL, not initialized. */
static CBlkDev no_bd;
static char *host_root[DRVS_NUM];       /* by drive slot: the host folder, if a host drive */
Bool drv_is_folder(const CDrv *dv) {
  const I64 i = drv_slot(dv);
  return i >= 0 && host_root[i];
}

I64 unix2cdate(I64 secs, I64 nsec);
I64 cdate2unix(I64 cdt);
U8 *ExpandBuf(CArcCompress *arc, CTask *mem_task);
CArcCompress *CompressBuf(const U8 *src, I64 size, CTask *mem_task);
Bool arc_looks_valid(const U8 *buf, I64 size);
Bool Silent(Bool val);
Bool IsSilent(void);
Bool IsRaw(void);
Bool BreakLock(CTask *task);
Bool BreakUnlock(CTask *task);

#define FILEMASK_JIT "*.HC*;*.HH*"
#define FILEMASK_AOT "*.HC*;*.HH*;*.PRJ*"
#define FILEMASK_SRC "*.HC*;*.HH*;*.IN*;*.PRJ*"
#define FILEMASK_DD FILEMASK_SRC ";*.DD*"
#define FILEMASK_TXT FILEMASK_DD ";*.TXT*"
#define FILEMASK_GR "*.GR*"
#define SK_NAME 0
#define SK_CLUS 1

static inline I64 Bsr(I64 x) { return x ? 63 - __builtin_clzll(x) : -1; }

static inline Bool is_host(CDrv *dv) {
  RT_NEED(rt_drives);
  return drv_is_folder(dv) && !Bt(&dv->fs_type, FStf_DISABLE);
}

static void fs_not_supported(void) { PrintErr((U8 *)"File System Not Supported\n"); }

/* A file in the program itself, by its whole name: "C:/Doc/X.DD.Z"; or a
 * folder: "D:/Src/". */
typedef struct OwnFile { const char *name; const U8 *data; I64 size, datetime; } OwnFile;
#ifdef TOS_RT
extern const OwnFile rt_files[], rt_files_end[];       /* the linker's (source/host/linkdata.c) */
#else
#define rt_files ((const OwnFile *)NULL)
#define rt_files_end rt_files
#endif

/* The one in place of the host file h, or NULL; *dir: h is a folder. */
static const OwnFile *own_file(CDrv *dv, const char *h, Bool *dir) {
  const char *path = h + strlen(host_root[dv - drv_tab]);
  size_t n = strlen(path);
  *dir = !n && rt_files_end - rt_files > 0;
  for (const OwnFile *f = rt_files; f < rt_files_end; f++) {
    if (f->name[0] != dv->drv_let || strncasecmp(f->name + 2, path, n)) continue;
    if (!f->name[2 + n]) return f;
    if (f->name[2 + n] == '/') *dir = TRUE;
  }
  return NULL;
}

#ifdef TOS_RT
static char data_dir[4096];        /* C: */

/* The folder for the host file h: it may only have been in the program,
 * and that of C: is made when something is first written there. */
static Bool dirs_make(const char *h) {
  if (errno != ENOENT || (rt_files_end - rt_files <= 0 && strncmp(h, data_dir, strlen(data_dir)))) return FALSE;
  char *p = need_mem(strdup(h));
  for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) {
    *s = 0;
    mkdir(p, 0777);
    *s = '/';
  }
  free(p);
  return TRUE;
}
#else
static Bool dirs_make(const char *h) { return FALSE; }
#endif

/* ------------------------------------------------------------ errors */

void GetOutOfDollar(void) {
  if (IsRaw()) {
    if (text.raw_flags & RWF_IN_DOLLAR) RawPutChar('$');
  } else if (fp_doc_put) {
    CDoc *doc = (CDoc *)hc_call1(fp_doc_put, (I64)Fs);
    if (doc && doc->flags & DOCF_IN_DOLLAR) PutChars('$');
  }
}

/* TempleOS's Caller(1) to Caller(4) from PrintErr(): its return address
 * first.  Caller(0) here is the PrintErr()/PrintWarn() frame itself, as
 * this helper has no TempleOS name. */
static void print_err_warn(const char *st, U8 *buf) {
  GetOutOfDollar();
  Print((U8 *)"%,p %,p %,p %,p %s%s", (I64)Caller(1), (I64)Caller(2), (I64)Caller(3), (I64)Caller(4), (I64)st,
        (I64)buf);
}

OWN_FRAME void PrintErr_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  print_err_warn(ST_ERR_ST, buf);
  Free(buf);
}

OWN_FRAME void PrintWarn_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  print_err_warn(ST_WARN_ST, buf);
  Free(buf);
}

/* C callers: every argument 8 bytes, as for Print(). */
void PrintErr(const U8 *fmt, ...) {
  I64 argv[16];
  va_list ap;
  va_start(ap, fmt);
  I64 argc = 0;
  for (const U8 *p = fmt; *p; p++)
    if (*p == '%') {
      if (p[1] == '%')
        p++;
      else if (argc < 16)
        argv[argc++] = va_arg(ap, I64);
    }
  va_end(ap);
  PrintErr_hc((U8 *)fmt, argc, argv);
}

/* ------------------------------------------------------------ host side */

/* Names that TempleOS sees: those that it could have made, since it can't
 * read files with others (it takes blanks off both ends), and not .tos,
 * where TOS keeps the files a patch replaced. */
static Bool host_name_ok(const char *name) {
  return FileNameChk((const U8 *)name) && *name != ' ' && name[strlen(name) - 1] != ' ' && strcmp(name, ".tos");
}

/* The same for "C:/Src/Main.HC": all of them. */
Bool host_names_ok(const U8 *abs) {
  char s[CDIR_FILENAME_LEN];
  for (const char *p = (const char *)abs + 2, *e; *p; p = e) {
    if (*p == '/') p++;
    e = strchrnul(p, '/');
    if (e == p) continue;
    if (e - p >= (I64)sizeof s) return FALSE;
    memcpy(s, p, e - p);
    s[e - p] = 0;
    if (!host_name_ok(s)) return FALSE;
  }
  return TRUE;
}

static Bool new_name_ok(const U8 *name) {
  if (FileNameChk(name)) return TRUE;
  PrintErr((U8 *)"Invalid FileName: \"%s\".\n", (I64)name);
  return FALSE;
}

/* There are files and folders.  A pipe or a device in a mounted folder
 * would keep TOS waiting when something reads it. */
static Bool host_stat(const char *path, struct stat *st) {
  return !stat(path, st) && (S_ISREG(st->st_mode) || S_ISDIR(st->st_mode));
}

static int fd_open(const char *path, int flags) { return open(path, flags | O_NONBLOCK | O_CLOEXEC, 0666); }

/* As much as goes of n bytes, from at on. */
static I64 fd_piece(Bool out, int fd, U8 *buf, I64 n, I64 at) {
  I64 done = 0;
  while (done < n) {
    ssize_t r = out ? pwrite(fd, buf + done, n - done, at + done) : pread(fd, buf + done, n - done, at + done);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) break;
    done += r;
  }
  return done;
}

/* Much goes in pieces: an interrupt can come between two of them, and
 * <CTRL-ALT-c> can end it there.  own: the file is open only for this.  A
 * task that would end there stops here, and ends in fd_over(), when the
 * file is closed. */
I64 fd_io(Bool out, int fd, U8 *buf, I64 n, I64 at, Bool own) {
  enum { PIECE = 1 << 22 };
  I64 done = 0;
  while (n - done > PIECE) {
    const I64 got = fd_piece(out, fd, buf + done, PIECE, at + done);
    done += got;
    if (got < PIECE) return done;
    kill_later = own ? KILL_WAITS : 0;
    IRQ_POLL();
    if (kill_later == KILL_DUE) return done;
    kill_later = 0;
  }
  return done + fd_piece(out, fd, buf + done, n - done, at + done);
}

static void fd_over(void) {
  if (kill_later != KILL_DUE) return;
  kill_later = 0;
  Yield();                         /* ended there */
}

/* Find name in the host folder dir, exactly or without regard to case;
 * out gets the host's spelling. */
static Bool host_match(const char *dir, const char *name, char *out, size_t outsz) {
  char p[4096];
  struct stat st;
  if (!host_name_ok(name)) return FALSE;
  snprintf(p, sizeof p, "%s/%s", dir, name);
  if (!lstat(p, &st)) {
    snprintf(out, outsz, "%s", name);
    return TRUE;
  }
  DIR *d = opendir(dir);
  if (!d) return FALSE;
  struct dirent *e;
  Bool found = FALSE;
  while ((e = readdir(d)))
    if (!strcasecmp(e->d_name, name)) {
      snprintf(out, outsz, "%s", e->d_name);
      found = TRUE;
      break;
    }
  closedir(d);
  return found;
}

/* The next part of a path, "" at its end. */
static const U8 *path_part(const U8 *p, char comp[1024]) {
  while (*p == '/') p++;
  const U8 *e = p;
  while (*e && *e != '/') e++;
  I64 n = e - p < 1024 ? e - p : 1023;
  memcpy(comp, p, n);
  comp[n] = 0;
  return e;
}

/* Adds to the host folder res the parts of path that are in it, spelled like
 * that, up to a "." or "..".  Returns what is left of path.  Mostly nothing
 * is, and then it takes one look, not one for each part.  Else it is the last
 * part that is missing, as for a new file; so it goes back from the end, in
 * steps that double, and then halves them. */
static const U8 *host_walk(char *res, const U8 *path) {
  char comp[1024];
  struct stat st;
  const size_t l0 = strlen(res);
  size_t l = l0, have = l0, back = 1;
  Bool halve = FALSE;
  const U8 *left = path;
  for (const U8 *p = path_part(path, comp); *comp; p = path_part(p, comp)) {
    size_t n = strlen(comp);
    if (l + n + 2 > PATH_MAX || !host_name_ok(comp) || !strcmp(comp, ".") || !strcmp(comp, "..")) break;
    res[l++] = '/';
    memcpy(res + l, comp, n + 1);
    l += n;
    left = p;
  }
  if (l == l0 || !lstat(res, &st)) return left;
  for (size_t gone = l;;) {        /* res is there up to have, but not up to gone */
    size_t at = gone, n = 0;
    while (n < back && at > have) {
      do at--;
      while (res[at] != '/');
      n++;
    }
    if (at <= have) {              /* no more than back parts between them */
      if (n <= 1) break;
      halve = TRUE;
      back = n / 2;
      continue;
    }
    res[at] = 0;
    Bool there = !lstat(res, &st);
    res[at] = '/';
    if (there) {
      have = at;
      halve = TRUE;
    } else
      gone = at;
    back = halve ? (back + 1) / 2 : back * 2;
  }
  res[have] = 0;
  /* Behind as many parts of path as it has now. */
  for (size_t at = l0; at < have; at++)
    if (res[at] == '/') path = path_part(path, comp);
  return path;
}

/* The host path of a path on a host drive ("/Adam/Gr" or "/Adam/Gr/X.HC").
 * *_exists: every part was found.  Parts not found keep their spelling.
 * One that is too long gets the name of something that can't be. */
static char *host_resolve_in(CDrv *dv, const char *top, const U8 *path, Bool *_exists) {
  char *res = need_mem(malloc(PATH_MAX)), comp[1024], real[1024];
  Bool exists = TRUE;
  snprintf(res, PATH_MAX, "%s", top);
  for (const U8 *p = path;;) {
    if (exists) p = host_walk(res, p);
    p = path_part(p, comp);
    if (!*comp) break;
    size_t l = strlen(res);
    if (!strcmp(comp, ".")) {
    } else if (!strcmp(comp, "..")) {
      char *sl = strrchr(res, '/');
      if (sl && (size_t)(sl - res) >= strlen(top)) *sl = 0;
    } else {
      exists = exists && host_match(res, comp, real, sizeof real);
      if (snprintf(res + l, PATH_MAX - l, "/%s", exists ? real : comp) >= (I64)(PATH_MAX - l)) {
        strcpy(res, "/dev/null/too long");
        if (_exists) *_exists = FALSE;
        return res;
      }
    }
  }
#ifdef TOS_RT
  /* The folder that the program's source was in is the one it is started
   * in, D:/, unless the host has one of that name there. */
  extern const char rt_dir[];      /* "/Src", or "" */
  size_t root = strlen(top), n = strlen(rt_dir);
  if (!exists && n && dv->drv_let == 'D' && !strncasecmp(res + root, rt_dir, n) && (!res[root + n] || res[root + n] == '/')) {
    char *dir = need_mem(strndup(res, root + n));
    Bool there = !access(dir, F_OK);
    free(dir);
    if (!there) {
      char *rest = need_mem(strdup(res + root + n));
      free(res);
      res = host_resolve_in(dv, top, (U8 *)rest, &exists);
      free(rest);
    }
  }
#endif
  if (_exists) *_exists = exists;
  return res;
}

#ifndef TOS_RT
char *host_over;                   /* tos lint: what is in this folder goes before what is on C: */
#else
#define host_over NULL
#endif

static char *host_resolve2(CDrv *dv, const U8 *path, Bool *_exists) {
  Bool there;
  if (host_over && dv->drv_let == 'C') {
    char *res = host_resolve_in(dv, host_over, path, &there);
    if (there) {
      if (_exists) *_exists = TRUE;
      return res;
    }
    free(res);
  }
  return host_resolve_in(dv, host_root[dv - drv_tab], path, _exists);
}

static char *host_dir_file(CDrv *dv, const U8 *cur_dir, const U8 *name, Bool *_exists) {
  U8 *p = MStrPrint((U8 *)"%s/%s", (I64)cur_dir, (I64)name);
  char *h = host_resolve2(dv, p, _exists);
  Free(p);
  return h;
}

/* TempleOS absolute name ("C:/a/b") -> host path, or NULL. */
U8 *host_path(const U8 *abs) {
  if (!abs || !*abs || abs[1] != ':') return NULL;
  CDrv *dv = Let2Drv(abs[0], FALSE);
  if (!is_host(dv)) return NULL;
  char *h = host_resolve2(dv, abs + 2, NULL);
  U8 *r = StrNew((U8 *)h, NULL);
  free(h);
  return r;
}

static void own_stat_de(CDirEntry *de, const OwnFile *f) {
  if (f) {
    de->size = f->size;
    de->datetime = f->datetime;
    de->clus = f - rt_files + 2;
    de->attr = FileAttr(de->name, de->attr) | RS_ATTR_CONTIGUOUS;
  } else {
    de->size = BLK_SIZE;
    de->clus = 1;
    de->attr |= RS_ATTR_DIR;
  }
}

static void host_stat_de(CDirEntry *de, const struct stat *st) {
  de->size = st->st_size;
  de->datetime = unix2cdate(st->st_mtim.tv_sec, st->st_mtim.tv_nsec);
  de->clus = st->st_ino;
  if (S_ISDIR(st->st_mode)) {
    de->attr |= RS_ATTR_DIR;
    de->size = BLK_SIZE;
  } else {
    de->attr = FileAttr(de->name, de->attr);
    de->attr |= RS_ATTR_CONTIGUOUS;   /* every block can be reached directly */
  }
  if (!(st->st_mode & 0222)) de->attr |= RS_ATTR_READ_ONLY;
}

Bool host_file_find(CDrv *dv, const U8 *cur_dir, const U8 *name, CDirEntry *_res, I64 fuf_flags) {
  U8 dname[CDIR_FILENAME_LEN];
  memset(_res, 0, sizeof(CDirEntry));
  if (!CFileNameTo(dname, name)) {
    PrintErr((U8 *)"Invalid FileName: \"%s\".\n", (I64)name);
    return FALSE;
  }
  Bool ex, dir = FALSE, res = FALSE, own_dir;
  char *h = host_dir_file(dv, cur_dir, dname, &ex);
  struct stat st;
  const OwnFile *own = NULL;
  if (ex && host_stat(h, &st)) dir = S_ISDIR(st.st_mode);
  else {
    ex = FALSE;
    own = own_file(dv, h, &dir);
  }
  if (ex && !dir && fuf_flags & FUF_JUST_DIRS) {        /* the program is "game", with a folder Game/ in it */
    own_file(dv, h, &own_dir);
    if (own_dir) ex = FALSE, dir = TRUE;
  }
  if ((ex || own || dir) && !(fuf_flags & FUF_JUST_DIRS && !dir) && !(fuf_flags & FUF_JUST_FILES && dir)) {
    const char *real = strcmp((char *)dname, ".") && strcmp((char *)dname, "..")
                           ? strrchr(own ? own->name : h, '/') + 1 : (char *)dname;
    if (host_name_ok(real)) {
      strcpy((char *)_res->name, real);
      if (ex) host_stat_de(_res, &st);
      else own_stat_de(_res, own);
      res = TRUE;
    }
  }
  free(h);
  return res;
}

static int de_name_cmp(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The folders that the one is in: a link to one of them isn't gone into.
 * blks: what the directories of a RedSea drive had in all so far. */
typedef struct UpDir { const struct UpDir *up; dev_t dev; ino_t ino; I64 *blks; } UpDir;

typedef struct Names { char **v; I64 n, cap; } Names;

static Bool is_dots(const char *name) { return !strcmp(name, ".") || !strcmp(name, ".."); }

static Bool name_add(Names *l, const char *s, size_t len) {
  if (l->n == l->cap) {
    char **v = realloc(l->v, (l->cap + 64) * 2 * sizeof *v);
    if (!v) return FALSE;
    l->v = v;
    l->cap = (l->cap + 64) * 2;
  }
  if (!(l->v[l->n] = strndup(s, len))) return FALSE;
  l->n++;
  return TRUE;
}

static void names_free(Names *l) {
  for (I64 i = 0; i < l->n; i++) free(l->v[i]);
  free(l->v);
}

/* What it has in hand: an exception gives it back. */
typedef struct FilesFindWork { char *h, *p; Names l; CDirEntry *res, *de; } FilesFindWork;

static CDirEntry *files_find(const U8 *files_find_mask, I64 fuf_flags, CDirEntry *parent, const UpDir *up);

/* w->de, from the folder that the task is in, goes to the others if it is to
 * be found, a folder with what is in it.  dev, ino: that is this folder, if it
 * isn't only in the program itself. */
static void files_find_add(FilesFindWork *w, const U8 *files_find_mask, I64 fuf_flags, const UpDir *up, dev_t dev, ino_t ino) {
  CDirEntry *const tmpde = w->de;
  if (Bt(&fuf_flags, FUf_RECURSE) && tmpde->attr & RS_ATTR_DIR && *tmpde->name != '.') {
    tmpde->next = w->res;
    w->res = tmpde;
    w->de = NULL;
    tmpde->full_name = DirNameAbs(tmpde->name);
    UpDir here = {up, dev, ino, up->blks};
    const UpDir *u = dev || ino ? up : NULL;
    while (u && (u->dev != dev || u->ino != ino)) u = u->up;
    if (!u && Cd(tmpde->name, FALSE)) {
      tmpde->sub = files_find(files_find_mask, fuf_flags, tmpde, &here);
      Cd((U8 *)"..", FALSE);
    }
  } else {
    tmpde->full_name = FileNameAbs(tmpde->name, 0);
    if ((tmpde->attr & RS_ATTR_DIR || !Bt(&fuf_flags, FUf_JUST_DIRS)) &&
        !(Bt(&fuf_flags, FUf_RECURSE) && *tmpde->name == '.' && tmpde->attr & RS_ATTR_DIR) &&
        FilesFindMatch(tmpde->full_name, files_find_mask, fuf_flags)) {
      tmpde->next = w->res;
      w->res = tmpde;
    } else
      DirEntryDel(tmpde);
    w->de = NULL;
  }
}

/* On a bad disk many names can lead to one directory, and that to many more: but
 * there are no more blocks with directories than the disk has. */
static void rs_files_find(FilesFindWork *w, const U8 *files_find_mask, I64 fuf_flags, CDirEntry *parent, const UpDir *up) {
  I64 n = 0;
  if ((*up->blks += rs_dir_read(Fs->cur_dv, Fs->cur_dir, &w->p, &n)) > Fs->cur_dv->size) throw_(CH8("Drv"));
  for (I64 i = 0; i < n; i++) {
    IRQ_POLL();
    w->de = CAlloc(sizeof(CDirEntry), NULL);
    memcpy(&w->de->attr, w->p + i * CDIR_SIZE, CDIR_SIZE);
    w->de->parent = parent;
    if (!strcmp((char *)w->de->name, "..")) w->de->clus = rs_dir_clus(Fs->cur_dv, Fs->cur_dir, TRUE);
    files_find_add(w, files_find_mask, fuf_flags, up, 0, w->de->clus);
  }
}

static void files_find_in(FilesFindWork *w, const U8 *files_find_mask, I64 fuf_flags, CDirEntry *parent, const UpDir *up) {
  CDrv *dv = Fs->cur_dv;
  CDirEntry *tmpde;
  Bool ex, own_dir;
  if (is_redsea(dv)) {
    rs_files_find(w, files_find_mask, fuf_flags, parent, up);
    return;
  }
  char *const h = w->h = host_resolve2(dv, Fs->cur_dir, &ex);
  DIR *d = ex ? opendir(h) : NULL;
  own_file(dv, h, &own_dir);
  if (!d && !own_dir) return;
  /* the folder's names, "." and ".." first, as in a RedSea directory */
  enum { P_SIZE = 4096 };
  char *const p = w->p = malloc(P_SIZE);      /* not on the stack, for there can be a folder in each folder */
  Bool room = p && name_add(&w->l, ".", 1) && name_add(&w->l, "..", 2);
  struct dirent *e;
  while (d && room && (e = readdir(d))) {
    if (is_dots(e->d_name) || !host_name_ok(e->d_name)) continue;
    room = name_add(&w->l, e->d_name, strlen(e->d_name));
  }
  if (d) closedir(d);
  const char *sub = h + strlen(host_root[dv - drv_tab]);
  size_t sub_n = strlen(sub);
  for (const OwnFile *f = rt_files; room && f < rt_files_end; f++) {
    if (f->name[0] != dv->drv_let || strncasecmp(f->name + 2, sub, sub_n) || f->name[2 + sub_n] != '/') continue;
    const char *name = f->name + 3 + sub_n;
    size_t len = strcspn(name, "/");
    I64 i = 0;
    while (i < w->l.n && (strncasecmp(w->l.v[i], name, len) || w->l.v[i][len])) i++;
    if (i < w->l.n || !len) continue;
    room = name_add(&w->l, name, len);
  }
  if (!room) throw_(CH8("OutMem"));
  char **const names = w->l.v;
  const I64 n = w->l.n;
  qsort(names + 2, n - 2, sizeof(char *), de_name_cmp);
  for (I64 i = 0; i < n; i++) {
    struct stat st;
    IRQ_POLL();
    if (i == 1) {
      char *sl = strrchr(h, '/');
      snprintf(p, P_SIZE, "%s", h);
      if (StrCmp(Fs->cur_dir, (U8 *)"/") && sl && sl - h < P_SIZE) p[sl - h] = 0;
    } else if (!i)
      snprintf(p, P_SIZE, "%s", h);
    else if (snprintf(p, P_SIZE, "%s/%s", h, names[i]) >= P_SIZE)
      continue;
    Bool host = host_stat(p, &st), dir = FALSE;
    const OwnFile *own = host ? NULL : own_file(dv, p, &dir);
    if (!host && !own && !dir && i > 1) continue;
    w->de = tmpde = CAlloc(sizeof(CDirEntry), NULL);
    strcpy((char *)tmpde->name, names[i]);
    if (host) host_stat_de(tmpde, &st);
    else own_stat_de(tmpde, own);
    tmpde->parent = parent;
    files_find_add(w, files_find_mask, fuf_flags, up, host ? st.st_dev : 0, host ? st.st_ino : 0);
  }
}

static CDirEntry *files_find(const U8 *files_find_mask, I64 fuf_flags, CDirEntry *parent, const UpDir *up) {
  STK_MORE(CDirEntry *, files_find, (I64)files_find_mask, fuf_flags, (I64)parent, (I64)up);
  if (fuf_flags & ~FUG_FILES_FIND) throw_(CH8("FUF"));
  FilesFindWork w = {0};
  volatile Bool ok = FALSE;
  KTRY {
    files_find_in(&w, files_find_mask, fuf_flags, parent, up);
    ok = TRUE;
  } KCATCH {} KEND
  names_free(&w.l);
  free(w.p);
  free(w.h);
  if (!ok) {
    DirEntryDel(w.de);
    DirTreeDel(w.res);
    rethrow();
  }
  return w.res;
}

CDirEntry *host_files_find(const U8 *files_find_mask, I64 fuf_flags, CDirEntry *parent) {
  struct stat st;
  Bool ex;
  I64 blks = 0;
  UpDir here = {.blks = &blks};
  if (is_redsea(Fs->cur_dv)) {
    here.ino = rs_dir_clus(Fs->cur_dv, Fs->cur_dir, FALSE);
    return files_find(files_find_mask, fuf_flags, parent, &here);
  }
  char *h = host_resolve2(Fs->cur_dv, Fs->cur_dir, &ex);
  if (!stat(h, &st)) here.dev = st.st_dev, here.ino = st.st_ino;
  free(h);
  return files_find(files_find_mask, fuf_flags, parent, &here);
}

/* A link to a folder: DelTree() leaves alone what is in there. */
Bool HostIsLink(const U8 *name) {
  U8 *abs = FileNameAbs(name, 0);
  CDrv *dv = Let2Drv(*abs, FALSE);
  Bool res = FALSE, ex;
  struct stat st;
  if (dv && is_host(dv)) {
    char *h = host_resolve2(dv, abs + 2, &ex);
    size_t n = strlen(h);
    while (n > strlen(host_root[dv - drv_tab]) + 1 && h[n - 1] == '/') h[--n] = 0;
    res = ex && !lstat(h, &st) && S_ISLNK(st.st_mode);
    free(h);
  }
  Free(abs);
  return res;
}

static Bool host_cd(CDrv *dv, const U8 *cur_dir, const U8 *name) {
  Bool ex, res;
  char *h = host_dir_file(dv, cur_dir, name, &ex);
  struct stat st;
  res = ex && !stat(h, &st) && S_ISDIR(st.st_mode);
  if (!res) own_file(dv, h, &res);
  free(h);
  if (!res) PrintErr((U8 *)"File not found: \"%s\".\n", (I64)name);
  return res;
}

static Bool host_mkdir(CDrv *dv, const U8 *cur_dir, const U8 *name) {
  Bool ex;
  if (!new_name_ok(name)) return FALSE;
  char *h = host_dir_file(dv, cur_dir, name, &ex);
  Bool res = !mkdir(h, 0777) || (dirs_make(h) && !mkdir(h, 0777));
  free(h);
  return res;
}

/* The wall paper shows these, and Adam/AutoComplete/ACInit.HC waits for one. */
void blks_count(I64 *cnt, I64 size) { __atomic_fetch_add(cnt, (size + BLK_SIZE - 1) >> BLK_SIZE_BITS, __ATOMIC_RELAXED); }

static U8 *host_file_read(CDrv *dv, const U8 *cur_dir, const U8 *name, I64 *_size, I64 *_attr) {
  CDirEntry de;
  if (!host_file_find(dv, cur_dir, name, &de, FUF_JUST_FILES)) return NULL;
  Bool ex;
  char *h = host_dir_file(dv, cur_dir, de.name, &ex);
  int fd = fd_open(h, O_RDONLY);
  const OwnFile *own = NULL;
  if (fd < 0) own = own_file(dv, h, &ex);
  free(h);
  if (own) {
    U8 *res = MAlloc(own->size + 1, NULL);
    memcpy(res, own->data, own->size);
    res[own->size] = 0;
    *_size = own->size;
    *_attr = de.attr;
    return res;
  }
  if (fd < 0) return NULL;
  struct stat st;
  fstat(fd, &st);
  U8 *volatile mem = NULL;
  volatile I64 got = 0;
  KTRY {
    mem = MAlloc(st.st_size + 1, NULL);
    got = fd_io(FALSE, fd, mem, st.st_size, 0, TRUE);
  } KCATCH {
    close(fd);
    Free(mem);
    rethrow();
  } KEND
  close(fd);
  fd_over();
  U8 *buf = mem;
  blks_count(&blkdev.read_cnt, got);
  buf[got] = 0;
  *_size = got;
  *_attr = de.attr;
  return buf;
}

static void host_set_time(const char *h, I64 cdt) {
  struct timespec ts[2];
  ts[0].tv_sec = ts[1].tv_sec = cdate2unix(cdt);
  ts[0].tv_nsec = ts[1].tv_nsec = 0;
  utimensat(AT_FDCWD, h, ts, 0);
}

/* Get the file, which has was bytes, room for the size bytes of buf.  A file
 * system that can't give room ahead (NTFS) gets what goes behind the old end
 * now: if that doesn't fit, the old is still whole. */
static Bool fd_room(int fd, const U8 *buf, I64 was, I64 size) {
  while (fallocate(fd, 0, 0, size)) {
    if (errno == EINTR) continue;
    if (errno != ENOSPC && errno != EFBIG && errno != EDQUOT &&
        (!was || fd_io(TRUE, fd, (U8 *)buf + was, size - was, was, TRUE) == size - was))
      return TRUE;
    (void)!ftruncate(fd, was);
    return FALSE;
  }
  return TRUE;
}

/* A file that is there keeps what it has until there is room on the
 * disk for the new. */
static I64 host_file_write(CDrv *dv, const U8 *cur_dir, const U8 *name, const U8 *buf, I64 size, I64 cdt) {
  Bool ex;
  if (!new_name_ok(name)) return 0;
  char *h = host_dir_file(dv, cur_dir, name, &ex);
  int fd = fd_open(h, O_WRONLY | O_CREAT);
  if (fd < 0 && dirs_make(h)) fd = fd_open(h, O_WRONLY | O_CREAT);
  volatile I64 done = -1;
  struct stat st;
  if (fd >= 0) {
    if (!fstat(fd, &st) && S_ISREG(st.st_mode)) {
      KTRY {
        if (size <= st.st_size || fd_room(fd, buf, st.st_size, size)) {
          done = fd_io(TRUE, fd, (U8 *)buf, size, 0, TRUE);
          if (ftruncate(fd, done)) done = -1;
        }
      } KCATCH {
        close(fd);
        if (!ex) unlink(h);
        free(h);
        rethrow();
      } KEND
      if (done != size && !ex) unlink(h);
    }
    close(fd);
    if (done == size) host_set_time(h, cdt);
  }
  free(h);
  fd_over();
  if (done != size) {
    PrintErr((U8 *)"Write failed: \"%s\".\n", (I64)name);
    return 0;
  }
  blks_count(&blkdev.write_cnt, size);
  return 1;
}

static I64 host_files_del(CDrv *dv, const U8 *cur_dir, const U8 *files_find_mask, I64 fuf_flags, Bool del_dir,
                          Bool print_msg) {
  I64 res = 0;
  Bool ex;
  char *h = host_resolve2(dv, cur_dir, &ex);
  DIR *d = ex ? opendir(h) : NULL;
  if (!d) {
    free(h);
    return 0;
  }
  struct dirent *e;
  Bool unlock_break = BreakLock(NULL);
  while ((e = readdir(d))) {
    char p[4096];
    struct stat st;
    if (*e->d_name == '.' || !host_name_ok(e->d_name)) continue;
    if (snprintf(p, sizeof p, "%s/%s", h, e->d_name) >= (int)sizeof p || !host_stat(p, &st)) continue;
    Bool dir = S_ISDIR(st.st_mode);
    if ((del_dir || !dir) && FilesFindMatch((U8 *)e->d_name, files_find_mask, fuf_flags)) {
      if (print_msg) Print((U8 *)"Del %s\n", (I64)e->d_name);
      if (!unlink(p))                 /* a file, or a link to anything */
        res += !dir;
      else if (!dir || rmdir(p))
        PrintErr((U8 *)"Can't delete: \"%s\".\n", (I64)e->d_name);
    }
  }
  if (unlock_break) BreakUnlock(NULL);
  closedir(d);
  free(h);
  return res;
}

/* Update a file's directory entry (size and date) after FClose. */
static Bool host_dir_new(CDrv *dv, const U8 *cur_dir, CDirEntry *tmpde) {
  Bool ex;
  if (!new_name_ok(tmpde->name)) return FALSE;
  char *h = host_dir_file(dv, cur_dir, tmpde->name, &ex);
  struct stat st;
  Bool res = FALSE;
  if (!stat(h, &st)) {
    if (!(tmpde->attr & RS_ATTR_DIR) && st.st_size != tmpde->size) res = !truncate(h, tmpde->size);
    host_set_time(h, tmpde->datetime);
    res = TRUE;
  } else if (tmpde->attr & RS_ATTR_DIR)
    res = !mkdir(h, 0777) || (dirs_make(h) && !mkdir(h, 0777));
  else {
    int fd = fd_open(h, O_WRONLY | O_CREAT);
    if (fd < 0 && dirs_make(h)) fd = fd_open(h, O_WRONLY | O_CREAT);
    if (fd >= 0) {
      res = !ftruncate(fd, tmpde->size);
      close(fd);
      host_set_time(h, tmpde->datetime);
    }
  }
  free(h);
  return res;
}

/* ------------------------------------------------------------ drives (DskDrv, DskBlkDev) */

/* The task's folder, or if there is no memory for its name, still the old one. */
static void cur_dir_set(const U8 *dir) {
  U8 *was = Fs->cur_dir;
  Fs->cur_dir = StrNew(dir, NULL);
  Free(was);
}

/* After an exception, which <CTRL-ALT-c> is too, the task goes back to where
 * it was; without allocating anything, for there may be no memory.  (In
 * TempleOS it stays in the folder of the file that it was at.)  dir is a
 * string of its own. */
static void dir_back(CDrv *dv, U8 *dir) {
  if (!dir) return;
  U8 *was = Fs->cur_dir;
  Fs->cur_dv = dv;
  Fs->cur_dir = dir;
  Free(was);
}

CBlkDev *BlkDevChk(CBlkDev *bd, Bool except) {
  if (!bd || bd->bd_signature != BD_SIGNATURE_VAL || !(BDT_NULL < bd->type && bd->type < BDT_TYPES_NUM)) {
    if (except) throw_(CH8("BlkDev"));
    return NULL;
  }
  return bd;
}

CDrv *DrvChk(CDrv *dv, Bool except) {
  if (!dv || dv->dv_signature != DRV_SIGNATURE_VAL) {
    if (except) throw_(CH8("Drv"));
    return NULL;
  }
  return dv;
}

/* While a task waits for a lock the drive can go: Unmount(). */
Bool BlkDevLock(CBlkDev *bd) {
  BlkDevChk(bd, TRUE);
  while (bd->lock_fwding) bd = bd->lock_fwding;
  if (!Bt(&bd->locked_flags, BDlf_LOCKED) || bd->owning_task != Fs) {
    while (LBts(&bd->locked_flags, BDlf_LOCKED)) Yield();
    if (!BlkDevChk(bd, FALSE)) {
      LBtr(&bd->locked_flags, BDlf_LOCKED);
      throw_(CH8("BlkDev"));
    }
    bd->owning_task = Fs;
    return TRUE;
  }
  return FALSE;
}

Bool BlkDevUnlock(CBlkDev *bd, Bool rst) {
  BlkDevChk(bd, TRUE);
  while (bd->lock_fwding) bd = bd->lock_fwding;
  if (Bt(&bd->locked_flags, BDlf_LOCKED) && bd->owning_task == Fs) {
    if (rst) bd->flags &= ~(BDF_INITIALIZED | BDF_INIT_IN_PROGRESS);
    bd->owning_task = NULL;
    LBtr(&bd->locked_flags, BDlf_LOCKED);
    Yield();
    return TRUE;
  }
  return FALSE;
}

Bool DrvLock(CDrv *dv) {
  DrvChk(dv, TRUE);
  CBlkDev *const bd = dv->bd;
  BlkDevLock(bd);
  if (!Bt(&dv->locked_flags, DVlf_LOCKED) || dv->owning_task != Fs) {
    while (LBts(&dv->locked_flags, DVlf_LOCKED)) Yield();
    if (!DrvChk(dv, FALSE) || dv->bd != bd) {
      LBtr(&dv->locked_flags, DVlf_LOCKED);
      if (BlkDevChk(bd, FALSE)) BlkDevUnlock(bd, FALSE);
      throw_(CH8("Drv"));
    }
    dv->owning_task = Fs;
    return TRUE;
  }
  return FALSE;
}

Bool DrvUnlock(CDrv *dv, Bool rst) {
  DrvChk(dv, TRUE);
  if (Bt(&dv->locked_flags, DVlf_LOCKED) && dv->owning_task == Fs) {
    BlkDevUnlock(dv->bd, rst);
    dv->owning_task = NULL;
    LBtr(&dv->locked_flags, DVlf_LOCKED);
    Yield();
    return TRUE;
  }
  return FALSE;
}

/* When a task dies, it lets go of its drives and block devices.  The
 * locks are dropped directly: Yield() is no use to a dying task.  Whoever next
 * uses a RAM disk that it had looks at the boot block again (redsea.c). */
void DrvsRelease(void) {
  for (I64 i = 0; i < DRVS_NUM; i++) {
    CDrv *dv = &drv_tab[i];
    if (dv->owning_task == Fs && dv->dv_signature == DRV_SIGNATURE_VAL) {
      dv->owning_task = NULL;
      LBtr(&dv->locked_flags, DVlf_LOCKED);
    }
  }
}

void BlkDevsRelease(void) {
  for (I64 i = 0; i < BLKDEVS_NUM; i++) {
    CBlkDev *bd = &blkdev_tab[i];
    if (bd->owning_task == Fs && bd->bd_signature == BD_SIGNATURE_VAL) {
      if (bd->type == BDT_RAM) bd->flags &= ~(BDF_INITIALIZED | BDF_INIT_IN_PROGRESS);
      bd->owning_task = NULL;
      LBtr(&bd->locked_flags, BDlf_LOCKED);
    }
  }
}

U8 Drv2Let(CDrv *dv) {
  RT_NEED(rt_drives);
  if (!dv) dv = Fs->cur_dv;
  DrvChk(dv, TRUE);
  return dv->drv_let;
}

U8 Let2Let(U8 drv_let) {
  if (!drv_let)
    drv_let = Drv2Let(Fs->cur_dv);
  else if (drv_let == ':')
    drv_let = blkdev.boot_drv_let;
  else if (drv_let == '~')
    drv_let = *blkdev.home_dir;
  return ToUpper(drv_let);
}

I64 Let2BlkDevType(U8 drv_let) {
  drv_let = Let2Let(drv_let);
  if ('A' <= drv_let && drv_let <= 'B') return BDT_RAM;
  if ('C' <= drv_let && drv_let <= 'L') return BDT_ATA;
  if ('M' <= drv_let && drv_let <= 'P') return BDT_ISO_FILE_READ;
  if ('Q' <= drv_let && drv_let <= 'S') return BDT_ISO_FILE_WRITE;
  if ('T' <= drv_let && drv_let <= 'Z') return BDT_ATAPI;
  return BDT_NULL;
}

CDrv *Let2Drv(I64 drv_let, Bool except) {
  RT_NEED(rt_drives);
  CDrv *dv;
  if (!drv_let)
    dv = Fs->cur_dv;
  else {
    drv_let = Let2Let(drv_let);
    if (!('A' <= drv_let && drv_let <= 'Z')) {
      if (except) throw_(CH8("Drv"));
      return NULL;
    }
    dv = blkdev.let_to_drv[drv_let - 'A'];
  }
  return DrvChk(dv, except);
}

CBlkDev *Let2BlkDev(U8 drv_let, Bool except) {
  CDrv *dv;
  if (!(dv = Let2Drv(drv_let, except))) return NULL;
  return BlkDevChk(dv->bd, except);
}

CBlkDev *DrvIsWritable(U8 drv_let, Bool except) {
  CBlkDev *bd;
  if (!(bd = Let2BlkDev(drv_let, except)) || bd->flags & BDF_READ_ONLY) {
    if (except) throw_(CH8("Drv"));
    return NULL;
  }
  return bd;
}

U8 DrvTextAttrGet(U8 drv_let) {
  static const U8 drv_text_attr[3] = {BLACK, BLUE, RED};
  static const U8 blkdev_text_attr[BDT_TYPES_NUM] = {BLACK, LTCYAN, WHITE, LTGREEN, LTRED, LTBLUE};
  drv_let = Let2Let(drv_let);
  if ('A' <= drv_let && drv_let <= 'Z')
    return blkdev_text_attr[Let2BlkDevType(drv_let)] << 4 | drv_text_attr[drv_let % 3];
  return BLACK << 4 | WHITE;
}

CDrv *DrvMakeFreeSlot(U8 drv_let) {
  I64 i = Let2Let(drv_let) - 'A';
  if (!(0 <= i && i < DRVS_NUM)) throw_(CH8("Drv"));
  CDrv *res = &drv_tab[i];
  redsea_places_drop(res);
  memset(res, 0, sizeof(CDrv));
  res->bd = &no_bd;
  free(host_root[i]);
  host_root[i] = NULL;
  res->drv_let = 'A' + i;
  return res;
}

U8 DrvNextFreeLet(U8 first_drv_let) {
  if (!first_drv_let) first_drv_let = 'C';
  I64 i = Let2Let(first_drv_let) - 'A', type = Let2BlkDevType(first_drv_let);
  if (!(0 <= i && i < DRVS_NUM)) throw_(CH8("Drv"));
  do
    if (drv_tab[i].dv_signature != DRV_SIGNATURE_VAL) {
      if (Let2BlkDevType(i + 'A') != type) throw_(CH8("Drv"));
      return i + 'A';
    }
  while (++i < DRVS_NUM);
  throw_(CH8("Drv"));
}

void DrvDel(CDrv *dv) {
  const I64 i = drv_slot(dv);
  if (i >= 0) {
    free(host_root[i]);
    host_root[i] = NULL;
    redsea_places_drop(dv);
  }
  Free(dv->cur_fat_blk);
  Free(dv->fis);
  memset(dv, 0, sizeof(CDrv));
  dv->bd = &no_bd;
}

void DrvBlkDevDel(CBlkDev *bd) {
  for (I64 i = 0; i < DRVS_NUM; i++)
    if (drv_tab[i].bd == bd) DrvDel(&drv_tab[i]);
}

Bool DrvMap(U8 drv_let, CDrv *dv) {
  drv_let = Let2Let(drv_let);
  if ('A' <= drv_let && drv_let <= 'Z') {
    blkdev.let_to_drv[drv_let - 'A'] = dv;
    dv->drv_let = drv_let;
    return TRUE;
  }
  return FALSE;
}

/* Neither memory nor the host's files need a cache. */
void DskCacheInit(I64 size_in_U8s) { (void)size_in_U8s; }
void DskCacheInvalidate(CDrv *dv) { DrvChk(dv, TRUE); }

void DskChg(U8 drv_let) {
  CDrv *dv = Let2Drv(drv_let, TRUE);
  Drv(drv_let);
  redsea_changed(dv);
}

Bool Drv(I64 drv_let) {
  CDrv *dv = Let2Drv(drv_let, TRUE);
  BlkDevChk(dv->bd, TRUE);
  redsea_ready(dv);
  cur_dir_set((U8 *)"/");
  Fs->cur_dv = dv;
  if (is_host(dv)) return TRUE;
  switch (dv->fs_type) {
    case FSt_REDSEA:
    case FSt_FAT32:
      return TRUE;
    default:
      fs_not_supported();
      return FALSE;
  }
}

U8 *DrvSerialNum(U8 drv_let) {
  CBlkDev *bd = Let2BlkDev(drv_let, TRUE);
  (void)bd;
  return NULL;     /* no ATA identify record */
}

U8 *DrvModelNum(U8 drv_let) {
  Let2BlkDev(drv_let, TRUE);
  return NULL;
}

Bool DrvEnable(U8 drv_let, Bool val) {
  CDrv *dv = Let2Drv(drv_let, FALSE);
  if (!dv) return FALSE;
  return !LBEqu(&dv->fs_type, FStf_DISABLE, !val);
}

CBlkDev *BlkDevNextFreeSlot(U8 first_drv_let, I64 type) {
  I64 i = 0;
  CBlkDev *res;
  if (Let2BlkDevType(first_drv_let) != type) throw_(CH8("BlkDev"));
  do {
    res = &blkdev_tab[i];
    if (res->bd_signature != BD_SIGNATURE_VAL) {
      memset(res, 0, sizeof(CBlkDev));
      res->first_drv_let = first_drv_let;
      res->type = type;
      res->flags = type == BDT_RAM ? 0 : type == BDT_ISO_FILE_READ ? BDF_READ_CACHE | BDF_READ_ONLY : BDF_READ_CACHE;
      res->blk_size = BLK_SIZE;
      res->max_blk = 0xEFFFFFFF;
      return res;
    }
  } while (++i < BLKDEVS_NUM);
  throw_(CH8("BlkDev"));
}

void BlkDevDel(CBlkDev *bd) {
  if (BlkDevChk(bd, FALSE) && bd->type == BDT_RAM) BlkDevLock(bd);       /* nobody is at work on it */
  DrvBlkDevDel(bd);
  redsea_dev_del(bd);
  Free(bd->file_dsk_name);
  Free(bd->dev_id_record);
  memset(bd, 0, sizeof(CBlkDev));
}

/* The host folder dir is drive drv_let, or will be when it exists. */
static void drv_set(U8 drv_let, const char *dir) {
  struct stat st = {0};
  struct statvfs sv;
  Bool there = !stat(dir, &st);
  char *const root = there ? realpath(dir, NULL) : NULL, *const name = root ? root : need_mem(strdup(dir));
  const I64 i = drv_let - 'A';
  if (drv_tab[i].bd != &no_bd) BlkDevDel(drv_tab[i].bd);
  CBlkDev *bd = BlkDevNextFreeSlot(drv_let, BDT_ATA);
  bd->bd_signature = BD_SIGNATURE_VAL;
  bd->flags = BDF_INITIALIZED;
  if (there && access(dir, W_OK)) bd->flags |= BDF_READ_ONLY;
  bd->max_blk = !statvfs(dir, &sv) ? (I64)sv.f_blocks * sv.f_frsize / BLK_SIZE - 1 : 0xEFFFFFFF;
  CDrv *dv = DrvMakeFreeSlot(drv_let);
  dv->dv_signature = DRV_SIGNATURE_VAL;
  dv->fs_type = FSt_REDSEA;
  dv->bd = bd;
  dv->size = bd->max_blk + 1;
  dv->spc = 1;
  dv->root_clus = st.st_ino;
  host_root[i] = name;
  blkdev.let_to_drv[i] = dv;
}

/* Mount a host folder as drive drv_let: the letters that TempleOS has for hard disks. */
Bool HostDrvMount(U8 drv_let, U8 *host_dir) {
  struct stat st;
  drv_let = ToUpper(drv_let);
  if (!('C' <= drv_let && drv_let <= 'L') || stat((char *)host_dir, &st) || !S_ISDIR(st.st_mode)) return FALSE;
  drv_set(drv_let, (char *)host_dir);
  return TRUE;
}

/* Adam's DrvUnused() (patched: adam_patch.c): what is free on the
 * host file system the drive's folder is on, in bytes. */
I64 HostDrvUnused(U8 drv_let) {
  CDrv *dv = Let2Drv(drv_let, TRUE);
  struct statvfs sv;
  if (!is_host(dv) || statvfs(host_root[dv - drv_tab], &sv)) return 0;
  return (I64)sv.f_bavail * (I64)sv.f_frsize;
}

/* Call fn for all that is in the host folder path, and then for the
 * folder; st: NULL if it can't be read. */
static void tree_walk(const char *path, void (*fn)(const char *path, const struct stat *st)) {
  STK_MORE(void, tree_walk, (I64)path, (I64)fn);
  struct stat st;
  Bool ok = !lstat(path, &st);
  if (ok && S_ISDIR(st.st_mode)) {
    DIR *d = opendir(path);
    Names l = {0};
    ok = d != NULL;
    for (struct dirent *e; d && (e = readdir(d));)
      if (!is_dots(e->d_name)) ok = name_add(&l, e->d_name, strlen(e->d_name)) && ok;
    if (d) closedir(d);                /* there can't be many open */
    char *volatile p = NULL;
    KTRY {
      for (I64 i = 0; i < l.n; i++) {
        char *in;
        if (asprintf(&in, "%s/%s", path, l.v[i]) < 0) continue;
        p = in;
        tree_walk(p, fn);
        free(p);
        p = NULL;
      }
    } KCATCH {
      free(p);
      names_free(&l);
      rethrow();
    } KEND
    names_free(&l);
  }
  IRQ_POLL();
  fn(path, ok ? &st : NULL);
}

/* Adam's DskChk() (patched: adam_patch.c): a host folder has no
 * allocation map to check.  Every file is read, and each compressed
 * one expanded; the result is the count of files with errors.  A .Z
 * file that is plain text is fine: TOS reads it as text. */
static __thread struct {
  const char *root;
  U8 let;
  I64 errs;
} chk;

static Bool chk_expands(U8 *buf, I64 size) {
  U8 *text = host_expand(buf, size, &size);
  const Bool res = text != NULL;
  if (!res && errno == ENOMEM) {
    free(buf);
    throw_(CH8("OutMem"));
  }
  free(text);
  return res;
}

static void chk_one(const char *path, const struct stat *st) {
  const char *name = path + strlen(chk.root);
  if (st && !S_ISREG(st->st_mode)) return;
  I64 size = 0;
  U8 *buf = st ? host_file_get(path, &size) : NULL;
  if (!buf || size != st->st_size) {
    PrintErr((U8 *)"Unreadable:%c:%s\n", (I64)chk.let, (I64)name);
    chk.errs++;
  } else {
    size_t n = strlen(path);
    if (n > 2 && !strcasecmp(path + n - 2, ".Z") && arc_looks_valid(buf, size) && !chk_expands(buf, size)) {
      PrintErr((U8 *)"Bad compression:%c:%s\n", (I64)chk.let, (I64)name);
      chk.errs++;
    }
  }
  free(buf);
}

I64 HostDrvChk(U8 drv_let) {
  CDrv *dv = Let2Drv(drv_let, TRUE);
  if (!is_host(dv)) {
    fs_not_supported();
    return 0;
  }
  chk.root = host_root[dv - drv_tab];
  chk.let = Drv2Let(dv);
  chk.errs = 0;
  tree_walk(chk.root, chk_one);
  return chk.errs;
}

static void blkdev_init(U8 boot, const char *home) {
  blkdev.boot_drv_let = boot;
  blkdev.first_hd_drv_let = 'C';
  blkdev.first_dvd_drv_let = 'T';
  blkdev.home_dir = StrNew((U8 *)home, adam_task);
  *blkdev.home_dir = boot;
  blkdev.tmp_filename = StrNew((U8 *)"~/Tmp.DD.Z", adam_task);
  blkdev.dft_iso_filename = StrNew((U8 *)"::/Tmp/CDDVD.ISO", adam_task);
  blkdev.dft_iso_c_filename = StrNew((U8 *)"::/Tmp/CDDVD.ISO.C", adam_task);
  blkdev.blkdevs = blkdev_tab;
  blkdev.drvs = drv_tab;
  for (I64 i = 0; i < DRVS_NUM; i++) drv_tab[i].bd = &no_bd;
}

/* B: is there from the start, and always empty then.  A: comes with Mount(). */
static void b_init(I64 blks) {
  KTRY {
    ram_drv_mount('B', blks);
  } KCATCH {
    host_log("tos: there is no memory for B: (%lld MB), so there is no B:", (long long)(blks >> (20 - BLK_SIZE_BITS)));
  } KEND
}

#ifdef TOS_RT
/* A program that has this has drives. */
__attribute__((used)) void rt_drives(void) {}

I64 rt_b_blks;                     /* tos build --b-size SIZE */
RT_INIT(30, rt_drives) {
  extern const char rt_name[];
  const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
  if (data && *data == '/') snprintf(data_dir, sizeof data_dir, "%s/%s", data, rt_name);
  else snprintf(data_dir, sizeof data_dir, "%s/.local/share/%s", home ? home : "", rt_name);
  blkdev_init('C', "C:/");
  drv_set('C', data_dir);
  drv_set('D', ".");
  for (const OwnFile *f = rt_files; f < rt_files_end; f++)       /* from another folder that TOS had mounted */
    if (!blkdev.let_to_drv[f->name[0] - 'A']) drv_set(f->name[0], data_dir);
  adam_task->cur_dv = blkdev.let_to_drv['C' - 'A'];
  adam_task->cur_dir = StrNew((U8 *)"/", adam_task);
}
/* B: is for those that can get to it: with a letter, or by themselves. */
RT_INIT(31, Let2Drv) { b_init(rt_b_blks ? rt_b_blks : B_BLKS); }
RT_INIT_HC(29, blkdev) { RT_NEED(Let2Drv); }         /* some use the names in it */
#else
void file_init(void) {
  blkdev_init(opts.boot, "C:/Home");
  b_init(opts.b_blks);
  for (I64 i = 0; i < 26; i++)
    if (opts.drives[i] && !HostDrvMount('A' + i, (U8 *)opts.drives[i]))
      host_log("tos: can't mount %s as %c:", opts.drives[i], (int)('A' + i));
}
#endif

/* ------------------------------------------------------------ names (DskStrA, DskStrB) */

U8 *FileExtDot(const U8 *src) {
  I64 ch;
  while ((ch = *src++))
    if (ch == '.' && *src != '/' && *src != '.') return (U8 *)src - 1;
  return NULL;
}

U8 *FileExtRem(U8 *src, U8 *dst) {
  U8 *ptr;
  if ((ptr = FileExtDot(src))) {
    if (dst) StrCpy(dst, ptr + 1);
    *ptr = 0;
  } else if (dst)
    *dst = 0;
  return dst;
}

Bool IsDotZ(const U8 *filename) {
  I64 i = StrLen(filename);
  return StrOcc(filename, '.') > 1 && filename[i - 1] == 'Z' && filename[i - 2] == '.';
}

Bool IsDotC(const U8 *filename) {
  I64 i = StrLen(filename);
  return StrOcc(filename, '.') > 1 && filename[i - 1] == 'C' && filename[i - 2] == '.';
}

Bool FilesFindMatch(const U8 *_test_name, const U8 *files_find_mask, I64 fuf_flags) {
  I64 tn_len = StrLen(_test_name), mask_len = StrLen(files_find_mask);
  U8 *mask1 = MAlloc(mask_len + 1, NULL), *mask2 = MAlloc(mask_len + 1, NULL), *test_name1, *test_name2;
  const U8 *ptr;
  Bool res = FALSE;
  StrCpy(mask1, files_find_mask);
  if (StrOcc(_test_name, '/')) {
    test_name1 = MAlloc(tn_len + 1, NULL);
    test_name2 = MAlloc(tn_len + 1, NULL);
    StrCpy(test_name1, _test_name);
    StrLastRem(test_name1, (U8 *)"/", test_name2);
  } else {
    test_name1 = NULL;
    test_name2 = NULL;
  }
  while (TRUE) {
    StrFirstRem(mask1, (U8 *)";", mask2);
    if (!test_name2 || StrOcc(mask2, '/'))
      ptr = _test_name;
    else
      ptr = test_name2;
    if (*mask2) {
      if (*mask2 == '!') {
        if (WildMatch(ptr, mask2 + 1)) {
          res = FALSE;
          break;
        }
      } else if (WildMatch(ptr, mask2)) {
        if ((Bt(&fuf_flags, FUf_JUST_TXT) && !FilesFindMatch(_test_name, (U8 *)FILEMASK_TXT, 0)) ||
            (Bt(&fuf_flags, FUf_JUST_DD) && !FilesFindMatch(_test_name, (U8 *)FILEMASK_DD, 0)) ||
            (Bt(&fuf_flags, FUf_JUST_SRC) && !FilesFindMatch(_test_name, (U8 *)FILEMASK_SRC, 0)) ||
            (Bt(&fuf_flags, FUf_JUST_AOT) && !FilesFindMatch(_test_name, (U8 *)FILEMASK_AOT, 0)) ||
            (Bt(&fuf_flags, FUf_JUST_JIT) && !FilesFindMatch(_test_name, (U8 *)FILEMASK_JIT, 0)) ||
            (Bt(&fuf_flags, FUf_JUST_GR) && !FilesFindMatch(_test_name, (U8 *)FILEMASK_GR, 0))) {
          res = FALSE;
          break;
        }
        res = TRUE;
      }
    } else
      break;
  }
  Free(test_name1);
  Free(test_name2);
  Free(mask1);
  Free(mask2);
  return res;
}

U8 *DirNameAbs(const U8 *_dirname) {
  I64 n;
  U8 drv[3], *res, *buf, *abs, *end, *next, *dirname, *free_dirname;
  if (!Fs->cur_dir || !*Fs->cur_dir) return StrNew(_dirname, NULL);
  free_dirname = dirname = MStrUtil(_dirname, SUF_REM_LEADING | SUF_REM_TRAILING | SUF_REM_CTRL_CHARS, 0);
  *drv = Drv2Let(NULL);
  drv[1] = ':';
  drv[2] = 0;
  if (*dirname && dirname[1] == ':') {
    if (*dirname == ':')
      *drv = blkdev.boot_drv_let;
    else if (*dirname == '~')
      *drv = *blkdev.home_dir;
    else
      *drv = *dirname;
    dirname = dirname + 2;
    buf = StrNew((U8 *)"/", NULL);
  } else
    buf = StrNew(Fs->cur_dir, NULL);
  if (*dirname == '/') {
    Free(buf);
    buf = StrNew((U8 *)"/", NULL);
    dirname++;
  }
  abs = MAlloc(StrLen(buf) + 1 + StrLen(dirname) + 1, NULL);
  StrCpy(abs, buf);
  end = abs + StrLen(abs);
  for (; *dirname; dirname = next) {          /* one folder of the path */
    n = strcspn((char *)dirname, "/");
    next = dirname + n;
    if (*next) next++;
    if (!n)
      end = abs;
    else if (n == 2 && !memcmp(dirname, "..", 2)) {
      while (end > abs && *--end != '/')
        ;
    } else if (n == 1 && *dirname == '~') {
      U8 *home = MAlloc(StrLen(blkdev.home_dir + 2) + 1 + StrLen(next) + 1, NULL);
      Free(abs);
      abs = home;
      StrCpy(abs, blkdev.home_dir + 2);
      end = abs + StrLen(abs);
      *drv = *blkdev.home_dir;
      continue;
    } else if (n != 1 || *dirname != '.') {
      if (end != abs + 1 || *abs != '/') *end++ = '/';
      memcpy(end, dirname, n);
      end += n;
    }
    if (end == abs) *end++ = '/';
    *end = 0;
  }
  Free(buf);
  res = MAlloc(StrLen(abs) + 3, NULL);
  StrCpy(res, drv);
  StrCpy(res + 2, abs);
  Free(abs);
  Free(free_dirname);
  return res;
}

U8 *FileNameAbs(const U8 *_filename, I64 fuf_flags) {
  U8 *res, *filename, *buf, *buf_file, *buf_dir, *free_filename, *free_buf;
  CDirEntry de;
  free_filename = filename = MStrUtil(_filename, SUF_REM_LEADING | SUF_REM_TRAILING | SUF_REM_CTRL_CHARS, 0);
  free_buf = buf = StrNew(filename, NULL);
  if (*buf && buf[1] == ':') {
    buf += 2;
    filename += 2;
  }
  buf_file = MAlloc(StrLen(free_filename) + 1, NULL);
  StrLastRem(buf, (U8 *)"/", buf_file);
  if (*filename == '/' && !*buf) StrCpy(buf, (U8 *)"/");
  buf_dir = DirNameAbs(free_buf);
  Free(free_buf);
  res = MAlloc(StrLen(buf_dir) + 1 + StrLen(buf_file) + 1, NULL);
  StrCpy(res, buf_dir);
  if (res[StrLen(res) - 1] != '/') CatPrint(res, (U8 *)"/");
  CatPrint(res, (U8 *)"%s", (I64)buf_file);
  Free(buf_file);
  Free(buf_dir);
  Free(free_filename);
  if (fuf_flags && FileFind(res, &de, fuf_flags | FUF_JUST_FILES)) {
    Free(res);
    res = de.full_name;
  }
  return res;
}

U8 *ExtChg(const U8 *filename, const U8 *extension) {
  U8 *res = MAlloc(StrLen(filename) + 1 + StrLen(extension) + 1, NULL);
  StrCpy(res, filename);
  if (FileExtDot(filename)) FileExtRem(res, NULL);
  return CatPrint(res, (U8 *)".%s", (I64)extension);
}

U8 *ExtDft(const U8 *filename, const U8 *extension) {
  U8 *res = MAlloc(StrLen(filename) + 1 + StrLen(extension) + 1, NULL);
  StrCpy(res, filename);
  if (!FileExtDot(filename)) CatPrint(res, (U8 *)".%s", (I64)extension);
  return res;
}

CDirEntry *Cd2DirEntry(CDirEntry *tmpde, U8 *abs_name) {
  I64 i;
  while (tmpde) {
    i = StrLen(tmpde->full_name);
    if (StrNCmp(tmpde->full_name, abs_name, i) ||
        (i && tmpde->full_name[i - 1] != '/' && abs_name[i] && abs_name[i] != '/'))
      tmpde = tmpde->next;
    else if (StrLen(abs_name) == i)
      return tmpde;
    else
      return Cd2DirEntry(tmpde->sub, abs_name);
  }
  return NULL;
}

I64 FileAttr(const U8 *name, I64 attr) {
  if (IsDotZ(name))
    attr |= RS_ATTR_COMPRESSED;
  else
    attr &= ~RS_ATTR_COMPRESSED;
  if (IsDotC(name)) attr |= RS_ATTR_CONTIGUOUS;
  return attr;
}

Bool FileNameChk(const U8 *filename) {
  const U8 *ptr = filename;
  if (!filename || !*ptr) return FALSE;
  if (*ptr == '.') {
    if (!ptr[1]) return TRUE;
    if (ptr[1] == '.' && !ptr[2]) return TRUE;
  }
  if (StrLen(filename) >= CDIR_FILENAME_LEN) return FALSE;
  while (*ptr)
    if (!Bt(char_bmp_filename, *ptr++)) return FALSE;
  return TRUE;
}

U8 *ToggleZorNotZ(const U8 *name) {
  U8 *res;
  if (IsDotZ(name)) {
    res = StrNew(name, NULL);
    res[StrLen(name) - 2] = 0;
  } else
    res = MStrPrint((U8 *)"%s.Z", (I64)name);
  return res;
}

U8 *FileNameTmpTxt(void) { return MStrPrint((U8 *)"~/SysTmp%X.DD.Z", GetTSC() >> 8 & 0xFFFFFFFF); }

U8 *DirCur(CTask *task, CTask *mem_task) {
  if (!task) task = Fs;
  if (!task->cur_dir) return NULL;
  U8 *st = MAlloc(StrLen(task->cur_dir) + 3, mem_task);
  *st = Drv2Let(task->cur_dv);
  st[1] = ':';
  StrCpy(st + 2, task->cur_dir);
  return st;
}

U8 *DirFile(U8 *dirname, U8 *name, U8 *_extension) {
  U8 *st = DirNameAbs(dirname), *st2, *st3, *res, *dft = NULL, *ext;
  if (_extension && *_extension) {
    if (*_extension == '.')
      ext = StrNew(_extension, NULL);
    else
      ext = MStrPrint((U8 *)".%s", (I64)_extension);
  } else
    ext = StrNew((U8 *)"", NULL);
  while (StrOcc(st, '/') && !IsDir(st)) StrLastRem(st, (U8 *)"/", NULL);
  while (StrOcc(st, '/')) {
    st2 = StrNew(st, NULL);
    st3 = StrNew(st, NULL);
    StrLastRem(st2, (U8 *)"/", st3);
    if (name)
      res = MStrPrint((U8 *)"%s/%s%s", (I64)st, (I64)name, (I64)ext);
    else if (*ext)
      res = MStrPrint((U8 *)"%s/%s%s", (I64)st, (I64)st3, (I64)ext);
    else
      res = StrNew(st, NULL);
    if (!dft) dft = StrNew(res, NULL);
    if ((!*ext && (!name || !*name)) || FileFind(res, NULL, 0)) {
      Free(st3);
      Free(st2);
      Free(st);
      Free(dft);
      Free(ext);
      return res;
    }
    Free(res);
    Free(st);
    st = st2;
    Free(st3);
  }
  Free(st);
  Free(ext);
  return dft;
}

Bool CFileNameTo(U8 *dst, const U8 *src) {
  memset(dst, 0, CDIR_FILENAME_LEN);
  if (!FileNameChk(src)) return FALSE;
  StrCpy(dst, src);
  return TRUE;
}

/* A directory's "cluster": its inode on a host drive. */
I64 Name2DirClus(CDrv *dv, U8 *dirname) {
  DrvChk(dv, TRUE);
  if (is_redsea(dv)) return rs_dir_clus(dv, dirname, FALSE);
  if (!is_host(dv)) throw_(CH8("Drv"));
  Bool ex;
  char *h = host_resolve2(dv, dirname, &ex);
  struct stat st;
  I64 res = 0;
  if (ex && !stat(h, &st) && S_ISDIR(st.st_mode))
    res = st.st_ino;
  else
    PrintErr((U8 *)"File not found: \"%s\".\n", (I64)dirname);
  free(h);
  return res;
}

I64 Name2ParentDirClus(CDrv *dv, U8 *dirname) {
  if (is_redsea(dv)) return rs_dir_clus(dv, dirname, TRUE);
  U8 *p = MStrPrint((U8 *)"%s/..", (I64)dirname);
  I64 res = Name2DirClus(dv, p);
  Free(p);
  return res;
}

/* ------------------------------------------------------------ DskDirContext */

/* A task's directory contexts are noted, the newest last, with the frame of
 * the function that has each and what that returns to (Find() and CopyTree()
 * are HolyC, and have some too). */
static void dir_note(CDirContext *dirc, U8 **frame) {
  HeldDir *held = heap_dirs(Fs->code_heap);
  for (int i = 0; dirc && held && i < HEAP_DIRS; i++)
    if (!held[i].dirc) {
      held[i] = (HeldDir){dirc, frame, frame[1]};
      break;
    }
}

static void dir_note_del(HeldDir *held, int i) {
  memmove(&held[i], &held[i + 1], (HEAP_DIRS - 1 - i) * sizeof *held);
  held[HEAP_DIRS - 1].dirc = NULL;
}

/* except.c: a throw is about to land in the frame at rbp, or in one outside
 * of that.  The functions on the way there won't come to DirContextDel().
 * (One that has returned without it has left its context to somebody else,
 * as the editor does.) */
void dirs_unwound(void *rbp) {
  HeldDir *held = heap_dirs(Fs->code_heap);
  if (!held || !held->dirc) return;
  for (U8 **f = __builtin_frame_address(0); f && frame_later(Fs, (U64)f, (U64)rbp); f = frame_up(f, Fs))
    for (int i = HEAP_DIRS - 1; i >= 0; i--) {
      CDirContext *d = held[i].dirc;
      if (!d || held[i].frame != f || held[i].ret != f[1]) continue;
      dir_note_del(held, i);
      if (is_block(d) && is_block(d->old_dir) && drv_slot(d->old_dv) >= 0) {
        dir_back(d->old_dv, d->old_dir);
        d->old_dir = NULL;
      }
    }
  for (int i = HEAP_DIRS - 1; i >= 0; i--)
    if (held[i].dirc && frame_later(Fs, (U64)held[i].frame, (U64)rbp)) dir_note_del(held, i);
}

static void dir_context_drop(CDirContext *dirc) {
  dir_back(dirc->old_dv, dirc->old_dir);
  Free(dirc->mask);
  Free(dirc);
}

void DirContextDel(CDirContext *dirc, Bool restore) {
  if (!dirc) return;
  HeldDir *held = heap_dirs(Fs->code_heap);
  for (int i = HEAP_DIRS - 1; held && i >= 0; i--)
    if (held[i].dirc == dirc) dir_note_del(held, i);
  if (restore) {
    CBlkDev *bd = dirc->old_dv->bd;
    if (!(bd->flags & BDF_INIT_IN_PROGRESS)) {
      if (dirc->old_dir) {
        KTRY {
          Drv(Drv2Let(dirc->old_dv));
          Cd(dirc->old_dir, FALSE);
        } KCATCH {
          dir_context_drop(dirc);
          rethrow();
        } KEND
      }
    } else {
      Fs->cur_dv = dirc->old_dv;
      cur_dir_set((U8 *)"/");
    }
  }
  Free(dirc->old_dir);
  Free(dirc->mask);
  Free(dirc);
}

/* Without output, but not for good when it throws: there may be no such drive. */
static Bool cd_silent(const U8 *dirname, Bool make_dirs) {
  const Bool old_silent = Silent(TRUE);
  volatile Bool res = FALSE;
  KTRY {
    res = Cd(dirname, make_dirs);
  } KCATCH {
    Silent(old_silent);
    rethrow();
  } KEND
  Silent(old_silent);
  return res;
}

/* FALSE: there is no such folder. */
static Bool dir_context_go(CDirContext *dirc, const U8 *_mask, Bool make_mask, Bool make_dirs, Bool no_mask) {
  Bool valid = TRUE;
  I64 mask_len = StrLen(_mask);
  U8 *buf, *mask, *tmp_mask, *semicolon_mask;
  mask = MStrUtil(_mask, SUF_REM_LEADING | SUF_REM_TRAILING | SUF_REM_CTRL_CHARS, 0);
  tmp_mask = mask;
  if (*mask && mask[1] == ':') {
    if (Fs->cur_dv != Let2Drv(*mask, FALSE) && !Drv(*mask)) valid = FALSE;
    mask += 2;
  }
  if (*mask == '~' && Fs->cur_dv != Let2Drv('~', FALSE) && !Drv('~')) valid = FALSE;
  dirc->dv = Fs->cur_dv;
  DrvChk(dirc->dv, TRUE);
  buf = MAlloc(mask_len + 2, NULL);
  StrCpy(buf, mask);
  dirc->mask = MAlloc(mask_len + 2, NULL);
  if (no_mask)
    *dirc->mask = 0;
  else if (StrOcc(buf, ';')) {
    semicolon_mask = MAlloc(mask_len + 2, NULL);
    StrCpy(semicolon_mask, mask);
    StrFirstRem(semicolon_mask, (U8 *)";", buf);
    StrLastRem(buf, (U8 *)"/", dirc->mask);
    CatPrint(dirc->mask, (U8 *)";%s", (I64)semicolon_mask);
    Free(semicolon_mask);
  } else
    StrLastRem(buf, (U8 *)"/", dirc->mask);
  if (*mask == '/' && !*buf) StrCpy(buf, (U8 *)"/");
  if (*buf && !Cd(buf, make_dirs)) valid = FALSE;
  if (valid && make_mask) {
    if (!*dirc->mask) {
      renew(&dirc->mask, StrNew((U8 *)"*", NULL));
    } else if (!make_dirs || FileNameChk(dirc->mask)) {
      if (cd_silent(dirc->mask, make_dirs)) {
        renew(&dirc->mask, StrNew((U8 *)"*", NULL));
      }
    }
  }
  Free(buf);
  Free(tmp_mask);
  return valid;
}

static CDirContext *dir_context_new(const U8 *_mask, Bool make_mask, Bool make_dirs, Bool no_mask) {
  volatile Bool valid = FALSE;
  CDirContext *const dirc = CAlloc(sizeof(CDirContext), NULL);
  dirc->old_dv = Fs->cur_dv;
  KTRY {
    dirc->old_dir = StrNew(Fs->cur_dir, NULL);
    valid = dir_context_go(dirc, _mask, make_mask, make_dirs, no_mask);
  } KCATCH {
    dir_context_drop(dirc);
    rethrow();
  } KEND
  if (valid) return dirc;
  DirContextDel(dirc, TRUE);
  return NULL;
}

OWN_FRAME CDirContext *DirContextNew(const U8 *mask, Bool make_mask, Bool make_dirs, Bool no_mask) {
  RT_NEED(dirs_unwound);
  CDirContext *dirc = dir_context_new(mask, make_mask, make_dirs, no_mask);
  U8 **frame = __builtin_frame_address(0);
  if (thunk_ret(frame[1])) frame = (U8 **)*frame;         /* the thunk's */
  dir_note(dirc, (U8 **)*frame);
  return dirc;
}

OWN_FRAME static CDirContext *dir_context_silent(const U8 *mask) {
  RT_NEED(dirs_unwound);
  const Bool old_silent = Silent(TRUE);
  CDirContext *volatile dirc = NULL;
  KTRY {
    dirc = dir_context_new(mask, FALSE, FALSE, FALSE);
  } KCATCH {
    Silent(old_silent);
    rethrow();
  } KEND
  Silent(old_silent);
  dir_note(dirc, *(U8 ***)__builtin_frame_address(0));
  return dirc;
}

/* ------------------------------------------------------------ DskDirA */

Bool DirNew(CDrv *dv, U8 *cur_dir, CDirEntry *tmpde, Bool free_old_chain) {
  if (is_redsea(dv)) return rs_dir_new(dv, cur_dir, tmpde, free_old_chain);
  if (is_host(dv)) return host_dir_new(dv, cur_dir, tmpde);
  fs_not_supported();
  return FALSE;
}

void DirEntryDel(CDirEntry *tmpde) {
  if (tmpde) {
    Free(tmpde->full_name);
    Free(tmpde);
  }
}

void DirEntryDel2(CDirEntry *tmpde) {
  if (tmpde) {
    Free(tmpde->full_name);
    Free((void *)tmpde->user_data);
    Free(tmpde);
  }
}

void DirTreeDel(CDirEntry *tmpde) {
  STK_MORE(void, DirTreeDel, (I64)tmpde);
  CDirEntry *tmpde2;
  while (tmpde) {
    tmpde2 = tmpde->next;
    if (tmpde->sub) DirTreeDel(tmpde->sub);
    DirEntryDel(tmpde);
    tmpde = tmpde2;
  }
}

void DirTreeDel2(CDirEntry *tmpde) {
  STK_MORE(void, DirTreeDel2, (I64)tmpde);
  CDirEntry *tmpde2;
  while (tmpde) {
    tmpde2 = tmpde->next;
    if (tmpde->sub) DirTreeDel2(tmpde->sub);
    DirEntryDel2(tmpde);
    tmpde = tmpde2;
  }
}

static int de_compare_name(const void *a, const void *b) {
  const CDirEntry *e1 = *(CDirEntry *const *)a, *e2 = *(CDirEntry *const *)b;
  U8 buf1[CDIR_FILENAME_LEN], buf2[CDIR_FILENAME_LEN], buf3[CDIR_FILENAME_LEN], buf4[CDIR_FILENAME_LEN];
  I64 d1 = (e1->attr & RS_ATTR_DIR) ? 1 : 0, d2 = (e2->attr & RS_ATTR_DIR) ? 1 : 0;
  if (d1 != d2) return (int)(d2 - d1);
  StrCpy(buf1, e1->name);
  StrCpy(buf2, e2->name);
  FileExtRem(buf1, buf3);
  FileExtRem(buf2, buf4);
  if ((d1 = StrCmp(buf3, buf4))) return d1 < 0 ? -1 : 1;
  d1 = StrCmp(buf1, buf2);
  return d1 < 0 ? -1 : d1 > 0;
}

static int de_compare_clus(const void *a, const void *b) {
  I64 d = (*(CDirEntry *const *)a)->clus - (*(CDirEntry *const *)b)->clus;
  return d < 0 ? -1 : d > 0;
}

void DirFilesSort(CDirEntry **_tmpde, I64 key) {
  I64 i, cnt;
  CDirEntry *tmpde = *_tmpde, *tmpde1, **sort_buf;
  if (!tmpde) return;
  cnt = LinkedLstCnt((U8 **)tmpde);
  if (cnt > 1) {
    sort_buf = MAlloc(cnt * sizeof(U8 *), NULL);
    i = 0;
    for (tmpde1 = tmpde; tmpde1; tmpde1 = tmpde1->next) sort_buf[i++] = tmpde1;
    qsort(sort_buf, cnt, sizeof(CDirEntry *), key == SK_CLUS ? de_compare_clus : de_compare_name);
    tmpde = sort_buf[0];
    *_tmpde = tmpde;
    for (i = 0; i < cnt - 1; i++) sort_buf[i]->next = sort_buf[i + 1];
    sort_buf[i]->next = NULL;
    Free(sort_buf);
    for (tmpde1 = tmpde; tmpde1; tmpde1 = tmpde1->next)
      if (tmpde1->sub) DirFilesSort(&tmpde1->sub, key);
  } else if (tmpde->sub)
    DirFilesSort(&tmpde->sub, key);
}

CDirEntry **DirFilesFlatten(CDirEntry *tmpde, CDirEntry **_res, I64 fuf_flags) {
  STK_MORE(CDirEntry **, DirFilesFlatten, (I64)tmpde, (I64)_res, fuf_flags);
  CDirEntry *tmpde1;
  Bool del;
  if (tmpde)
    while (TRUE) {
      tmpde1 = tmpde->next;
      if (!(tmpde->attr & RS_ATTR_DIR) || !(fuf_flags & FUF_JUST_FILES)) {
        *_res = tmpde;
        _res = &tmpde->next;
        del = FALSE;
      } else
        del = TRUE;
      if (tmpde->sub) {
        _res = DirFilesFlatten(tmpde->sub, _res, fuf_flags);
        tmpde->sub = NULL;
      }
      if (del) DirEntryDel(tmpde);
      if (tmpde1)
        tmpde = tmpde1;
      else
        break;
    }
  *_res = NULL;
  return _res;
}

void PutFileLink(U8 *filename, U8 *full_name, I64 line, Bool plain_text) {
  U8 *st;
  if (!filename) return;
  if (IsRaw()) {
    if (line)
      Print((U8 *)"%s,%04d", (I64)filename, line);
    else
      Print((U8 *)"%s", (I64)filename);
  } else if (filename[0] == 'A' && filename[2] == ':') {
    if (line)
      Print((U8 *)"$LK,\"%s,%04d\",A=\"AL:%s,%d\"$", (I64)(filename + 3), line, (I64)(filename + 3), line);
    else
      Print((U8 *)"$LK,\"%s\",A=\"AI:%s\"$", (I64)(filename + 3), (I64)(filename + 3));
  } else {
    if (!full_name)
      full_name = st = FileNameAbs(filename, 0);
    else
      st = NULL;
    const char *k1 = plain_text ? "PL" : "FL", *k2 = plain_text ? "PI" : "FI";
    if (line)
      Print((U8 *)"$LK,\"%s,%04d\",A=\"%s:%s,%d\"$", (I64)filename, line, (I64)k1, (I64)full_name, line);
    else
      Print((U8 *)"$LK,\"%s\",A=\"%s:%s\"$", (I64)filename, (I64)k2, (I64)full_name);
    Free(st);
  }
}

void PutDirLink(U8 *dirname, U8 *full_name) {
  U8 *st;
  if (!dirname) return;
  if (IsRaw())
    Print((U8 *)"%s", (I64)dirname);
  else {
    if (!full_name)
      full_name = st = DirNameAbs(dirname);
    else
      st = NULL;
    Print((U8 *)"$MA,T=\"%s\",LM=\"Cd(\\\"%s\\\");Dir;\n\"$", (I64)dirname, (I64)full_name);
    Free(st);
  }
}

/* ------------------------------------------------------------ DskFind */

static CDirEntry *FilesFind2(U8 *files_find_mask, I64 fuf_flags) {
  CDrv *dv = Fs->cur_dv;
  CDirEntry *res = NULL;
  DrvChk(dv, TRUE);
  if (is_host(dv) || is_redsea(dv))
    res = host_files_find(files_find_mask, fuf_flags, NULL);
  else
    fs_not_supported();
  if (res) {
    DirFilesSort(&res, SK_NAME);
    if (fuf_flags & (FUF_FLATTEN_TREE | FUF_JUST_FILES)) DirFilesFlatten(res, &res, fuf_flags);
    if (fuf_flags & FUF_CLUS_ORDER) DirFilesSort(&res, SK_CLUS);
  }
  return res;
}

CDirEntry *FilesFind(U8 *files_find_mask, I64 fuf_flags) {
  CDirEntry *res;
  CDirContext *dirc;
  if (fuf_flags & ~FUG_FILES_FIND) throw_(CH8("FUF"));
  if (fuf_flags & FUF_SINGLE) {
    res = MAlloc(sizeof(CDirEntry), NULL);
    if (!FileFind(files_find_mask, res, 0)) {
      Free(res);
      return NULL;
    }
  } else if ((dirc = DirContextNew(files_find_mask, TRUE, FALSE, FALSE))) {
    res = FilesFind2(dirc->mask, fuf_flags);
    DirContextDel(dirc, TRUE);
  } else
    return NULL;
  return res;
}

static Bool fs_file_find(CDirContext *dirc, U8 *name, CDirEntry *de, I64 fuf_flags) {
  if (is_host(dirc->dv)) return host_file_find(dirc->dv, Fs->cur_dir, name, de, fuf_flags);
  if (is_redsea(dirc->dv)) return rs_file_find(dirc->dv, Fs->cur_dir, name, de, fuf_flags);
  fs_not_supported();
  return FALSE;
}

/* The file dirc->mask in the current folder, and its full name. */
static Bool file_find_here(CDirContext *dirc, CDirEntry *de, U8 **_full_name, I64 fuf_flags) {
  if (!fs_file_find(dirc, dirc->mask, de, fuf_flags)) return FALSE;
  if (_full_name) {
    if (StrCmp(Fs->cur_dir, (U8 *)"/"))
      *_full_name = MStrPrint((U8 *)"%C:%s/%s", (I64)Drv2Let(Fs->cur_dv), (I64)Fs->cur_dir, (I64)de->name);
    else
      *_full_name = MStrPrint((U8 *)"%C:/%s", (I64)Drv2Let(Fs->cur_dv), (I64)de->name);
  }
  return TRUE;
}

Bool FileFind(const U8 *filename, CDirEntry *_de, I64 fuf_flags) {
  I64 i, j;
  U8 *altname, *curname, *full_name = NULL;
  CDirEntry de;
  CDirContext *dirc;
  Bool res = FALSE;
  if (fuf_flags & ~FUG_FILE_FIND) throw_(CH8("FUF"));
  if (!filename || (*filename && filename[1] == ':' && !Let2Drv(*filename, FALSE))) return FALSE;
  altname = ToggleZorNotZ(filename);
  j = (fuf_flags & FUF_Z_OR_NOT_Z) ? 2 : 1;
  for (i = 0; i < j && !res; i++) {
    curname = !i ? (U8 *)filename : altname;
    if ((dirc = dir_context_silent(curname))) {
      res = file_find_here(dirc, &de, _de ? &full_name : NULL, fuf_flags);
      DirContextDel(dirc, TRUE);
    }
  }
  for (i = 0; i < j && !res && fuf_flags & FUF_SCAN_PARENTS; i++) {
    curname = !i ? (U8 *)filename : altname;
    if ((dirc = dir_context_silent(curname))) {
      while (!res && StrCmp(Fs->cur_dir, (U8 *)"/")) {
        Cd((U8 *)"..", FALSE);
        res = file_find_here(dirc, &de, _de ? &full_name : NULL, fuf_flags);
      }
      DirContextDel(dirc, TRUE);
    }
  }
  if (_de) {
    if (res) {
      memcpy(_de, &de, sizeof(CDirEntry));
      _de->full_name = full_name;
    } else
      memset(_de, 0, sizeof(CDirEntry));
  }
  Free(altname);
  return res;
}

/* ------------------------------------------------------------ DskDirB */

void HomeSet(U8 *dirname) {
  dirname = DirNameAbs(dirname);
  renew(&blkdev.home_dir, AStrNew(dirname));
  Free(dirname);
}

/* Where the names ("a/b") lead to from dir, if the drive has all of them,
 * spelled like that; else NULL.  Mostly it has, and then it takes one look,
 * not one for each name: DirContextDel() comes here each time. */
static U8 *cd_exact(CDrv *dv, const U8 *dir, const U8 *names) {
  const Bool host = is_host(dv);
  if (!*names || (!host && !is_redsea(dv))) return NULL;
  for (const U8 *p = names; *p;) {               /* "a//b" and "a/~/b" lead elsewhere */
    if (*p == '/' || (*p == '~' && (!p[1] || p[1] == '/'))) return NULL;
    if (*p == '.' && !host) return NULL;         /* "." and "..": the loop below knows them */
    while (*p && *p++ != '/') {}
  }
  I64 n = StrLen(dir), m = StrLen(names);
  if (names[m - 1] == '/') m--;
  U8 *res = MAlloc(n + 1 + m + 1, NULL);
  memcpy(res, dir, n);
  if (n != 1 || *dir != '/') res[n++] = '/';
  memcpy(res + n, names, m);
  res[n + m] = 0;
  if (!host) {
    if (rs_is_dir(dv, res)) return res;
  } else {
    char h[PATH_MAX];
    struct stat st;
    snprintf(h, sizeof h, "%s", host_root[dv - drv_tab]);
    if (!*host_walk(h, res) && !stat(h, &st) && S_ISDIR(st.st_mode)) return res;
  }
  Free(res);
  return NULL;
}

Bool DirMk(const U8 *filename, I64 entry_cnt);

static Bool cd_go(const U8 *dirname, Bool make_dirs) {
  I64 maxlen;
  U8 *chg_to_buf, *free_chg_to_buf, *new_cur_dir, *buf;
  CDrv *dv;
  Bool res = TRUE;
  if (dirname[1] == ':') {
    if (*dirname == ':') {
      if (Fs->cur_dv != Let2Drv(':', FALSE) && !Drv(*dirname)) return FALSE;
    } else if (Fs->cur_dv != Let2Drv(*dirname, FALSE) && !Drv(*dirname))
      return FALSE;
    dirname += 2;
  }
  if (*dirname == '/' || !*dirname || !Fs->cur_dir) {
    cur_dir_set((U8 *)"/");
    if (*dirname == '/') dirname++;
  }
  free_chg_to_buf = chg_to_buf = MStrUtil(dirname, SUF_REM_LEADING | SUF_REM_TRAILING | SUF_REM_CTRL_CHARS, 0);
  if ((new_cur_dir = cd_exact(Fs->cur_dv, Fs->cur_dir, chg_to_buf))) {
    Free(Fs->cur_dir);
    Fs->cur_dir = new_cur_dir;
    Free(chg_to_buf);
    return TRUE;
  }
  maxlen = StrLen(Fs->cur_dir) + 1 + StrLen(chg_to_buf) + 1;
  new_cur_dir = MAlloc(maxlen, NULL);
  buf = MAlloc(maxlen, NULL);
  StrCpy(new_cur_dir, Fs->cur_dir);
  while (*chg_to_buf && res) {
    StrFirstRem(chg_to_buf, (U8 *)"/", buf);
    if (!*buf)
      StrCpy(new_cur_dir, (U8 *)"/");
    else if (!StrCmp(buf, (U8 *)"..")) {
      StrLastRem(new_cur_dir, (U8 *)"/", NULL);
      if (!*new_cur_dir) StrCpy(new_cur_dir, (U8 *)"/");
    } else if (!StrCmp(buf, (U8 *)"~")) {
      Free(new_cur_dir);
      new_cur_dir = MAlloc(StrLen(blkdev.home_dir + 2) + 1 + StrLen(chg_to_buf) + 1, NULL);
      StrCpy(new_cur_dir, blkdev.home_dir + 2);
      if (Fs->cur_dv != Let2Drv('~', FALSE) && !Drv('~')) {
        Free(buf);
        Free(free_chg_to_buf);
        Free(new_cur_dir);
        return FALSE;
      }
    } else if (StrCmp(buf, (U8 *)".") && *buf) {
      dv = Fs->cur_dv;
      if (is_host(dv))
        res = host_cd(dv, new_cur_dir, buf);
      else if (is_redsea(dv))
        res = rs_cd(dv, new_cur_dir, buf);
      else {
        fs_not_supported();
        res = FALSE;
      }
      if (!res && make_dirs) {
        cur_dir_set(new_cur_dir);
        res = DirMk(buf, 0);
      }
      if (res) {
        if (StrCmp(new_cur_dir, (U8 *)"/")) CatPrint(new_cur_dir, (U8 *)"/");
        if (!is_host(dv)) {
          CatPrint(new_cur_dir, (U8 *)"%s", (I64)buf);
          continue;
        }
        /* the host's spelling of the name */
        Bool ex;
        char *h = host_dir_file(dv, new_cur_dir, buf, &ex), *last = strrchr(h, '/') + 1;
        CatPrint(new_cur_dir, (U8 *)"%s", (I64)(ex && !strcasecmp(last, (char *)buf) ? last : (char *)buf));
        free(h);
      }
    }
  }
  cur_dir_set(new_cur_dir);
  Free(buf);
  Free(free_chg_to_buf);
  Free(new_cur_dir);
  return res;
}

Bool Cd(const U8 *dirname, Bool make_dirs) {
  if (dirname && !*dirname) return TRUE;
  volatile Bool res = FALSE;
  CDrv *const dv = Fs->cur_dv;
  U8 *const dir = Fs->cur_dir ? StrNew(Fs->cur_dir, NULL) : NULL;
  KTRY {
    res = cd_go(dirname ? dirname : (U8 *)"~", make_dirs);
  } KCATCH {
    dir_back(dv, dir);
    rethrow();
  } KEND
  Free(dir);
  return res;
}

Bool IsDir(const U8 *dir_name) {
  U8 *mask = MStrPrint((U8 *)"%s/*", (I64)dir_name);
  CDirContext *dirc = dir_context_silent(mask);
  Free(mask);
  if (!dirc) return FALSE;
  DirContextDel(dirc, TRUE);
  return TRUE;
}

I64 Dir(U8 *files_find_mask, Bool full) {
  CDirEntry *tmpde1 = NULL, *tmpde2;
  U8 *st;
  CDateStruct ds;
  I64 csize = 0xFFFF, c = 0xFFFF, res = 0;
  if (!files_find_mask) files_find_mask = (U8 *)"*";
  tmpde1 = FilesFind(files_find_mask, 0);
  if (!(st = DirCur(NULL, NULL)))
    PrintErr((U8 *)"Invalid Drive\n");
  else {
    if (tmpde1) {
      Free(st);
      st = MAllocIdent(tmpde1->full_name, NULL);
      StrLastRem(st, (U8 *)"/", NULL);
      if (!st[2]) StrCpy(st + 2, (U8 *)"/");
      for (tmpde2 = tmpde1; tmpde2; tmpde2 = tmpde2->next) {
        if (tmpde2->size > csize) csize = tmpde2->size;
        if (tmpde2->clus > c) c = tmpde2->clus;
      }
      csize = Bsr(csize) / 4 + 1;
      c = Bsr(c) / 4 + 1;
      Print((U8 *)"$MA,T=\"Directory\",LM=\"PopUpCd;Dir;\n\"$ of %s\n", (I64)st);
      if (full)
        Print((U8 *)"__DATE__ __TIME__ %*ts %*ts\n", csize, (I64)"SIZE", c, (I64)"BLK");
      else
        Print((U8 *)"DATE_ TIME_ %*ts\n", csize, (I64)"SIZE");
      while (tmpde1) {
        tmpde2 = tmpde1->next;
        res++;
        if (full)
          Print((U8 *)"%D %T %0*tX %0*tX ", tmpde1->datetime, tmpde1->datetime, csize, tmpde1->size, c,
                tmpde1->clus);
        else {
          Date2Struct(&ds, tmpde1->datetime + local_time_offset);
          Print((U8 *)"%02d/%02d %02d:%02d %0*tX ", (I64)ds.mon, (I64)ds.day_of_mon, (I64)ds.hour, (I64)ds.min,
                csize, tmpde1->size);
        }
        if (tmpde1->attr & RS_ATTR_DIR)
          PutDirLink(tmpde1->name, tmpde1->full_name);
        else
          PutFileLink(tmpde1->name, tmpde1->full_name, 0, FALSE);
        PutChars('\n');
        DirEntryDel(tmpde1);
        tmpde1 = tmpde2;
      }
    } else
      Print((U8 *)"No matching entries\n");
    Free(st);
  }
  return res;
}

Bool DirMk(const U8 *filename, I64 entry_cnt) {
  U8 *name;
  CDirContext *dirc;
  Bool res = FALSE;
  if (FileFind(filename, NULL, FUF_JUST_DIRS)) return FALSE;
  if ((dirc = DirContextNew(filename, FALSE, FALSE, FALSE))) {
    if (*dirc->mask) {
      if (!FileNameChk(dirc->mask))
        PrintErr((U8 *)"Invalid FileName: \"%s\".\n", (I64)dirc->mask);
      else {
        Print((U8 *)"Make Directory:%s\n", (I64)filename);
        name = MStrUtil(dirc->mask, SUF_REM_LEADING | SUF_REM_TRAILING | SUF_REM_CTRL_CHARS, 0);
        if (is_host(dirc->dv))
          res = host_mkdir(dirc->dv, Fs->cur_dir, name);
        else if (is_redsea(dirc->dv))
          res = rs_mkdir(dirc->dv, Fs->cur_dir, name, entry_cnt);
        else
          fs_not_supported();
        Free(name);
      }
    }
    DirContextDel(dirc, TRUE);
  }
  return res;
}

/* ------------------------------------------------------------ DskCopy */

static Bool CopySingleZ(U8 *f1, U8 *f2) {
  U8 *file_buf = NULL;
  I64 size, attr = 0, c;
  CDirEntry de;
  if (FileFind(f1, &de, FUF_JUST_FILES)) {
    Free(de.full_name);
    file_buf = FileRead(f1, &size, &attr);
    attr = FileAttr(f2, attr);
    if (file_buf) {
      Print((U8 *)"Copying %s to %s\n", (I64)f1, (I64)f2);
      c = FileWrite(f2, file_buf, size, de.datetime, attr);
      Free(file_buf);
      return c != 0;
    }
    PrintErr((U8 *)"File not found: \"%s\".\n", (I64)f1);
  } else
    PrintErr((U8 *)"File not found: \"%s\".\n", (I64)f1);
  return FALSE;
}

#define COPY_BUF_BLKS 0x80

static void file_drop(CFile *f);
Bool FBlkRead(CFile *f, U8 *buf, I64 blk, I64 cnt);
Bool FBlkWrite(CFile *f, U8 *buf, I64 blk, I64 cnt);
I64 FSize(CFile *f);

Bool CopySingle(U8 *f1, U8 *f2) {
  U8 *absf1 = FileNameAbs(f1, 0), *absf2 = FileNameAbs(f2, 0), *buf;
  I64 cnt, size, attr1 = FileAttr(f1, 0), attr2 = FileAttr(f2, 0);
  CFile *in_file, *volatile out_file = NULL;
  if (!StrCmp(absf1, absf2)) {
    Free(absf1);
    Free(absf2);
    return FALSE;
  }
  Free(absf1);
  Free(absf2);
  if (attr1 != attr2) return CopySingleZ(f1, f2);
  buf = MAlloc(COPY_BUF_BLKS << BLK_SIZE_BITS, NULL);
  if ((in_file = FOpen(f1, (U8 *)"r", 0))) {
    size = FSize(in_file);
    cnt = (size + BLK_SIZE - 1) >> BLK_SIZE_BITS;
    KTRY {
      if ((out_file = FOpen(f2, (U8 *)"w", cnt))) {
        Print((U8 *)"Copying %s to %s\n", (I64)f1, (I64)f2);
        for (I64 left = cnt, n; left > 0; left -= n) {
          n = left > COPY_BUF_BLKS ? COPY_BUF_BLKS : left;
          FBlkRead(in_file, buf, FFB_NEXT_BLK, n);
          FBlkWrite(out_file, buf, FFB_NEXT_BLK, n);
          IRQ_POLL();
        }
        out_file->flags |= FF_USE_OLD_DATETIME;
        out_file->de.datetime = in_file->de.datetime;
        out_file->de.size = size;
        out_file->de.attr = FileAttr(f2, in_file->de.attr);
      } else
        PrintErr((U8 *)"File not found: \"%s\".\n", (I64)f2);
    } KCATCH {                     /* <CTRL-ALT-c>: the files don't stay open */
      file_drop(in_file);
      if (out_file) file_drop(out_file);
      Free(buf);
      rethrow();
    } KEND
    FClose(out_file);
    FClose(in_file);
  } else
    PrintErr((U8 *)"File not found: \"%s\".\n", (I64)f1);
  Free(buf);
  return out_file != NULL;
}

I64 Del(const U8 *files_find_mask, Bool make_mask, Bool del_dir, Bool print_msg) {
  I64 res = 0;
  CDirContext *dirc;
  if ((dirc = DirContextNew(files_find_mask, make_mask, FALSE, FALSE))) {
    if (is_host(dirc->dv))
      res = host_files_del(dirc->dv, Fs->cur_dir, dirc->mask, 0, del_dir, print_msg);
    else if (is_redsea(dirc->dv))
      res = rs_files_del(dirc->dv, Fs->cur_dir, dirc->mask, 0, del_dir, print_msg);
    else
      fs_not_supported();
    DirContextDel(dirc, TRUE);
  }
  return res;
}

/* ------------------------------------------------------------ DskFile */

static U8 *fs_file_read(CDirContext *dirc, I64 *_size, I64 *_attr) {
  if (is_host(dirc->dv)) return host_file_read(dirc->dv, Fs->cur_dir, dirc->mask, _size, _attr);
  if (is_redsea(dirc->dv)) return rs_file_read(dirc->dv, Fs->cur_dir, dirc->mask, _size, _attr);
  fs_not_supported();
  return NULL;
}

U8 *FileRead(const U8 *filename, I64 *_size, I64 *_attr) {
  CHashGeneric *tmph;
  U8 *absname, *altname, *curname = NULL, *res = NULL;
  I64 i, size = 0, attr = 0;
  CDirContext *dirc;
  absname = FileNameAbs(filename, 0);
  altname = ToggleZorNotZ(absname);
  if ((tmph = (CHashGeneric *)HashFind(absname, adam_task->hash_table, HTT_FILE, 1)) ||
      (tmph = (CHashGeneric *)HashFind(altname, adam_task->hash_table, HTT_FILE, 1))) {
    size = tmph->user_data1;
    res = MAlloc(size + 1, NULL);
    memcpy(res, (void *)tmph->user_data0, size);
    res[size] = 0;
    attr = FileAttr(tmph->str, attr);
  } else {
    for (i = 0; i < 2 && !res; i++) {
      curname = !i ? absname : altname;
      if ((dirc = DirContextNew(curname, FALSE, FALSE, FALSE))) {
        res = fs_file_read(dirc, &size, &attr);
        DirContextDel(dirc, TRUE);
      }
    }
    for (i = 0; i < 2 && !res; i++) {     /* parent directories */
      curname = !i ? absname : altname;
      if ((dirc = DirContextNew(curname, FALSE, FALSE, FALSE))) {
        while (!res && StrCmp(Fs->cur_dir, (U8 *)"/")) {
          Cd((U8 *)"..", FALSE);
          res = fs_file_read(dirc, &size, &attr);
        }
        DirContextDel(dirc, TRUE);
      }
    }
    if (!res) PrintErr((U8 *)"File not found: \"%s\".\n", (I64)filename);
    if (res && attr & RS_ATTR_RESIDENT)
      HashGenericAdd(curname, HTT_FILE, (I64)AMAllocIdent(res), size, 0, adam_task);
  }
  if (res && attr & RS_ATTR_COMPRESSED) {
    if (arc_looks_valid(res, size)) {
      CArcCompress *arc = (CArcCompress *)res;
      size = arc->expanded_size;
      res = ExpandBuf(arc, NULL);
      Free(arc);
    } else
      attr &= ~RS_ATTR_COMPRESSED;   /* a .Z file that is plain text on the host */
  }
  if (_attr) *_attr = attr;
  if (_size) *_size = size;
  Free(absname);
  Free(altname);
  return res;
}

/* A file that stays in memory.  fbuf need not be a block of a heap, as
 * TempleOS's MAllocIdent() has it. */
static U8 *adam_copy(const U8 *fbuf, I64 size) {
  U8 *res = AMAlloc(size + 1);
  memcpy(res, fbuf, size);
  res[size] = 0;
  return res;
}

I64 FileWrite(const U8 *filename, const void *fbuf, I64 size, I64 cdt, I64 attr) {
  I64 c = 0;
  CHashGeneric *tmph;
  CDirContext *dirc;
  U8 *fbuf2, *absname = FileNameAbs(filename, 0);
  if (size < 0) size = 0;
  if ((dirc = DirContextNew(filename, FALSE, TRUE, FALSE))) {
    attr = FileAttr(dirc->mask, attr);
    if (attr & RS_ATTR_COMPRESSED) {
      fbuf = CompressBuf(fbuf, size, NULL);
      size = ((CArcCompress *)fbuf)->compressed_size;
      fbuf2 = (U8 *)fbuf;
    } else
      fbuf2 = NULL;
    if (!cdt) cdt = Now();
    if (is_host(dirc->dv))
      c = host_file_write(dirc->dv, Fs->cur_dir, dirc->mask, fbuf, size, cdt);
    else if (is_redsea(dirc->dv))
      c = rs_file_write(dirc->dv, Fs->cur_dir, dirc->mask, fbuf, size, cdt, attr);
    else
      fs_not_supported();
    if ((tmph = (CHashGeneric *)HashFind(absname, adam_task->hash_table, HTT_FILE, 1))) {
      if (attr & RS_ATTR_RESIDENT) {
        renew(&tmph->user_data0, adam_copy(fbuf, size));
        tmph->user_data1 = size;
      } else
        HashRemDel((CHash *)tmph, adam_task->hash_table, 1);
    } else if (attr & RS_ATTR_RESIDENT)
      HashGenericAdd(absname, HTT_FILE, (I64)adam_copy(fbuf, size), size, 0, adam_task);
    Free(fbuf2);
    DirContextDel(dirc, TRUE);
  }
  Free(absname);
  return c;
}

/* ------------------------------------------------------------ DskCFile
 *
 * On a host drive a CFile reads and writes the host file directly.  Its
 * clus is only a number that TOS gave it: programs write over a CFile, or
 * go on with one that they have closed, and would get at a file or a
 * connection of TOS's own. */

typedef struct OpenFile { struct OpenFile *next; CFile *f; I64 num; int fd; } OpenFile;
static OpenFile *open_files;
static U8 open_lock;

/* The file that f has open, or NULL. */
static OpenFile **open_file(const CFile *f) {
  for (OpenFile **p = &open_files; *p; p = &(*p)->next)
    if ((*p)->num == f->clus) return p;
  return NULL;
}

/* A new number, or -1.  A program that ended without FClose() leaves its
 * files: they are closed here. */
static I64 open_file_add(CFile *f, int fd) {
  static I64 nums = 0x7051E0000000;
  OpenFile *o = fd < 0 ? NULL : malloc(sizeof *o), *gone = NULL;
  if (!o) {
    if (fd >= 0) close(fd);
    return -1;
  }
  spin_lock_bit(&open_lock, 0);
  for (OpenFile **p = &open_files, *k; (k = *p);)
    if (is_block(k->f)) p = &k->next;
    else {
      *p = k->next;
      k->next = gone;
      gone = k;
    }
  *o = (OpenFile){open_files, f, ++nums, fd};
  open_files = o;
  I64 num = o->num;
  spin_unlock_bit(&open_lock, 0);
  while ((o = gone)) {
    gone = o->next;
    close(o->fd);
    free(o);
  }
  return num;
}

static int open_file_fd(const CFile *f) {
  spin_lock_bit(&open_lock, 0);
  OpenFile **p = open_file(f);
  int fd = p ? (*p)->fd : -1;
  spin_unlock_bit(&open_lock, 0);
  return fd;
}

static void open_file_close(const CFile *f) {
  spin_lock_bit(&open_lock, 0);
  OpenFile **p = open_file(f), *o = p ? *p : NULL;
  if (o) *p = o->next;
  spin_unlock_bit(&open_lock, 0);
  if (o) close(o->fd);
  free(o);
}

I64 FSize(CFile *f) { return f ? f->de.size : 0; }

static I64 host_open(CFile *f, Bool write, Bool trunc) {
  U8 *abs = f->de.full_name;
  Bool ex, dir;
  char *h = host_resolve2(f->dv, abs + 2, &ex);
  const OwnFile *own = ex || trunc ? NULL : own_file(f->dv, h, &dir);
  int flags = write ? (O_RDWR | O_CREAT | (trunc ? O_TRUNC : 0)) : O_RDONLY, fd;
  if (own && !write) fd = memfd_create("file", MFD_CLOEXEC);
  else if ((fd = fd_open(h, flags)) < 0 && write && dirs_make(h)) fd = fd_open(h, flags);
  if (own && fd >= 0 && fd_piece(TRUE, fd, (U8 *)own->data, own->size, 0) != own->size) {
    close(fd);
    fd = -1;
  }
  free(h);
  return open_file_add(f, fd);
}

/* On an ISO.C drive a CFile goes by the blocks of its entry. */
static Bool cfile_open(CFile *f, Bool write, Bool trunc) {
  if (is_redsea(f->dv)) return TRUE;
  f->clus = host_open(f, write, trunc);
  return f->clus >= 0;
}

CFile *FOpen(const U8 *filename, const U8 *flags, I64 cnt) {
  CFile *f = CAlloc(sizeof(CFile), NULL);
  CDirContext *dirc;
  U8 *full_name;
  f->clus = INVALID_CLUS;
  f->fblk_num = 0;
  f->max_blk = cnt > 0 ? cnt - 1 : I64_MAX;
  f->file_clus_num = INVALID_CLUS;
  full_name = FileNameAbs(filename, 0);
  f->dv = Let2Drv(*full_name, TRUE);
  if (!is_host(f->dv) && !is_redsea(f->dv)) {
    fs_not_supported();
    Free(full_name);
    Free(f);
    return NULL;
  }
  f->flags |= FF_CONTIGUOUS;
  if (StrOcc(flags, 'w')) {
    f->flags |= FF_WRITE | FF_NEEDS_WRITE;
    if (StrOcc(flags, '+')) {
      if (FileFind(full_name, &f->de, FUF_JUST_FILES)) {
        Free(full_name);
        f->max_blk = ((FSize(f) + BLK_SIZE - 1) >> BLK_SIZE_BITS) - 1;
        if (!cfile_open(f, TRUE, FALSE)) goto fail;
        return f;
      }
    } else
      Del(full_name, FALSE, FALSE, FALSE);
    f->de.full_name = full_name;
    f->flags |= FF_NEW_FILE;
    if ((dirc = DirContextNew(full_name, FALSE, FALSE, FALSE))) {
      const Bool ok = new_name_ok(dirc->mask);
      if (ok) StrCpy(f->de.name, dirc->mask);
      if (ok && cnt > 0 && is_redsea(f->dv)) {
        if (cnt > I64_MAX >> BLK_SIZE_BITS) throw_(CH8("Drv"));
        f->de.size = cnt << BLK_SIZE_BITS;
        rs_file_room(f->dv, Fs->cur_dir, &f->de);
        f->flags &= ~FF_NEW_FILE;
      }
      DirContextDel(dirc, TRUE);
      if (!ok || !cfile_open(f, TRUE, TRUE)) goto fail2;
      if (cnt > 0 && is_host(f->dv)) {
        if (cnt > I64_MAX >> BLK_SIZE_BITS || ftruncate(open_file_fd(f), cnt << BLK_SIZE_BITS)) {
          open_file_close(f);          /* as when TempleOS has no room for it */
          Del(f->de.full_name, FALSE, FALSE, FALSE);
          throw_(CH8("Drv"));
        }
        f->de.size = cnt << BLK_SIZE_BITS;
        f->flags &= ~FF_NEW_FILE;
      }
      return f;
    }
  fail2:
    Free(f->de.full_name);
    Free(f);
    return NULL;
  } else if (FileFind(full_name, &f->de, FUF_JUST_FILES)) {
    Free(full_name);
    f->max_blk = ((FSize(f) + BLK_SIZE - 1) >> BLK_SIZE_BITS) - 1;
    if (!cfile_open(f, FALSE, FALSE)) goto fail;
    return f;
  }
  Free(full_name);
  Free(f);
  return NULL;
fail:
  Free(f->de.full_name);
  Free(f);
  return NULL;
}

/* FClose() without a date and a size for the file. */
static void file_drop(CFile *f) {
  open_file_close(f);
  Free(f->clus_buf);
  Free(f->de.full_name);
  Free(f);
}

void FClose(CFile *f) {
  CDirContext *dirc;
  if (!f) return;
  open_file_close(f);
  if (f->flags & FF_NEEDS_WRITE) {
    if ((dirc = DirContextNew(f->de.full_name, FALSE, FALSE, FALSE))) {
      if (!(f->flags & FF_USE_OLD_DATETIME)) f->de.datetime = Now();
      DirNew(dirc->dv, Fs->cur_dir, &f->de, !!(f->flags & FF_NEW_FILE));
      DirContextDel(dirc, TRUE);
    } else
      throw_(CH8("File"));
  }
  file_drop(f);
}

Bool FBlkRead(CFile *f, U8 *buf, I64 blk, I64 cnt) {
  if (!f || !f->dv) return FALSE;
  if (blk == FFB_NEXT_BLK) blk = f->fblk_num;
  if (blk + cnt - 1 > f->max_blk) return FALSE;
  if (cnt <= 0) return TRUE;
  if (is_redsea(f->dv)) {
    BlkRead(f->dv, buf, f->de.clus + blk, cnt);
    f->fblk_num = blk + cnt;
    return TRUE;
  }
  I64 want = cnt << BLK_SIZE_BITS, got = fd_io(FALSE, open_file_fd(f), buf, want, blk << BLK_SIZE_BITS, FALSE);
  if (got < want) memset(buf + got, 0, want - got);
  blks_count(&blkdev.read_cnt, want);
  f->fblk_num = blk + cnt;
  return TRUE;
}

Bool FBlkWrite(CFile *f, U8 *buf, I64 blk, I64 cnt) {
  if (!f || !f->dv) return FALSE;
  if (blk == FFB_NEXT_BLK) blk = f->fblk_num;
  if (blk + cnt - 1 > f->max_blk) return FALSE;
  if (!(f->flags & FF_WRITE)) return FALSE;
  if (cnt <= 0) return TRUE;
  if (is_redsea(f->dv)) {
    BlkWrite(f->dv, buf, f->de.clus + blk, cnt);
    f->fblk_num = blk + cnt;
    return TRUE;
  }
  I64 want = cnt << BLK_SIZE_BITS;
  if (fd_io(TRUE, open_file_fd(f), buf, want, blk << BLK_SIZE_BITS, FALSE) != want) return FALSE;
  blks_count(&blkdev.write_cnt, want);
  blk += cnt;
  if (f->de.size < blk << BLK_SIZE_BITS) f->de.size = blk << BLK_SIZE_BITS;
  f->fblk_num = blk;
  return TRUE;
}
