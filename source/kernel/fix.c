/* fix.c --- F64 arithmetic that TempleOS gets wrong, put right.
 *
 * TempleOS's own results come from x87.c.  Each fix here is a patch that
 * the command line can turn off (tosrun_fix[], source/host/install.c); then
 * TOSRUN gives TempleOS's bits.
 */
#include "../tosrun.h"
#include "kernel.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The digits of a decimal number, as the lexer and Str2F64() meet them:
 * 800 are enough to round any number to the nearest F64. */
void dec_digit(DecNum *d, I64 ch, Bool frac) {
  if (d->n < DEC_DIGITS) {
    d->d[d->n++] = (char)ch;
    d->e -= frac;
  } else {
    if (ch != '0') d->d[DEC_DIGITS - 1] = '1';
    d->e += !frac;
  }
}

/* The nearest F64 to digits*10^e.  (No decimal point, which the host's
 * locale could change.) */
F64 dec_f64(DecNum *d, I64 e) {
  char b[DEC_DIGITS + 32];
  if (!d->n) return 0.0;
  snprintf(b, sizeof(b), "%.*se%ld", (int)d->n, d->d, (long)ClampI64(e + d->e, -100000, 100000));
  return strtod(b, NULL);
}

/* The powers of ten.  A program that tosrun -o makes gets them from the TOSRUN
 * that makes it. */
F64 pow10_tab[618];
#ifndef TOSRUN_RT
void pow10_table(void) {
  char b[16];
  for (I64 i = -308; i < 309; i++)
    if (tosrun_fix[FIX_FLOAT_LITERALS]) {
      snprintf(b, sizeof(b), "1e%ld", (long)i);
      pow10_tab[i + 309] = strtod(b, NULL);
    } else
      pow10_tab[i + 309] = x87_pow10((F64)i);
  pow10_I64 = pow10_tab;
}
#endif

/* The rest has the x87's 64 bits all the way, so its results are the
 * nearest F64 but for about one in a thousand that are next to it. */
typedef long double F80;

/* d*log2(10) is a whole number and a rest.  The rest keeps its bits with
 * the constant in two parts, the first of 11 bits. */
static F64 exp10_near(F64 d) {
  F80 n, m, r;
  if (isnan(d)) return d;
  if (d > 400 || d < -400) return d > 0 ? INFINITY : 0.0;
  if ((F64)(I64)d == d && fabs(d) <= 308) return Pow10I64((I64)d);
  r = d * 0x6A4p-9L;
  __asm__("frndint" : "=t"(n) : "0"(r));
  r = r - n + d * 0xD3C25E68DC57F249p-73L;
  __asm__("frndint" : "=t"(m) : "0"(r));
  r -= m;
  n += m;
  __asm__("f2xm1" : "=t"(r) : "0"(r));
  r += 1;
  __asm__("fscale" : "=t"(r) : "0"(r), "u"(n));
  return (F64)r;
}

F64 rt_pow10(F64 d) { return tosrun_fix[FIX_FLOAT_LITERALS] ? exp10_near(d) : x87_pow10(d); }

/* x`y where the x87 has it wrong: x of 0, no numbers and infinities, and
 * roots of negative numbers, as C has them. */
static F64 pow_odd(F64 x, F64 y) {
  if (y == 0 || x == 1) return 1;
  if (isnan(x) || isnan(y)) return x + y;
  F64 a = fabs(x);
  if (isinf(y)) return a == 1 ? 1 : (a > 1) == (y > 0) ? INFINITY : 0;
  F64 r = (a > 1) == (y > 0) ? INFINITY : 0;
  Bool whole = fabs(y) >= 0x1p53 || (F64)(I64)y == y, odd = whole && fabs(y) < 0x1p53 && (I64)y & 1;
  if (a == 0 || isinf(a)) return signbit(x) && odd ? -r : r;
  return (x - x) / (x - x);        /* the root of a negative number */
}

