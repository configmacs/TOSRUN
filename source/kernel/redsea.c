/* redsea.c --- RedSea, TempleOS's file system: RAM disks, and drives that are ISO.C files.
 *
 * Most drives of TOSRUN are host folders (file.c).  A: and B: are what they are
 * in TempleOS, a RedSea file system in memory, and at bd->RAM_dsk a program has
 * each byte of it.  TempleOS also has drives in files: RedSeaISO(), with
 * which ::/Misc/DoDistro.HC makes a CD of the system, copies a tree of files
 * to one (Q: to S:), and MountFile() reads one (M: to P:).  This is what they
 * need of Kernel/BlkDev: FileSysRedSea.HC, DskBlk.HC, DskClus.HC, DskBlkDev.HC,
 * DskAddDev.HC and DskFmt.HC.  What a program does to a disk gets it the same
 * blocks as there.
 *
 * On such a drive are a boot block; a map with a bit for each block that is in
 * use, from dv->data_area on; and files and directories, each in one piece.
 * Blocks are counted from the start of the memory, or of the ISO.C file; the
 * first ones there are an ISO 9660 header and the boot loader, and the file
 * system begins at dv->drv_offset.  The first entry of a directory is its own,
 * the second its parent's, and one without a name ends it.
 *
 * A program can write anything to a RAM disk, at any time.  So each block that
 * is read or written is looked for on the disk first (blks_chk(), ram_at()), a
 * block of a directory is copied before somebody goes by it, and no walk is
 * longer than the disk. */
#include "../tosrun.h"
#include "kernel.h"
#include "../host/host.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct __attribute__((packed)) RsEntry {      /* CDirEntry from its start on */
  U16 attr;
  U8 name[CDIR_FILENAME_LEN];
  I64 clus, size, datetime;
} RsEntry;
_Static_assert(sizeof(RsEntry) == CDIR_SIZE, "");

enum { ENTRIES = BLK_SIZE / CDIR_SIZE, MAP_BITS = BLK_SIZE * 8 };

static I64 blks_of(I64 size) { return size > 0 ? ((size - 1) >> BLK_SIZE_BITS) + 1 : 0; }

/* By block device: the memory that TOSRUN got for a RAM disk.  (A program can
 * also say where the disk is.) */
static struct { U8 *mem; I64 size; } ram_mem[BLKDEVS_NUM];

static Bool is_ram(const CBlkDev *bd) { return blkdev_slot(bd) >= 0 && bd->type == BDT_RAM; }

#ifndef TOSRUN_RT
/* By block device: where the ISO.C file is.  Its open file + 1, or, when it is
 * on a RAM disk, that drive, and the file's first block there. */
static struct { int fd1; CDrv *on; I64 clus; } images[BLKDEVS_NUM];

static Bool is_image(const CBlkDev *bd) {
  const I64 i = blkdev_slot(bd);
  return i >= 0 && (images[i].fd1 || images[i].on);
}

static void image_read(const CBlkDev *bd, U8 *buf, I64 blk, I64 cnt) {
  const I64 i = blkdev_slot(bd), want = cnt << BLK_SIZE_BITS;
  if (images[i].on) {
    BlkRead(images[i].on, buf, images[i].clus + blk, cnt);
    return;
  }
  const I64 got = fd_io(FALSE, images[i].fd1 - 1, buf, want, blk << BLK_SIZE_BITS, FALSE);
  if (got < want) memset(buf + got, 0, want - got);
  blks_count(&blkdev.read_cnt, want);
}

static void image_write(const CBlkDev *bd, U8 *buf, I64 blk, I64 cnt) {
  const I64 i = blkdev_slot(bd), want = cnt << BLK_SIZE_BITS;
  if (images[i].on) {
    BlkWrite(images[i].on, buf, images[i].clus + blk, cnt);
    return;
  }
  if (fd_io(TRUE, images[i].fd1 - 1, buf, want, blk << BLK_SIZE_BITS, FALSE) != want) throw_(CH8("Drv"));
  blks_count(&blkdev.write_cnt, want);
}
#else
#define is_image(bd) FALSE
#endif

static Bool has_blks(CDrv *dv) { return drv_slot(dv) >= 0 && !drv_is_folder(dv) && (is_ram(dv->bd) || is_image(dv->bd)); }

/* Is there a RedSea file system on it?  (DrvEnable() can say that there isn't, for now.) */
Bool is_redsea(CDrv *dv) { return has_blks(dv) && !Bt(&dv->fs_type, FStf_DISABLE); }

/* IRQ_POLL() where a task has a drive.  When somebody ends it, it goes on until
 * it gives the drive back, as in TempleOS, where a task ends when it yields: a
 * half of what it does to the disk would leave that broken. */
static void poll(void) {
  kill_later = KILL_WAITS;
  IRQ_POLL();
  kill_later = 0;
}

/* One task at a time, as in TempleOS.  The lock is TempleOS's, too: a task can
 * have it while it allocates, for an exception gives it back.  Meanwhile the
 * drive can have gone: a program can write over it. */
static void drv_let_go(CDrv *dv) {
  if (DrvChk(dv, FALSE) && BlkDevChk(dv->bd, FALSE)) DrvUnlock(dv, FALSE);
}

#define LOCKED(dv, ...) do { \
  const Bool unlock_ = DrvLock(dv); \
  KTRY { __VA_ARGS__; } KCATCH { \
    if (unlock_) drv_let_go(dv); \
    rethrow(); \
  } KEND \
  if (unlock_) drv_let_go(dv); \
} while (0)

/* The same for what changes a disk: on a RAM disk <CTRL-ALT-c> waits until that is done, as in TempleOS. */
#define CHANGES(dv, ...) do { \
  const Bool unlock_break_ = is_ram((dv)->bd) && BreakLock(NULL); \
  KTRY { LOCKED(dv, __VA_ARGS__); } KCATCH { \
    if (unlock_break_) BreakUnlock(NULL); \
    rethrow(); \
  } KEND \
  if (unlock_break_) BreakUnlock(NULL); \
} while (0)

