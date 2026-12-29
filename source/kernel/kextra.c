/* kextra.c --- smaller kernel and compiler routines, ported from
 * Kernel/StrA.HC, StrB.HC, StrScan.HC, KDefine.HC, FunSeg.HC,
 * EdLite.HC, KHashB.HC and Compiler/CHash.HC, LexLib.HC, CExcept.HC.
 *
 * The routines that drive hardware TOSRUN does not have (ATA and ATAPI
 * disks, PCI, the IDT, page tables, block-level file systems) are here
 * too, as stubs that report "nothing there": TOSRUN drives are host
 * folders and its devices are the host's.
 */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/hc.h"
#include <math.h>

I64 FirstDayOfMon(I64 i), LastDayOfMon(I64 i), FirstDayOfYear(I64 i), LastDayOfYear(I64 i);
void hash_src_file_set(CCmpCtrl *cc, CHashSrcSym *h, I64 line_offset);
Bool Raw(Bool val), DbgMode(Bool val), SingleUser(Bool val);

/* ------------------------------------------------------------ StrA.HC */

U8 *StrPrintHex(U8 *dst, I64 num, I64 width) {
  U8 *res = dst + width;
  dst = res;
  while (width-- > 0) {
    *--dst = "0123456789ABCDEF"[num & 15];
    num >>= 4;
  }
  return res;
}

void PutHex(I64 num, I64 width) {
  U8 buf[17];
  if (width > 16) width = 16;
  if (width < 0) width = 0;
  *StrPrintHex(buf, num, width) = 0;
  Print((U8 *)"%s", (I64)buf);
}

/* ------------------------------------------------------------ StrB.HC */

U8 *ScaleIndent(U8 *src, F64 indent_scale_factor) {
  I64 ch, i, col = 0;
  while ((ch = *src++)) {
    if (ch == '\t')
      col = (col + 8) & -8;
    else if (ch == ' ')
      col++;
    else
      break;
  }
  src--;
  col = (I64)nearbyint(x87_mul(indent_scale_factor, col));   /* Round(): FRNDINT, half to even */
  U8 *dst = MAlloc(StrLen(src) + col / 8 + (col & 7) + 1, NULL), *dst2 = dst;
  for (i = col / 8; i > 0; i--) *dst2++ = '\t';
  for (i = col & 7; i > 0; i--) *dst2++ = ' ';
  StrCpy(dst2, src);
  return dst;
}

Bool YorN(void) {
  Print((U8 *)"(y or n)? ");
  while (TRUE) {
    I64 ch = ToUpper(GetChar(NULL, FALSE, FALSE));
    if (ch == 'Y') {
      Print((U8 *)"$PT$YES$FG$\n");
      return TRUE;
    } else if (ch == 'N') {
      Print((U8 *)"$PT$NO$FG$\n");
      return FALSE;
    }
  }
}

I64 PressAKey(void) {
  Print((U8 *)"$BK,1$PRESS A KEY$BK,0$\n");
  return GetChar(NULL, FALSE, FALSE);
}

Bool AreYouSure(void) {
  Print((U8 *)"ARE YOU SURE ");
  return YorN();
}

/* More than 64 flags, passed by ref.  "+Dump-R" sets Dump, clears R. */
void ScanFlags(U8 *_dst_flags, U8 *lst, U8 *src) {
  if (!src) return;
  U8 *buf = MAlloc(StrLen(src) + 1, NULL);
  while (*src) {
    while (*src && *src != '+' && *src != '-') src++;
    if (*src == '+' || *src == '-') {
      Bool set = *src++ == '+';
      if (*src) {
        U8 *ptr = buf;
        while (*src && *src != '+' && *src != '-' && *src != ' ' && *src != CH_SHIFT_SPACE) *ptr++ = *src++;
        *ptr = 0;
        I64 i = LstMatch(buf, lst, 0);
        if (i < 0) {
          Free(buf);
          throw_(CH8("ScanFlag"));
        }
        if (set)
          LBts(_dst_flags, i);
        else
          LBtr(_dst_flags, i);
      }
    }
  }
  Free(buf);
}

/* Only 64 flags, passed by value. */
U8 *StrPrintFlags(U8 *dst, U8 *lst, I64 flags) {
  *dst = 0;
  while (flags) {
    I64 i = __builtin_ctzll(flags);
    flags &= ~(1LL << i);
    CatPrint(dst, (U8 *)"+%z", i, (I64)lst);
  }
  return dst;
}

/* ------------------------------------------------------------ StrScan.HC */

CDate Str2Date(U8 *_src) {
  CDate res = 0;
  CDateStruct ds, ds_now;
  U8 *src = MStrUtil(_src, SUF_REM_SPACES | SUF_TO_UPPER, 0), *v = StrNew(src, NULL), *ptr = src;
  Bool start_mon = FALSE, end_mon = FALSE, start_year = FALSE, end_year = FALSE;
  memset(&ds, 0, sizeof ds);
  if (!StrNCmp(ptr, (U8 *)"SM(", 3)) {
    ptr += 3;
    start_mon = TRUE;
  } else if (!StrNCmp(ptr, (U8 *)"EM(", 3)) {
    ptr += 3;
    end_mon = TRUE;
  } else if (!StrNCmp(ptr, (U8 *)"SY(", 3)) {
    ptr += 3;
    start_year = TRUE;
  } else if (!StrNCmp(ptr, (U8 *)"EY(", 3)) {
    ptr += 3;
    end_year = TRUE;
  }
  if (*ptr == '*') {
    ptr++;
    if (*ptr == '+' || *ptr == '-') res = (U64)(U32)Str2I64(ptr, 10, &ptr) << 32;
    res += Now() + local_time_offset;
  } else {
    StrFirstRem(ptr, (U8 *)"/", v);   /* month into v */
    ds.mon = Str2I64(v, 10, NULL);
    if (StrOcc(ptr, '/')) {
      StrFirstRem(ptr, (U8 *)"/", v);   /* day into v, year left in ptr */
      ds.day_of_mon = Str2I64(v, 10, NULL);
      ds.year = Str2I64(ptr, 10, &ptr);
      if (ds.year < 100) ds.year += 2000;
    } else {
      ds.day_of_mon = Str2I64(ptr, 10, &ptr);
      Date2Struct(&ds_now, Now() + local_time_offset);
      ds.year = ds_now.year;
    }
    res = Struct2Date(&ds);
  }
  if (*ptr == ')') ptr++;
  I64 date = res >> 32;
  if (start_mon)
    date = FirstDayOfMon(date);
  else if (end_mon)
    date = LastDayOfMon(date);
  else if (start_year)
    date = FirstDayOfYear(date);
  else if (end_year)
    date = LastDayOfYear(date);
  res = (I64)((U64)(U32)res | (U64)date << 32);
  if (*ptr == '+' || *ptr == '-') res += (U64)Str2I64(ptr, 10, NULL) << 32;
  Free(src);
  Free(v);
  return res - local_time_offset;
}

