/* compress.c --- TempleOS LZW compression of .Z files (Kernel/Compress.HC).
 * Needed to read files from real TempleOS disks and ISOs. */
#include "../tosrun.h"
#include "kernel.h"
#include "../host/host.h"
#include <errno.h>

/* Both work on the U64 at the bit's byte, whatever their names say, but
 * touch only the bytes that matter. */
void BFieldOrU32(U8 *bf, I64 bit, U64 pattern) {
  U64 v = pattern << (bit & 7);
  U8 *p = bf + (bit >> 3);
  for (I64 i = 0; i < 8 && v; i++, v >>= 8) p[i] |= (U8)v;
}

U64 BFieldExtU32(U8 *bf, I64 bit, I64 size) {
  const U8 *p = bf + (bit >> 3);
  size &= 63;
  const I64 need = MinI64(((bit & 7) + size + 7) >> 3, 8);
  U64 v = 0;
  for (I64 i = 0; i < need; i++) v |= (U64)p[i] << (8 * i);
  return v >> (bit & 7) & ((1ULL << size) - 1);
}

void ArcEntryGet(CArcCtrl *c) {
  if (!c->entry_used) return;
  I64 i = c->free_idx;
  c->entry_used = FALSE;
  c->cur_entry = c->next_entry;
  c->cur_bits_in_use = c->next_bits_in_use;
  if (c->next_bits_in_use < ARC_BITS_MAX) {
    c->next_entry = &c->compress[i++];
    if (i == c->free_limit) {
      c->next_bits_in_use++;
      c->free_limit = 1 << c->next_bits_in_use;
    }
  } else {
    I64 n = 0;         /* in a damaged stream every entry can be in use */
    do
      if (++i == c->free_limit) i = c->min_table_entry;
    while (c->hash[i] && ++n < 1 << ARC_BITS_MAX);
    CArcEntry *tmp = &c->compress[i];
    c->next_entry = tmp;
    CArcEntry *tmp1 = (CArcEntry *)&c->hash[tmp->basecode];
    while (tmp1) {
      if (tmp1->next == tmp) {
        tmp1->next = tmp->next;
        break;
      }
      tmp1 = tmp1->next;
    }
  }
  c->free_idx = i;
}

I64 ArcDetermineCompressionType(const U8 *src, I64 size) {
  U64 v;
  for (; size >= 8; src += 8, size -= 8) {
    memcpy(&v, src, 8);
    if (v & 0x8080808080808080) return CT_8_BIT;
  }
  while (size-- > 0)
    if (*src++ & 0x80) return CT_8_BIT;
  return CT_7_BIT;
}

void ArcCompressBuf(CArcCtrl *c) {
  CArcEntry *tmp, *tmp1;
  I64 ch, basecode;
  U8 *src_ptr = c->src_buf + c->src_pos, *src_limit = c->src_buf + c->src_size;
  if (c->saved_basecode == U32_MAX)
    basecode = *src_ptr++;
  else
    basecode = c->saved_basecode;
  while (src_ptr < src_limit && c->dst_pos + c->cur_bits_in_use <= c->dst_size) {
    ArcEntryGet(c);
  ac_start:
    if (src_ptr >= src_limit) goto ac_done;
    ch = *src_ptr++;
    if ((tmp = c->hash[basecode])) do {
        if (tmp->ch == ch) {
          basecode = tmp - &c->compress[0];
          goto ac_start;
        }
      } while ((tmp = tmp->next));
    BFieldOrU32(c->dst_buf, c->dst_pos, (U32)basecode);
    c->dst_pos += c->cur_bits_in_use;
    c->entry_used = TRUE;
    tmp = c->cur_entry;
    tmp->basecode = basecode;
    tmp->ch = ch;
    tmp1 = (CArcEntry *)&c->hash[basecode];
    tmp->next = tmp1->next;
    tmp1->next = tmp;
    basecode = ch;
  }
ac_done:
  c->saved_basecode = basecode;
  c->src_pos = src_ptr - c->src_buf;
}

Bool ArcFinishCompression(CArcCtrl *c) {
  if (c->dst_pos + c->cur_bits_in_use <= c->dst_size) {
    BFieldOrU32(c->dst_buf, c->dst_pos, (U32)c->saved_basecode);
    c->dst_pos += c->next_bits_in_use;
    return TRUE;
  }
  return FALSE;
}