/* ------------------------------------------------------------ blocks (DskBlk, DskClus) */

static Bool blk_dev(CDrv *dv) {
  DrvChk(dv, TRUE);
  if (has_blks(dv)) return TRUE;
  PrintErr((U8 *)"%C: is a host folder: no block access.\n", (I64)Drv2Let(dv));
  return FALSE;
}

/* A drive has these blocks, or it throws. */
static void blks_chk(const CDrv *dv, I64 blk, I64 cnt) {
  if (cnt > dv->size || blk < dv->drv_offset || blk > dv->drv_offset + dv->size - cnt) throw_(CH8("Drv"));
}

static void write_chk(const CBlkDev *bd) {
  if (bd->flags & BDF_READ_ONLY && !(bd->flags & BDF_READ_ONLY_OVERRIDE)) throw_(CH8("BlkDev"));
}

/* Is there memory for a RAM disk?  In what TOSRUN got for one, or where programs
 * have their data; one: all in one block. */
static Bool ram_there(const U8 *at, U64 n, Bool one) {
  for (I64 i = 0; i < BLKDEVS_NUM; i++) {
    const U64 off = (U64)at - (U64)ram_mem[i].mem, size = ram_mem[i].size;
    if (ram_mem[i].mem && off <= size && n <= size - off) return TRUE;
  }
  return mem_for_data((U64)at, n, one);
}

#define BLKS_MOST (1L << 40)

/* Where the blocks of a RAM disk are.  Everything that this goes by can be written to by programs. */
static U8 *ram_at(const CDrv *dv, I64 blk, I64 cnt) {
  U8 *const dsk = dv->bd->RAM_dsk;
  if (!dsk || blk < 0 || blk > BLKS_MOST || cnt > BLKS_MOST || !ram_there(dsk + (blk << BLK_SIZE_BITS), cnt << BLK_SIZE_BITS, FALSE))
    throw_(CH8("Drv"));
  return dsk + (blk << BLK_SIZE_BITS);
}

static Bool ram_init(CDrv *dv);

static void ram_io(Bool write, CDrv *dv, U8 *buf, I64 blk, I64 cnt) {
  enum { PIECE = 4 << (20 - BLK_SIZE_BITS) };
  if (!ram_init(dv)) throw_(CH8("Drv"));
  if (write) write_chk(dv->bd);
  blks_chk(dv, blk, cnt);
  for (I64 n; cnt > 0; blk += n, cnt -= n, buf += n << BLK_SIZE_BITS) {
    n = MinI64(cnt, PIECE);
    U8 *const at = ram_at(dv, blk, n);
    memmove(write ? at : buf, write ? buf : at, n << BLK_SIZE_BITS);       /* buf can be on the disk, too */
    if (cnt > n) poll();
  }
  dv->bd->last_time = tS();
}

Bool BlkRead(CDrv *dv, U8 *buf, I64 blk, I64 cnt) {
  if (cnt <= 0) return TRUE;
  if (!blk_dev(dv)) return FALSE;
  if (is_ram(dv->bd)) LOCKED(dv, ram_io(FALSE, dv, buf, blk, cnt));
#ifndef TOSRUN_RT
  else {
    blks_chk(dv, blk, cnt);
    image_read(dv->bd, buf, blk, cnt);
  }
#endif
  return TRUE;
}

Bool BlkWrite(CDrv *dv, U8 *buf, I64 blk, I64 cnt) {
  if (cnt <= 0) return TRUE;
  if (!blk_dev(dv)) return FALSE;
  if (is_ram(dv->bd)) LOCKED(dv, ram_io(TRUE, dv, buf, blk, cnt));
#ifndef TOSRUN_RT
  else {
    write_chk(dv->bd);
    blks_chk(dv, blk, cnt);
    image_write(dv->bd, buf, blk, cnt);
  }
#endif
  return TRUE;
}

void BlkWriteZero(CDrv *dv, I64 blk, I64 cnt) {
  static U8 zeros[128 << BLK_SIZE_BITS];
  I64 done = 0;
  for (I64 n; cnt > 0 && blk_dev(dv); blk += n, cnt -= n) {
    n = cnt < 128 ? cnt : 128;
    BlkWrite(dv, zeros, blk, n);
    poll();
    if (is_ram(dv->bd) && !(++done & 15)) Yield();         /* as TempleOS, for each 2048 blocks */
  }
}

I64 Clus2Blk(CDrv *dv, I64 c) { return c; }
I64 ClusNumNext(CDrv *dv, I64 c, I64 cnt) { return cnt > 0 ? c + cnt : c; }

I64 ClusBlkRead(CDrv *dv, U8 *buf, I64 c, I64 blks) {
  if (blks <= 0 || !BlkRead(dv, buf, c, blks)) return c;
  return c + blks;
}

I64 ClusBlkWrite(CDrv *dv, U8 *buf, I64 c, I64 blks) {
  if (blks <= 0 || !BlkWrite(dv, buf, c, blks)) return c;
  return 0;
}

I64 ClusRead(CDrv *dv, U8 *buf, I64 c, I64 cnt) { return ClusBlkRead(dv, buf, c, cnt); }
I64 ClusWrite(CDrv *dv, U8 *buf, I64 c, I64 cnt) { return ClusBlkWrite(dv, buf, c, cnt); }

/* ------------------------------------------------------------ the map of the blocks in use */

typedef struct Map {
  CDrv *dv;
  I64 bits, at;                 /* how many; the first bit of what is in b, or -1 */
  U64 b[BLK_SIZE / 8];
} Map;

static void map_open(Map *m, CDrv *dv) {
  m->dv = dv;
  m->bits = dv->drv_offset + dv->size - dv->data_area;
  m->at = -1;
}

static void map_load(Map *m, I64 bit) {
  const I64 at = bit & -(I64)MAP_BITS;
  if (at == m->at) return;
  BlkRead(m->dv, (U8 *)m->b, m->dv->fat1 + at / MAP_BITS, 1);
  m->at = at;
}