/* The opposite of StrPrint: pass pointers to what is scanned in.  It stays
 * at the end of a text that is shorter than fmt wants. */
U8 *StrScan_hc(U8 *src, U8 *fmt, I64 argc, I64 *argv) {
  I64 ch, cur_arg = 0, i, len;
  if (!fmt) throw_(CH8("Scan"));
  while ((ch = *fmt++)) {
    if (ch == '%') {
      if (*fmt == '%') {
        if (*src) src++;
        fmt++;
      } else {
        if (*fmt == '-') fmt++;
        len = 0;
        while ('0' <= *fmt && *fmt <= '9') len = len * 10 + (*fmt++ - '0');
        if (*fmt == '*') {
          fmt++;
          if (cur_arg >= argc) throw_(CH8("Scan"));
          len = argv[cur_arg++];
        }
        ch = *fmt++;
        if (ch && !len) {
          U8 *ptr = src;
          while (*ptr && *ptr != *fmt) ptr++;
          len = ptr - src;
        } else if (ch == '.') {
          while ('0' <= *fmt && *fmt <= '9') fmt++;
          if (*fmt == '*') {
            fmt++;
            if (cur_arg >= argc) throw_(CH8("Scan"));
            cur_arg++;
          }
          ch = *fmt++;
        }
        U8 *buf = MAlloc(len + 1, NULL);
        for (i = 0; i < len && *src; i++) buf[i] = *src++;
        buf[i] = 0;
        switch (ch) {
          case 's':
            if (cur_arg >= argc) throw_(CH8("Scan"));
            StrCpy(*(U8 **)argv[cur_arg++], buf);
            break;
          case 'c':
            if (cur_arg >= argc) throw_(CH8("Scan"));
            *(U8 *)argv[cur_arg++] = *buf;
            break;
          case 'C':
            if (cur_arg >= argc) throw_(CH8("Scan"));
            *(U8 *)argv[cur_arg++] = (U8)ToUpper(*buf);
            break;
          case 'z':
            if (cur_arg + 1 >= argc) throw_(CH8("Scan"));
            *(I64 *)argv[cur_arg] = LstMatch(buf, (U8 *)argv[cur_arg + 1], 0);
            cur_arg += 2;
            break;
          case 'Z':
            if (cur_arg + 1 >= argc) throw_(CH8("Scan"));
            *(I64 *)argv[cur_arg] = DefineMatch(buf, (U8 *)argv[cur_arg + 1], 0);
            cur_arg += 2;
            break;
          case 'd':
            if (cur_arg >= argc) throw_(CH8("Scan"));
            *(I64 *)argv[cur_arg++] = Str2I64(buf, 10, NULL);
            break;
          case 'X':
            if (cur_arg >= argc) throw_(CH8("Scan"));
            *(I64 *)argv[cur_arg++] = Str2I64(buf, 16, NULL);
            break;
          case 'b':
            if (cur_arg >= argc) throw_(CH8("Scan"));
            *(I64 *)argv[cur_arg++] = Str2I64(buf, 2, NULL);
            break;
          case 'e':
          case 'f':
          case 'g':
          case 'n':
            if (cur_arg >= argc) throw_(CH8("Scan"));
            *(F64 *)argv[cur_arg++] = Str2F64(buf, NULL);
            break;
          case 'D':
            if (cur_arg >= argc) throw_(CH8("Scan"));
            *(I64 *)argv[cur_arg++] = Str2Date(buf);
            break;
        }
        Free(buf);
      }
    } else if (*src)
      src++;
  }
  return src;
}

/* ------------------------------------------------------------ KDefine.HC: colors */

static void color_cat(U8 *buf, U32 c16) {
  U8 color = c16 & 0xFF, rop = c16 >> 8;
  if (rop & ROPBF_TWO_SIDED) CatPrint(buf, (U8 *)"TWO|");
  if (rop & ROPBF_HALF_RANGE_COLOR) CatPrint(buf, (U8 *)"HALF|");
  if (color < 16)
    CatPrint(buf, (U8 *)"%s", (I64)DefineSub(color, (U8 *)"ST_COLORS"));
  else if (color == TRANSPARENT)
    CatPrint(buf, (U8 *)"TRANSPARENT");
  else
    CatPrint(buf, (U8 *)"INVALID");
}

/* CColorROPU32 with flags to a DCLighting string. */
U8 *Color2Str(U8 *buf, I64 c) {
  *buf = 0;
  color_cat(buf, (U32)c & 0xFFFF);
  if (c & ROPF_DITHER) {
    CatPrint(buf, (U8 *)"/");
    color_cat(buf, ((U32)c >> 16) & 0xFFFF);
  }
  return buf;
}

static const U8 *str2color_lst = (const U8 *)"/,)}>";

