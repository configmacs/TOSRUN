/* libc.c --- the C library of the programs that tosrun -o makes.
 *
 * They run on any x86-64 Linux, whatever C library it has, or none: this
 * is the part of one that TOSRUN's kernel uses, straight on system calls.
 * The code around it is compiled with the host's headers, so these
 * functions have their types; what is inside a FILE, a DIR or a mutex is
 * of no concern to anybody else.  thread.c and math.c have the rest. */
#include "libc.h"
#include <dirent.h>
#include <elf.h>
#include <emmintrin.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/auxv.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#undef memchr                      /* new headers have macros that keep a const */
#undef strchr
#undef strrchr
#undef strstr

/* ------------------------------------------------------------ system calls */

static __thread int err;
int *__errno_location(void) { return &err; }

/* A call's result, or -1 with errno. */
long rt_ret(long r) {
  if ((unsigned long)r < -4095UL) return r;
  err = (int)-r;
  return -1;
}

long syscall(long n, ...) {
  va_list ap;
  va_start(ap, n);
  long a = va_arg(ap, long), b = va_arg(ap, long), c = va_arg(ap, long), d = va_arg(ap, long), e = va_arg(ap, long),
       f = va_arg(ap, long);
  va_end(ap);
  return rt_ret(SYS(n, a, b, c, d, e, f));
}

ssize_t read(int fd, void *p, size_t n) { return rt_ret(SYS(SYS_read, fd, p, n)); }
ssize_t write(int fd, const void *p, size_t n) { return rt_ret(SYS(SYS_write, fd, p, n)); }
ssize_t pread(int fd, void *p, size_t n, off_t at) { return rt_ret(SYS(SYS_pread64, fd, p, n, at)); }
ssize_t pwrite(int fd, const void *p, size_t n, off_t at) { return rt_ret(SYS(SYS_pwrite64, fd, p, n, at)); }
off_t lseek(int fd, off_t at, int how) { return rt_ret(SYS(SYS_lseek, fd, at, how)); }
int close(int fd) { return (int)rt_ret(SYS(SYS_close, fd)); }
int open(const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  int mode = va_arg(ap, int);
  va_end(ap);
  return (int)rt_ret(SYS(SYS_open, path, flags | O_CLOEXEC, mode));
}
int openat(int dir, const char *path, int flags, ...) {     /* not to make a file */
  return (int)rt_ret(SYS(SYS_openat, dir, path, flags | O_CLOEXEC, 0));
}
int access(const char *path, int how) { return (int)rt_ret(SYS(SYS_access, path, how)); }
int mkdir(const char *path, mode_t mode) { return (int)rt_ret(SYS(SYS_mkdir, path, mode)); }
int rmdir(const char *path) { return (int)rt_ret(SYS(SYS_rmdir, path)); }
int unlink(const char *path) { return (int)rt_ret(SYS(SYS_unlink, path)); }
int remove(const char *path) { return unlink(path) ? rmdir(path) : 0; }
int unlinkat(int dir, const char *path, int flags) { return (int)rt_ret(SYS(SYS_unlinkat, dir, path, flags)); }
int renameat(int from_dir, const char *from, int to_dir, const char *to) {
  return (int)rt_ret(SYS(SYS_renameat, from_dir, from, to_dir, to));
}
int truncate(const char *path, off_t n) { return (int)rt_ret(SYS(SYS_truncate, path, n)); }
int fallocate(int fd, int mode, off_t at, off_t n) { return (int)rt_ret(SYS(SYS_fallocate, fd, mode, at, n)); }
int ftruncate(int fd, off_t n) { return (int)rt_ret(SYS(SYS_ftruncate, fd, n)); }
int stat(const char *path, struct stat *st) { return (int)rt_ret(SYS(SYS_stat, path, st)); }
int flock(int fd, int op) { return (int)rt_ret(SYS(SYS_flock, fd, op)); }
int rename(const char *from, const char *to) { return (int)rt_ret(SYS(SYS_rename, from, to)); }
int lstat(const char *path, struct stat *st) { return (int)rt_ret(SYS(SYS_lstat, path, st)); }
int fstat(int fd, struct stat *st) { return (int)rt_ret(SYS(SYS_fstat, fd, st)); }
int utimensat(int dir, const char *path, const struct timespec ts[2], int flags) {
  return (int)rt_ret(SYS(SYS_utimensat, dir, path, ts, flags));
}
char *getcwd(char *buf, size_t n) { return rt_ret(SYS(SYS_getcwd, buf, n)) < 0 ? NULL : buf; }
void *mmap(void *at, size_t n, int prot, int flags, int fd, off_t off) {
  return (void *)rt_ret(SYS(SYS_mmap, at, n, prot, flags, fd, off));
}
int ioctl(int fd, unsigned long what, ...) {
  va_list ap;
  va_start(ap, what);
  long arg = va_arg(ap, long);
  va_end(ap);
  return (int)rt_ret(SYS(SYS_ioctl, fd, what, arg));
}
int socket(int family, int type, int proto) { return (int)rt_ret(SYS(SYS_socket, family, type, proto)); }
int socketpair(int family, int type, int proto, int fds[2]) { return (int)rt_ret(SYS(SYS_socketpair, family, type, proto, fds)); }
int setsockopt(int fd, int level, int what, const void *v, socklen_t n) { return (int)rt_ret(SYS(SYS_setsockopt, fd, level, what, v, n)); }
ssize_t send(int fd, const void *p, size_t n, int flags) { return rt_ret(SYS(SYS_sendto, fd, p, n, flags)); }
int connect(int fd, const struct sockaddr *to, socklen_t n) { return (int)rt_ret(SYS(SYS_connect, fd, to, n)); }
int poll(struct pollfd *p, nfds_t n, int ms) { return (int)rt_ret(SYS(SYS_poll, p, n, ms)); }
int eventfd(unsigned n, int flags) { return (int)rt_ret(SYS(SYS_eventfd2, n, flags)); }
int memfd_create(const char *name, unsigned flags) { return (int)rt_ret(SYS(SYS_memfd_create, name, flags)); }
int pipe2(int fds[2], int flags) { return (int)rt_ret(SYS(SYS_pipe2, fds, flags)); }
int dup2(int from, int to) { return (int)rt_ret(SYS(SYS_dup2, from, to)); }
int execve(const char *path, char *const *argv, char *const *env) { return (int)rt_ret(SYS(SYS_execve, path, argv, env)); }
pid_t fork(void) { return (pid_t)rt_ret(SYS(SYS_fork)); }
int uname(struct utsname *u) { return (int)rt_ret(SYS(SYS_uname, u)); }
int shmget(key_t key, size_t n, int flags) { return (int)rt_ret(SYS(SYS_shmget, key, n, flags)); }
void *shmat(int id, const void *at, int flags) { return (void *)rt_ret(SYS(SYS_shmat, id, at, flags)); }
int shmdt(const void *p) { return (int)rt_ret(SYS(SYS_shmdt, p)); }
int shmctl(int id, int what, struct shmid_ds *d) { return (int)rt_ret(SYS(SYS_shmctl, id, what, d)); }
int fcntl(int fd, int what, ...) {     /* with an integer */
  va_list ap;
  va_start(ap, what);
  const long v = va_arg(ap, long);
  va_end(ap);
  return (int)rt_ret(SYS(SYS_fcntl, fd, what, v));
}
int getrlimit(int what, void *l) { return (int)rt_ret(SYS(SYS_prlimit64, 0, what, NULL, l)); }
int setrlimit(int what, const void *l) { return (int)rt_ret(SYS(SYS_prlimit64, 0, what, l, NULL)); }
int munmap(void *p, size_t n) { return (int)rt_ret(SYS(SYS_munmap, p, n)); }
int mprotect(void *p, size_t n, int prot) { return (int)rt_ret(SYS(SYS_mprotect, p, n, prot)); }
int madvise(void *p, size_t n, int how) { return (int)rt_ret(SYS(SYS_madvise, p, n, how)); }
int msync(void *p, size_t n, int how) { return (int)rt_ret(SYS(SYS_msync, p, n, how)); }