/* The x87 is right for a positive base, and for a negative one to a
 * whole power. */
F64 rt_pow(F64 x, F64 y) {
  if (tosrun_fix[FIX_POW] && !(isfinite(x) && isfinite(y) && (x > 0 || (x < 0 && (fabs(y) >= 0x1p53 || (F64)(I64)y == y)))))
    return pow_odd(x, y);
  return x87_pow(x, y);
}

/* FSIN, FCOS and FPTAN take angles below 2^63.  For others: d is a whole
 * number m of 53 bits times 2^e.  Multiples of 4 in d*2/pi make no
 * difference, so of 2/pi only 192 bits count, from the one that stands
 * for 2 on; the product has the quadrant in its first two bits and then
 * the angle, as a part of one. */
static I64 big_angle(F64 d, F80 *angle) {
  static const U64 two_over_pi[] = {
      0xA2F9836E4E441529, 0xFC2757D1F534DDC0, 0xDB6295993C439041, 0xFE5163ABDEBBC561, 0xB7246E3A424DD2E0,
      0x06492EEA09D1921C, 0xFE1DEB1CB129A73E, 0xE88235F52EBB4484, 0xE99C7026B45F7E41, 0x3991D639835339F4,
      0x9C845F8BBDF9283B, 0x1FF897FFDE05980F, 0xEF2F118B5A0A6D1F, 0x6D367ECF27CB09B7, 0x4F463F669E5FEA2D,
      0x7527BAC7EBE5F17B, 0x3D0739F78A5292EA, 0x6BFB5FB11F8D5D08, 0x56033046FC7B6BAB};
  U64 u, m, w[3];
  memcpy(&u, &d, 8);
  m = (u & 0xFFFFFFFFFFFFF) | 0x10000000000000;
  I64 at = (I64)(u >> 52 & 0x7FF) - 1075 - 2, s = at & 63;
  for (I64 i = 0; i < 3; i++) {
    const U64 *t = two_over_pi + (at >> 6) + i;
    w[i] = s ? t[0] << s | t[1] >> (64 - s) : t[0];
  }
  unsigned __int128 c = (unsigned __int128)m * w[2], f;
  U64 low = (U64)c;
  c = (unsigned __int128)m * w[1] + (U64)(c >> 64);
  f = c + ((unsigned __int128)(m * w[0]) << 64);
  I64 q = (I64)(f >> 126);
  f = f << 2 | low >> 62;
  Bool neg = (Bool)(f >> 127);
  if (neg) {                       /* nearer to the next quadrant */
    f = -f;
    q++;
  }
  I64 z = 0;
  while (!(f >> 127)) {            /* it is never 0 */
    f <<= 1;
    z++;
  }
  F80 a = (F80)(U64)(f >> 64) * 0x1p-64L * 0xC90FDAA22168C235p-63L, scale = -z;
  __asm__("fscale" : "=t"(a) : "0"(a), "u"(scale));
  *angle = neg ? -a : a;
  return q & 3;
}

static F64 big_sin_from(F64 d, I64 quarters) {
  F80 a, r;
  if (!isfinite(d)) return d - d;
  I64 q = big_angle(fabs(d), &a);
  if (d < 0) {
    q = -q;
    a = -a;
  }
  q += quarters;
  if (q & 1) __asm__("fcos" : "=t"(r) : "0"(a));
  else __asm__("fsin" : "=t"(r) : "0"(a));
  return (F64)(q & 2 ? -r : r);
}
F64 big_sin(F64 d) { return big_sin_from(d, 0); }
F64 big_cos(F64 d) { return big_sin_from(d, 1); }
F64 big_tan(F64 d) {
  F80 a, s, c;
  if (!isfinite(d)) return d - d;
  I64 q = big_angle(fabs(d), &a);
  __asm__("fsincos" : "=t"(c), "=u"(s) : "0"(a));
  a = q & 1 ? -c / s : s / c;
  return (F64)(d < 0 ? -a : a);
}