/* A damaged stream (a code that leads back to itself) ends the expansion:
 * dst_pos then stays short of dst_size. */
void ArcExpandBuf(CArcCtrl *c) {
  U8 *dst_ptr = c->dst_buf + c->dst_pos, *dst_limit = c->dst_buf + c->dst_size;
  I64 basecode, lastcode, code;
  CArcEntry *tmp, *tmp1;
  while (dst_ptr < dst_limit && c->stk_ptr != c->stk_base) *dst_ptr++ = *--c->stk_ptr;
  if (c->stk_ptr == c->stk_base && dst_ptr < dst_limit) {
    if (c->saved_basecode == U32_MAX) {
      lastcode = BFieldExtU32(c->src_buf, c->src_pos, c->next_bits_in_use);
      c->src_pos += c->next_bits_in_use;
      *dst_ptr++ = (U8)lastcode;
      ArcEntryGet(c);
      c->last_ch = lastcode;
    } else
      lastcode = c->saved_basecode;
    while (dst_ptr < dst_limit && c->src_pos + c->next_bits_in_use <= c->src_size) {
      basecode = BFieldExtU32(c->src_buf, c->src_pos, c->next_bits_in_use);
      c->src_pos += c->next_bits_in_use;
      if (c->cur_entry == &c->compress[basecode]) {
        *c->stk_ptr++ = (U8)c->last_ch;
        code = lastcode;
      } else
        code = basecode;
      while (code >= c->min_table_entry) {
        if (c->stk_ptr - c->stk_base >= (1 << ARC_BITS_MAX) - 1) {
          c->stk_ptr = c->stk_base;
          c->src_pos = c->src_size;
          goto damaged;
        }
        *c->stk_ptr++ = c->compress[code].ch;
        code = c->compress[code].basecode;
      }
      *c->stk_ptr++ = (U8)code;
      c->last_ch = code;
      c->entry_used = TRUE;
      tmp = c->cur_entry;
      tmp->basecode = lastcode;
      tmp->ch = (U8)c->last_ch;
      tmp1 = (CArcEntry *)&c->hash[lastcode];
      tmp->next = tmp1->next;
      tmp1->next = tmp;
      ArcEntryGet(c);
      while (dst_ptr < dst_limit && c->stk_ptr != c->stk_base) *dst_ptr++ = *--c->stk_ptr;
      lastcode = basecode;
    }
    c->saved_basecode = lastcode;
  }
damaged:
  c->dst_pos = dst_ptr - c->dst_buf;
}

/* c is all zero, but for its expansion stack. */
static void arc_ctrl_init(CArcCtrl *c, I64 compression_type) {
  c->stk_ptr = c->stk_base;
  c->min_bits = compression_type == CT_7_BIT ? 7 : 8;
  c->min_table_entry = 1 << c->min_bits;
  c->free_idx = c->min_table_entry;
  c->next_bits_in_use = c->min_bits + 1;
  c->free_limit = 1 << c->next_bits_in_use;
  c->saved_basecode = U32_MAX;
  c->entry_used = TRUE;
  ArcEntryGet(c);
  c->entry_used = TRUE;
}

CArcCtrl *ArcCtrlNew(Bool expand, I64 compression_type) {
  CArcCtrl *c = (CArcCtrl *)CAlloc(sizeof(CArcCtrl), NULL);
  if (expand) c->stk_base = MAlloc(1 << ARC_BITS_MAX, NULL);
  arc_ctrl_init(c, compression_type);
  return c;
}

void ArcCtrlDel(CArcCtrl *c) {
  Free(c->stk_base);
  Free(c);
}

/* ------------------------------------------------------------ a whole text at once */

/* The same codes as above, bit for bit, without lists: how many codes go on
 * from each one is enough to know which are free to be used again. */
enum { CODES = 1 << ARC_BITS_MAX, CELL_BITS = ARC_BITS_MAX + 2, CELLS = 1 << CELL_BITS };

typedef struct ArcCodes {
  I64 min, cur, next;              /* the code that is made now, and the one after it */
  I64 at, limit;
  I64 bits, next_bits;
  U64 busy[CODES / 64];            /* a bit for each code that others go on from, and for the characters */
  U16 kids[CODES], len[CODES];     /* len 0: this code stands for nothing now */
  U16 up[CODES];                   /* its text without the last character */
  union {
    const U8 *text[CODES];         /* expanding: its text, in what has come out */
    struct {                       /* compressing: */
      U8 ch[CODES];                /*   its last character */
      U32 cell[CELLS];             /*   hash table: up, ch and the code */
    };
  };
} ArcCodes;

