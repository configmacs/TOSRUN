/* print.c --- formatted printing (Kernel/StrPrint.HC).
 *
 * StrPrintJoin is the TempleOS Print() engine, ported line by line:
 * the same codes (%d %u %x %X %b %c %C %s %S %z %Z %f %e %g %n %p %P %q
 * %Q %D %T %F), the same flags (- 0 , t $ / h) and the same rounding.
 * Arguments are always 8-byte values, F64 as their bit pattern. */
#include "../tosrun.h"
#include "kernel.h"
#include <math.h>

#ifdef TOSRUN_RT
RT_WEAK(FileRead);                 /* the linker looks for %F in the program's strings */
#define FileRead(name, size, attr) (FileRead ? FileRead(name, size, attr) : NULL)
#endif

/* local_time_offset is in glbls.c */
void Date2Struct(CDateStruct *ds, I64 cdt);    /* date.c */
U8 *DocSave_hook(void *doc, I64 *_size);       /* adam */
Bool IsRaw(void);

I64 f2i(F64 d) { I64 r; memcpy(&r, &d, 8); return r; }
F64 i2f(I64 i) { F64 r; memcpy(&r, &i, 8); return r; }
/* HolyC's if (d) on an F64 tests its 64 bits (TEST RAX,RAX), so -0.0 is
 * true there. */
static Bool f64_true(F64 d) { I64 i; memcpy(&i, &d, 8); return i != 0; }

F64 Pow10I64(I64 i) {
  if (i > 308) return INFINITY;
  if (i < -308) return 0.0;
  if (!pow10_I64) return x87_pow10(i);    /* before the table is made */
  return pow10_I64[i + 309];
}

/* x86 CVTTSD2SI: out of range and NaN give I64_MIN */
I64 trunc_i64(F64 d) {
  if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0)) return I64_MIN;
  return (I64)d;
}

I64 FloorI64(I64 num, I64 to) {
  if (num >= 0) return num - num % to;
  num++;
  return num - num % to - to;
}

/* Where the text goes: a buffer that grows (end: where the room in it
 * ends), or the caller's, of which nobody knows how big it is (end NULL). */
typedef struct Out { U8 *dst, *buf, *end; } Out;

static void out_new(Out *o, U8 *dst) {
  if ((o->dst = o->buf = dst)) {
    o->end = NULL;
    return;
  }
  o->dst = o->buf = MAlloc(STR_LEN, NULL);
  o->end = o->buf + MSize(o->buf);
}

__attribute__((noinline)) static void out_grow(Out *o, I64 more) {
  const I64 have = o->dst - o->buf;
  U8 *b = MAlloc((have << 1) + more, NULL);
  memcpy(b, o->buf, have);
  Free(o->buf);
  o->buf = b;
  o->dst = b + have;
  o->end = b + MSize(b);
}

static inline void sput(Out *o, U8 ch) {
  if (o->dst == o->end) out_grow(o, 1);
  *o->dst++ = ch;
}

static void sput_n(Out *o, U8 ch, I64 n) {
  if (n <= 0) return;
  if (o->end && o->end - o->dst < n) out_grow(o, n);
  if (n < 16)
    while (n--) *o->dst++ = ch;
  else
    memset(o->dst, ch, n), o->dst += n;
}

static void sput_str(Out *o, const U8 *s, I64 n) {
  if (n <= 0) return;
  if (o->end && o->end - o->dst < n) out_grow(o, n);
  if (!o->end && (U64)(o->dst - s) < (U64)n)       /* onto itself: one by one, as TempleOS */
    while (n--) *o->dst++ = *s++;
  else
    memmove(o->dst, s, n), o->dst += n;
}

static void out_str(Out *o, const U8 *ptr, I64 len, I64 flags) {
  I64 i = ptr ? StrLen(ptr) : 0;
  if (flags & PRTF_TRUNCATE && i > len) i = MaxI64(len, 0);
  if (!(flags & PRTF_LEFT_JUSTIFY)) sput_n(o, CH_SPACE, len - i);
  sput_str(o, ptr, i);
  if (flags & PRTF_LEFT_JUSTIFY) sput_n(o, CH_SPACE, len - i);
}

U8 *MPrintTime(I64 cdt) {
  CDateStruct ds;
  Date2Struct(&ds, cdt + local_time_offset);
  return MStrPrint((U8 *)"%02d:%02d:%02d", (I64)ds.hour, (I64)ds.min, (I64)ds.sec);
}