I64 Str2ColorU16(U8 *st) {
  U8 color = COLOR_INVALID, rop = 0;    /* res=COLOR_INVALID: "TWO" alone is no color */
  if (!st) return COLOR_INVALID;
  while (TRUE) {
    if (!*st || StrOcc((U8 *)str2color_lst, *st)) return (I64)rop << 8 | color;
    if (Bt(char_bmp_alpha, *st)) {
      U8 *ptr = st;
      while (Bt(char_bmp_alpha_numeric, *ptr)) ptr++;
      U8 *st2 = MAlloc(ptr - st + 1, NULL), *ptr2 = st2;
      while (st < ptr) *ptr2++ = *st++;
      *ptr2 = 0;
      I64 i;
      if (!StrICmp(st2, (U8 *)"TWO"))
        rop |= ROPBF_TWO_SIDED;
      else if (!StrICmp(st2, (U8 *)"HALF"))
        rop |= ROPBF_HALF_RANGE_COLOR;
      else if ((i = DefineMatch(st2, (U8 *)"ST_COLORS", LMF_IGNORE_CASE)) >= 0)
        color = (U8)i;
      else if (!StrICmp(st2, (U8 *)"TRANSPARENT"))
        color = TRANSPARENT;
      else {
        Free(st2);
        return COLOR_INVALID;
      }
      Free(st2);
    } else if (*st == '+' || *st == '|' || Bt(char_bmp_white_space, *st))
      st++;
    else if ('0' <= *st && *st <= '9') {
      U8 *ptr;
      I64 i = Str2I64(st, 10, &ptr);
      if (0 <= i && i <= 0xFF) {
        color = (U8)i;
        st = ptr;
      } else
        return COLOR_INVALID;
    } else
      return COLOR_INVALID;
  }
}

I64 Str2ColorU32(U8 *st) {
  if (!st) return COLOR_INVALID;
  /* TempleOS cuts the first color off st: with a string constant it was right only once. */
  U8 *second = st;
  while (*second && !StrOcc((U8 *)str2color_lst, *second)) second++;
  if (*second) second++;
  U32 c0 = (U32)Str2ColorU16(st) & 0xFFFF, c1 = 0, res;
  res = c0;
  if (*second) {
    c1 = (U32)Str2ColorU16(second) & 0xFFFF;
    res |= c1 << 16 | ROPF_DITHER;
  }
  if ((c0 & 0xFF) == COLOR_INVALID || (c1 & 0xFF) == COLOR_INVALID) return COLOR_INVALID;
  return res;
}

/* ------------------------------------------------------------ hash sizes (Compiler/CHash.HC) */

static I64 member_lst_size(CHashClass *c) {
  I64 res = 0;
  for (CMemberLst *m = c->member_lst_and_root; m; m = m->next) {
    res += MSize2(m) + MSize2(m->str);
    res += LinkedLstSize((U8 **)m->dim.next);
    if (m->flags & MLF_STR_DFT_AVAILABLE) res += MSize2((U8 *)m->dft_val);
  }
  return res;
}

I64 HashEntrySize(CHashSrcSym *h) {
  CDbgInfo *d;
  switch (HashTypeNum((CHash *)h)) {
    case HTt_DEFINE_STR: return MSize(((CHashDefineStr *)h)->data);
    case HTt_GLBL_VAR:
    case HTt_CLASS:
    case HTt_INTERNAL_TYPE: return ((CHashClass *)h)->size;
    case HTt_FUN:
      if ((d = h->dbg_info)) return (I64)d->body[d->max_line + 1 - d->min_line] - (I64)d->body[0];
      return -1;
    case HTt_FILE:
    case HTt_MODULE: return MSize((void *)((CHashGeneric *)h)->user_data0);
    case HTt_WORD: return StrLen(h->str);
  }
  return -1;
}

I64 HashEntrySize2(CHashSrcSym *h) {
  CDbgInfo *d;
  I64 res = MSize2(h);
  if (!(h->type & HTT_DICT_WORD)) res += MSize2(h->str);
  if (h->type & HTG_SRC_SYM) {
    res += MSize2(h->src_link) + MSize2(h->idx) + MSize2(h->import_name);
    res += LinkedLstSize((U8 **)h->ie_lst);
    if (h->type & (HTT_FUN | HTT_EXPORT_SYS_SYM)) res += MSize2(h->dbg_info);
    if (h->type & HTT_CLASS)
      res += member_lst_size((CHashClass *)h);
    else if (h->type & HTT_FUN) {
      res += member_lst_size((CHashClass *)h);
      if ((d = h->dbg_info)) res += (I64)d->body[d->max_line + 1 - d->min_line] - (I64)d->body[0];
    } else if (h->type & HTT_DEFINE_STR)
      res += MSize2(((CHashDefineStr *)h)->data);
    else if (h->type & HTT_GLBL_VAR) {
      CHashGlblVar *g = (CHashGlblVar *)h;
      res += LinkedLstSize((U8 **)g->dim.next);
      if (!(g->flags & GVF_ALIAS)) res += MSize2(g->data_addr);
      if (g->fun_ptr) res += HashEntrySize2((CHashSrcSym *)(g->fun_ptr - g->fun_ptr->ptr_stars_cnt));
    }
  } else if (h->type & (HTT_FILE | HTT_MODULE))
    res += MSize2((void *)((CHashGeneric *)h)->user_data0);
  return res;
}

I64 HashTableSize2(CHashTable *table) {
  I64 res = 0;
  if (!table) return 0;
  for (I64 i = 0; i <= table->mask; i++)
    for (CHash *h = table->body[i]; h; h = h->next) res += HashEntrySize2((CHashSrcSym *)h);
  return res + MSize2(table->body) + MSize2(table);
}

void HashSrcFileSet(CCmpCtrl *cc, CHashSrcSym *h, I64 line_num_offset) {
  hash_src_file_set(cc, h, line_num_offset);
}

/* ------------------------------------------------------------ members (Compiler/LexLib.HC) */

CMemberLst *MemberClassBaseFind(CHashClass *needle_class, CHashClass *haystack_class) {
  CMemberLst *m = haystack_class->member_class_base_root;
  while (m) {
    if (needle_class == m->member_class_base) return m;
    m = needle_class < m->member_class_base ? m->left_class_base : m->right_class_base;
  }
  return NULL;
}