/* The kernel maps a small library into each program.  The clock in there
 * is five times as fast as a system call. */
const long *rt_aux;
typedef int (*ClockFun)(clockid_t, struct timespec *);
static int clock_slow(clockid_t c, struct timespec *ts) { return (int)SYS(SYS_clock_gettime, c, ts); }
static ClockFun clock_find(void) {
  const char *base = NULL, *load = NULL, *names = NULL, *at;
  const Elf64_Dyn *d = NULL;
  const Elf64_Sym *s = NULL;
  size_t size = 0;
  for (const long *a = rt_aux; *a; a += 2)
    if (*a == AT_SYSINFO_EHDR) base = (const char *)a[1];
  if (!base) return clock_slow;
  const Elf64_Ehdr *e = (const void *)base;
  const Elf64_Phdr *p = (const void *)(base + e->e_phoff);
  for (int i = 0; i < e->e_phnum; i++) {
    if (p[i].p_type == PT_LOAD && !load) load = base + p[i].p_offset - p[i].p_vaddr;
    if (p[i].p_type == PT_DYNAMIC) d = (const void *)(base + p[i].p_offset);
  }
  for (; load && d && d->d_tag; d++) {
    at = load + d->d_un.d_ptr;
    if (d->d_tag == DT_STRTAB) names = at;
    if (d->d_tag == DT_STRSZ) size = d->d_un.d_val;
    if (d->d_tag == DT_SYMTAB) s = (const void *)at;
  }
  for (; s && (const char *)s < names; s++)            /* the names are right behind the symbols */
    if (s->st_shndx && s->st_name < size && !strcmp(names + s->st_name, "__vdso_clock_gettime"))
      return (ClockFun)(size_t)(load + s->st_value);
  return clock_slow;
}
int clock_gettime(clockid_t c, struct timespec *ts) {
  static ClockFun fun;
  ClockFun f = __atomic_load_n(&fun, __ATOMIC_RELAXED);
  if (!f) __atomic_store_n(&fun, f = clock_find(), __ATOMIC_RELAXED);
  return (int)rt_ret(f(c, ts));
}
int clock_nanosleep(clockid_t c, int flags, const struct timespec *ts, struct timespec *left) {
  return (int)-SYS(SYS_clock_nanosleep, c, flags, ts, left);
}
int nanosleep(const struct timespec *ts, struct timespec *left) { return (int)rt_ret(SYS(SYS_nanosleep, ts, left)); }
int usleep(useconds_t us) {
  struct timespec ts = {us / 1000000, us % 1000000 * 1000};
  return nanosleep(&ts, NULL);
}
int gettimeofday(struct timeval *tv, void *zone) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  *tv = (struct timeval){ts.tv_sec, ts.tv_nsec / 1000};
  return 0;
}
time_t time(time_t *t) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  if (t) *t = ts.tv_sec;
  return ts.tv_sec;
}
pid_t getpid(void) { return (pid_t)SYS(SYS_getpid); }
void _exit(int status) {
  for (;;) SYS(SYS_exit_group, status);
}

int statvfs(const char *path, struct statvfs *v) {
  struct statfs s;
  if (rt_ret(SYS(SYS_statfs, path, &s))) return -1;
  memset(v, 0, sizeof *v);
  v->f_bsize = s.f_bsize;
  v->f_frsize = s.f_frsize ? s.f_frsize : s.f_bsize;
  v->f_blocks = s.f_blocks;
  v->f_bfree = s.f_bfree;
  v->f_bavail = s.f_bavail;
  v->f_files = s.f_files;
  v->f_ffree = v->f_favail = s.f_ffree;
  v->f_namemax = s.f_namelen;
  return 0;
}

long sysconf(int what) {
  if (what == _SC_PAGESIZE) return 4096;
  if (what == _SC_PHYS_PAGES || what == _SC_AVPHYS_PAGES) {
    struct sysinfo si;
    if (rt_ret(SYS(SYS_sysinfo, &si))) return -1;
    return (long)((unsigned long)(what == _SC_PHYS_PAGES ? si.totalram : si.freeram) * si.mem_unit / 4096);
  }
  if (what == _SC_NPROCESSORS_ONLN) {      /* those it may run on */
    unsigned long set[128];
    long n = SYS(SYS_sched_getaffinity, 0, sizeof set, set), cnt = 0;
    for (long i = 0; i < n / 8; i++) cnt += __builtin_popcountl(set[i]);
    return cnt > 0 ? cnt : 1;
  }
  return -1;
}