U8 *MPrintDate(I64 cdt) {
  CDateStruct ds;
  Date2Struct(&ds, cdt + local_time_offset);
  return MStrPrint((U8 *)"%02d/%02d/%02d", (I64)ds.mon, (I64)ds.day_of_mon, (I64)(ds.year % 100));
}

U8 *MPrintQ(const U8 *ptr, I64 flags) {
  Out out, *const o = &out;
  U8 buf2[8];
  out_new(o, NULL);
  I64 ch;
  if (ptr)
    while ((ch = *ptr++)) {
      switch (ch) {
        case '$':
          if (flags & PRTF_DOLLAR) {
            sput(o, '\\');
            sput(o, 'd');
          } else {
            sput(o, ch);
            sput(o, ch);
          }
          break;
        case '%':
          sput(o, ch);
          if (flags & PRTF_SLASH) sput(o, ch);
          break;
        case '\n': sput(o, '\\'); sput(o, 'n'); break;
        case '\r': sput(o, '\\'); sput(o, 'r'); break;
        case '\t': sput(o, '\\'); sput(o, 't'); break;
        case '"':
        case '\\':
          sput(o, '\\');
          sput(o, ch);
          break;
        default:
          if (ch >= CH_SHIFT_SPACE && ch != 0x7F)
            sput(o, ch);
          else {
            StrPrint(buf2, (U8 *)"\\x%02X", ch);
            for (U8 *p2 = buf2; *p2;) sput(o, *p2++);
          }
      }
    }
  sput(o, 0);
  return o->buf;
}

U8 *MPrintq(const U8 *ptr, I64 flags) {
  Out out, *const o = &out;
  out_new(o, NULL);
  I64 i, j, ch, ch1;
  if (ptr)
    while ((ch = *ptr++)) {
      ch1 = *ptr;
      switch (ch) {
        case '\\':
          switch (ch1) {
            case '0': sput(o, 0); ptr++; break;
            case '\'': sput(o, '\''); ptr++; break;
            case '`': sput(o, '`'); ptr++; break;
            case '"': sput(o, '"'); ptr++; break;
            case '\\': sput(o, '\\'); ptr++; break;
            case 'd': sput(o, '$'); ptr++; break;
            case 'n': sput(o, '\n'); ptr++; break;
            case 'r': sput(o, '\r'); ptr++; break;
            case 't': sput(o, '\t'); ptr++; break;
            case 'x':
            case 'X':
              i = 0;
              ptr++;
              for (j = 0; j < 2; j++) {
                ch1 = ToUpper(*ptr++);
                if (Bt(char_bmp_hex_numeric, ch1)) {
                  if (ch1 <= '9')
                    i = (i << 4) + ch1 - '0';
                  else
                    i = (i << 4) + ch1 - 'A' + 10;
                } else {
                  ptr--;
                  break;
                }
              }
              sput(o, i);
              break;
            default:
              sput(o, ch);
          }
          break;
        case '$':
          sput(o, ch);
          if (ch1 == '$') ptr++;
          break;
        case '%':
          sput(o, ch);
          if (flags & PRTF_SLASH && ch1 == '%') ptr++;
          break;
        default:
          sput(o, ch);
      }
    }
  sput(o, 0);
  return o->buf;
}

static const U8 sys_pos_pows_lets[] = " KMGTPEZY";
static const U8 sys_neg_pows_lets[] = {' ', 'm', 0xE6, 'n', 'p', 'f', 'a', 'z', 'y', 0};

/* That of 1000 to the power of i, blank where there is none. */
static U8 pow_let(I64 i) {
  if (i < -8 || i > 8) return CH_SPACE;
  return i < 0 ? sys_neg_pows_lets[-i] : sys_pos_pows_lets[i];
}

#define TMP_BUF_LEN 256
#define SLOP 8
static void fun_seg_print(U8 *buf, I64 size, void *addr, I64 field_len, I64 flags);
#define NEED_ARG(n) do { if (cur_arg + (n) > argc) throw_(CH8("StrPrint")); } while (0)

__attribute__((always_inline)) static inline U64 mod_u64(U64 *m, U64 d) {
  U64 r = *m % d;
  *m /= d;
  return r;
}