void MemberLstDel(CMemberLst *m) {
  while (m) {
    CMemberLst *m1 = m->next;
    Free(m->str);
    LinkedLstDel((U8 **)m->dim.next);
    if (m->flags & MLF_STR_DFT_AVAILABLE) Free((U8 *)m->dft_val);
    if (m->flags & MLF_FUN) HashDel((CHash *)(m->fun_ptr - m->fun_ptr->ptr_stars_cnt));
    CMemberLstMeta *meta = m->meta;
    while (meta) {
      CMemberLstMeta *meta1 = meta->next;
      Free(meta->str);
      if (meta->flags & MLMF_IS_STR) Free((U8 *)meta->user_data);
      Free(meta);
      meta = meta1;
    }
    Free(m);
    m = m1;
  }
}

I64 IsLexExpression2Bin(CCmpCtrl *cc, U8 **_machine_code) {
  return (*_machine_code = LexExpression2Bin(cc, NULL)) != NULL;
}

/* Print the rest of the line from start; returns the next line. */
U8 *LexPutLine(CCmpCtrl *cc, U8 *start) {
  I64 ch;
  if (!start) return NULL;
  /* TOSRUN lexes text even from docs (CLexFile.doc holds only their
   * binary attachments), so the line is always plain text. */
  U8 *ptr = start;
  while ((ch = *ptr++)) {
    if (ch == '\n') {
      if (*ptr == '\r') ptr++;
      break;
    } else if (ch == '\r') {
      if (*ptr == '\n') ptr++;
      break;
    }
    /* Others are commands to the document: ^D would open the File Manager. */
    PutChars(ch == '\t' || Bt(char_bmp_displayable, ch) ? ch : '.');
  }
  if (!ch) ptr--;
  PutChars('\n');
  return ptr;
}

/* ------------------------------------------------------------ source links (FunSeg.HC) */

I64 SrcLineNum(U8 *addr, I64 cnt) {
  I64 offset;
  CHashSrcSym *h = (CHashSrcSym *)FunSegFind(addr, &offset);
  if (!h || !(h->type & (HTT_FUN | HTT_EXPORT_SYS_SYM))) return -1;
  CDbgInfo *d = h->dbg_info;
  if (d) {
    I64 num_lines = d->max_line - d->min_line + 1, first = 0, last, cur;
    U32 *body = d->body;
    while (!body[first])
      if (++first >= num_lines) return -1;
    last = num_lines - 1;
    while (!body[last] && last > first) last--;
    cur = ClampI64((I64)((F64)((I64)addr - body[first]) * (last - first + 1) / (body[last] - body[first] + 1)), first,
                   last);
    while ((!body[cur] || body[cur] >= (U64)addr) && cur > first) cur--;
    while ((!body[cur] || body[cur] < (U64)addr) && cur < last) cur++;
    if ((U64)addr < body[cur] + (U64)cnt) return cur + d->min_line;
  } else if (h->src_link) {
    U8 *src = StrNew(h->src_link, NULL), *src2 = StrNew(h->src_link, NULL);
    StrLastRem(src, (U8 *)",", src2);
    I64 line = Str2I64(src2, 10, NULL);
    Free(src);
    Free(src2);
    return line;
  }
  return -1;
}

U8 *SrcFileName(U8 *addr, I64 cnt, CTask *mem_task) {
  I64 offset;
  U8 *best = NULL;
  CHashSrcSym *h = (CHashSrcSym *)FunSegFind(addr, &offset);
  if (h && h->type & (HTT_FUN | HTT_EXPORT_SYS_SYM)) {
    CDbgInfo *d = h->dbg_info;
    if (d) {
      I64 j = d->max_line - d->min_line + 1, best_d = 0x7FFFFFFFFFFFFFFFLL;
      U32 *body = d->body;
      for (I64 i = 0; i < j; i++)
        if (0 < body[i] && body[i] <= (U64)addr && (U64)addr < body[i] + (U64)cnt) {
          I64 ii = i + 1;
          while (!body[ii]) ii++;
          if ((U64)addr < body[ii]) {
            I64 dd = (I64)addr - body[i];
            if (dd < best_d) {
              best_d = dd;
              best = h->src_link;
            }
          }
        }
    } else
      best = h->src_link;
  }
  if (!best) return NULL;
  U8 *src = StrNew(best, mem_task);
  StrFirstRem(src, (U8 *)":", NULL);
  StrLastRem(src, (U8 *)",", NULL);
  return src;
}

U8 *SrcEdLink(U8 *addr, I64 cnt, CTask *mem_task) {
  U8 *filename = SrcFileName(addr, cnt, NULL);
  if (!filename) return NULL;
  I64 linenum = SrcLineNum(addr, cnt);
  if (linenum < 1) linenum = 1;
  U8 *st2 = MStrPrint((U8 *)"FL:%s,%d", (I64)filename, linenum);
  Free(filename);
  U8 *st = StrNew(st2, mem_task);
  Free(st2);
  return st;
}

/* ------------------------------------------------------------ EdLite.HC */

void ToFileLine(U8 *_fl_file_line, U8 **_filename, I64 *_linenum) {
  U8 *fl_file_line = StrNew(_fl_file_line, NULL);
  StrFirstRem(fl_file_line, (U8 *)":", NULL);
  U8 *st = StrNew(fl_file_line, NULL);
  StrLastRem(fl_file_line, (U8 *)",", st);
  *_linenum = Str2I64(st, 10, NULL);
  Free(st);
  *_filename = fl_file_line;
}

typedef struct CLine { struct CLine *next, *last; U8 *line; } CLine;

static void EdLiteUpdate(CLine *head, CLine *cur_line, I64 cur_col, I64 line_start_col) {
  I64 ch, i, j, k, k2, cursor_col = 0, cursor_row = -1;
  CLine *l = cur_line;
  Bool done_eof = FALSE;
  text.raw_col = 0;
  for (i = 0; i < RAW_ROWS / 2; i++)
    if (l->last != head) l = l->last;
  for (i = 0; i < RAW_ROWS; i++) {
    if (cursor_row < 0 && l == cur_line) {
      k = 0;
      for (j = 0; j < cur_col; j++)
        if (l->line[j] == '\t')
          k = (k + 8) & ~7;
        else
          k++;
      cursor_col = k;
      cursor_row = i;
    }
    if (l != head) {
      U8 *st = l->line;
      k = 0;
      j = 0;
      while ((ch = *st++)) {
        k2 = ch == '\t' ? (k + 8) & ~7 : k + 1;
        if (line_start_col <= k && k < line_start_col + RAW_COLS) {
          PutChars(ch);
          j = k2 - line_start_col;
        }
        k = k2;
      }
      if (j < RAW_COLS) PutChars('\n');
      l = l->next;
    } else {
      if (!done_eof) {
        Print((U8 *)"<EOF>");
        done_eof = TRUE;
      }
      PutChars('\n');
    }
  }
  text.raw_col = RAW_COLS * cursor_row + cursor_col - line_start_col;
  RawPutChar(0x7F);
}