/* The first bit from bit on that is val, or m->bits. */
static I64 map_next(Map *m, I64 bit, Bool val) {
  while (bit < m->bits) {
    if (!(bit % MAP_BITS)) poll();
    map_load(m, bit);
    const U64 w = (val ? 0 : ~0ULL) ^ m->b[bit % MAP_BITS / 64], left = w >> bit % 64;
    if (left) {
      bit += __builtin_ctzll(left);
      return bit < m->bits ? bit : m->bits;
    }
    bit = (bit | 63) + 1;
  }
  return m->bits;
}

static void map_set(CDrv *dv, I64 clus, I64 cnt, Bool val) {
  Map m;
  map_open(&m, dv);
  I64 bit = clus - dv->data_area;
  if (cnt <= 0) return;
  if (cnt > m.bits || bit < 0 || bit > m.bits - cnt) throw_(CH8("Drv"));
  while (cnt > 0) {
    map_load(&m, bit);
    do {
      const U64 one = 1ULL << bit % 64;
      if (val) m.b[bit % MAP_BITS / 64] |= one;
      else m.b[bit % MAP_BITS / 64] &= ~one;
      bit++;
    } while (--cnt > 0 && bit % MAP_BITS);
    BlkWrite(dv, (U8 *)m.b, dv->fat1 + m.at / MAP_BITS, 1);
  }
}

/* The free places.
 *
 * TempleOS has a list of them for each drive, which it makes when it first needs
 * one (RedSeaFreeLstBuild).  A file gets the smallest that is large enough, and
 * of several the one that is first in the list.  What is freed is joined only to
 * the first that is next to it: so there can be room for a file that the list
 * has no place for, until DskChg() has it made anew.  All that is the same here.
 * For an ISO.C file it is always made anew.
 *
 * The drive's lock is for this, too.  But a drive can go while it is locked, so
 * each step has a lock of its own. */
typedef struct Place { I64 at, cnt; } Place;
typedef struct Places { Place *v; I64 n, cap; U8 lock; Bool there; } Places;
static Places places[DRVS_NUM];

static Places *places_of(const CDrv *dv) { return &places[drv_slot(dv)]; }

/* What the list says is not true any more. */
void redsea_places_drop(const CDrv *dv) {
  if (drv_slot(dv) >= 0) places_of(dv)->there = FALSE;
}

/* join: to the first that is next to it. */
static void place_add(Places *l, I64 at, I64 cnt, Bool join) {
  Place *more = NULL;
  for (I64 i, cap = 0;;) {
    spin_lock_bit(&l->lock, 0);
    for (i = join ? 0 : l->n; i < l->n && l->v[i].at + l->v[i].cnt != at && at + cnt != l->v[i].at; i++) {}
    if (i < l->n) {
      l->v[i].at = MinI64(l->v[i].at, at);
      l->v[i].cnt += cnt;
    } else {
      if (i == l->cap) {
        if (cap <= i) {              /* somebody else can make it longer meanwhile */
          cap = i ? 2 * i : 64;
          spin_unlock_bit(&l->lock, 0);
          free(more);
          more = need_mem(malloc(cap * sizeof *more));
          continue;
        }
        if (i) memcpy(more, l->v, i * sizeof *more);
        Place *const was = l->v;
        l->v = more;
        l->cap = cap;
        more = was;
      }
      l->v[l->n++] = (Place){at, cnt};
    }
    spin_unlock_bit(&l->lock, 0);
    free(more);
    return;
  }
}

/* cnt blocks, or -1 */
static I64 place_take(Places *l, I64 cnt) {
  I64 best = -1, res = -1;
  spin_lock_bit(&l->lock, 0);
  for (I64 i = 0; i < l->n && (best < 0 || l->v[best].cnt > cnt); i++)
    if (l->v[i].cnt >= cnt && (best < 0 || l->v[i].cnt < l->v[best].cnt)) best = i;
  if (best >= 0) {
    Place *const p = &l->v[best];
    res = p->at;
    p->at += cnt;
    if (!(p->cnt -= cnt)) memmove(p, p + 1, (--l->n - best) * sizeof *p);
  }
  spin_unlock_bit(&l->lock, 0);
  return res;
}

static void places_find(CDrv *dv) {
  Places *const l = places_of(dv);
  Map m;
  spin_lock_bit(&l->lock, 0);
  l->n = 0;
  spin_unlock_bit(&l->lock, 0);
  map_open(&m, dv);
  for (I64 end, bit = 0; (bit = map_next(&m, bit, FALSE)) < m.bits; bit = end) {
    end = map_next(&m, bit, TRUE);
    place_add(l, dv->data_area + bit, end - bit, FALSE);
  }
  l->there = TRUE;
}

/* RedSeaAllocClus: cnt blocks in one piece. */
static I64 clus_alloc(CDrv *dv, I64 cnt) {
  Places *const l = places_of(dv);
  if (!l->there || !is_ram(dv->bd)) places_find(dv);
  const I64 clus = place_take(l, cnt);
  if (clus < 0) throw_(CH8("Drv"));
  map_set(dv, clus, cnt, TRUE);
  return clus;
}

/* RedSeaFreeClus */
static void clus_free(CDrv *dv, I64 clus, I64 cnt) {
  Places *const l = places_of(dv);
  if (cnt <= 0) return;
  if (!l->there && is_ram(dv->bd)) places_find(dv);
  map_set(dv, clus, cnt, FALSE);
  if (!l->there) return;
  l->there = FALSE;                              /* without memory for this one it is made anew */
  place_add(l, clus, cnt, TRUE);
  l->there = TRUE;
}

I64 ClusAlloc(CDrv *dv, I64 c, I64 cnt, Bool contiguous) {
  volatile I64 res = c;
  if (cnt > 0 && blk_dev(dv)) CHANGES(dv, res = clus_alloc(dv, cnt));
  return res;
}