enum { ARC_MEM = sizeof(CArcCtrl) + CODES };       /* what arc_make() and arc_expand() work in */
_Static_assert(sizeof(ArcCodes) <= ARC_MEM, "ARC_MEM");

static ArcCodes *codes_init(void *mem, I64 type) {
  ArcCodes *c = mem;
  memset(c, 0, offsetof(ArcCodes, up));
  c->bits = c->next_bits = type == CT_7_BIT ? 8 : 9;
  c->next = c->min = 1 << (c->bits - 1);
  c->at = c->min + 1;
  c->limit = 1 << c->bits;
  for (I64 i = 0; i < c->min; i++) c->kids[i] = c->len[i] = 1;
  memset(c->busy, 0xFF, c->min >> 3);
  return c;
}

static inline U32 cell_of(U32 key) { return key * 0x9E3779B1u >> (32 - CELL_BITS); }

static void cell_del(ArcCodes *c, U32 key) {
  U32 i = cell_of(key), j, v;
  while (c->cell[i] >> ARC_BITS_MAX != key) i = (i + 1) % CELLS;
  for (j = i; (v = c->cell[j = (j + 1) % CELLS]);)
    if ((j - cell_of(v >> ARC_BITS_MAX)) % CELLS >= (j - i) % CELLS) {
      c->cell[i] = v;
      i = j;
    }
  c->cell[i] = 0;
}

/* The code made now is up's text and one more character. */
static inline void code_set(ArcCodes *c, I64 up, I64 len) {
  c->up[c->cur] = (U16)up;
  c->len[c->cur] = (U16)len;
  c->kids[up]++;
  c->busy[up / 64] |= 1ULL << up % 64;
}

/* ArcEntryGet().  The code made last has none that goes on from it, so there
 * always is one to be found. */
static inline void codes_next(ArcCodes *c, Bool cells) {
  I64 i = c->at;
  c->cur = c->next;
  c->bits = c->next_bits;
  if (c->next_bits < ARC_BITS_MAX) {
    c->next = i++;
    if (i == c->limit) c->limit = 1 << ++c->next_bits;
  } else {
    i = (i + 1) % CODES;
    U64 w = i / 64, m = ~c->busy[w] >> i % 64 << i % 64;
    while (!m) m = ~c->busy[w = (w + 1) % (CODES / 64)];
    i = (I64)w * 64 + __builtin_ctzll(m);
    if (c->len[i]) {
      const U64 up = c->up[i];
      c->len[i] = 0;
      c->busy[up / 64] &= ~((U64)!--c->kids[up] << up % 64);
      if (cells) cell_del(c, (U32)up << 8 | c->ch[i]);
    }
    c->next = i;
  }
  c->at = i;
}

/* So much at a time; then an interrupt can come, for a task (not before
 * there are any), and an exception out of it. */
#define PIECE (1 << 20)

/* dst: room for size + sizeof(CArcCompress) + 8 bytes.  The result is how
 * many it takes, the header (still to be filled in) too; 0: more than size
 * and the header. */
static I64 arc_make(void *mem, I64 type, const U8 *src, I64 size, U8 *dst, Bool task) {
  if (size <= 0) return 0;
  ArcCodes *c = codes_init(mem, type);
  memset(c->cell, 0, sizeof c->cell);
  const U8 *end = src + size, *stop = task ? src + PIECE : end;
  const I64 room = (size + (I64)sizeof(CArcCompress)) << 3;
  I64 pos = (I64)sizeof(CArcCompress) << 3;
  U64 acc = 0;                     /* bits that are not in dst yet */
  int have = 0;
  U32 code = *src++;
  dst += sizeof(CArcCompress);
  while (src < end && pos + c->bits <= room) {
    U32 key, i, v;
    if (src >= stop) {
      IRQ_POLL();
      stop = src + PIECE;
    }
    codes_next(c, TRUE);
    do {
      if (src == end) goto done;
      key = code << 8 | *src++;
      for (i = cell_of(key); (v = c->cell[i]) && v >> ARC_BITS_MAX != key;) i = (i + 1) % CELLS;
      if (v) code = v % CODES;
    } while (v);
    acc |= (U64)code << have;
    have += (int)c->bits;
    pos += c->bits;
    if (have >= 32) {
      memcpy(dst, &acc, 4);
      dst += 4;
      acc >>= 32;
      have -= 32;
    }
    c->cell[i] = key << ARC_BITS_MAX | (U32)c->cur;
    c->ch[c->cur] = (U8)key;
    code_set(c, code, 1);
    code = (U8)key;
  }
done:
  if (src < end || pos + c->bits > room) return 0;
  acc |= (U64)code << have;
  memcpy(dst, &acc, 8);
  return (pos + c->next_bits + 7) >> 3;
}