static U8 *strcat2(U8 *a, U8 *b) { return MStrPrint((U8 *)"%s%s", (I64)a, (I64)b); }

static Bool ed_lite(U8 *filename, I64 num, I64 edf_dof_flags) {
  U8 *src, *src2, *src3, *dst, *buf, *bin_data = NULL;
  I64 i, cnt = 0, ch, sc, size = 0, bin_size = 0, line_start_col = 0, cur_col = 0;
  CLine head, *l, *l1, *cur_line;
  Bool res = FALSE;

  if (!filename) filename = blkdev.tmp_filename;
  buf = FileRead(filename, &size, NULL);
  text.raw_flags = (text.raw_flags & ~RWF_SCROLL) | RWF_SHOW_DOLLAR;
  kbd.scan_code = 0;
  QueInit(&head);
  head.line = StrNew((U8 *)"", NULL);
  if (buf) {
    src = buf;
    while (*src) {
      src2 = src;
      while ((ch = *src++) && ch != '\r' && ch != '\n')
        ;
      src--;
      *src++ = 0;
      if (!ch) src--;
      while ((ch == '\r' && *src == '\n') || *src == CH_CURSOR) src++;
      dst = src3 = src2;
      while ((ch = *src3++))
        if (ch != '\n' && ch != CH_CURSOR) *dst++ = ch;
      *dst = 0;
      l = MAlloc(sizeof(CLine), NULL);
      l->line = StrNew(src2, NULL);
      QueIns(l, head.last);
      cnt++;
    }
    if (src + 1 - buf < size) {
      bin_data = MAlloc(bin_size = size - (src - buf), NULL);
      memcpy(bin_data, src, bin_size);
    }
    Free(buf);
    res = TRUE;
  }
  cur_line = head.next;
  if (--num < 0)
    res = FALSE;
  else if (num <= cnt)
    while (num--) cur_line = cur_line->next;
  else {
    cur_line = &head;
    res = FALSE;
  }
  do {
    if (cur_line == &head) cur_col = 0;
    while (cur_col - line_start_col < 0) line_start_col -= 8;
    while (cur_col - line_start_col >= RAW_COLS) line_start_col += 8;
    EdLiteUpdate(&head, cur_line, cur_col, line_start_col);
    switch (ch = GetKey(&sc, FALSE, TRUE)) {
      case 0:
        switch (sc & 0xFF) {
          case SC_CURSOR_UP:
            if (cur_line->last != &head) cur_line = cur_line->last;
            if (cur_col > StrLen(cur_line->line)) cur_col = StrLen(cur_line->line);
            break;
          case SC_CURSOR_DOWN:
            if (cur_line != &head) cur_line = cur_line->next;
            if (cur_col > StrLen(cur_line->line)) cur_col = StrLen(cur_line->line);
            break;
          case SC_CURSOR_RIGHT:
            cur_col++;
            if (cur_col > StrLen(cur_line->line)) {
              l = cur_line->next;
              if (l != &head) {
                cur_col = 0;
                cur_line = l;
              } else
                cur_col = StrLen(cur_line->line);
            }
            break;
          case SC_CURSOR_LEFT:
            if (cur_col)
              cur_col--;
            else {
              l = cur_line->last;
              if (l != &head) {
                cur_line = l;
                cur_col = StrLen(l->line);
              }
            }
            break;
          case SC_PAGE_UP:
            for (i = 1; i < RAW_ROWS; i++) {
              if (cur_line->last != &head) cur_line = cur_line->last;
              if (cur_col > StrLen(cur_line->line)) cur_col = StrLen(cur_line->line);
            }
            break;
          case SC_PAGE_DOWN:
            for (i = 1; i < RAW_ROWS; i++) {
              if (cur_line != &head) cur_line = cur_line->next;
              if (cur_col > StrLen(cur_line->line)) cur_col = StrLen(cur_line->line);
            }
            break;
          case SC_DELETE:
            if (cur_col == StrLen(cur_line->line)) {
              l = cur_line->next;
              if (cur_line != &head && l != &head) {
                src = strcat2(cur_line->line, l->line);
                Free(cur_line->line);
                Free(l->line);
                cur_line->line = src;
                QueRem(l);
                Free(l);
              }
            } else
              memmove(cur_line->line + cur_col, cur_line->line + cur_col + 1, StrLen(cur_line->line + cur_col));
            break;
        }
        break;
      case '\n':
      case '\r':
        l = MAlloc(sizeof(CLine), NULL);
        l->line = StrNew(cur_line->line + cur_col, NULL);
        cur_line->line[cur_col] = 0;
        QueIns(l, cur_line);
        cur_line = l;
        cur_col = 0;
        break;
      case CH_BACKSPACE:
        if (cur_col) {
          memmove(cur_line->line + cur_col - 1, cur_line->line + cur_col, StrLen(cur_line->line + cur_col) + 1);
          cur_col--;
        } else if (cur_line != &head && cur_line->last != &head) {
          l = cur_line->last;
          src = strcat2(l->line, cur_line->line);
          cur_col = StrLen(l->line);
          Free(cur_line->line);
          Free(l->line);
          l->line = src;
          QueRem(cur_line);
          Free(cur_line);
          cur_line = l;
        }
        break;
      case CH_CTRLY:
        if (cur_line != &head) {
          l = cur_line;
          cur_line = cur_line->next;
          QueRem(l);
          Free(l->line);
          Free(l);
          cur_col = 0;
        }
        break;
      default:
        if (ch < 256 && Bt(char_bmp_printable, ch)) {
          if (cur_line == &head) {
            cur_line = MAlloc(sizeof(CLine), NULL);
            cur_line->line = StrNew((U8 *)"", NULL);
            QueIns(cur_line, head.last);
          }
          I64 len = StrLen(cur_line->line);
          src = MAlloc(len + 2, NULL);
          memcpy(src, cur_line->line, cur_col);
          src[cur_col] = (U8)ch;
          memcpy(src + cur_col + 1, cur_line->line + cur_col, len - cur_col + 1);
          Free(cur_line->line);
          cur_line->line = src;
          cur_col++;
        }
    }
  } while (ch != CH_SHIFT_ESC && ch != CH_ESC);

  if (ch != CH_ESC) {
    if (edf_dof_flags & EDF_WAS_WRITE) res = FALSE;
  } else {
    size = bin_size;
    for (l = head.next; l != &head; l = l->next) size += StrLen(l->line) + 1;
    buf = dst = MAlloc(size ? size : 1, NULL);
    for (l = head.next; l != &head; l = l->next) {
      i = StrLen(l->line);
      memcpy(dst, l->line, i);
      dst += i;
      *dst++ = '\n';
    }
    if (bin_data) memcpy(dst, bin_data, bin_size);
    FileWrite(filename, buf, size, 0, 0);
    Free(buf);
    if (edf_dof_flags & EDF_WAS_WRITE) res = TRUE;
  }
  for (l = head.next; l != &head; l = l1) {
    l1 = l->next;
    QueRem(l);
    Free(l->line);
    Free(l);
  }
  Free(head.line);
  Free(bin_data);
  return res;
}