void RedSeaFreeClus(CDrv *dv, I64 c, I64 cnt) {
  if (c && blk_dev(dv)) CHANGES(dv, clus_free(dv, c, cnt));
}

/* ------------------------------------------------------------ directories */

typedef struct Walk {
  CDrv *dv;
  I64 clus, blks, i;            /* where the directory is; the entry that dir_next() gave */
  RsEntry e[ENTRIES];           /* the block with that one */
} Walk;

static void dir_open(Walk *d, CDrv *dv, I64 clus) {
  if (!clus) throw_(CH8("Drv"));                 /* dir_clus() found none */
  d->dv = dv;
  d->clus = clus;
  d->blks = 1;
  d->i = -1;
}

/* The next entry, or NULL.  The first gives its size. */
static RsEntry *dir_next(Walk *d) {
  const I64 i = ++d->i;
  RsEntry *e = &d->e[i % ENTRIES];
  if (e == d->e) {
    if (i / ENTRIES >= d->blks) return NULL;
    BlkRead(d->dv, (U8 *)d->e, d->clus + i / ENTRIES, 1);
    if (!i) d->blks = blks_of(e->size);
  }
  e->name[CDIR_FILENAME_LEN - 1] = 0;
  return *e->name ? e : NULL;
}

/* The block with the entry that dir_next() gave, or where it found none. */
static void dir_put(Walk *d) { BlkWrite(d->dv, (U8 *)d->e, d->clus + d->i / ENTRIES, 1); }

/* A directory has its own name in its first entry; there it is called "." */
static void dir_self(Walk *d) {
  if (!d->i) strcpy((char *)d->e->name, ".");
}

static Bool entry_find(CDrv *dv, I64 clus, const U8 *name, RsEntry *res, I64 fuf_flags) {
  Walk d;
  RsEntry *e;
  for (dir_open(&d, dv, clus); (e = dir_next(&d));) {
    poll();
    dir_self(&d);
    if (e->attr & RS_ATTR_DELETED || fuf_flags & (e->attr & RS_ATTR_DIR ? FUF_JUST_FILES : FUF_JUST_DIRS)) continue;
    if (strcmp((char *)name, (char *)e->name)) continue;
    *res = *e;
    return TRUE;
  }
  return FALSE;
}

/* The next name of a path, "a/b": what comes after it, or NULL if there is
 * none that long. */
static const U8 *path_name(const U8 *p, U8 name[CDIR_FILENAME_LEN]) {
  while (*p == '/') p++;
  const size_t n = strcspn((char *)p, "/");
  if (n >= CDIR_FILENAME_LEN) return NULL;
  memcpy(name, p, n);
  name[n] = 0;
  return p + n;
}

/* The block where the directory is; 0: there is none.  *_up: the one that it is in. */
static I64 dir_look(CDrv *dv, const U8 *dirname, I64 *_up) {
  I64 clus = dv->root_clus, up = clus;
  U8 name[CDIR_FILENAME_LEN];
  RsEntry e;
  for (const U8 *p = dirname;; clus = e.clus) {
    if (!(p = path_name(p, name))) return 0;
    if (!*name) break;
    up = clus;
    if (!entry_find(dv, clus, name, &e, FUF_JUST_DIRS)) return 0;
  }
  if (_up) *_up = up;
  return clus;
}

/* The same, or with parent the one that it is in; and it says so if there is none. */
static I64 dir_clus(CDrv *dv, const U8 *dirname, Bool parent) {
  I64 up;
  const I64 clus = dir_look(dv, dirname, &up);
  if (!clus) PrintErr((U8 *)"File not found: \"%s\".\n", (I64)dirname);
  return clus && parent ? up : clus;
}

I64 rs_dir_clus(CDrv *dv, const U8 *dirname, Bool parent) {
  volatile I64 res = 0;
  LOCKED(dv, res = dir_clus(dv, dirname, parent));
  return res;
}

static I64 dir_read(CDrv *dv, const U8 *dirname, char **_entries, I64 *_n) {
  Walk d;
  RsEntry *e;
  *_n = 0;
  for (dir_open(&d, dv, dir_clus(dv, dirname, FALSE)); (e = dir_next(&d));) {
    poll();
    if (!d.i) {
      if (d.blks > dv->size) throw_(CH8("Drv"));
      *_entries = need_mem(malloc((d.blks + 1) << BLK_SIZE_BITS));
    }
    if (e->attr & RS_ATTR_DELETED) continue;
    dir_self(&d);
    memcpy(*_entries + (*_n)++ * CDIR_SIZE, e, CDIR_SIZE);
  }
  return d.blks;
}

/* For FilesFind(): the entries of a directory, *_n of them, each as in a
 * CDirEntry from attr on.  *_entries, from malloc(), may also be there when it
 * throws.  The directory has so many blocks. */
I64 rs_dir_read(CDrv *dv, const U8 *dirname, char **_entries, I64 *_n) {
  volatile I64 res = 0;
  LOCKED(dv, res = dir_read(dv, dirname, _entries, _n));
  return res;
}

Bool rs_file_find(CDrv *dv, const U8 *cur_dir, const U8 *name, CDirEntry *res, I64 fuf_flags) {
  U8 dname[CDIR_FILENAME_LEN];
  RsEntry e;
  volatile Bool found = FALSE;
  memset(res, 0, sizeof *res);
  if (!CFileNameTo(dname, name)) {
    PrintErr((U8 *)"Invalid FileName: \"%s\".\n", (I64)name);
    return FALSE;
  }
  LOCKED(dv, found = entry_find(dv, dir_clus(dv, cur_dir, FALSE), dname, &e, fuf_flags));
  if (found) memcpy(&res->attr, &e, CDIR_SIZE);
  return found;
}

Bool rs_cd(CDrv *dv, const U8 *cur_dir, const U8 *name) {
  CDirEntry de;
  if (rs_file_find(dv, cur_dir, name, &de, FUF_JUST_DIRS)) return TRUE;
  PrintErr((U8 *)"File not found: \"%s\".\n", (I64)name);
  return FALSE;
}