U8 *StrPrintJoin(U8 *dst, const U8 *fmt, I64 argc, const I64 *argv) {
  I64 i, j, l, ch, k, k0, n, n0, len, dec_len, flags, aux_fmt_num, comma_cnt = 0, comma_fmt_cnt = 0, cur_arg = 0;
  U64 m;
  F64 d, d1;
  U8 *ptr, tmp_buf[TMP_BUF_LEN], tmp_buf2[TMP_BUF_LEN * 2];
  Out out, *const o = &out;
  if (!fmt) throw_(CH8("StrPrint"));
  out_new(o, dst);
  while ((ch = *fmt++)) {
    if (ch != '%') {
      sput(o, ch);
      continue;
    }
    flags = 0;
    if (*fmt == '-') {
      flags |= PRTF_LEFT_JUSTIFY;
      fmt++;
    }
    if (*fmt == '0') {
      flags |= PRTF_PAD_ZERO;
      fmt++;
    }
    len = 0;
    while ('0' <= *fmt && *fmt <= '9') len = len * 10 + *fmt++ - '0';
    if (*fmt == '*') {
      fmt++;
      NEED_ARG(1);
      len = argv[cur_arg++];
    }
    dec_len = 0;
    if (*fmt == '.') {
      fmt++;
      while ('0' <= *fmt && *fmt <= '9') dec_len = dec_len * 10 + *fmt++ - '0';
      if (*fmt == '*') {
        fmt++;
        NEED_ARG(1);
        dec_len = argv[cur_arg++];
      }
      flags |= PRTF_DECIMAL;
    }
    aux_fmt_num = 0;
    while (TRUE) {
      switch (*fmt) {
        case '$': flags |= PRTF_DOLLAR; fmt++; continue;
        case '/': flags |= PRTF_SLASH; fmt++; continue;
        case ',': flags |= PRTF_COMMA; fmt++; continue;
        case 't': flags |= PRTF_TRUNCATE; fmt++; continue;
        case 'l': fmt++; continue;
        case 'h':
          fmt++;
          flags |= PRTF_AUX_FMT_NUM;
          if (*fmt == '?') {
            fmt++;
            flags |= PRTF_QUESTION;
          } else if (*fmt == '*') {
            fmt++;
            NEED_ARG(1);
            aux_fmt_num = argv[cur_arg++];
          } else {
            if (*fmt == '-') {
              fmt++;
              flags |= PRTF_NEG_AUX_FMT_NUM;
            }
            while ('0' <= *fmt && *fmt <= '9') aux_fmt_num = aux_fmt_num * 10 + *fmt++ - '0';
            if (flags & PRTF_NEG_AUX_FMT_NUM) aux_fmt_num = -aux_fmt_num;
          }
          continue;
      }
      break;
    }
    k = 0;
    switch (*fmt++) {
      case 'F':
        NEED_ARG(1);
        if (flags & PRTF_DOLLAR)
          ptr = DocSave_hook((void *)argv[cur_arg++], NULL);
        else
          ptr = FileRead((U8 *)argv[cur_arg++], NULL, NULL);
        goto out_free;
      case 'Q':
        NEED_ARG(1);
        ptr = MPrintQ((U8 *)argv[cur_arg++], flags);
        goto out_free;
      case 'q':
        NEED_ARG(1);
        ptr = MPrintq((U8 *)argv[cur_arg++], flags);
        goto out_free;
      case 'D':
        NEED_ARG(1);
        ptr = MPrintDate(argv[cur_arg++]);
        goto out_free;
      case 'T':
        NEED_ARG(1);
        ptr = MPrintTime(argv[cur_arg++]);
      out_free:
        out_str(o, ptr, len, flags);
        Free(ptr);
        break;
      case 's':
        NEED_ARG(1);
        ptr = (U8 *)argv[cur_arg++];
        goto out_plain;
      case 'S':
        NEED_ARG(1);
        ptr = Define((U8 *)argv[cur_arg++]);
        goto out_plain;
      case 'z':
        NEED_ARG(2);
        ptr = LstSub(argv[cur_arg], (U8 *)argv[cur_arg + 1]);
        cur_arg += 2;
        goto out_plain;
      case 'Z':
        NEED_ARG(2);
        ptr = DefineSub(argv[cur_arg], (U8 *)argv[cur_arg + 1]);
        cur_arg += 2;
      out_plain:
        out_str(o, ptr, len, flags);
        break;
      case 'c':
        NEED_ARG(1);
        memcpy(tmp_buf, &argv[cur_arg++], 8);
        tmp_buf[8] = 0;
        goto out_chars;
      case 'C':
        NEED_ARG(1);
        memcpy(tmp_buf, &argv[cur_arg++], 8);
        tmp_buf[8] = 0;
        for (ptr = tmp_buf; *ptr; ptr++) *ptr = ToUpper(*ptr);
      out_chars:
        if (!(flags & PRTF_AUX_FMT_NUM)) aux_fmt_num = 1;
        while (aux_fmt_num-- > 0) out_str(o, tmp_buf, len, flags);
        break;
      case 'p':
        NEED_ARG(1);
        fun_seg_print(tmp_buf, TMP_BUF_LEN, (void *)argv[cur_arg++], len, flags);
        out_str(o, tmp_buf, len, flags);
        break;
      case 'P':
        NEED_ARG(1);
        fun_seg_print(tmp_buf, TMP_BUF_LEN, (void *)argv[cur_arg], len, flags);
        if (!IsRaw() || dst) {
          StrPrint(tmp_buf2, (U8 *)"$LK,\"%s\",A=\"AD:0x%X\"$", tmp_buf, argv[cur_arg]);
          out_str(o, tmp_buf2, len, flags);
        } else
          out_str(o, tmp_buf, len, flags);
        cur_arg++;
        break;
      case 'd':
        NEED_ARG(1);
        m = (U64)argv[cur_arg++];
        if ((I64)m < 0) {
          flags |= PRTF_NEG;
          m = -m;
        }
      sp_out_dec:
        if (flags & PRTF_AUX_FMT_NUM) {
          if (!len) len = 12;
          d = (F64)(I64)m;           /* d=m: m is an I64 there, FILD */
          goto sp_out_eng;
        }
        if (flags & PRTF_COMMA) {
          comma_fmt_cnt = comma_cnt = 3;
          do {
            tmp_buf[k++] = mod_u64(&m, 10) + '0';
            if (!m) break;
            if (!--comma_cnt) {
              tmp_buf[k++] = ',';
              comma_cnt = 3;
            }
          } while (k < TMP_BUF_LEN - SLOP);
        sp_out_comma_num:
          i = flags & PRTF_NEG ? 1 : 0;
          if (len < 0) len = 0;
          if (flags & PRTF_TRUNCATE && k + i > len) k = len - i;
          if (k < 0) k = 0;
          if (flags & PRTF_PAD_ZERO) {
            if (flags & PRTF_NEG) sput(o, '-');
            comma_cnt = (len - k - i + comma_fmt_cnt - comma_cnt + 1) % (comma_fmt_cnt + 1) + 1;
            for (; i < len - k; i++) {
              if (!--comma_cnt) {
                sput(o, ',');
                comma_cnt = comma_fmt_cnt;
                if (++i >= len - k) break;
              }
              sput(o, '0');
            }
          } else {
            for (; i < len - k; i++) sput(o, CH_SPACE);
            if (flags & PRTF_NEG) sput(o, '-');
          }
        } else {
          do {
            tmp_buf[k++] = mod_u64(&m, 10) + '0';
            if (!m) break;
          } while (k < TMP_BUF_LEN - SLOP);
        sp_out_num:
          i = flags & PRTF_NEG ? 1 : 0;
          if (len < 0) len = 0;
          if (flags & PRTF_TRUNCATE && k + i > len) k = len - i;
          if (k < 0) k = 0;
          if (flags & PRTF_PAD_ZERO) {
            if (flags & PRTF_NEG) sput(o, '-');
            for (; i < len - k; i++) sput(o, '0');
          } else {
            for (; i < len - k; i++) sput(o, CH_SPACE);
            if (flags & PRTF_NEG) sput(o, '-');
          }
        }
        for (i = k - 1; i >= 0; i--) sput(o, tmp_buf[i]);
        break;
      case 'u':
        NEED_ARG(1);
        m = (U64)argv[cur_arg++];
        goto sp_out_dec;
      case 'f':
        NEED_ARG(1);
        d = i2f(argv[cur_arg++]);
        if (signbit(d)) {       /* that is how TempleOS compiles d<0 */
          flags |= PRTF_NEG;
          d = -d;
        }
        if (d == INFINITY) {
        sp_out_inf:
          i = flags & PRTF_NEG ? 1 : 0;
          k = 1;
          if (len < 0) len = 0;
          if (flags & PRTF_TRUNCATE && k + i > len) k = len - i;
          if (k < 0) k = 0;
          for (; i < len - k; i++) sput(o, CH_SPACE);
          if (flags & PRTF_NEG) sput(o, '-');
          for (i = 0; i < k; i++) sput(o, 0xEC);   /* infinity sign */
          break;
        }
      sp_out_f:
        if (dec_len < 0) dec_len = 0;
        n = trunc_i64(x87_log10(d));
        if ((i = dec_len)) {
          if (flags & PRTF_COMMA) i = i - i / 4;
          if (n + i > 17) {
            n += i - 17;
            d = x87_mul(d, Pow10I64(i - n));
          } else {
            n = 0;
            d = x87_mul(d, Pow10I64(i));
          }
          i = dec_len;
        } else if (n > 17) {
          n -= 17;
          d = x87_mul(d, Pow10I64(-n));
        } else
          n = 0;
        m = (U64)trunc_i64(nearbyint(d));
        if (flags & PRTF_COMMA) {
          comma_cnt = i & 3;
          while (i-- && k < TMP_BUF_LEN - SLOP) {
            if (i > 2 && !comma_cnt--) {
              tmp_buf[k++] = ',';
              comma_cnt = 2;
              if (!--i) break;
            }
            if (n) {
              n--;
              tmp_buf[k++] = '0';
            } else
              tmp_buf[k++] = mod_u64(&m, 10) + '0';
            if (!i) break;
          }
        } else {
          while (i-- && k < TMP_BUF_LEN - SLOP) {
            if (n) {
              n--;
              tmp_buf[k++] = '0';
            } else
              tmp_buf[k++] = mod_u64(&m, 10) + '0';
          }
        }
        if (dec_len) tmp_buf[k++] = '.';
        if (flags & PRTF_COMMA) {
          comma_cnt = 3;
          do {
            if (n) {
              n--;
              tmp_buf[k++] = '0';
            } else
              tmp_buf[k++] = mod_u64(&m, 10) + '0';
            if (!m) break;
            if (!--comma_cnt) {
              tmp_buf[k++] = ',';
              comma_cnt = 3;
            }
          } while (k < TMP_BUF_LEN - SLOP);
        } else {
          do {
            if (n) {
              n--;
              tmp_buf[k++] = '0';
            } else
              tmp_buf[k++] = mod_u64(&m, 10) + '0';
            if (!m) break;
          } while (k < TMP_BUF_LEN - SLOP);
        }
        goto sp_out_num;
      case 'e':
        if (!len) len = 12;
        flags |= PRTF_TRUNCATE;
        NEED_ARG(1);
        d = i2f(argv[cur_arg++]);
        if (signbit(d)) {       /* that is how TempleOS compiles d<0 */
          flags |= PRTF_NEG;
          d = -d;
        }
        if (d == INFINITY) goto sp_out_inf;
        n = f64_true(d) ? trunc_i64(floor(x87_log10(d))) : 0;
      sp_out_e:
        d = x87_div(d, Pow10I64(n));
        k0 = k;
        for (l = 0; l < 2; l++) {
          n0 = n;
          if (n < 0) {
            n = -n;
            flags |= PRTF_NEG_E;
          } else
            flags &= ~PRTF_NEG_E;
          i = 3;
          {
            U64 un = (U64)n;
            do tmp_buf[k++] = mod_u64(&un, 10) + '0';
            while (un && i--);
            n = (I64)un;
          }
          if (flags & PRTF_NEG_E) tmp_buf[k++] = '-';
          tmp_buf[k++] = 'e';
          dec_len = len - k - 2;
          if (flags & PRTF_NEG) dec_len--;
          if (f64_true(d)) {
            d1 = x87_add_half(d, Pow10I64(-dec_len));
            if (d1 < 1.0) {
              d = x87_mul(d, 10);
              n = n0 - 1;
              k = k0;
            } else if (d1 >= 10) {
              d = x87_div(d, 10);
              n = n0 + 1;
              k = k0;
            } else
              break;
          } else
            break;
        }
        goto sp_out_f;
      case 'g':
        if (!len) len = 12;
        flags |= PRTF_TRUNCATE;
        NEED_ARG(1);
        d = i2f(argv[cur_arg++]);
        if (signbit(d)) {       /* that is how TempleOS compiles d<0 */
          flags |= PRTF_NEG;
          d = -d;
        }
        if (d == INFINITY) goto sp_out_inf;
        n = f64_true(d) ? trunc_i64(floor(x87_log10(d))) : 0;
        if (n >= len - 1 - dec_len || n < -(dec_len - 1))
          goto sp_out_e;
        else
          goto sp_out_f;
      case 'n':
        if (!len) len = 12;
        flags |= PRTF_TRUNCATE;
        NEED_ARG(1);
        d = i2f(argv[cur_arg++]);
        if (signbit(d)) {       /* that is how TempleOS compiles d<0 */
          flags |= PRTF_NEG;
          d = -d;
        }
      sp_out_eng:
        if (d == INFINITY) goto sp_out_inf;
        n = f64_true(d) ? FloorI64(trunc_i64(floor(x87_log10(d))), 3) : 0;
        d = x87_div(d, Pow10I64(n));
        if (n < 0) {
          n = -n;
          flags |= PRTF_NEG_E;
        }
        if (flags & PRTF_AUX_FMT_NUM && -24 <= n && n <= 24) {
          if (flags & PRTF_QUESTION) {
            i = flags & PRTF_NEG_E ? -n / 3 : n / 3;
            j = 0;
          } else {
            j = flags & PRTF_NEG_E ? -n - aux_fmt_num : n - aux_fmt_num;
            d = x87_mul(d, Pow10I64(j));
            i = aux_fmt_num / 3;
          }
          if (i || len) tmp_buf[k++] = pow_let(i);
          if (!(flags & PRTF_DECIMAL)) {
            dec_len = len - k - 2;
            if (flags & PRTF_NEG) dec_len--;
            if (j > 0) {
              if (flags & PRTF_COMMA)
                dec_len -= 4 * j / 3;
              else
                dec_len -= j;
            }
            d1 = x87_add_half(d, Pow10I64(-dec_len + 1));
            if (d1 >= 10) {
              dec_len--;
              if (d1 >= 100) dec_len--;
            }
          }
        } else {
          i = 3;
          {
            U64 un = (U64)n;
            do tmp_buf[k++] = mod_u64(&un, 10) + '0';
            while (un && i--);
            n = (I64)un;
          }
          if (flags & PRTF_NEG_E) tmp_buf[k++] = '-';
          tmp_buf[k++] = 'e';
          if (!dec_len) {
            dec_len = len - k - 2;
            if (flags & PRTF_NEG) dec_len--;
            d1 = x87_add_half(d, Pow10I64(-dec_len + 1));
            if (d1 >= 10) {
              dec_len--;
              if (d1 >= 100) dec_len--;
            }
          }
        }
        if (flags & PRTF_COMMA) {
          if (len && dec_len > 0 && !(dec_len & 3)) tmp_buf[k++] = ',';
          dec_len -= dec_len / 4;
        }
        goto sp_out_f;
      case 'X':
      case 'x': {
        U8 base_ch = fmt[-1] == 'X' ? 'A' : 'a';
        NEED_ARG(1);
        m = (U64)argv[cur_arg++];
        if (flags & PRTF_COMMA) {
          comma_fmt_cnt = comma_cnt = 4;
          do {
            tmp_buf[k] = (m & 15) + '0';
            if (tmp_buf[k] > '9') tmp_buf[k] += base_ch - 0x3A;
            k++;
            m >>= 4;
            if (!m) break;
            if (!--comma_cnt) {
              tmp_buf[k++] = ',';
              comma_cnt = 4;
            }
          } while (k < TMP_BUF_LEN - SLOP);
          goto sp_out_comma_num;
        }
        do {
          tmp_buf[k] = (m & 15) + '0';
          if (tmp_buf[k] > '9') tmp_buf[k] += base_ch - 0x3A;
          k++;
          m >>= 4;
        } while (m && k < TMP_BUF_LEN - SLOP);
        goto sp_out_num;
      }
      case 'b':
      case 'B':
        NEED_ARG(1);
        m = (U64)argv[cur_arg++];
        if (flags & PRTF_COMMA) {
          comma_fmt_cnt = comma_cnt = 4;
          do {
            tmp_buf[k++] = (m & 1) + '0';
            m >>= 1;
            if (!m) break;
            if (!--comma_cnt) {
              tmp_buf[k++] = ',';
              comma_cnt = 4;
            }
          } while (k < TMP_BUF_LEN - SLOP);
          goto sp_out_comma_num;
        }
        do {
          tmp_buf[k++] = (m & 1) + '0';
          m >>= 1;
        } while (m && k < TMP_BUF_LEN - SLOP);
        goto sp_out_num;
      case '%':
        sput(o, '%');
        break;
    }
  }
  sput(o, 0);
  return o->buf;
}