/* A light-weight text editor for debugging, on the raw screen.  All others
 * stop meanwhile, so the keys are for this task, whoever had them before. */
Bool EdLite(U8 *filename, I64 num, I64 edf_dof_flags) {
  CTask *const old_focus = sys_focus_task;
  const I64 old_raw_flags = text.raw_flags;
  const Bool old_raw = Raw(TRUE), old_debug = DbgMode(TRUE), old_single = SingleUser(TRUE);
  volatile Bool res = FALSE, threw = FALSE;
  sys_focus_task = Fs;
  KTRY {
    res = ed_lite(filename, num, edf_dof_flags);
  } KCATCH {
    threw = TRUE;
  } KEND
  if (old_focus != Fs && sys_focus_task == Fs) sys_focus_task = TaskValidate(old_focus) ? old_focus : NULL;
  Raw(old_raw);
  DbgMode(old_debug);
  SingleUser(old_single);
  text.raw_flags = (text.raw_flags & ~(RWF_SHOW_DOLLAR | RWF_SCROLL)) | (old_raw_flags & (RWF_SHOW_DOLLAR | RWF_SCROLL));
  if (threw) rethrow();
  return res;
}

Bool EdLiteFileLine(U8 *fl_file_line, I64 edf_dof_flags) {
  U8 *filename;
  I64 linenum;
  ToFileLine(fl_file_line, &filename, &linenum);
  Bool res = EdLite(filename, linenum, edf_dof_flags);
  Free(filename);
  return res;
}

static Bool ed_file_line(U8 *st, I64 edf_dof_flags) {
  if (IsRaw()) return EdLiteFileLine(st, edf_dof_flags);
  I64 argv[2] = {(I64)st, edf_dof_flags};
  return (Bool)k_call_ext_str((U8 *)"Ed", 2, argv);
}

/* Edit the source at addr. */
Bool E(U8 *addr, I64 cnt, I64 edf_dof_flags) {
  Bool res = FALSE;
  U8 *st = SrcEdLink(addr, cnt, NULL);
  if (st) {
    res = ed_file_line(st, edf_dof_flags);
    Free(st);
  }
  return res;
}

/* The compiler calls this to set the file and line for Fix. */
void FixSet(U8 *filename, I64 line) {
  U8 *st = MStrPrint((U8 *)"FL:%s,%d", (I64)filename, line), *a = AStrNew(st), *old;
  Free(st);
  while (LBts(&sys_semas[SEMA_FIX], 0)) Yield();
  old = dbg.fix_file_line;
  dbg.fix_file_line = a;
  LBtr(&sys_semas[SEMA_FIX], 0);
  Free(old);
}

/* Jump to the last error's source, to fix it. */
Bool Fix(I64 edf_dof_flags) {
  Bool res = FALSE;
  while (LBts(&sys_semas[SEMA_FIX], 0)) Yield();
  U8 *st = dbg.fix_file_line ? StrNew(dbg.fix_file_line, NULL) : NULL;
  LBtr(&sys_semas[SEMA_FIX], 0);
  if (st) res = ed_file_line(st, edf_dof_flags);
  Free(st);
  return res;
}

/* ------------------------------------------------------------ memory */


/* No bp is sys_code_bp, as in TempleOS. */
static int pool_what(CBlkPool *bp) { return bp && bp == sys_data_bp ? 0 : MEM_CODE; }

/* A heap of its own.  TOSRUN heaps keep private state after the
 * CHeapCtrl, so one is always made fresh; hc, if given, is not used. */
CHeapCtrl *HeapCtrlInit(CHeapCtrl *hc, CTask *task, CBlkPool *bp) {
  return heap_new(task ? task : Fs, pool_what(bp));
}

void HeapCtrlDel(CHeapCtrl *hc) { heap_del(hc); }

/* Pages not linked to a task; the CMemBlk header is at the start. */
/* "It might give you more than you asked for": from
 * MEM_FREE_PAG_HASH_SIZE pages up, a power of two plus
 * MEM_EXTRA_HASH2_PAGS, as TempleOS's free lists hand them out. */
U8 *MemPagAlloc(I64 pags, CBlkPool *bp) {
  if (pags <= 0 || pags > 1LL << 40) return NULL;
  const I64 want = pags << MEM_PAG_BITS;
  if (pags >= 0x100) pags = (1LL << (64 - __builtin_clzll(pags - 2))) + 2;
  CMemBlk *m = pages_alloc(pags << MEM_PAG_BITS, want, pool_what(bp));
  if (!m) return NULL;
  m->mb_signature = MBS_USED_SIGNATURE_VAL;
  m->pags = (U32)pags;
  return (U8 *)m;
}