/* The text of a code is the text of the one before it and one more character,
 * so it is in what has come out already.  FALSE: a damaged stream. */
static Bool arc_read(void *mem, const CArcCompress *arc, U8 *dst, Bool task) {
  if (!arc->expanded_size) return TRUE;
  ArcCodes *c = codes_init(mem, arc->compression_type);
  U8 chars[256 + 16];
  for (I64 i = 0; i < c->min; i++) c->text[chars[i] = (U8)i] = chars + i;
  const U8 *src = (const U8 *)arc, *limit = dst + arc->expanded_size, *last = dst, *stop = task ? dst + PIECE : limit;
  const I64 end = arc->compressed_size << 3;
  I64 pos = (I64)sizeof(CArcCompress) << 3, last_code = -1, last_len = 0;
  while (dst < limit) {
    if (dst >= stop) {
      IRQ_POLL();
      stop = dst + PIECE;
    }
    U32 v;
    I64 code;
    if (pos + 32 <= end) {
      memcpy(&v, src + (pos >> 3), 4);
      code = v >> (pos & 7) & ((1 << c->next_bits) - 1);
    } else if (pos + c->next_bits <= end)
      code = (I64)BFieldExtU32((U8 *)src, pos, c->next_bits);
    else
      return FALSE;
    pos += c->next_bits;
    const U8 *text = c->text[code];
    I64 n = c->len[code], left;
    if (!n) {                      /* it can be the one that is made now */
      if (code != c->cur || last_code < 0) return FALSE;
      text = last;
      n = last_len + 1;
    }
    if (limit - dst >= n + 16) {
      U8 *d = dst;
      left = n;
      do {
        memcpy(d, text, 16);
        d += 16;
        text += 16;
      } while ((left -= 16) > 0);
      if (code == c->cur) dst[n - 1] = *dst;
    } else
      for (left = MinI64(n, limit - dst), n = 0; n < left; n++) dst[n] = text[n];
    if (last_code >= 0) {
      c->text[c->cur] = last;
      code_set(c, last_code, last_len + 1);
    }
    codes_next(c, FALSE);
    if (c->next == code) return FALSE;
    last = dst;
    last_code = code;
    last_len = n;
    dst += n;
  }
  return TRUE;
}

/* Expand all of arc; the result is how many bytes came out: a damaged stream
 * gives what ArcExpandBuf() makes of it. */
static I64 arc_expand(void *mem, const CArcCompress *arc, U8 *dst, Bool task) {
  if (arc_read(mem, arc, dst, task)) return arc->expanded_size;
  CArcCtrl *c = mem;
  memset(c, 0, sizeof *c);
  c->stk_base = (U8 *)(c + 1);
  arc_ctrl_init(c, arc->compression_type);
  c->src_size = arc->compressed_size << 3;
  c->src_pos = sizeof(CArcCompress) << 3;
  c->src_buf = (U8 *)arc;
  c->dst_size = arc->expanded_size;
  c->dst_buf = dst;
  ArcExpandBuf(c);
  return c->dst_pos;
}

/* No code, of 8 bits or more, stands for more than 2^ARC_BITS_MAX bytes. */
static Bool arc_sane(const CArcCompress *a) {
  return CT_NONE <= a->compression_type && a->compression_type <= CT_8_BIT && a->expanded_size >= 0 &&
         a->expanded_size >> ARC_BITS_MAX <= a->compressed_size;
}

Bool arc_looks_valid(const U8 *buf, I64 size) {
  if (size < (I64)sizeof(CArcCompress)) return FALSE;
  const CArcCompress *a = (const CArcCompress *)buf;
  return a->compressed_size == size && arc_sane(a);
}