/* C callers pass 8-byte args through C varargs */
#define COLLECT_ARGS(last)                        \
  I64 argv[64];                                   \
  I64 argc = 0;                                   \
  {                                               \
    va_list ap;                                   \
    va_start(ap, last);                           \
    argc = count_args(fmt);                       \
    for (I64 _i = 0; _i < argc; _i++) argv[_i] = va_arg(ap, I64); \
    va_end(ap);                                   \
  }

/* number of argument slots a format consumes (for C callers) */
static I64 count_args(const U8 *fmt) {
  I64 n = 0;
  while (*fmt) {
    if (*fmt++ != '%') continue;
    if (*fmt == '%') {
      fmt++;
      continue;
    }
    while (*fmt && strchr("-0123456789.$/,tlh?", *fmt)) fmt++;
    while (*fmt == '*') {
      n++;
      fmt++;
      while (*fmt && strchr("-0123456789.$/,tlh?*", *fmt)) {
        if (*fmt == '*') n++;
        fmt++;
      }
    }
    if (!*fmt) break;
    n += (*fmt == 'z' || *fmt == 'Z') ? 2 : 1;
    fmt++;
  }
  return n > 64 ? 64 : n;
}

U8 *StrPrint(U8 *dst, const U8 *fmt, ...) {
  COLLECT_ARGS(fmt);
  return StrPrintJoin(dst, fmt, argc, argv);
}