/* Is there this directory?  That takes one walk, and rs_cd() one for each name of the path. */
Bool rs_is_dir(CDrv *dv, const U8 *dirname) {
  volatile Bool res = FALSE;
  LOCKED(dv, res = dir_look(dv, dirname, NULL) != 0);
  return res;
}

static void entry_put(CDrv *dv, const U8 *cur_dir, const RsEntry *new, Bool free_old);

/* The directory in d, whose last block is there with a new entry, has no room for
 * another one: it moves to where there is a block more. */
static I64 dir_move(Walk *d) {
  CDrv *const dv = d->dv;
  volatile I64 to = 0;
  U8 b[BLK_SIZE];
  clus_free(dv, d->clus, d->blks);
  KTRY {
    to = clus_alloc(dv, d->blks + 1);
  } KCATCH {                                     /* TempleOS leaves them free, for the next file */
    redsea_places_drop(dv);
    map_set(dv, d->clus, d->blks, TRUE);
    rethrow();
  } KEND
  for (I64 i = 0; i <= d->blks; i++) {           /* where the two overlap, the new one is lower */
    if (i == d->i / ENTRIES) memcpy(b, d->e, BLK_SIZE);
    else if (i < d->blks) BlkRead(dv, b, d->clus + i, 1);
    else memset(b, 0, BLK_SIZE);
    if (!i) {
      ((RsEntry *)b)->clus = to;
      ((RsEntry *)b)->size = (d->blks + 1) << BLK_SIZE_BITS;
    }
    BlkWrite(dv, b, to + i, 1);
  }
  return to;
}

static void dir_grow(Walk *d, const U8 *cur_dir) {
  CDrv *const dv = d->dv;
  if (d->clus == dv->root_clus) {
    U8 b[BLK_SIZE];
    const I64 to = dir_move(d);
    BlkRead(dv, b, dv->drv_offset, 1);
    ((CRedSeaBoot *)b)->root_clus = to;
    BlkWrite(dv, b, dv->drv_offset, 1);
    dv->root_clus = to;
    return;
  }
  U8 name[CDIR_FILENAME_LEN];
  U8 *const parent = StrNew(cur_dir, NULL), *const sl = StrLastOcc(parent, (U8 *)"/");
  KTRY {
    RsEntry e;
    if (!sl || !path_name(sl, name)) throw_(CH8("Drv"));
    *sl = 0;
    if (!entry_find(dv, dir_clus(dv, parent, FALSE), name, &e, FUF_JUST_DIRS)) throw_(CH8("Drv"));
    e.clus = dir_move(d);
    e.size = (d->blks + 1) << BLK_SIZE_BITS;
    entry_put(dv, parent, &e, FALSE);
  } KCATCH {
    Free(parent);
    rethrow();
  } KEND
  Free(parent);
}

/* RedSeaDirNew: the entry goes where one was deleted, or to the end, and one of
 * the same name goes.  free_old: with its blocks. */
static void entry_put(CDrv *dv, const U8 *cur_dir, const RsEntry *new, Bool free_old) {
  STK_MORE(void, entry_put, (I64)dv, (I64)cur_dir, (I64)new, free_old);
  Walk d;
  RsEntry *e;
  Bool written = FALSE;
  dir_open(&d, dv, dir_clus(dv, cur_dir, FALSE));
  dir_next(&d);                                  /* its own */
  while ((e = dir_next(&d))) {
    if (e->attr & RS_ATTR_DELETED) {
      if (written) continue;
      *e = *new;
      e->attr |= RS_ATTR_CONTIGUOUS;
      written = TRUE;
      dir_put(&d);
    } else if (!strcmp((char *)new->name, (char *)e->name)) {
      if (free_old) clus_free(dv, e->clus, blks_of(e->size));
      if (written) e->attr |= RS_ATTR_DELETED;
      else {
        *e = *new;
        e->attr |= RS_ATTR_CONTIGUOUS;
      }
      dir_put(&d);
      return;
    }
  }
  if (d.i / ENTRIES >= d.blks) throw_(CH8("Drv"));       /* no end: that is no directory */
  if (!written) {
    e = &d.e[d.i % ENTRIES];
    *e = *new;
    e->attr |= RS_ATTR_CONTIGUOUS;
  }
  if (d.i + 1 < d.blks * ENTRIES) dir_put(&d);
  else dir_grow(&d, cur_dir);
}

Bool rs_dir_new(CDrv *dv, const U8 *cur_dir, CDirEntry *de, Bool free_old) {
  CHANGES(dv, entry_put(dv, cur_dir, (RsEntry *)&de->attr, free_old));
  return TRUE;
}

/* ------------------------------------------------------------ files */

static U8 *file_read(CDrv *dv, const U8 *cur_dir, const U8 *name, I64 *_size, I64 *_attr) {
  CDirEntry de;
  if (!rs_file_find(dv, cur_dir, name, &de, FUF_JUST_FILES)) return NULL;
  const I64 blks = blks_of(de.size);
  if (de.size < 0) throw_(CH8("Drv"));
  if (blks) blks_chk(dv, de.clus, blks);
  U8 *const buf = MAlloc((blks << BLK_SIZE_BITS) + 1, NULL);
  KTRY {
    BlkRead(dv, buf, de.clus, blks);
  } KCATCH {
    Free(buf);
    rethrow();
  } KEND
  buf[de.size] = 0;
  *_size = de.size;
  *_attr = FileAttr(de.name, de.attr);
  return buf;
}

U8 *rs_file_read(CDrv *dv, const U8 *cur_dir, const U8 *name, I64 *_size, I64 *_attr) {
  U8 *volatile res = NULL;
  LOCKED(dv, res = file_read(dv, cur_dir, name, _size, _attr));
  return res;
}