void MemPagFree(CMemBlk *m, CBlkPool *bp) {
  if (!m) return;
  if ((U64)m & 4095 || !in_mem((U64)m, sizeof(CMemBlk)) || heap_num_at((U64)m) || m->mb_signature != MBS_USED_SIGNATURE_VAL) {
  bad:
    Panic_hc((U8 *)"Bad Free:", (I64)m, TRUE);
    return;
  }
  m->mb_signature = MBS_UNUSED_SIGNATURE_VAL;
  if (!pages_free(m, ALL_USED)) goto bad;
}

/* No page tables to show: a harmless entry. */
I64 *MemPageTable(U8 *a) {
  static I64 pte;
  pte = ((I64)a & ~0xFFFLL) | 0x87;
  return &pte;
}

void Mem32DevFree(U8 *base) {}
U8 *Mem64DevAlloc(I64 *_pages1Gig) { return NULL; }
void Mem64DevFree(U8 *base, I64 pages1Gig) {}

/* ------------------------------------------------------------ hardware TOSRUN does not have */

void CoreAPSethTask(void) {}
/* MultiProc.HC: a CPU's task state segment and its two GDT entries, as
 * TempleOS makes them.  Demo/Lectures/Ring3.HC loads them (LTR is a
 * no-op here) and crash.c takes the ring 0 stack, rsp0, from it when
 * ring 3 faults to ring 0. */
extern CGDT sys_gdt;

static void gdt_tss(I64 sel, CTSS *tss, U32 flags) {
  U8 *d = (U8 *)&sys_gdt + sel;
  U64 t = (U64)tss;
  U32 v;
  v = 0x0000FFFF; memcpy(d, &v, 4);
  v = flags; memcpy(d + 4, &v, 4);
  memcpy(&v, d + 2, 4); v |= t & 0x00FFFFFF; memcpy(d + 2, &v, 4);
  memcpy(&v, d + 4, 4); v |= t & 0xFF000000; memcpy(d + 4, &v, 4);
  v = (U32)(t >> 32); memcpy(d + 8, &v, 4);
  v = 0; memcpy(d + 12, &v, 4);
}

CTSS *TSSNew(I64 cpu_num) {
  CTSS *tss = CAlloc(sizeof(CTSS), adam_task);
  tss->io_map_offset = offsetof(CTSS, io_map);
  memset(tss->io_map, 0xFF, 0x10000 / 8);
  tss->st0 = MAlloc(MEM_INTERRUPT_STK, adam_task);
  tss->rsp0 = (I64)tss->st0 + MSize(tss->st0);
  tss->st1 = MAlloc(MEM_INTERRUPT_STK, adam_task);
  tss->rsp1 = (I64)tss->st1 + MSize(tss->st1);
  tss->st2 = MAlloc(MEM_INTERRUPT_STK, adam_task);
  tss->rsp2 = (I64)tss->st2 + MSize(tss->st2);
  tss->tr = offsetof(CGDT, tr) + cpu_num * 16;
  tss->tr_ring3 = offsetof(CGDT, tr_ring3) + cpu_num * 16;
  gdt_tss(tss->tr, tss, 0x008F8900);
  gdt_tss(tss->tr_ring3, tss, 0x008FE900);
  return tss;
}

void TSSBusy(I64 tr, Bool val) { LBEqu((U8 *)&sys_gdt + tr + 4, 9, val); }

#ifdef TOSRUN_RT                   /* mp_start() does it for programs with more CPUs */
static void tss_new(void) {
  if (!cpu_structs[0].tss) cpu_structs[0].tss = TSSNew(0);
}
RT_INIT_HC(13, TSSBusy) { tss_new(); }
RT_INIT_FUN(13, TSSSize) { tss_new(); }
#endif

/* The interrupt table.  There are no hardware interrupts to route, but
 * TempleOS code may raise software interrupts with INT n: crash.c runs
 * the handler set here, the way the CPU would (an IRET returns). */
U8 *tosrun_idt[256];

U8 *IntEntryGet(I64 irq) { return irq >= 0 && irq < 256 ? tosrun_idt[irq] : NULL; }

U8 *IntEntrySet(I64 irq, void *fp_new_hndlr, I64 type, I64 dpl) {
  (void)type;
  (void)dpl;
  if (irq < 0 || irq >= 256) return NULL;
  return __atomic_exchange_n(&tosrun_idt[irq], (U8 *)fp_new_hndlr, __ATOMIC_SEQ_CST);
}
void CInit(Bool first) {}

I64 PCIClassFind(I64 class_code, I64 n) { return -1; }
I64 PCIReadU8(I64 bus, I64 dev, I64 fun, I64 rg) { return 0xFF; }
I64 PCIReadU16(I64 bus, I64 dev, I64 fun, I64 rg) { return 0xFFFF; }
I64 PCIReadU32(I64 bus, I64 dev, I64 fun, I64 rg) { return 0xFFFFFFFFLL; }
void PCIWriteU8(I64 bus, I64 dev, I64 fun, I64 rg, I64 val) {}
void PCIWriteU16(I64 bus, I64 dev, I64 fun, I64 rg, I64 val) {}
void PCIWriteU32(I64 bus, I64 dev, I64 fun, I64 rg, I64 val) {}

static void no_blk_dev(void) { PrintErr((U8 *)"TOSRUN has no ATA drives: no block access.\n"); }