U8 *CatPrint(U8 *_dst, const U8 *fmt, ...) {
  COLLECT_ARGS(fmt);
  U8 *dst = _dst;
  while (*dst) dst++;
  StrPrintJoin(dst, fmt, argc, argv);
  return _dst;
}

U8 *MStrPrint(const U8 *fmt, ...) {
  COLLECT_ARGS(fmt);
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv), *res = StrNew(buf, NULL);
  Free(buf);
  return res;
}

void Print(const U8 *fmt, ...) {
  COLLECT_ARGS(fmt);
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  PutS(buf);
  Free(buf);
}

/* HolyC entry points: (fixed args, argc, argv) */
U8 *StrPrint_hc(U8 *dst, U8 *fmt, I64 argc, I64 *argv) { return StrPrintJoin(dst, fmt, argc, argv); }
U8 *CatPrint_hc(U8 *_dst, U8 *fmt, I64 argc, I64 *argv) {
  U8 *dst = _dst;
  while (*dst) dst++;
  StrPrintJoin(dst, fmt, argc, argv);
  return _dst;
}
U8 *MStrPrint_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv), *res = StrNew(buf, NULL);
  Free(buf);
  return res;
}
void Print_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  PutS(buf);
  Free(buf);
}

/* printf-style helper for C code (host side messages) */
U8 *kfmt(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  char *s = NULL;
  if (vasprintf(&s, fmt, ap) < 0) s = NULL;
  va_end(ap);
  U8 *r = StrNew((U8 *)(s ? s : ""), NULL);
  free(s);
  return r;
}