static I64 files_del(CDrv *dv, const U8 *cur_dir, const U8 *mask, I64 fuf_flags, Bool del_dir, Bool print_msg) {
  Walk d;
  RsEntry *e;
  I64 res = 0;
  for (dir_open(&d, dv, dir_clus(dv, cur_dir, FALSE)); (e = dir_next(&d));) {
    const Bool dir = !!(e->attr & RS_ATTR_DIR);
    poll();
    dir_self(&d);
    if (e->attr & RS_ATTR_DELETED || *e->name == '.' || (dir && !del_dir) || !FilesFindMatch(e->name, mask, fuf_flags))
      continue;
    if (!dir) res++;
    if (print_msg) Print((U8 *)"Del %s\n", (I64)e->name);
    e->attr |= RS_ATTR_DELETED;
    dir_put(&d);
    clus_free(dv, e->clus, blks_of(e->size));
  }
  return res;
}

I64 rs_files_del(CDrv *dv, const U8 *cur_dir, const U8 *mask, I64 fuf_flags, Bool del_dir, Bool print_msg) {
  volatile I64 res = 0;
  CHANGES(dv, res = files_del(dv, cur_dir, mask, fuf_flags, del_dir, print_msg));
  return res;
}

/* Blocks for a new file, and its entry. */
static void file_room(CDrv *dv, const U8 *cur_dir, RsEntry *e) {
  e->clus = e->size > 0 ? clus_alloc(dv, blks_of(e->size)) : INVALID_CLUS;
  KTRY {
    entry_put(dv, cur_dir, e, TRUE);
  } KCATCH {                                     /* there is no room for the directory */
    clus_free(dv, e->clus, blks_of(e->size));
    rethrow();
  } KEND
}

/* FOpen(name,"w",cnt) */
void rs_file_room(CDrv *dv, const U8 *cur_dir, CDirEntry *de) { CHANGES(dv, file_room(dv, cur_dir, (RsEntry *)&de->attr)); }

static Bool name_chk(const U8 *name) {
  if (FileNameChk(name)) return TRUE;
  PrintErr((U8 *)"Invalid FileName: \"%s\".\n", (I64)name);
  return FALSE;
}

/* buf NULL: with zeros.  The first block, or INVALID_CLUS for an empty file. */
static I64 file_write(CDrv *dv, const U8 *cur_dir, const U8 *name, const U8 *buf, I64 size, I64 cdt, I64 attr) {
  RsEntry e = {.attr = attr, .size = size, .datetime = cdt};
  U8 last[BLK_SIZE] = {0};
  strcpy((char *)e.name, (char *)name);
  files_del(dv, cur_dir, e.name, 0, FALSE, FALSE);
  file_room(dv, cur_dir, &e);
  const I64 whole = size >> BLK_SIZE_BITS, rest = size & (BLK_SIZE - 1);
  if (!buf) {
    BlkWriteZero(dv, e.clus, blks_of(size));
    return e.clus;
  }
  BlkWrite(dv, (U8 *)buf, e.clus, whole);
  if (rest) {
    memcpy(last, buf + (whole << BLK_SIZE_BITS), rest);
    BlkWrite(dv, last, e.clus + whole, 1);
  }
  return e.clus;
}

I64 rs_file_write(CDrv *dv, const U8 *cur_dir, const U8 *name, const U8 *buf, I64 size, I64 cdt, I64 attr) {
  volatile I64 res = 0;
  if (name_chk(name)) CHANGES(dv, res = file_write(dv, cur_dir, name, buf, size, cdt, attr));
  return res;
}

/* The two entries that a new directory has. */
static void dir_first(CDrv *dv, const U8 *name, I64 clus, I64 size, I64 up) {
  RsEntry e[ENTRIES] = {0};
  e[0].attr = e[1].attr = RS_ATTR_DIR | RS_ATTR_CONTIGUOUS;
  e[0].datetime = e[1].datetime = Now();
  strcpy((char *)e[0].name, (char *)name);
  strcpy((char *)e[1].name, "..");
  e[0].clus = clus;
  e[0].size = size;
  e[1].clus = up;
  BlkWrite(dv, (U8 *)e, clus, 1);
}

static void dir_make(CDrv *dv, const U8 *cur_dir, const U8 *name, I64 entry_cnt) {
  if (entry_cnt < 0 || entry_cnt > dv->size * ENTRIES) throw_(CH8("Drv"));
  const I64 up = dir_clus(dv, cur_dir, FALSE), size = blks_of((entry_cnt + 3) * CDIR_SIZE) << BLK_SIZE_BITS;
  const I64 clus = file_write(dv, cur_dir, name, NULL, size, Now(), RS_ATTR_DIR);
  dir_first(dv, name, clus, size, up);
}

/* entry_cnt: it gets room for so many. */
Bool rs_mkdir(CDrv *dv, const U8 *cur_dir, const U8 *name, I64 entry_cnt) {
  if (!name_chk(name)) return FALSE;
  CHANGES(dv, dir_make(dv, cur_dir, name, entry_cnt));
  return TRUE;
}

/* ------------------------------------------------------------ the file system (RedSeaValidate, -Init, -Fmt) */

static Bool boot_read(CDrv *dv, CRedSeaBoot *br) {
  BlkRead(dv, (U8 *)br, dv->drv_offset, 1);
  return br->signature == MBR_PT_REDSEA && br->signature2 == 0xAA55;
}

/* FALSE: there is none.  It can't be larger than the drive, and has a map for
 * all of it: a search in that has an end. */
static Bool fs_init(CDrv *dv) {
  CRedSeaBoot br;
  if (!boot_read(dv, &br) || br.sects < 0 || br.sects > dv->bd->max_blk + 1 - dv->drv_offset) return FALSE;
  if (br.bitmap_sects < (br.sects + MAP_BITS - 1) / MAP_BITS || br.bitmap_sects > br.sects) return FALSE;
  redsea_places_drop(dv);
  dv->fs_type = FSt_REDSEA;
  dv->spc = 1;
  dv->size = br.sects;
  dv->data_area = dv->drv_offset + br.bitmap_sects;
  dv->root_clus = br.root_clus;
  dv->fat1 = dv->fat2 = dv->drv_offset + 1;
  return TRUE;
}