char **environ;
char *getenv(const char *name) {
  size_t n = strlen(name);
  for (char **e = environ; e && *e; e++)
    if (!strncmp(*e, name, n) && (*e)[n] == '=') return *e + n + 1;
  return NULL;
}

/* ------------------------------------------------------------ memory and strings */

/* 16 bytes at a time, as every x86-64 can.  Forward, that is right too for
 * a copy to somewhat below its source, on which memmove() relies. */
typedef __m128i V;
#define LOAD(p) _mm_loadu_si128((const V *)(p))
#define STORE(p, v) _mm_storeu_si128((V *)(p), v)
#define EQ(a, b) ((unsigned)_mm_movemask_epi8(_mm_cmpeq_epi8(a, b)))      /* a bit for each byte */
#define BIG_BLK 512                /* from here on REP is faster, for all the time that it takes to start */

void *memcpy(void *d, const void *s, size_t n) {
  char *to = d;
  const char *from = s;
  if (n >= BIG_BLK) {
    size_t w = n / 8;
    __asm__ volatile("rep movsq" : "+D"(to), "+S"(from), "+c"(w) : : "memory");
    n &= 7;
  }
  for (; n >= 16; n -= 16, to += 16, from += 16) STORE(to, LOAD(from));
  if (n & 8) {
    _mm_storel_epi64((V *)to, _mm_loadl_epi64((const V *)from));
    to += 8;
    from += 8;
    n -= 8;
  }
  while (n--) *to++ = *from++;
  return d;
}

void *memmove(void *d, const void *s, size_t n) {
  if ((size_t)d - (size_t)s >= n) return memcpy(d, s, n);
  char *to = d;
  const char *from = s;
  for (; n >= 16; n -= 16) STORE(to + n - 16, LOAD(from + n - 16));
  while (n--) to[n] = from[n];
  return d;
}

void *memset(void *d, int v, size_t n) {
  char *to = d;
  if (n >= BIG_BLK) {
    size_t w = n / 8;
    __asm__ volatile("rep stosq" : "+D"(to), "+c"(w) : "a"((unsigned char)v * 0x0101010101010101UL) : "memory");
    n &= 7;
  }
  for (const V x = _mm_set1_epi8((char)v); n >= 16; n -= 16, to += 16) STORE(to, x);
  while (n--) *to++ = (char)v;
  return d;
}

int memcmp(const void *a, const void *b, size_t n) {
  const unsigned char *x = a, *y = b;
  for (; n >= 16; n -= 16, x += 16, y += 16) {
    const unsigned ne = EQ(LOAD(x), LOAD(y)) ^ 0xFFFF;
    if (ne) return x[__builtin_ctz(ne)] - y[__builtin_ctz(ne)];
  }
  for (; n; n--, x++, y++)
    if (*x != *y) return *x - *y;
  return 0;
}

/* The first c, or, with zero, also a 0, in the n bytes at s; NULL: there is
 * none.  It reads whole aligned 16 bytes, which are all there if one is. */
static char *find(const char *s, char c, int zero, size_t n) {
  const char *p = (const char *)((size_t)s & -16);
  const V x = _mm_set1_epi8(c), z = zero ? _mm_setzero_si128() : x;
  if (!n) return NULL;
  const char *last = (size_t)s + n - 1 < (size_t)s ? (const char *)SIZE_MAX : s + n - 1;
  unsigned m = (EQ(*(const V *)p, x) | EQ(*(const V *)p, z)) >> (s - p) << (s - p);
  while (!m) {
    if ((size_t)last - (size_t)p < 16) return NULL;
    p += 16;
    m = EQ(*(const V *)p, x) | EQ(*(const V *)p, z);
  }
  p += __builtin_ctz(m);
  return p <= last ? (char *)p : NULL;
}

void *memchr(const void *s, int c, size_t n) { return find(s, (char)c, 0, n); }

void *memmem(const void *h, size_t hn, const void *n, size_t nn) {
  if (!nn) return (void *)h;
  for (const char *p = h; hn >= nn; p++) {
    const char *q = find(p, *(const char *)n, 0, hn - nn + 1);
    if (!q) break;
    if (!memcmp(q, n, nn)) return (void *)q;
    hn -= q - p + 1;
    p = q;
  }
  return NULL;
}