/* ------------------------------------------------------------ FunSeg */

#ifndef TOSRUN_RT
static Bool has_lower(const U8 *s) {
  for (; *s; s++)
    if ('a' <= *s && *s <= 'z') return TRUE;
  return FALSE;
}

/* A report about a program that has written over its symbols must not
 * fault on them. */
Bool sym_mem(const void *p, U64 n) {
  extern char __executable_start, _end;
  U64 lo = (U64)&__executable_start;
  return in_mem((U64)p, n) || ((U64)p - lo < (U64)&_end - lo && n <= (U64)&_end - (U64)p);
}

Bool sym_name_ok(const U8 *s) {
  for (I64 i = 0; i < STR_LEN; i++) {
    if (!sym_mem(s + i, 1)) return FALSE;
    if (!s[i]) return i > 0;
  }
  return FALSE;
}

/* FALSE: it is broken, and so is what it says about the next one. */
static Bool hash_fun_seg_find(CHashTable *h, U8 *addr, Bool *_hl, U64 *_best, CHash **_res) {
  Bool hl = *_hl, ok = TRUE;
  U64 best = *_best;
  CHash *res = *_res;
  if (!sym_mem(h, sizeof(CHashTable)) || (U64)h->mask > 0xFFFFF || !sym_mem(h->body, (h->mask + 1) * 8)) return FALSE;
  for (I64 i = 0; i <= h->mask && ok; i++) {
    I64 left = SYM_CHAIN_MAX;
    for (CHash *t = h->body[i]; t; t = t->next) {
      U64 j = 0;
      if (!sym_mem(t, sizeof(CHashGeneric)) || !left--) {
        ok = FALSE;
        break;
      }
      if (t->type & HTT_FUN) {
        CHashFun *f = (CHashFun *)t;
        if (sym_mem(f, sizeof(CHashFun)) && !Bt(&f->flags, Cf_EXTERN) && !Bt(&f->flags, Ff_INTERNAL)) j = (U64)f->exe_addr;
      } else if (t->type & HTT_EXPORT_SYS_SYM)
        j = ((CHashExport *)t)->val;
      if (!j) continue;
      j = (U64)addr - j;
      if ((I64)j >= 0 && j <= best && sym_name_ok(t->str)) {
        if (t->type & HTT_EXPORT_SYS_SYM) {
          if (j < best || (j == best && !hl)) {
            hl = has_lower(t->str);
            best = j;
            res = t;
          }
        } else if (j < best || (j == best && ((res && res->type & HTT_EXPORT_SYS_SYM) || !hl))) {
          hl = has_lower(t->str);
          best = j;
          res = t;
        }
      }
    }
  }
  *_hl = hl;
  *_best = best;
  *_res = res;
  return ok;
}