static void fs_new(CDrv *dv, Bool quick) {
  CRedSeaBoot br = {0};
  const I64 n = (dv->size + MAP_BITS - 1) / MAP_BITS;
  I64 blks = dv->bd->init_root_dir_blks;
  if (blks < 1) blks = 1;
  BlkWriteZero(dv, dv->drv_offset, quick ? n + 1 : dv->size);
  br.signature = MBR_PT_REDSEA;
  br.signature2 = 0xAA55;
  br.drv_offset = dv->drv_offset;
  br.sects = dv->size;
  br.bitmap_sects = n;
  br.unique_id = GetTSC() ^ Now();
  BlkWrite(dv, (U8 *)&br, dv->drv_offset, 1);
  fs_init(dv);
  clus_alloc(dv, 1);                             /* the last block of the map */
  br.root_clus = clus_alloc(dv, blks);
  BlkWrite(dv, (U8 *)&br, dv->drv_offset, 1);
  BlkWriteZero(dv, br.root_clus, blks);
  dir_first(dv, (U8 *)".", br.root_clus, blks << BLK_SIZE_BITS, br.root_clus);
  fs_init(dv);
}

/* ------------------------------------------------------------ RAM disks (DskBlkDev) */

/* What it had for a disk goes back to the host. */
static void ram_drop(const CBlkDev *bd) {
  const I64 i = blkdev_slot(bd);
  U8 *const mem = i < 0 ? NULL : __atomic_exchange_n(&ram_mem[i].mem, NULL, __ATOMIC_ACQ_REL);
  if (mem) disk_mem_del(mem, ram_mem[i].size);
}

/* The disk's memory: where the program says, or some that it gets here. */
static void ram_get(CDrv *dv) {
  CBlkDev *const bd = dv->bd;
  const I64 blks = bd->max_blk + 1, i = blkdev_slot(bd);
  if (bd->drv_offset < 0 || blks <= bd->drv_offset) throw_(CH8("Drv"));
  if (!bd->RAM_dsk) {
    const I64 size = MinI64(blks, BLKS_MOST) << BLK_SIZE_BITS;
    U8 *const mem = disk_mem_new(size);
    ram_drop(bd);
    ram_mem[i].size = size;
    __atomic_store_n(&ram_mem[i].mem, mem, __ATOMIC_RELEASE);
    bd->RAM_dsk = mem;
  }
  dv->fs_type = FSt_REDSEA;
  dv->size = blks - bd->drv_offset;
  bd->flags |= BDF_INITIALIZED;
}

/* BlkDevInit: when somebody first uses the disk, and again after a task has
 * ended that had it locked.  Memory that has a file system keeps it.  FALSE:
 * what is there says that it is one, and can't be.  The drive is locked. */
static Bool ram_init(CDrv *dv) {
  CBlkDev *const bd = dv->bd;
  volatile Bool ok = TRUE;
  if (!is_ram(bd)) throw_(CH8("BlkDev"));
  if (bd->flags & BDF_INITIALIZED) return TRUE;
  ram_get(dv);
  KTRY {
    CRedSeaBoot br;
    if (boot_read(dv, &br)) ok = fs_init(dv);
    else fs_new(dv, TRUE);
  } KCATCH {
    bd->flags &= ~BDF_INITIALIZED;
    rethrow();
  } KEND
  if (!ok) bd->flags &= ~BDF_INITIALIZED;
  return ok;
}

/* For Drv(). */
void redsea_ready(CDrv *dv) {
  if (has_blks(dv) && is_ram(dv->bd) && !(dv->bd->flags & BDF_INITIALIZED))
    LOCKED(dv, if (!ram_init(dv)) throw_(CH8("Drv")));
}

/* For DskChg(): somebody has put something else on the disk. */
void redsea_changed(CDrv *dv) {
  redsea_places_drop(dv);
  if (has_blks(dv) && is_ram(dv->bd)) LOCKED(dv, (void)fs_init(dv));
}

/* A whole format: it is as large as it was made, whatever a program wrote there. */
static void ram_fmt(CDrv *dv, Bool quick) {
  ram_get(dv);
  fs_new(dv, quick);
}

void Fmt(I64 drv_let, Bool quick, Bool confirm, I64 type) {
  CDrv *dv = Let2Drv(drv_let, TRUE);
  if (confirm && !AreYouSure()) return;          /* asked first, as on TempleOS */
  DrvChk(dv, TRUE);
  if (!has_blks(dv)) {
    PrintErr((U8 *)"%C: is a host folder: it can't be formatted.\n", (I64)Drv2Let(dv));
    return;
  }
  if (type == FSt_FAT32) Print((U8 *)"Using RedSea File System.\n");
  else if (type != FSt_REDSEA) {
    PrintErr((U8 *)"File System Not Supported\n");
    return;
  }
  CHANGES(dv, is_ram(dv->bd) ? ram_fmt(dv, quick) : fs_new(dv, quick));
  Drv(drv_let);
}

/* ------------------------------------------------------------ ISO.C files */

#ifndef TOSRUN_RT
static void image_close(const CBlkDev *bd) {
  const I64 i = blkdev_slot(bd);
  if (!is_image(bd)) return;
  if (images[i].fd1) close(images[i].fd1 - 1);
  memset(&images[i], 0, sizeof images[i]);
}

/* The file abs is on a RAM disk, and in one piece there. */
static Bool image_open_ram(CBlkDev *bd, const U8 *abs, CDrv *on) {
  const I64 slot = blkdev_slot(bd);
  CDirEntry de;
  if (bd->type == BDT_ISO_FILE_WRITE) {
    CFile *f = FOpen(abs, (U8 *)"wc", bd->max_blk + 1);
    if (!f) return FALSE;
    de.clus = f->de.clus;
    FClose(f);
  } else {
    if (!FileFind(abs, &de, FUF_JUST_FILES)) return FALSE;
    Free(de.full_name);
    bd->max_blk = (de.size >> BLK_SIZE_BITS) - 1;
  }
  images[slot].clus = de.clus;
  images[slot].on = on;
  return TRUE;
}

