/* shot.c --- HostScrnShot() in a program: the picture as a PNG file.
 *
 * TOSRUN has libpng for this.  Here the deflate stream has the format's
 * fixed codes, and of all matches only two are tried: the byte before,
 * and the row above.  That makes most TempleOS screens a few KB. */
#include "../kernel/kernel.h"
#include "../host/host.h"
#include <fcntl.h>
#include <unistd.h>

typedef struct Buf { U8 *b; size_t n, cap; U64 acc; int nacc; Bool full; } Buf;

static void put(Buf *o, U8 c) {
  if (o->n == o->cap) {
    U8 *p = realloc(o->b, o->cap = o->cap ? 2 * o->cap : 16384);
    if (!p) o->full = TRUE, o->n = o->cap = 0;
    o->b = p ? p : o->b;
  }
  if (!o->full) o->b[o->n++] = c;
}

static void put32(Buf *o, U32 v) {
  for (int i = 24; i >= 0; i -= 8) put(o, (U8)(v >> i));
}

/* n bits, the lowest first. */
static void bits(Buf *o, U32 v, int n) {
  o->acc |= (U64)v << o->nacc;
  for (o->nacc += n; o->nacc >= 8; o->nacc -= 8, o->acc >>= 8) put(o, (U8)o->acc);
}

/* A code of n bits, the highest first. */
static void code(Buf *o, U32 v, int n) {
  U32 r = 0;
  for (int i = 0; i < n; i++) r |= (v >> i & 1) << (n - 1 - i);
  bits(o, r, n);
}

static void symbol(Buf *o, U32 s) {
  if (s < 144) code(o, 0x30 + s, 8);
  else if (s < 256) code(o, 0x190 + s - 144, 9);
  else if (s < 280) code(o, s - 256, 7);
  else code(o, 0xC0 + s - 280, 8);
}

/* The n bytes that were dist bytes before, again; n is 3 to 258. */
static void again(Buf *o, U32 n, U32 dist) {
  if (n == 258) symbol(o, 285);
  else if (n < 11) symbol(o, 254 + n);
  else {
    int e = 29 - __builtin_clz(n - 3);
    symbol(o, 257 + 4 * e + ((n - 3) >> e));
    bits(o, (n - 3) & ((1U << e) - 1), e);
  }
  if (dist < 5) code(o, dist - 1, 5);
  else {
    int e = 30 - __builtin_clz(dist - 1);
    code(o, 2 * e + ((dist - 1) >> e), 5);
    bits(o, (dist - 1) & ((1U << e) - 1), e);
  }
}

static void squeeze(Buf *o, const U8 *s, size_t n, size_t row) {
  U32 a = 1, b = 0;                /* Adler-32 */
  bits(o, 0x0178, 16);
  bits(o, 1 | 1 << 1, 3);          /* the last block; fixed codes */
  for (size_t i = 0; i < n;) {
    size_t best = 0, dist = 0, max = MinI64(258, n - i);
    for (int k = 0; k < 2; k++) {
      size_t d = k ? 1 : row, m = 0;
      if (i < d) continue;
      while (m < max && s[i + m] == s[i + m - d]) m++;
      if (m > best) best = m, dist = d;
    }
    if (best > 2) again(o, best, dist);
    else symbol(o, s[i]), best = 1;
    for (; best; best--, i++) a = (a + s[i]) % 65521, b = (b + a) % 65521;
  }
  symbol(o, 256);
  bits(o, 0, -o->nacc & 7);
  put32(o, b << 16 | a);
}

/* What was put since at is a chunk's name and data: its length goes before
 * them, and their sum after. */
static size_t chunk(Buf *o, const char *name) {
  put32(o, 0);
  for (int i = 0; i < 4; i++) put(o, (U8)name[i]);
  return o->n - 4;
}

static void chunk_end(Buf *o, size_t at) {
  if (o->full) return;
  U32 c = ~0U, n = (U32)(o->n - at - 4);
  for (size_t i = at; i < o->n; i++) {
    c ^= o->b[i];
    for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320 & -(c & 1));
  }
  put32(o, ~c);
  for (int i = 0; i < 4 && !o->full; i++) o->b[at - 4 + i] = (U8)(n >> (24 - 8 * i));
}

Bool HostScrnShot(U8 *filename) {
  HostFrame f = {0};
  Buf o = {0};
  if (!scrn_get(&f)) return FALSE;
  size_t row = 1 + (f.v.w + 1) / 2, at;
  U8 *s = calloc(row, f.v.h);
  if (s) {
    for (I64 y = 0; y < f.v.h; y++)
      for (I64 x = 0; x < f.v.w; x++) s[y * row + 1 + x / 2] |= (U8)(f.px[y * f.v.w + x] << (x & 1 ? 0 : 4));
    for (int i = 0; i < 8; i++) put(&o, (U8)"\x89PNG\r\n\x1A\n"[i]);
    at = chunk(&o, "IHDR");
    put32(&o, (U32)f.v.w), put32(&o, (U32)f.v.h);
    for (int i = 0; i < 5; i++) put(&o, (U8)"\4\3\0\0\0"[i]);
    chunk_end(&o, at);
    at = chunk(&o, "PLTE");
    for (int i = 0; i < 16; i++) put(&o, (U8)(f.pal[i] >> 16)), put(&o, (U8)(f.pal[i] >> 8)), put(&o, (U8)f.pal[i]);
    chunk_end(&o, at);
    at = chunk(&o, "IDAT");
    squeeze(&o, s, row * f.v.h, row);
    chunk_end(&o, at);
    chunk_end(&o, chunk(&o, "IEND"));
  }
  Bool ok = s && !o.full;
  int fd = ok ? open((char *)filename, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666) : -1;
  ok = fd >= 0;
  for (size_t i = 0; ok && i < o.n;) {
    ssize_t k = write(fd, o.b + i, o.n - i);
    if (k > 0) i += k;
    else ok = FALSE;
  }
  if (fd >= 0 && close(fd)) ok = FALSE;
  free(f.px);
  free(s);
  free(o.b);
  return ok;
}