CHash *FunSegFind(U8 *addr, I64 *_offset) {
  CHash *res = NULL;
  Bool hl = FALSE;
  U64 best = 0xFFFF;
  U64 start;
  const char *tname;
  U8 *thunk;
  const char *name = NULL;
  void *fn = thunk_fn(addr, &thunk, &name);
  if (fn) {               /* a thunk: the kernel function it calls */
    if (!name && host_fun_find((U64)fn, &start, &tname, NULL)) name = tname;
    if (name && adam_task) res = HashFind((U8 *)name, adam_task->hash_table, HTT_FUN | HTT_EXPORT_SYS_SYM, 1);
    if (_offset) *_offset = res ? (I64)(addr - thunk) : (I64)best;
    return res;
  }
  if (!mem_place((U64)addr) && host_fun_find((U64)addr, &start, &tname, NULL)) {
    /* Host code: the C function around it, by its TempleOS name.  A C
     * helper TempleOS has no name for gets none (it prints as hex). */
    if (tname && adam_task)
      res = HashFind((U8 *)tname, adam_task->hash_table, HTT_FUN | HTT_EXPORT_SYS_SYM, 1);
    if (_offset) *_offset = res ? (I64)((U64)addr - start) : (I64)best;
    return res;
  }
  Bool adams = FALSE;
  int tables = 0;
  for (CHashTable *h = Fs ? Fs->hash_table : NULL; h && tables < 256; h = h->next, tables++) {
    adams |= h == adam_task->hash_table;
    if (!hash_fun_seg_find(h, addr, &hl, &best, &res)) break;
  }
  if (!adams && adam_task) hash_fun_seg_find(adam_task->hash_table, addr, &hl, &best, &res);
  if (_offset) *_offset = best;
  return res;
}
#else
/* A program has names for reports (rt_fun_at()), but no symbols. */
CHash *FunSegFind(U8 *addr, I64 *_offset) {
  if (_offset) *_offset = 0xFFFF;
  return NULL;
}
#endif