size_t strlen(const char *s) { return find(s, 0, 0, SIZE_MAX) - s; }
size_t strnlen(const char *s, size_t max) {
  const char *e = find(s, 0, 0, max);
  return e ? (size_t)(e - s) : max;
}
int strncmp(const char *a, const char *b, size_t n) {
  for (;;) {
    while (n >= 16 && ((size_t)a & 4095) <= 4080 && ((size_t)b & 4095) <= 4080) {
      const V x = LOAD(a);
      const unsigned m = (EQ(x, LOAD(b)) ^ 0xFFFF) | EQ(x, _mm_setzero_si128());
      if (m) {
        a += __builtin_ctz(m);
        b += __builtin_ctz(m);
        return (unsigned char)*a - (unsigned char)*b;
      }
      a += 16;
      b += 16;
      n -= 16;
    }
    if (!n) return 0;
    if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
    a++;
    b++;
    n--;
  }
}
int strcmp(const char *a, const char *b) { return strncmp(a, b, SIZE_MAX); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int strncasecmp(const char *a, const char *b, size_t n) {
  for (; n; n--, a++, b++)
    if (low(*a) != low(*b) || !*a) return low((unsigned char)*a) - low((unsigned char)*b);
  return 0;
}
int strcasecmp(const char *a, const char *b) { return strncasecmp(a, b, SIZE_MAX); }
char *stpcpy(char *d, const char *s) {
  size_t n = strlen(s);
  memcpy(d, s, n + 1);
  return d + n;
}
char *strcpy(char *d, const char *s) {
  stpcpy(d, s);
  return d;
}
char *strncpy(char *d, const char *s, size_t n) {
  size_t k = strnlen(s, n);
  memcpy(d, s, k);
  memset(d + k, 0, n - k);
  return d;
}
char *strcat(char *d, const char *s) {
  strcpy(d + strlen(d), s);
  return d;
}
char *strncat(char *d, const char *s, size_t n) {
  size_t k = strnlen(s, n), at = strlen(d);
  memcpy(d + at, s, k);
  d[at + k] = 0;
  return d;
}
char *strchr(const char *s, int c) {
  char *p = find(s, (char)c, 1, SIZE_MAX);
  return *p == (char)c ? p : NULL;
}
char *strrchr(const char *s, int c) {
  const char *r = NULL;
  for (;; s++) {
    if (*s == (char)c) r = s;
    if (!*s) return (char *)r;
  }
}
char *strstr(const char *h, const char *n) {
  const size_t len = strlen(n);
  if (!len) return (char *)h;
  for (;; h++) {
    h = find(h, *n, 1, SIZE_MAX);
    if (!*h) return NULL;
    if (!strncmp(h, n, len)) return (char *)h;
  }
}
size_t strcspn(const char *s, const char *set) {
  if (!*set || !set[1]) return find(s, *set, 1, SIZE_MAX) - s;
  size_t in[4] = {1}, n = 0;                 /* a bit for each char; the 0 ends it too */
  for (; *set; set++) in[(unsigned char)*set >> 6] |= 1UL << (*set & 63);
  while (!(in[(unsigned char)s[n] >> 6] >> (s[n] & 63) & 1)) n++;
  return n;
}
size_t strspn(const char *s, const char *set) {
  size_t n = 0;
  while (s[n] && strchr(set, s[n])) n++;
  return n;
}

char *strerror(int e) {
  static const struct { int e; const char *s; } texts[] = {
      {EPERM, "Operation not permitted"}, {ENOENT, "No such file or directory"}, {EIO, "Input/output error"},
      {ENOMEM, "Cannot allocate memory"}, {EACCES, "Permission denied"}, {EEXIST, "File exists"},
      {ENOTDIR, "Not a directory"}, {EISDIR, "Is a directory"}, {ENOSPC, "No space left on device"},
      {EROFS, "Read-only file system"}, {ECONNREFUSED, "Connection refused"}};
  static __thread char b[24];
  for (size_t i = 0; i < sizeof texts / sizeof *texts; i++)
    if (texts[i].e == e) return (char *)texts[i].s;
  snprintf(b, sizeof b, "error %d", e);
  return b;
}

/* ------------------------------------------------------------ malloc */

/* Blocks of 32, 48, 64, 96, 128 ... bytes, each with its size in front,
 * and a list of free ones for each size; from 128 KB up, a mapping. */
#define BIG (128 << 10)
#define CHUNK (256 << 10)
typedef struct Blk { size_t size, pad; struct Blk *next; } Blk;
static Blk *blks[32];
static char *chunk, *chunk_end;
static int malloc_lock;

static int size_class(size_t n, size_t *size) {
  int c = 0;
  size_t s = 32;
  while (s < n) {
    s = c & 1 ? s / 3 * 4 : s / 2 * 3;
    c++;
  }
  *size = s;
  return c;
}

void *malloc(size_t n) {
  Blk *b;
  size_t size;
  if (n > (size_t)1 << 46) {
    err = ENOMEM;
    return NULL;
  }
  n += 16;
  if (n > BIG) {
    size = (n + 4095) & ~4095UL;
    b = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (b == MAP_FAILED) return NULL;
    b->size = size;
    return &b->next;
  }
  int c = size_class(n, &size);
  rt_lock(&malloc_lock);
  if ((b = blks[c]))
    blks[c] = b->next;
  else {
    if (chunk_end - chunk < (ptrdiff_t)size) {
      char *p = mmap(NULL, CHUNK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      if (p == MAP_FAILED) {
        rt_unlock(&malloc_lock);
        return NULL;
      }
      chunk = p;
      chunk_end = p + CHUNK;
    }
    b = (Blk *)chunk;
    chunk += size;
    b->size = size;
  }
  rt_unlock(&malloc_lock);
  return &b->next;
}

void free(void *p) {
  if (!p) return;
  Blk *b = (Blk *)((char *)p - 16);
  size_t size;
  if (b->size > BIG) {
    munmap(b, b->size);
    return;
  }
  int c = size_class(b->size, &size);
  rt_lock(&malloc_lock);
  b->next = blks[c];
  blks[c] = b;
  rt_unlock(&malloc_lock);
}

void *calloc(size_t n, size_t size) {
  size_t all;
  if (__builtin_mul_overflow(n, size, &all)) return NULL;
  void *p = malloc(all);
  if (p) memset(p, 0, all);
  return p;
}

void *realloc(void *p, size_t n) {
  if (!p) return malloc(n);
  size_t had = ((Blk *)((char *)p - 16))->size - 16;
  if (n <= had && (n >= had / 4 || had < 256)) return p;
  void *q = malloc(n);
  if (!q) return NULL;
  memcpy(q, p, n < had ? n : had);
  free(p);
  return q;
}

char *strdup(const char *s) {
  size_t n = strlen(s) + 1;
  char *p = malloc(n);
  return p ? memcpy(p, s, n) : NULL;
}

char *strndup(const char *s, size_t n) {
  n = strnlen(s, n);
  char *p = malloc(n + 1);
  if (!p) return NULL;
  memcpy(p, s, n);
  p[n] = 0;
  return p;
}

/* The last six characters of path, "XXXXXX", become something new. */
char *mkdtemp(char *path) {
  char *x = path + strlen(path) - 6;
  struct timespec t;
  for (int i = 0; i < 100; i++) {
    clock_gettime(CLOCK_MONOTONIC, &t);
    unsigned long v = (unsigned long)(t.tv_nsec ^ t.tv_sec << 20 ^ (long)getpid() << 8) * 0x9E3779B97F4A7C15ul >> 28;
    for (int k = 0; k < 6; k++, v /= 36) x[k] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % 36];
    if (!mkdir(path, 0700)) return path;
    if (errno != EEXIST) break;
  }
  return NULL;
}

/* Keeps the order of equal ones. */
static void merge_sort(char *a, char *tmp, size_t n, size_t w, int (*cmp)(const void *, const void *)) {
  if (n < 2) return;
  size_t m = n / 2, i = 0, j = m, k = 0;
  merge_sort(a, tmp, m, w, cmp);
  merge_sort(a + m * w, tmp, n - m, w, cmp);
  while (i < m && j < n) {
    char *from = cmp(a + i * w, a + j * w) <= 0 ? a + i++ * w : a + j++ * w;
    memcpy(tmp + k++ * w, from, w);
  }
  memcpy(tmp + k * w, a + i * w, (m - i) * w);
  k += m - i;                      /* what is left of the second half is in its place */
  memcpy(a, tmp, k * w);
}

void qsort(void *a, size_t n, size_t w, int (*cmp)(const void *, const void *)) {
  char *tmp = malloc(n * w + 1);
  if (tmp) merge_sort(a, tmp, n, w, cmp);
  free(tmp);
}

/* ------------------------------------------------------------ numbers */

/* (The headers may give it another name for the linker.) */
long strtol(const char *s, char **end, int base) {
  const char *p = s;
  long n = 0;
  while (*p == ' ' || (*p >= '\t' && *p <= '\r')) p++;
  int neg = *p == '-';
  if (*p == '-' || *p == '+') p++;
  if ((base == 16 || !base) && p[0] == '0' && low(p[1]) == 'x') {
    p += 2;
    base = 16;
  }
  if (!base) base = *p == '0' ? 8 : 10;
  const char *first = p;
  for (;; p++) {
    int c = low(*p), d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : 99;
    if (d >= base) break;
    n = n * base + d;
  }
  if (end) *end = (char *)(p == first ? s : p);
  return neg ? -n : n;
}

/* Natural numbers of up to 4000 bits, the lowest word first. */
#define BIG_WORDS 130
typedef struct Big { int n; unsigned w[BIG_WORDS]; } Big;

static void big_mul(Big *b, unsigned m, unsigned add) {
  unsigned long c = add;
  for (int i = 0; i < b->n; i++) {
    c += (unsigned long)b->w[i] * m;
    b->w[i] = (unsigned)c;
    c >>= 32;
  }
  if (c && b->n < BIG_WORDS) b->w[b->n++] = (unsigned)c;
}

static void big_pow10(Big *b, int e) {
  for (; e >= 9; e -= 9) big_mul(b, 1000000000, 0);
  while (e-- > 0) big_mul(b, 10, 0);
}

static int big_bits(const Big *b) { return b->n ? 32 * b->n - __builtin_clz(b->w[b->n - 1]) : 0; }

static void big_shl(Big *b, int k) {
  int words = k / 32, bits = k % 32;
  if (!b->n) return;
  if (bits) big_mul(b, 1u << bits, 0);
  if (b->n + words > BIG_WORDS) words = BIG_WORDS - b->n;
  memmove(b->w + words, b->w, b->n * sizeof *b->w);
  memset(b->w, 0, words * sizeof *b->w);
  b->n += words;
}

static int big_cmp(const Big *a, const Big *b) {
  if (a->n != b->n) return a->n - b->n;
  for (int i = a->n - 1; i >= 0; i--)
    if (a->w[i] != b->w[i]) return a->w[i] > b->w[i] ? 1 : -1;
  return 0;
}

static void big_sub(Big *a, const Big *b) {      /* a>=b */
  long c = 0;
  for (int i = 0; i < a->n; i++) {
    c += (long)a->w[i] - (i < b->n ? b->w[i] : 0);
    a->w[i] = (unsigned)c;
    c >>= 32;
  }
  while (a->n && !a->w[a->n - 1]) a->n--;
}

/* Decimal numbers, to the nearest double: the digits as a whole number,
 * times or divided by a power of ten, give the double's bits one by one. */
double strtod(const char *s, char **end) {
  const char *p = s;
  while (*p == ' ' || (*p >= '\t' && *p <= '\r')) p++;
  int neg = *p == '-', nd = 0, any = 0, exp = 0, point = 0, more = 0;
  if (*p == '-' || *p == '+') p++;
  static const Big zero;
  Big a = zero, b = zero;
  for (;; p++) {
    if (*p == '.' && !point) {
      point = 1;
      continue;
    }
    if (*p < '0' || *p > '9') break;
    any = 1;
    if (point) exp--;
    if (!nd && *p == '0') continue;
    if (nd < 800) {
      nd++;
      if (a.n) big_mul(&a, 10, *p - '0');
      else a.w[a.n++] = *p - '0';
    } else {                       /* only whether they are 0 counts so far out */
      if (*p != '0') more = 1;
      exp++;
    }
  }
  if (more) a.w[0] |= 1;           /* (the last of the 800 digits hardly ever counts) */
  if (!any) {
    p = s;
    neg = 0;
  } else if (*p == 'e' || *p == 'E') {
    char *e;
    long x = strtol(p + 1, &e, 10);
    if (e != p + 1 && p[1] != ' ') {
      exp += x > 100000 ? 100000 : x < -100000 ? -100000 : (int)x;
      p = e;
    }
  }
  if (end) *end = (char *)p;
  unsigned long bits = 0;
  if (a.n && nd + exp > 310)
    bits = 0x7FFUL << 52;
  else if (a.n && nd + exp > -330) {
    b.w[b.n++] = 1;
    if (exp > 0) big_pow10(&a, exp);
    else big_pow10(&b, -exp);
    int k = big_bits(&a) - big_bits(&b);           /* a/b is in 2^(k-1) to 2^(k+1) */
    if (k > 0) big_shl(&b, k);
    else big_shl(&a, -k);
    if (big_cmp(&a, &b) < 0) {
      k--;
      big_shl(&a, 1);
    }                                              /* now a/b, in 1 to 2, times 2^k */
    int want = k >= -1022 ? 53 : 53 + k + 1022;    /* bits before rounding */
    unsigned long m = 0;
    for (int i = 0; i < want; i++) {
      m <<= 1;
      if (big_cmp(&a, &b) >= 0) {
        big_sub(&a, &b);
        m |= 1;
      }
      big_shl(&a, 1);
    }
    if (want >= 0) {                               /* a/2 of b's is left */
      int c = big_cmp(&a, &b);
      if (c > 0 || (!c && m & 1)) m++;
      bits = k > 1023 ? 0x7FFUL << 52 : k >= -1022 ? ((unsigned long)(k + 1022) << 52) + m : m;
    }
  }
  bits |= (unsigned long)neg << 63;
  double r;
  memcpy(&r, &bits, 8);
  return r;
}

/* To whole numbers: from 2^52 on they all are. */
#define NEAR 0x1p52
double trunc(double d) { return __builtin_fabs(d) < NEAR ? __builtin_copysign((double)(long)d, d) : d; }
double floor(double d) {
  double t = trunc(d);
  return t > d ? t - 1 : t;
}
double ceil(double d) {
  double t = trunc(d);
  return t < d ? t + 1 : t;
}
double nearbyint(double d) {       /* half to even */
  volatile double t = __builtin_fabs(d);
  if (!(t < NEAR)) return d;
  t += NEAR;
  t -= NEAR;
  return __builtin_copysign(t, d);
}

/* What gcc calls for 128 bit division and for counting bits. */
static unsigned __int128 udiv(unsigned __int128 a, unsigned __int128 b) {
  if (!(b >> 64)) {
    unsigned long d = (unsigned long)b, hi = (unsigned long)(a >> 64), lo = (unsigned long)a, qh = hi / d, ql;
    hi %= d;
    __asm__("divq %3" : "=a"(ql), "+d"(hi) : "a"(lo), "r"(d));
    return (unsigned __int128)qh << 64 | ql;
  }
  unsigned __int128 q = 0, r = 0;
  for (int i = 127; i >= 0; i--) {
    r = r << 1 | (a >> i & 1);
    if (r >= b) {
      r -= b;
      q |= (unsigned __int128)1 << i;
    }
  }
  return q;
}
unsigned __int128 __udivti3(unsigned __int128 a, unsigned __int128 b) { return udiv(a, b); }
unsigned __int128 __umodti3(unsigned __int128 a, unsigned __int128 b) { return a - udiv(a, b) * b; }
__int128 __divti3(__int128 a, __int128 b) {
  unsigned __int128 x = a, y = b, q = udiv(a < 0 ? -x : x, b < 0 ? -y : y);
  return (a < 0) != (b < 0) ? -q : q;
}
int __popcountdi2(long x) {
  unsigned long v = x;
  v -= v >> 1 & 0x5555555555555555UL;
  v = (v & 0x3333333333333333UL) + (v >> 2 & 0x3333333333333333UL);
  return (int)(((v + (v >> 4)) & 0x0F0F0F0F0F0F0F0FUL) * 0x0101010101010101UL >> 56);
}

/* ------------------------------------------------------------ printing */

/* TOSRUN's C code prints no floating point numbers: TempleOS's Print() has
 * its own way with those. */
int vsnprintf(char *buf, size_t size, const char *f, va_list ap) {
  size_t n = 0;
#define PUT(c) (n < size ? (void)(buf[n] = (c)) : (void)0, n++)
  for (; *f; f++) {
    if (*f != '%') {
      PUT(*f);
      continue;
    }
    int left = 0, zero = 0, alt = 0, plus = 0, width = 0, prec = -1, big = 0;
    for (f++;; f++)
      if (*f == '-') left = 1;
      else if (*f == '0') zero = 1;
      else if (*f == '#') alt = 1;
      else if (*f == '+' || *f == ' ') plus = *f;
      else break;
    if (*f == '*') {
      if ((width = va_arg(ap, int)) < 0) {
        left = 1;
        width = -width;
      }
      f++;
    } else
      while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
    if (*f == '.') {
      prec = 0;
      if (*++f == '*') {
        prec = va_arg(ap, int);
        f++;
      } else
        while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0';
    }
    for (; *f == 'l' || *f == 'z' || *f == 'j' || *f == 't' || *f == 'h'; f++) big |= *f != 'h';
    char tmp[72], sign = 0;
    const char *s = tmp, *pre = "";
    size_t len;
    if (*f == 's') {
      if (!(s = va_arg(ap, const char *))) s = "(null)";
      len = prec < 0 ? strlen(s) : strnlen(s, prec);
      zero = 0;
    } else if (*f == 'c' || *f == '%') {
      tmp[0] = *f == '%' ? '%' : (char)va_arg(ap, int);
      len = 1;
      zero = 0;
    } else {
      unsigned long v;
      unsigned base = *f == 'o' ? 8 : *f == 'x' || *f == 'X' || *f == 'p' ? 16 : 10;
      if (*f == 'd' || *f == 'i') {
        long d = big ? va_arg(ap, long) : va_arg(ap, int);
        sign = d < 0 ? '-' : (char)plus;
        v = d < 0 ? -(unsigned long)d : (unsigned long)d;
      } else
        v = big || *f == 'p' ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
      if ((alt && v && base == 16) || *f == 'p') pre = *f == 'X' ? "0X" : "0x";
      char *e = tmp + sizeof tmp;
      if (prec >= 0) zero = 0;
      for (s = e; v || (s == e && prec); v /= base) *(char *)--s = (*f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef")[v % base];
      while (e - s < prec && s > tmp) *(char *)--s = '0';
      len = e - s;
    }
    size_t all = len + (sign != 0) + strlen(pre);
    int fill = width > (int)all ? width - (int)all : 0;
    if (!left && !zero)
      for (; fill; fill--) PUT(' ');
    if (sign) PUT(sign);
    while (*pre) PUT(*pre++);
    if (!left)
      for (; fill; fill--) PUT('0');
    for (size_t i = 0; i < len; i++) PUT(s[i]);
    for (; fill > 0; fill--) PUT(' ');
  }
#undef PUT
  if (size) buf[n < size ? n : size - 1] = 0;
  return (int)n;
}

int snprintf(char *buf, size_t size, const char *f, ...) {
  va_list ap;
  va_start(ap, f);
  int n = vsnprintf(buf, size, f, ap);
  va_end(ap);
  return n;
}
int sprintf(char *buf, const char *f, ...) {
  va_list ap;
  va_start(ap, f);
  int n = vsnprintf(buf, INT_MAX, f, ap);
  va_end(ap);
  return n;
}
int vasprintf(char **s, const char *f, va_list ap) {
  va_list ap2;
  va_copy(ap2, ap);
  int n = vsnprintf(NULL, 0, f, ap2);
  va_end(ap2);
  if (!(*s = malloc(n + 1))) return -1;
  return vsnprintf(*s, n + 1, f, ap);
}
int asprintf(char **s, const char *f, ...) {
  va_list ap;
  va_start(ap, f);
  int n = vasprintf(s, f, ap);
  va_end(ap);
  return n;
}

/* stdout and stderr, without buffers. */
static FILE out = {._fileno = 1}, errs = {._fileno = 2};
FILE *stdout = &out, *stderr = &errs;

size_t fwrite(const void *p, size_t size, size_t cnt, FILE *f) {
  size_t n = size * cnt, done = 0;
  while (done < n) {
    ssize_t w = write(f->_fileno, (const char *)p + done, n - done);
    if (w < 0 && err == EINTR) continue;
    if (w <= 0) break;
    done += w;
  }
  return size ? done / size : 0;
}
int fflush(FILE *f) { return 0; }
int fputs(const char *s, FILE *f) { return fwrite(s, 1, strlen(s), f) ? 0 : EOF; }
int fputc(int c, FILE *f) {
  char b = (char)c;
  return fwrite(&b, 1, 1, f) ? c : EOF;
}
int vfprintf(FILE *f, const char *fmt, va_list ap) {
  char *s;
  int n = vasprintf(&s, fmt, ap);
  if (n >= 0) fwrite(s, 1, n, f);
  free(s);
  return n;
}
int fprintf(FILE *f, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int n = vfprintf(f, fmt, ap);
  va_end(ap);
  return n;
}
int printf(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int n = vfprintf(stdout, fmt, ap);
  va_end(ap);
  return n;
}

/* ------------------------------------------------------------ folders */

struct __dirstream { int fd, at, end; char b[8192] __attribute__((aligned(8))); };

DIR *fdopendir(int fd) {
  DIR *d = malloc(sizeof *d);
  if (!d) return NULL;
  d->fd = fd;
  d->at = d->end = 0;
  return d;
}
DIR *opendir(const char *path) {
  int fd = open(path, O_RDONLY | O_DIRECTORY);
  if (fd < 0) return NULL;
  DIR *d = fdopendir(fd);
  if (!d) close(fd);
  return d;
}
void rewinddir(DIR *d) {
  lseek(d->fd, 0, SEEK_SET);
  d->at = d->end = 0;
}
struct dirent *readdir(DIR *d) {
  if (d->at >= d->end) {
    long n = SYS(SYS_getdents64, d->fd, d->b, sizeof d->b);
    if (n <= 0) return NULL;
    d->at = 0;
    d->end = (int)n;
  }
  struct dirent *e = (struct dirent *)(d->b + d->at);
  d->at += e->d_reclen;
  return e;
}
int closedir(DIR *d) {
  close(d->fd);
  free(d);
  return 0;
}

/* Without links to follow, a name is cleaned up; with some, the kernel
 * says where they go. */
char *realpath(const char *path, char *res) {
  char link[40], *r = malloc(PATH_MAX);
  int fd = open(path, O_PATH);
  if (!r || fd < 0) {
    if (fd >= 0) close(fd);
    free(r);
    return NULL;
  }
  snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
  long n = rt_ret(SYS(SYS_readlink, link, r, PATH_MAX - 1));
  close(fd);
  if (n <= 0) {
    free(r);
    return NULL;
  }
  r[n] = 0;
  if (!res) return r;
  strcpy(res, r);
  free(r);
  return res;
}

/* ------------------------------------------------------------ the calendar */

static long days_of(long y, int m, int d) {      /* since 1970; m from 1 */
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static void civil(long t, struct tm *tm) {
  long days = t / 86400, s = t % 86400;
  if (s < 0) {
    s += 86400;
    days--;
  }
  tm->tm_hour = (int)(s / 3600);
  tm->tm_min = (int)(s / 60 % 60);
  tm->tm_sec = (int)(s % 60);
  tm->tm_wday = (int)(((days + 4) % 7 + 7) % 7);
  long z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
  long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long mp = (5 * doy + 2) / 153, m = mp < 10 ? mp + 3 : mp - 9, y = yoe + era * 400 + (m <= 2);
  tm->tm_mday = (int)(doy - (153 * mp + 2) / 5 + 1);
  tm->tm_mon = (int)m - 1;
  tm->tm_year = (int)(y - 1900);
  tm->tm_yday = (int)(days - days_of(y, 1, 1));
}

/* The time zone: what /etc/localtime or the file TZ names says of the
 * past, and for the time after that a rule: "EST5EDT,M3.2.0,M11.1.0",
 * which can also be all of TZ. */
static struct Zone {
  int wide;                        /* times of eight bytes, not four */
  const unsigned char *times, *idx, *types;
  long ntimes, ntypes;
  const char *rule;
} zone;

static long be(const unsigned char *p, int n) {
  long v = (signed char)*p;
  while (--n) v = v * 256 + *++p;
  return v;
}

/* The n bytes of a zone's file, with a 0 behind them.  A damaged one is
 * no zone at all. */
static void zone_read(unsigned char *f, long n) {
  unsigned char *p = f, *end = f + n;
  for (int pass = 0; end - p >= 44 && !memcmp(p, "TZif", 4); pass++) {
    long c[6], w = pass ? 8 : 4, wide = f[4] >= '2';
    for (int i = 0; i < 6; i++)
      if ((c[i] = be(p + 20 + 4 * i, 4)) < 0) return;
    const long times = c[3], types = c[4];                /* c: isut, isstd, leap, times, types, chars */
    p += 44;
    const long size = times * (w + 1) + types * 6 + c[5] + c[2] * (w + 4) + c[1] + c[0];
    if (size > end - p) return;
    if (pass < wide) {
      p += size;
      continue;
    }
    for (long i = 0; i < times; i++)
      if (p[times * w + i] >= types) return;
    if (wide && p[size] == '\n') {
      zone.rule = (char *)p + size + 1;
      p[size + 1 + strcspn(zone.rule, "\n")] = 0;
    }
    zone.wide = pass;
    zone.times = p;
    zone.idx = p + times * w;
    zone.types = zone.idx + times;
    zone.ntimes = times;
    zone.ntypes = types;
    return;
  }
}

static void zone_load(void) {
  const char *tz = getenv("TZ");
  char path[300];
  if (tz && *tz == ':') tz++;
  if (!tz) strcpy(path, "/etc/localtime");
  else if (*tz == '/') snprintf(path, sizeof path, "%s", tz);
  else snprintf(path, sizeof path, "/usr/share/zoneinfo/%s", *tz ? tz : "UTC");
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  struct stat st;
  if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 44 || st.st_size > 1 << 20) zone.rule = tz;
  else {
    unsigned char *f = calloc(1, st.st_size + 1);
    if (f && read(fd, f, st.st_size) == st.st_size) zone_read(f, st.st_size);
  }
  if (fd >= 0) close(fd);
}

/* The number at *p, which goes behind it. */
static long number(const char **p) {
  long v = 0;
  while (**p >= '0' && **p <= '9') v = (v * 10 + *(*p)++ - '0') % 1000000;
  return v;
}

static long hms(const char **p) {
  int neg = **p == '-';
  if (**p == '-' || **p == '+') ++*p;
  long s = 0;
  for (int i = 3600; i; i /= 60) {
    s += number(p) * i;
    if (**p != ':') break;
    ++*p;
  }
  return neg ? -s : s;
}

static void zone_name(const char **p) {
  if (**p == '<') {
    while (**p && **p != '>') ++*p;
    if (**p) ++*p;
  } else
    while ((**p >= 'A' && **p <= 'Z') || (**p >= 'a' && **p <= 'z')) ++*p;
}

/* When a year's change comes, in seconds of that year, by the clock
 * before it: "M3.2.0/2", "J60" or "59". */
static long change(const char **p, long year) {
  long day, at = 7200, jan1 = days_of(year, 1, 1);
  if (**p == ',') ++*p;
  if (**p == 'M') {
    long v[3] = {1, 1, 0};         /* month, week, day */
    for (int i = 0; i < 3 && **p == "M.."[i]; i++) ++*p, v[i] = number(p);
    long m = v[0] < 1 ? 1 : v[0] > 12 ? 12 : v[0], w = v[1], d = v[2] % 7;
    long first = days_of(year, (int)m, 1), wd = ((first + 4) % 7 + 7) % 7,
         next = m == 12 ? days_of(year + 1, 1, 1) : days_of(year, (int)m + 1, 1);
    day = first + (d - wd + 7) % 7 + 7 * (w - 1);
    while (day >= next) day -= 7;
    day -= jan1;
  } else {
    int j = **p == 'J';
    if (j) ++*p;
    day = number(p);
    int leap = days_of(year, 3, 1) - days_of(year, 2, 1) == 29;
    if (j) day += leap && day >= 60 ? 0 : -1;
  }
  if (**p == '/') {
    ++*p;
    at = hms(p);
  }
  return day * 86400 + at;
}

static long rule_offset(const char *p, long t, int *dst) {
  *dst = 0;
  if (!p || !*p) return 0;
  zone_name(&p);
  long std = -hms(&p), summer = std + 3600;
  if (!*p) return std;
  zone_name(&p);
  if (*p && *p != ',') summer = -hms(&p);
  if (!*p) p = ",M3.2.0,M11.1.0";
  struct tm tm;
  civil(t + std, &tm);
  long year = tm.tm_year + 1900, jan1 = days_of(year, 1, 1) * 86400;
  long from = jan1 + change(&p, year) - std, to = jan1 + change(&p, year) - summer;
  *dst = from < to ? t >= from && t < to : t >= from || t < to;
  return *dst ? summer : std;
}

static long zone_offset(long t, int *dst) {
  static int lock, ready;
  if (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) {
    rt_lock(&lock);
    if (!ready) zone_load();
    __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
    rt_unlock(&lock);
  }
  int w = zone.wide ? 8 : 4;
  long n = zone.ntimes;
  *dst = 0;
  if (zone.ntypes && (!n || t < be(zone.times + (n - 1) * w, w) || !zone.rule || !*zone.rule)) {
    long i = 0;                    /* the last change at or before t */
    while (i < n && be(zone.times + i * w, w) <= t) i++;
    const unsigned char *y = zone.types + 6 * (i ? zone.idx[i - 1] : 0);
    if (i || !zone.rule || n) {
      *dst = y[4];
      return be(y, 4);
    }
  }
  return rule_offset(zone.rule, t, dst);
}

/* Who asks often asks for the same second: the last one, in one word. */
static long offset_at(long t, int *dst) {
  static unsigned long last;       /* t: 44 bits, its offset: 18, *dst, 1 */
  unsigned long l = __atomic_load_n(&last, __ATOMIC_RELAXED);
  if (l & 1 && (long)l >> 20 == t) {
    *dst = l >> 1 & 1;
    return (long)(l << 44) >> 46;
  }
  long off = zone_offset(t, dst);
  l = (unsigned long)t << 20 | ((unsigned long)off & 0x3FFFF) << 2 | (*dst ? 3 : 1);
  if ((long)l >> 20 == t && (long)(l << 44) >> 46 == off) __atomic_store_n(&last, l, __ATOMIC_RELAXED);
  return off;
}

struct tm *localtime_r(const time_t *t, struct tm *tm) {
  int dst;
  long off = offset_at(*t, &dst);
  memset(tm, 0, sizeof *tm);
  civil(*t + off, tm);
  tm->tm_isdst = dst;
  tm->tm_gmtoff = off;
  return tm;
}

time_t mktime(struct tm *tm) {
  long mon = tm->tm_mon, y = tm->tm_year + 1900 + mon / 12, dst;
  mon %= 12;
  if (mon < 0) {
    mon += 12;
    y--;
  }
  long t = (days_of(y, (int)mon + 1, 1) + tm->tm_mday - 1) * 86400 + tm->tm_hour * 3600L + tm->tm_min * 60 + tm->tm_sec, u = t;
  for (int i = 0; i < 3; i++) u = t - offset_at(u, (int *)&dst);
  localtime_r(&u, tm);
  return u;
}