/* The file of a new drive.  To write one, it is new, too. */
static Bool image_open(CBlkDev *bd) {
  const Bool write = bd->type == BDT_ISO_FILE_WRITE;
  const I64 slot = blkdev_slot(bd);
  struct stat st;
  image_close(bd);
  if (write) {
    if (!bd->file_dsk_name) {
      char name[] = "C:/DrvQ.ISO.C";
      name[0] = blkdev.boot_drv_let;
      name[6] = bd->first_drv_let;
      bd->file_dsk_name = AStrNew((U8 *)name);
    }
    if (bd->max_blk < 7) bd->max_blk = 7;
  }
  if (!bd->file_dsk_name) return FALSE;
  U8 *const abs = FileNameAbs(bd->file_dsk_name, 0);
  CDrv *const on = Let2Drv(*abs, FALSE);
  if (is_redsea(on) && is_ram(on->bd)) {
    const Bool ok = image_open_ram(bd, abs, on);
    Free(abs);
    return ok;
  }
  U8 *const path = host_names_ok(abs) ? host_path(abs) : NULL;
  Free(abs);
  if (!path) return FALSE;
  const int fd = open((char *)path, (write ? O_RDWR | O_CREAT : O_RDONLY) | O_NONBLOCK | O_CLOEXEC, 0666);
  Free(path);
  if (fd < 0) return FALSE;
  if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (write && ftruncate(fd, 0)) ||
      (write && ftruncate(fd, (bd->max_blk + 1) << BLK_SIZE_BITS))) {
    close(fd);
    return FALSE;
  }
  if (!write) bd->max_blk = (st.st_size >> BLK_SIZE_BITS) - 1;
  images[slot].fd1 = fd + 1;
  return TRUE;
}

/* BlkDevInit */
static Bool image_init(CBlkDev *bd, CDrv *dv) {
  if (!image_open(bd)) return FALSE;
  dv->size = bd->max_blk + 1 - bd->drv_offset;
  bd->flags |= BDF_INITIALIZED;
  if (bd->type == BDT_ISO_FILE_WRITE) {
    fs_new(dv, TRUE);
    k_call_ext_str((U8 *)"RedSeaISO9660", 2, (I64[]){(I64)bd->file_dsk_name, bd->first_drv_let});
    return TRUE;
  }
  if (bd->max_blk >= bd->drv_offset && fs_init(dv)) return TRUE;
  PrintErr((U8 *)"Not RedSea\n");
  return FALSE;
}
#else
#define image_close(bd) ((void)0)
#endif

/* ------------------------------------------------------------ drives come and go (DskAddDev) */

/* What a block device has goes with it. */
void redsea_dev_del(const CBlkDev *bd) {
  image_close(bd);
  ram_drop(bd);
}

/* The drive is there whatever the memory has.  When that says it is a larger
 * disk than this one, all that can be done with the drive is Fmt(). */
static void ram_add(CDrv *dv) {
  volatile Bool ok = FALSE;
  LOCKED(dv, ok = ram_init(dv));
  if (!ok) PrintErr((U8 *)"What is at 0x%X is not a disk of 0x%X blocks: %C: needs Fmt().\n",
                    (I64)dv->bd->RAM_dsk, dv->bd->max_blk + 1, (I64)dv->drv_let);
}

I64 BlkDevAdd(CBlkDev *bd, I64 prt_num, Bool whole_drv, Bool make_free) {
  volatile Bool ok = TRUE;
  const Bool ram = is_ram(bd);
#ifndef TOSRUN_RT
  if (blkdev_slot(bd) < 0 || !(ram || bd->type == BDT_ISO_FILE_READ || bd->type == BDT_ISO_FILE_WRITE)) return 0;
#else
  if (!ram) return 0;
#endif
  if (ram && bd->RAM_dsk && !ram_there(bd->RAM_dsk, (U64)ClampI64(bd->max_blk + 1, 1, BLKS_MOST) << BLK_SIZE_BITS, TRUE)) {
    PrintErr((U8 *)"There is no memory for a disk of 0x%X blocks at 0x%X.\n", bd->max_blk + 1, (I64)bd->RAM_dsk);
    BlkDevDel(bd);
    return 0;
  }
  const U8 drv_let = make_free ? bd->first_drv_let : DrvNextFreeLet(bd->first_drv_let);
  CDrv *const was = drv_in_slot(Let2Let(drv_let));        /* TempleOS never gives back the memory of that */
  if (ram && was && was->bd != bd && is_ram(was->bd)) BlkDevDel(was->bd);
  CDrv *const dv = DrvMakeFreeSlot(drv_let);
  bd->bd_signature = BD_SIGNATURE_VAL;
  dv->bd = bd;
  dv->drv_offset = bd->drv_offset;
  dv->fs_type = FSt_REDSEA;
  dv->dv_signature = DRV_SIGNATURE_VAL;
  blkdev.let_to_drv[dv->drv_let - 'A'] = dv;
  KTRY {
#ifndef TOSRUN_RT
    if (!ram) ok = image_init(bd, dv);
    else
#endif
      ram_add(dv);
  } KCATCH {
    BlkDevDel(bd);
    rethrow();
  } KEND
  if (!ok) BlkDevDel(bd);
  return ok;
}

/* A RAM disk as Mount() makes it. */
void ram_drv_mount(U8 drv_let, I64 blks) {
  CBlkDev *const bd = BlkDevNextFreeSlot(drv_let, BDT_RAM);
  bd->max_blk = blks - 1;
  bd->drv_offset = (19 << 2) + (DVD_BLK_SIZE * 2 + DVD_BOOT_LOADER_SIZE) / BLK_SIZE;
  BlkDevAdd(bd, 0, TRUE, TRUE);
}