U8 *ExpandBuf(CArcCompress *arc, CTask *mem_task) {
  if (!arc_sane(arc)) throw_(CH8("Compress"));
  U8 *res = MAlloc(arc->expanded_size + 1, mem_task);
  res[arc->expanded_size] = 0;
  switch (arc->compression_type) {
    case CT_NONE: {
      const I64 have = ClampI64(arc->compressed_size - (I64)sizeof(CArcCompress), 0, arc->expanded_size);
      memcpy(res, (U8 *)arc + sizeof(CArcCompress), have);
      memset(res + have, 0, arc->expanded_size - have);         /* damaged, as below */
      break;
    }
    case CT_7_BIT:
    case CT_8_BIT: {
      void *volatile mem = NULL;
      KTRY {
        mem = MAlloc(ARC_MEM, NULL);
        const I64 have = arc_expand(mem, arc, res, TRUE);
        memset(res + have, 0, arc->expanded_size - have);       /* damaged: what is missing is 0 */
      } KCATCH {
        Free(mem);
        Free(res);
        rethrow();
      } KEND
      Free(mem);
      break;
    }
  }
  return res;
}

CArcCompress *CompressBuf(const U8 *src, I64 size, CTask *mem_task) {
  const I64 head = sizeof(CArcCompress);
  const volatile I64 type = ArcDetermineCompressionType(src, size);
  U8 *mem = MAlloc(ARC_MEM + size + head + 8, NULL), *dst = mem + ARC_MEM;
  volatile I64 made = 0;
  CArcCompress *volatile _arc = NULL;
  KTRY {
    made = arc_make(mem, type, src, size, dst, TRUE);
    _arc = (CArcCompress *)MAlloc(made ? made : size + head, mem_task);
  } KCATCH {
    Free(mem);
    rethrow();
  } KEND
  CArcCompress *arc = _arc;
  I64 n = made;
  if (n)
    memcpy((U8 *)arc + head, dst + head, n - head);
  else
    memcpy((U8 *)arc + head, src, size);
  arc->compressed_size = n ? n : size + head;
  arc->expanded_size = size;
  arc->compression_type = n ? type : CT_NONE;
  Free(mem);
  return arc;
}

/* ------------------------------------------------------------ before TempleOS's heap exists */

/* The text of a .Z file, malloc'ed, or NULL if it is not a good one
 * (or with errno ENOMEM: there is no memory for it). */
U8 *host_expand(const U8 *file, I64 size, I64 *_size) {
  const CArcCompress *arc = (const CArcCompress *)file;
  errno = 0;
  if (!arc_looks_valid(file, size)) return NULL;
  U8 *res = malloc(arc->expanded_size + 1);
  if (!res) return NULL;
  if (arc->compression_type == CT_NONE) {
    if (size - (I64)sizeof(CArcCompress) < arc->expanded_size) {
      free(res);
      return NULL;
    }
    memcpy(res, file + sizeof(CArcCompress), arc->expanded_size);
  } else {
    void *mem = malloc(ARC_MEM);
    if (!mem) {
      free(res);
      errno = ENOMEM;
      return NULL;
    }
    Bool ok = arc_expand(mem, arc, res, FALSE) == arc->expanded_size;
    free(mem);
    if (!ok) {
      free(res);
      return NULL;
    }
  }
  res[arc->expanded_size] = 0;
  *_size = arc->expanded_size;
  return res;
}

/* A .Z file with this text, malloc'ed, or NULL: no memory. */
U8 *host_compress(const U8 *src, I64 size, I64 *_size) {
  const I64 head = sizeof(CArcCompress);
  I64 type = ArcDetermineCompressionType(src, size), n;
  U8 *res = malloc(size + head + 8);
  void *mem = malloc(ARC_MEM);
  if (!res || !mem) {
    free(res);
    free(mem);
    return NULL;
  }
  memset(res, 0, head);
  if (!(n = arc_make(mem, type, src, size, res, FALSE))) {
    n = size + head;
    type = CT_NONE;
    memcpy(res + head, src, size);
  }
  free(mem);
  CArcCompress *arc = (CArcCompress *)res;
  arc->compression_type = type;
  arc->compressed_size = n;
  arc->expanded_size = size;
  *_size = n;
  return res;
}
