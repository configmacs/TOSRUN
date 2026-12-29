/* libc.h --- shared by the files that make up a program's C library. */
#ifndef TOSRUN_RT_LIBC_H
#define TOSRUN_RT_LIBC_H
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/syscall.h>

typedef uint8_t Bool;
#define TRUE 1
#define FALSE 0

/* SYS(number, up to six arguments): what the kernel says, -errno and all. */
static inline long sys6(long n, long a, long b, long c, long d, long e, long f) {
  long r;
  register long r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
  __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
  return r;
}
#define SYS_7(n, a, b, c, d, e, f, ...) sys6((long)(n), (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))
#define SYS(...) SYS_7(__VA_ARGS__, 0, 0, 0, 0, 0, 0, 0)

long rt_ret(long r);               /* the same as a result and errno */
extern const long *rt_aux;         /* what the kernel tells a new program: pairs of a number and a value, up to 0 */
void rt_lock(int *l);              /* a lock is an int that starts as 0 */
void rt_unlock(int *l);
#endif