/* buf has room for size characters. */
static void fun_seg_print(U8 *buf, I64 size, void *addr, I64 field_len, I64 flags) {
  I64 offset;
  field_len = flags & PRTF_TRUNCATE ? MinI64(field_len, size - 1) : 0;
  if (addr) {
#ifdef TOSRUN_RT
    const Bool is_fun = TRUE;
    const U8 *str = rt_fun_at(addr, &offset);
    if (str) {
#else
    CHash *t = FunSegFind(addr, &offset);
    if (t) {
      Bool is_fun = (t->type & HTT_FUN) != 0;
      U8 *str = t->str;
#endif
      if (offset > 0xFFFF) offset = 0xFFFF;
      U8 *str2 = is_fun ? MStrPrint((U8 *)"&%s", str) : StrNew(str, NULL);
      if (StrLen(str2) > size - 8) str2[size - 8] = 0;       /* and "+0x1234" */
      if (flags & PRTF_COMMA) {
        if (!field_len || (flags & PRTF_LEFT_JUSTIFY && StrLen(str2) < field_len))
          StrCpy(buf, str2);
        else
          StrPrint(buf, (U8 *)"%*ts", field_len, str2);
      } else if (field_len && field_len > 7) {
        if (flags & PRTF_LEFT_JUSTIFY && StrLen(str2) < field_len - 7)
          StrPrint(buf, (U8 *)"%s+0x%04X", str2, offset);
        else
          StrPrint(buf, (U8 *)"%*ts+0x%04X", field_len - 7, str2, offset);
      } else
        StrPrint(buf, (U8 *)"%s+0x%04X", str2, offset);
      Free(str2);
      return;
    }
  }
  if (flags & PRTF_COMMA)
    StrCpy(buf, (U8 *)".");
  else if (flags & PRTF_TRUNCATE && field_len)
    StrPrint(buf, (U8 *)"%*tX", field_len, (I64)addr);
  else
    StrPrint(buf, (U8 *)"%X", (I64)addr);
}

U8 *StrPrintFunSeg(U8 *buf, void *addr, I64 field_len, I64 flags) {
  fun_seg_print(buf, MaxI64(STR_LEN, field_len + 1), addr, field_len, flags);
  return buf;
}
