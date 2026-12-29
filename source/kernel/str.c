/* str.c --- TempleOS string and character routines (Kernel/StrA.HC, StrB.HC). */
#include "../tosrun.h"
#include "kernel.h"

/* Bitmaps go to 0-511 so Lex() can test token codes (StrA.HC). */
U32 char_bmp_alpha[16] = {0x0000000, 0x00000000, 0x87FFFFFF, 0x07FFFFFE,
                          0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_alpha_numeric[16] = {0x0000000, 0x03FF0000, 0x87FFFFFF, 0x07FFFFFE,
                                  0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_alpha_numeric_no_at[16] = {0x0000000, 0x03FF0000, 0x87FFFFFE, 0x07FFFFFE,
                                        0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_word[16] = {0x0000000, 0x03FF0080, 0x87FFFFFE, 0x07FFFFFE,
                         0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_filename[16] = {0x0000000, 0x03FF73FB, 0xEFFFFFFF, 0x6FFFFFFF,
                             0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_dec_numeric[16] = {0x0000000, 0x03FF0000};
U32 char_bmp_dec_numeric_dot[16] = {0x0000000, 0x03FF4000};
U32 char_bmp_hex_numeric[16] = {0x0000000, 0x03FF0000, 0x7E, 0x7E};
U32 char_bmp_white_space[16] = {0x80002600, 1};
U32 char_bmp_non_eol_white_space[16] = {0x80000200, 1};
U32 char_bmp_zero_cr_nl_cursor[16] = {0x00002421};
U32 char_bmp_zero_tab_cr_nl_cursor[16] = {0x00002621};
U32 char_bmp_zero_tab_cr_nl_cursor_dollar[16] = {0x00002621, 0x10};
U32 char_bmp_macro[16] = {0x80002600, 0xFFFFFFDF, 0xFFFFFFFF, 0x7FFFFFFF,
                          0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_printable[16] = {0x80002600, 0xFFFFFFFF, 0xFFFFFFFF, 0x7FFFFFFF,
                              0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_displayable[16] = {0x80000000, 0xFFFFFFFF, 0xFFFFFFFF, 0x7FFFFFFF,
                                0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_safe_dollar[16] = {0x80000000, 0xFFFFFFEF, 0xFFFFFFFF, 0x7FFFFFFF,
                                0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_non_eol[16] = {0xFFFFDBFE, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF,
                            0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF,
                            0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF,
                            0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
U32 char_bmp_lst[16] = {0};

I64 LBts(void *bits, I64 bit) { return __atomic_fetch_or((U8 *)bits + (bit >> 3), 1 << (bit & 7), __ATOMIC_SEQ_CST) >> (bit & 7) & 1; }
I64 LBtr(void *bits, I64 bit) { return __atomic_fetch_and((U8 *)bits + (bit >> 3), ~(1 << (bit & 7)), __ATOMIC_SEQ_CST) >> (bit & 7) & 1; }
I64 LBtc(void *bits, I64 bit) { return __atomic_fetch_xor((U8 *)bits + (bit >> 3), 1 << (bit & 7), __ATOMIC_SEQ_CST) >> (bit & 7) & 1; }

I64 ToUpper(I64 ch) { return 'a' <= ch && ch <= 'z' ? ch - 0x20 : ch; }
I64 ToLower(I64 ch) { ch &= 0xFF; return ('A' <= ch && ch <= 'Z') ? ch + 0x20 : ch; }

I64 StrLen(const U8 *s) { return s ? (I64)strlen((const char *)s) : 0; }

/* StrCmp() and friends are TempleOS's assembly routines (StrA.HC): they
 * return -1, 0 or 1, compare unsigned bytes, and count N as unsigned.
 * TempleOS faults on a NULL string; TOSRUN takes it as "". */
static inline I64 sign(int i) { return (i > 0) - (i < 0); }

I64 StrCmp(const U8 *st1, const U8 *st2) {
  return sign(strcmp(st1 ? (const char *)st1 : "", st2 ? (const char *)st2 : ""));
}

static inline U8 to_upper_u8(U8 ch) { return 'a' <= ch && ch <= 'z' ? ch + 'A' - 'a' : ch; }

I64 StrICmp(const U8 *st1, const U8 *st2) {
  if (!st1) st1 = (const U8 *)"";
  if (!st2) st2 = (const U8 *)"";
  while (TRUE) {
    U8 al = *st2++;
    if (!al) return *st1 ? 1 : 0;
    al = to_upper_u8(al);
    U8 bl = to_upper_u8(*st1++);
    if (al != bl) return al > bl ? -1 : 1;
  }
}

I64 StrNCmp(const U8 *st1, const U8 *st2, I64 n) {
  return sign(strncmp(st1 ? (const char *)st1 : "", st2 ? (const char *)st2 : "", (size_t)n));
}

I64 StrNICmp(const U8 *st1, const U8 *st2, I64 _n) {
  U64 n = (U64)_n;
  if (!st1) st1 = (const U8 *)"";
  if (!st2) st2 = (const U8 *)"";
  while (n--) {
    U8 al = *st2++;
    if (!al) return *st1 ? 1 : 0;
    al = to_upper_u8(al);
    U8 bl = to_upper_u8(*st1++);
    if (al != bl) return al > bl ? -1 : 1;
  }
  return 0;
}

U8 *StrCpy(U8 *dst, const U8 *src) {
  if (!dst) return dst;
  if (!src) src = (const U8 *)"";
  memmove(dst, src, strlen((const char *)src) + 1);
  return dst;
}

/* First occurrence of needle in haystack_str; an empty needle matches at
 * the start. */
U8 *StrMatch(const U8 *needle, const U8 *haystack_str) {
  if (!needle || !haystack_str) return NULL;
  return (U8 *)strstr((const char *)haystack_str, (const char *)needle);
}

U8 *StrIMatch(const U8 *needle, const U8 *haystack_str) {
  if (!needle || !haystack_str) return NULL;
  U8 dl = to_upper_u8(*needle);
  if (!dl) return (U8 *)haystack_str;
  for (const U8 *p = haystack_str; *p; p++)
    if (to_upper_u8(*p) == dl) {
      I64 i = 1;
      while (needle[i] && to_upper_u8(needle[i]) == to_upper_u8(p[i])) i++;
      if (!needle[i]) return (U8 *)p;
    }
  return NULL;
}

U8 *StrFind(const U8 *needle, const U8 *_haystack_str, I64 flags) {
  Bool cont;
  U8 *haystack_str = (U8 *)_haystack_str, *saved_haystack_str = haystack_str;
  I64 plen = StrLen(needle);
  do {
    cont = FALSE;
    if (flags & SFF_IGNORE_CASE)
      haystack_str = StrIMatch(needle, haystack_str);
    else
      haystack_str = StrMatch(needle, haystack_str);
    if (haystack_str && flags & SFF_WHOLE_LABELS_BEFORE && haystack_str != saved_haystack_str &&
        Bt(char_bmp_alpha_numeric, *(haystack_str - 1))) {
      haystack_str++;
      if (*haystack_str)
        cont = TRUE;
      else
        haystack_str = NULL;
    }
    if (haystack_str && flags & SFF_WHOLE_LABELS_AFTER && Bt(char_bmp_alpha_numeric, *(haystack_str + plen))) {
      haystack_str++;
      if (*haystack_str)
        cont = TRUE;
      else
        haystack_str = NULL;
    }
  } while (cont);
  return haystack_str;
}

I64 StrOcc(const U8 *src, I64 ch) {
  I64 i = 0;
  if (!src) return 0;
  while (*src)
    if (*src++ == ch) i++;
  return i;
}

/* How many chars of src come before the first one of marker. */
static I64 seg_len(const U8 *src, const U8 *marker) {
  return (I64)strcspn((const char *)src, marker ? (const char *)marker : "");
}

U8 *StrFirstOcc(const U8 *src, const U8 *marker) {
  src += seg_len(src, marker);
  return *src ? (U8 *)src : NULL;
}

U8 *StrLastOcc(const U8 *src, const U8 *marker) {
  U8 *res = NULL;
  if (marker && *marker && !marker[1]) return (U8 *)strrchr((const char *)src, *marker);
  while ((src = StrFirstOcc(src, marker))) res = (U8 *)src++;
  return res;
}

/* Remove the first segment of src, up to the first char of marker, and
 * put it in dst (if dst).  Returns dst. */
U8 *StrFirstRem(U8 *src, const U8 *marker, U8 *dst) {
  I64 n = seg_len(src, marker);
  Bool more = src[n] != 0;
  if (dst) {
    memmove(dst, src, n);
    dst[n] = 0;
  }
  if (more)
    StrCpy(src, src + n + 1);
  else
    *src = 0;
  return dst;
}

U8 *StrLastRem(U8 *src, const U8 *marker, U8 *dst) {
  U8 *ptr;
  if ((ptr = StrLastOcc(src, marker))) {
    if (dst) StrCpy(dst, ptr + 1);
    *ptr = 0;
  } else {
    if (dst) StrCpy(dst, src);
    *src = 0;
  }
  return dst;
}

/* Runs of spaces to tabs, at 8-column stops.  dst may be src.  Returns how
 * many chars were saved. */
I64 Spaces2Tabs(U8 *dst, const U8 *src) {
  const U8 *src2;
  I64 chged = 0, space_cnt, space_cnt2, col = 0;
  if (*src)
    while (TRUE) {
      src2 = src;
      while (*src2 == CH_SPACE) src2++;
      space_cnt = src2 - src;
      while (col + space_cnt >= 8) {
        space_cnt2 = 8 - col;
        if (space_cnt2 == 1)
          *dst++ = CH_SPACE;
        else {
          *dst++ = '\t';
          chged += space_cnt2 - 1;
        }
        space_cnt -= space_cnt2;
        col = 0;
      }
      if (*src2 == '\t') {
        if (space_cnt == 1 && col == 7)
          *dst++ = CH_SPACE;
        else
          chged += space_cnt;
        *dst++ = '\t';
        col = 0;
      } else {
        while (space_cnt--) {
          *dst++ = CH_SPACE;
          if (++col == 8) col = 0;
        }
        if (*src2) {
          *dst++ = *src2;
          if (++col == 8) col = 0;
        } else
          break;
      }
      src = ++src2;
    }
  *dst = 0;
  return chged;
}

/* Modifies in place.  See SUF_REM_SPACES for the flags. */
U8 *StrUtil(U8 *_src, I64 flags) {
  U8 *src = _src, *dst = _src;
  I64 ch;
  if (flags & SUF_REM_LEADING)
    while (Bt(char_bmp_white_space, *src)) src++;
  while ((ch = *src++))
    if (Bt(char_bmp_white_space, ch)) {
      if (!(flags & SUF_REM_SPACES)) {
        if (flags & SUF_SINGLE_SPACE) {
          *dst++ = CH_SPACE;
          while ((ch = *src++) && Bt(char_bmp_white_space, ch))
            ;
          src--;
        } else
          *dst++ = ch;
      }
    } else if (!(flags & SUF_REM_CTRL_CHARS) || ch >= CH_SHIFT_SPACE)
      *dst++ = ch;
  *dst = 0;
  if (flags & SUF_REM_TRAILING)
    while (dst != _src && (!*dst || Bt(char_bmp_white_space, *dst))) *dst-- = 0;
  if (flags & SUF_TO_UPPER)
    for (dst = _src; *dst; dst++) {
      ch = *dst;
      if ('a' <= ch && ch <= 'z') *dst = ch - 0x20;
    }
  if (flags & SUF_TO_LOWER)
    for (dst = _src; *dst; dst++) {
      ch = *dst;
      if ('A' <= ch && ch <= 'Z') *dst = ch + 0x20;
    }
  if (flags & SUF_SAFE_DOLLAR)
    for (dst = _src; *dst; dst++)
      if (!Bt(char_bmp_safe_dollar, *dst)) *dst = '.';
  if (flags & SUF_S2T) Spaces2Tabs(_src, _src);
  return _src;
}

/* MAlloc StrUtil(), then SUF_T2S and SUF_SCALE_INDENT. */
U8 *MStrUtil(const U8 *src, I64 flags, F64 indent_scale_factor) {
  U8 *dst = StrNew(src, NULL), *dst2, *tmp;
  StrUtil(dst, flags);
  if (flags & SUF_T2S) {
    tmp = Tabs2Spaces(dst);
    Free(dst);
    dst = tmp;
  }
  if (flags & SUF_SCALE_INDENT)
    dst2 = ScaleIndent(dst, indent_scale_factor);
  else
    dst2 = StrNew(dst, NULL);   /* just the right size */
  Free(dst);
  return dst2;
}

/* MAlloc str with tabs to spaces.  (Columns run on past newlines, as on
 * TempleOS.) */
U8 *Tabs2Spaces(const U8 *src) {
  I64 ch, i, j, l = (StrLen(src) << 1) + 2, col = 0;
  U8 *dst = MAlloc(l, NULL), *tmp;
  while ((ch = *src++)) {
    if (ch == '\t') {
      j = (col + 8) & ~7;
      for (i = col; i < j; i++) {
        dst[i] = CH_SPACE;
        if (i >= l - 2) {
          tmp = MAlloc(l << 1, NULL);
          memcpy(tmp, dst, i + 1);
          Free(dst);
          l <<= 1;
          dst = tmp;
        }
      }
      col = j;
    } else {
      dst[col] = ch;
      if (col >= l - 2) {
        tmp = MAlloc(l << 1, NULL);
        memcpy(tmp, dst, col + 1);
        Free(dst);
        l <<= 1;
        dst = tmp;
      }
      col++;
    }
  }
  dst[col] = 0;
  return dst;
}

/* Wildcard match with '*' and '?', case sensitive.  As on TempleOS, the
 * fall back after a '*' is one level deep, and a test_str that runs out
 * matches if what is left of wild_str starts with '*'. */
Bool WildMatch(const U8 *test_str, const U8 *wild_str) {
  I64 ch1, ch2;
  const U8 *fall_back_src = NULL, *fall_back_wild = NULL;
  while (TRUE) {
    if (!(ch1 = *test_str++)) {
      if (*wild_str && *wild_str != '*')
        return FALSE;
      else
        return TRUE;
    } else {
      if (!(ch2 = *wild_str++))
        return FALSE;
      else {
        if (ch2 == '*') {
          fall_back_wild = wild_str - 1;
          fall_back_src = test_str;
          if (!(ch2 = *wild_str++)) return TRUE;
          while (ch2 != ch1)
            if (!(ch1 = *test_str++)) return FALSE;
        } else if (ch2 != '?' && ch1 != ch2) {
          if (fall_back_wild) {
            wild_str = fall_back_wild;
            test_str = fall_back_src;
            fall_back_wild = NULL;
            fall_back_src = NULL;
          } else
            return FALSE;
        }
      }
    }
  }
}

/* Entry sub of a list of strings separated by NULs, ended by an empty
 * string.  An entry starting with '@' is an alias of the one before: it
 * has no number of its own. */
U8 *LstSub(I64 sub, const U8 *lst) {
  if (!lst) return NULL;
  while (*lst && sub > 0) {
    while (*lst) lst++;
    lst++;
    if (*lst == '@')
      lst++;
    else
      sub--;
  }
  if (sub || !*lst)
    return NULL;
  else
    return (U8 *)lst;
}

/* -2 if ambiguous, -1 if not found. */
I64 LstMatch(const U8 *needle, const U8 *haystack_lst, I64 flags) {
  I64 sub = 0, res = -1;
  const U8 *ptr;
  Bool exact_match = FALSE;
  if (!haystack_lst) return -1;
  while (*haystack_lst) {
    if (*haystack_lst == '@') {
      sub--;
      haystack_lst++;
    }
    ptr = needle;
    if (flags & LMF_IGNORE_CASE)
      while (*ptr && ToUpper(*ptr) == ToUpper(*haystack_lst)) {
        ptr++;
        haystack_lst++;
      }
    else
      while (*ptr && *ptr == *haystack_lst) {
        ptr++;
        haystack_lst++;
      }
    if (!*ptr) {
      if (!*haystack_lst)
        return sub;
      else {
        if (res != -1) {
          if (!exact_match) res = -2;
        } else {
          if (!(flags & LMF_EXACT)) res = sub;
        }
      }
    }
    while (*haystack_lst) haystack_lst++;
    haystack_lst++;
    sub++;
  }
  return res;
}

/* String to I64, like strtoul().  "0x20" "0b1010" "0d123" change the
 * radix, if the radix allows. */
I64 Str2I64(const U8 *st, I64 radix, U8 **_end_ptr) {
  Bool neg = FALSE;
  I64 ch, res = 0;
  if (!st || !(2 <= radix && radix <= 36)) {
    if (_end_ptr) *_end_ptr = (U8 *)st;
    return 0;
  }
  while (Bt(char_bmp_white_space, *st)) st++;
  while (TRUE)
    switch (*st) {
      case '-':
        st++;
        neg = !neg;
        break;
      case '+':
        st++;
        break;
      case '0':
        st++;
        ch = ToUpper(*st);
        if (ch >= 'B' && (radix <= 10 || ch > 'A' + radix - 11)) switch (ch) {
            case 'B': radix = 2; st++; break;
            case 'D': radix = 10; st++; break;
            case 'X': radix = 16; st++; break;
          }
        goto ai_cont;
      default:
        goto ai_cont;
    }
ai_cont:
  while ((ch = ToUpper(*st++))) {
    if (radix > 10) {
      if ('0' <= ch && ch <= '9')
        res = res * radix + ch - '0';
      else if ('A' <= ch && ch <= 'A' + radix - 11)
        res = res * radix + ch - 'A' + 10;
      else
        break;
    } else if ('0' <= ch && ch <= '0' + radix - 1)
      res = res * radix + ch - '0';
    else
      break;
  }
  if (_end_ptr) *_end_ptr = (U8 *)st - 1;
  return neg ? -res : res;
}

/* String to F64.  As on TempleOS: digits gather in an I64 (at most 18
 * before or after the point), then scale by Pow10I64() on the x87.  With
 * the patch "float-literals", the nearest F64, and "1e+5" has a power. */
F64 Str2F64(const U8 *src, U8 **_end_ptr) {
  I64 i, j, k, ch;
  F64 d;
  Bool neg = FALSE, neg_e = FALSE, fix = tosrun_fix[FIX_FLOAT_LITERALS];
  DecNum num;
  num.n = num.e = 0;
  ch = *src++;
  while (Bt(char_bmp_white_space, ch)) ch = *src++;
  if (ch == '-') {
    neg = TRUE;
    ch = *src++;
  }
  if (!StrNCmp(src - 1, (U8 *)"inf", 3)) {
    d = __builtin_inf();
    src += 3;
    goto a2f_end;
  }
  if (*src == 0xEC) {   /* TempleOS tests the char after ch */
    d = __builtin_inf();
    src++;
    goto a2f_end;
  }
  i = 0;
  while (TRUE) {
    if (Bt(char_bmp_dec_numeric, ch)) {
      i = (I64)((U64)i * 10 + ch - '0');
      dec_digit(&num, ch, FALSE);
    } else {
      if (ch == '.' || ch == 'e' || ch == 'E') break;
      d = fix ? dec_f64(&num, 0) : (F64)i;
      goto a2f_end;
    }
    ch = *src++;
  }
  if (ch == '.') ch = *src++;
  k = 0;
  while (TRUE) {
    if (Bt(char_bmp_dec_numeric, ch)) {
      i = (I64)((U64)i * 10 + ch - '0');
      dec_digit(&num, ch, TRUE);
      k++;
    } else {
      if (ch == 'e' || ch == 'E') break;
      d = fix ? dec_f64(&num, 0) : x87_i64_mul(i, Pow10I64(-k));
      goto a2f_end;
    }
    ch = *src++;
  }
  ch = *src++;
  if (ch == '-') {
    neg_e = TRUE;
    ch = *src++;
  } else if (fix && ch == '+' && Bt(char_bmp_dec_numeric, *src))
    ch = *src++;
  j = 0;
  while (TRUE) {
    if (Bt(char_bmp_dec_numeric, ch))
      j = fix && j > 99999 ? j : (I64)((U64)j * 10 + ch - '0');
    else {
      if (fix)
        d = dec_f64(&num, neg_e ? -j : j);
      else if (neg_e)
        d = x87_i64_mul(i, Pow10I64(-j - k));
      else
        d = x87_i64_mul(i, Pow10I64(j - k));
      goto a2f_end;
    }
    ch = *src++;
  }
a2f_end:
  if (_end_ptr) *_end_ptr = (U8 *)src - 1;
  return neg ? -d : d;
}

I64 StrNCpyUtil(U8 *dst, const U8 *src, I64 n) {
  I64 i = 0;
  for (; i < n - 1 && src[i]; i++) dst[i] = src[i];
  dst[i] = 0;
  return i;
}