CATARep *ATAIDDrvs(CATARep *head, CATARep **_ata_drv, CATARep **_atapi_drv) {
  if (_ata_drv) *_ata_drv = NULL;
  if (_atapi_drv) *_atapi_drv = NULL;
  return NULL;
}
CBlkDev *ATAMount(U8 first_drv_let, I64 type, I64 base0, I64 base1, I64 unit) { return NULL; }
I64 ATAProbe(I64 base0, I64 base1, I64 unit) { return 0; }
Bool ATAPIStartStop(CBlkDev *bd, F64 timeout, Bool start) { return FALSE; }
void ATAReadBlks(CBlkDev *bd, U8 *buf, I64 blk, I64 cnt) { no_blk_dev(); }
void ATAWriteBlks(CBlkDev *bd, U8 *buf, I64 blk, I64 cnt) { no_blk_dev(); }
I64 MountIDEAuto(void) { return 0; }
void BlkPoolAdd(CBlkPool *bp, CMemBlk *m, I64 pags) {}
void BlkPoolInit(CBlkPool *bp, I64 pags) {}
void FAT32FreeClus(CDrv *dv, I64 c) {}
void DVDImageRead(U8 dvd_drv_let, U8 *out_name) { no_blk_dev(); }
void DVDImageWrite(U8 dvd_drv_let, U8 *in_name, I64 media_type) { no_blk_dev(); }

/* ------------------------------------------------------------ more of StrB.HC, LexLib.HC, FunSeg.HC */

void DbgHelp(void);
I64 PopUp(U8 *buf, CTask *parent, CTask **_pu_task);

/* Debugger help, or the master help index. */
void Help(void) {
  if (IsDbgMode())
    DbgHelp();
  else
    PopUp(HC_TEXT("Type(\"::/Doc/HelpIndex.DD\");DocTop;View;"), NULL, NULL);
}

/* ClassMemberLstDel is in hc/prs_stmt.c. */

/* Print a DolDoc file,line link to the source of addr. */
Bool PutSrcLink(U8 *addr, I64 cnt, U8 *buf) {
  U8 *src = SrcEdLink(addr, cnt, NULL);
  if (src) {
    if (buf)
      StrPrint(buf, (U8 *)"$LK,\"%p\",A=\"%s\"$", (I64)addr, (I64)src);
    else
      Print((U8 *)"$LK,\"%p\",A=\"%s\"$", (I64)addr, (I64)src);
    Free(src);
    return TRUE;
  } else if (buf)
    *buf = 0;
  return FALSE;
}

/* Helps pick cache and RAM disk sizes: scales with the memory TOSRUN has. */
I64 Scale2Mem(I64 min, I64 max, I64 limit) {
  I64 i = (sys_data_bp ? sys_data_bp : sys_code_bp)->alloced_u8s;
  if (limit <= 0 || i >= limit) return max;
  return min + (max - min) * i / limit;
}

/* ------------------------------------------------------------ drives (DskDrv.HC, DskATAId.HC) */

U8 Drv2Let(CDrv *dv);
U8 DrvTextAttrGet(U8 drv_let);
U8 *DrvModelNum(U8 drv_let);
U8 *DrvSerialNum(U8 drv_let);
extern CBlkDevGlbls blkdev;

/* Drive report. */
void DrvRep(void) {
  Print((U8 *)"\nDefined Drives:\n");
  CDrv *dv = blkdev.drvs;
  for (I64 i = 0; i < DRVS_NUM; i++, dv++) {
    if (dv->dv_signature != DRV_SIGNATURE_VAL) continue;
    CBlkDev *bd = dv->bd;
    I64 drv_let = Drv2Let(dv), attr;
    attr = DrvTextAttrGet((U8)drv_let);
    Print((U8 *)"$FG,%d$$BG,%d$%C %-8Z %-10Z %04X %04X %02X\n", attr & 15, attr >> 4, drv_let,
          (I64)(dv->fs_type & FSG_TYPE_MASK), (I64)"ST_DRV_TYPES", (I64)bd->type, (I64)"ST_BLKDEV_TYPES",
          (I64)bd->base0, (I64)bd->base1, (I64)bd->unit);
    U8 *st;
    if ((st = DrvModelNum((U8)drv_let))) {
      Print((U8 *)"   Model# :%s\n", (I64)st);
      Free(st);
    }
    if ((st = DrvSerialNum((U8)drv_let))) {
      Print((U8 *)"   Serial#:%s\n", (I64)st);
      Free(st);
    }
    if (bd->type == BDT_ISO_FILE_READ || bd->type == BDT_ISO_FILE_WRITE)
      Print((U8 *)"   File=\"%s\"\n", (I64)bd->file_dsk_name);
    Print((U8 *)"   %016X-%016X\n$FG$$BG$", (I64)dv->drv_offset, (I64)(dv->drv_offset + dv->size - 1));
  }
  Print((U8 *)"Home Dir:\"%s\"\n", (I64)blkdev.home_dir);
}

/* Kernel/BlkDev/DskATAId.HC asks first, and so do we: scripts answer. */
static Bool ATARepExitAllApplications(void) {
  Print((U8 *)"\nWe're going to probe hardware.\n"
              "$RED$Exit all other applications.$FG$\n"
              "Press '$PURPLE$p$FG$' to probe or '$PURPLE$s$FG$' to skip.\n");
  return ToUpper(GetChar(NULL, FALSE, FALSE)) == 'S';
}

I64 ATARep(Bool pmt, Bool just_ide, CATARep **_head) {
  if (_head) *_head = NULL;
  if (pmt && ATARepExitAllApplications()) return 0;
  Print((U8 *)"\nTOSRUN's drives are host folders and memory; there are no ATA drives.\n");
  return 0;
}

CATARep *ATARepFind(CATARep *haystack_head, I64 needle_num) { return NULL; }

U8 *Mem32DevAlloc(I64 size, I64 alignment) { return NULL; }

/* ------------------------------------------------------------ AOT (Compiler/CMain.HC, Kernel/KLoad.HC) */

/* hc/module.c.  A program that tosrun -o made has no compiler of TempleOS's. */
#ifdef TOSRUN_RT
I64 Cmp(U8 *filename, U8 *map_name, U8 *out_name, I64 mapfile_drv_let) {
  PrintErr((U8 *)"Cmp: this program can't write .BIN files.\n");
  Yield();
  return 1;
}

CBinFile *Load(U8 *filename, I64 ld_flags, CBinFile *bfh_addr) {
  PrintErr((U8 *)"Load: this program can't load .BIN files (%s).\n", (I64)filename);
  Yield();
  return NULL;
}

void SysSymImportsResolve(U8 *st_ptr, I64 ld_flags) {}
#endif
