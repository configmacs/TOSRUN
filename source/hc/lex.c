/* lex.c --- the HolyC lexer and preprocessor.
 *
 * A C reimplementation of TempleOS Compiler/Lex.HC and LexLib.HC with the
 * same CCmpCtrl/CLexFile state, so HolyC code (DolDoc, menus, Psalmody)
 * can drive it.  Source files are DolDoc text: `$$` is a literal dollar
 * (kept doubled, as with DOCF_DBL_DOLLARS), other `$...$` commands are
 * invisible to code, except $TX$ (its text is code), $IB$ (inserts
 * binary data) and $IS$ (inserts its size).  Inside a string literal a
 * command keeps its text, as LexDollar() does.  A `$` that starts no
 * command is a dollar, too.
 */
#include "hc.h"
#include <math.h>

CCmpGlbls cmp __attribute__((aligned(64)));   /* TempleOS's compiler globals */
CUAsmGlbls uasm __attribute__((aligned(64)));
static U32 dual1[TK_TKS_NUM], dual2[TK_TKS_NUM], dual3[TK_TKS_NUM];

/* ------------------------------------------------------------ include stack */

static CLexFile *LexFilePush(CCmpCtrl *cc) {
  CLexFile *res = (CLexFile *)CAlloc(sizeof(CLexFile), NULL);
  if ((res->next = cc->lex_include_stk))
    res->depth = res->next->depth + 1;
  else
    res->depth = -1;
  return cc->lex_include_stk = res;
}

static void srcdoc_free(SrcDoc *d) {
  if (!d) return;
  for (I64 i = 0; i < d->nbins; i++) Free(d->bins[i].data);
  Free(d->bins);
  Free(d);
}

static CLexFile *LexFilePop(CCmpCtrl *cc) {
  CLexFile *tmpf = cc->lex_include_stk;
  if (tmpf) {
    if ((cc->lex_include_stk = tmpf->next) || !(cc->flags & CCF_DONT_FREE_BUF)) {
      Free(tmpf->buf);
    }
    if (tmpf->flags & LFSF_TEXT_DOC) srcdoc_free((SrcDoc *)tmpf->doc);
    if (!(tmpf->flags & LFSF_NAME_BELOW)) Free(tmpf->full_name);
    Free(tmpf);
  }
  return cc->lex_include_stk;
}

CCmpCtrl *CmpCtrlNew(U8 *buf, I64 flags, U8 *filename) {
  CCmpCtrl *cc = (CCmpCtrl *)CAlloc(sizeof(CCmpCtrl), NULL);
  QueInit(cc);
  cc->flags = flags;
  cc->opts = 1 << OPTf_WARN_UNUSED_VAR | 1 << OPTf_WARN_HEADER_MISMATCH;
  cc->htc.hash_mask = HTG_TYPE_MASK - HTT_IMPORT_SYS_SYM;
  cc->htc.define_hash_table = cc->htc.hash_table_lst = cc->htc.glbl_hash_table =
      cc->htc.local_hash_table = Fs->hash_table;
  cc->char_bmp_alpha_numeric = (flags & CCF_KEEP_AT_SIGN) ? char_bmp_alpha_numeric_no_at
                                                          : char_bmp_alpha_numeric;
  CLexFile *tmpf = LexFilePush(cc);
  QueInit(&cc->next_stream_blk);
  if (filename)
    tmpf->full_name = FileNameAbs(filename, 0);
  else
    tmpf->full_name = StrNew((U8 *)"(cmd line)", NULL);
  if (flags & CCF_PMT) buf = CAlloc(8, NULL);
  tmpf->buf = tmpf->buf_ptr = tmpf->line_start = cc->cur_buf_ptr = buf;
  tmpf->line_num = 1;
  return cc;
}

void CmpCtrlDel(CCmpCtrl *cc) {
  if (!cc) return;
  while (LexFilePop(cc));
  CLexFile *t = cc->lex_prs_stk;
  while (t) { CLexFile *n = t->next; Free(t); t = n; }
  Free(cc->cur_str);
  Free(cc->cur_help_idx);
  Free(cc->dollar_buf);
  Free(cc);
}

/* Memory of a CCmpCtrl and its members (MemRep).  The first file's
 * buffer is the caller's with CCF_DONT_FREE_BUF: not counted. */
I64 CmpCtrlSize(CCmpCtrl *cc) {
  I64 res = 0;
  for (CLexFile *f = cc->lex_include_stk; f; f = f->next) {
    if (f->next || !(cc->flags & CCF_DONT_FREE_BUF)) {
      if (f->flags & LFSF_DOC) {
        if (f->doc) {
          I64 argv[1] = {(I64)f->doc};
          res += k_call_ext_str((U8 *)"DocSize", 1, argv);
        }
      } else
        res += MSize2(f->buf);
    }
    if (f->flags & LFSF_TEXT_DOC && f->doc) {
      SrcDoc *d = (SrcDoc *)f->doc;
      res += MSize2(d) + MSize2(d->bins);
      for (I64 i = 0; i < d->nbins; i++) res += MSize2(d->bins[i].data);
    }
    if (!(f->flags & LFSF_NAME_BELOW)) res += MSize2(f->full_name);
    res += MSize2(f);
  }
  return res + MSize2(cc->cur_str) + MSize2(cc);
}

static void LexBackupLastChar(CCmpCtrl *cc) {
  CLexFile *tmpf = cc->lex_include_stk;
  tmpf->buf_ptr = cc->cur_buf_ptr;
  if (cc->flags & CCF_USE_LAST_U16) {
    tmpf->last_U16 = cc->last_U16;
    cc->flags &= ~CCF_USE_LAST_U16;
  } else
    tmpf->last_U16 = 0;
}

void LexPush(CCmpCtrl *cc) {
  LexBackupLastChar(cc);
  if (cc->lex_include_stk->last_U16) cc->flags |= CCF_USE_LAST_U16;
  CLexFile *tmpf = (CLexFile *)MAllocIdent(cc->lex_include_stk, NULL);
  tmpf->next = cc->lex_prs_stk;
  cc->lex_prs_stk = tmpf;
}

void LexPopRestore(CCmpCtrl *cc) {
  CLexFile *tmpf = cc->lex_prs_stk;
  cc->cur_buf_ptr = tmpf->buf_ptr;
  if ((cc->last_U16 = tmpf->last_U16))
    cc->flags |= CCF_USE_LAST_U16;
  else
    cc->flags &= ~CCF_USE_LAST_U16;
  memcpy((U8 *)cc->lex_include_stk + sizeof(U8 *), (U8 *)tmpf + sizeof(U8 *),
         sizeof(CLexFile) - sizeof(U8 *));
  cc->lex_prs_stk = tmpf->next;
  Free(tmpf);
}

void LexPopNoRestore(CCmpCtrl *cc) {
  CLexFile *tmpf = cc->lex_prs_stk;
  cc->lex_prs_stk = tmpf->next;
  Free(tmpf);
}

void LexIncludeStr(CCmpCtrl *cc, const U8 *abs_filename, U8 *src, Bool actual_file) {
  LexBackupLastChar(cc);
  CLexFile *tmpf = LexFilePush(cc);
  if (actual_file)
    tmpf->full_name = StrNew(abs_filename, NULL);
  else if (tmpf->next && tmpf->next->full_name) {
    tmpf->full_name = tmpf->next->full_name;
    tmpf->flags = LFSF_NAME_BELOW;
  } else
    tmpf->full_name = StrNew((U8 *)"", NULL);
  tmpf->line_num = actual_file ? 1 : (tmpf->next ? tmpf->next->line_num : 1);
  tmpf->buf = tmpf->buf_ptr = tmpf->line_start = cc->cur_buf_ptr = src;
}

/* ------------------------------------------------------------ DolDoc source files */

/* Split DolDoc text (as a file holds it, or DocSave gives it) from its
 * binary attachments, which follow the text's terminating zero. */
static U8 *lex_doc_text(U8 *src, I64 size, I64 *_size, SrcDoc **_doc) {
  SrcDoc *d = (SrcDoc *)CAlloc(sizeof(SrcDoc), NULL);
  I64 tlen = strnlen((char *)src, size);
  U8 *p = src + tlen + 1, *end = src + size;
  I64 cap = 0;
  while (p + 16 <= end) {
    SrcBin b;
    memcpy(&b, p, 16);
    p += 16;
    if (b.size > (U64)(end - p)) break;
    if (d->nbins == cap) {
      cap = cap ? cap * 2 : 8;
      SrcBin *nb = (SrcBin *)MAlloc(cap * sizeof(SrcBin), NULL);
      if (d->bins) { memcpy(nb, d->bins, d->nbins * sizeof(SrcBin)); Free(d->bins); }
      d->bins = nb;
    }
    b.data = MAlloc(b.size ? b.size : 1, NULL);
    memcpy(b.data, p, b.size);
    p += b.size;
    d->bins[d->nbins++] = b;
  }
  if (_size) *_size = tlen;
  *_doc = d;
  return src;
}

/* Read a file and split off its DolDoc binary attachments. */
U8 *lex_file_text(const U8 *abs_name, I64 *_size, SrcDoc **_doc) {
  I64 size = 0;
  U8 *src = FileRead(abs_name, &size, NULL);
  if (!src) return NULL;
  src = adam_patch_file(abs_name, src, &size);
  return lex_doc_text(src, size, _size, _doc);
}

/* The text of a file, src, comes next. */
static CLexFile *attach_text(CCmpCtrl *cc, const U8 *abs_filename, U8 *src, SrcDoc *d) {
  LexBackupLastChar(cc);
  CLexFile *tmpf = LexFilePush(cc);
  tmpf->full_name = StrNew(abs_filename, NULL);
  tmpf->line_num = 1;
  tmpf->flags = LFSF_TEXT_DOC;
  tmpf->doc = (CDoc *)d;
  tmpf->buf = tmpf->buf_ptr = tmpf->line_start = cc->cur_buf_ptr = src;
  return tmpf;
}

/* The same, of size bytes and with its bins. */
CLexFile *lex_attach(CCmpCtrl *cc, const U8 *abs_filename, U8 *src, I64 size) {
  SrcDoc *d;
  lex_doc_text(src, size, NULL, &d);
  return attach_text(cc, abs_filename, src, d);
}

/* The first file of cc is such text, of size bytes. */
void lex_doc_attach(CCmpCtrl *cc, I64 size) {
  CLexFile *f = cc->lex_include_stk;
  SrcDoc *d;
  lex_doc_text(f->buf, size, NULL, &d);
  f->flags |= LFSF_TEXT_DOC;
  f->doc = (CDoc *)d;
}

void LexAttachFile(CCmpCtrl *cc, const U8 *abs_filename) {
  SrcDoc *d = NULL;
  U8 *src = lex_file_text(abs_filename, NULL, &d);
  if (!src) {
    static Bool said;
    if (prog_host_file() && !said) host_log("tos: %s runs by itself; to include files from its folder, --mount the folder", prog_host_file());
    said = TRUE;
    U8 *msg = MStrPrint((U8 *)"File not found: %s ", abs_filename);
    LexExcept(cc, msg);
  }
  attach_text(cc, abs_filename, src, d);
}

/* ------------------------------------------------------------ live docs
 *
 * A CDoc in memory is lexed as TempleOS lexes it, entry by entry
 * (LexGetChar() below): tmpf->cur_entry is the entry being read, which
 * the editor's Reindent (EdRICode) uses for line numbers, and errors
 * give the doc's own line numbers. */

static U32 lex_zeros = 0;

/* Doc entry types that are source code: the rest are skipped. */
static Bool doct_src_code(I64 type) {
  return type == DOCT_TEXT || type == DOCT_TAB || type == DOCT_INS_BIN || type == DOCT_INS_BIN_SIZE;
}

/* Inside a string, a doc entry that isn't text is its DolDoc text:
 * "$...$" with its own dollars escaped (TempleOS's LexDollar). */
static Bool LexDollar(CCmpCtrl *cc, CDoc *doc, CDocEntry *doc_e) {
  if (!(cc->flags & CCF_IN_QUOTES)) return FALSE;
  I64 argv[2] = {(I64)doc, (I64)doc_e};
  U8 *st = (U8 *)k_call_ext_str((U8 *)"Doc2PlainText", 2, argv);
  renew(&cc->dollar_buf, MStrPrint((U8 *)"$%$Q$", st));
  cc->dollar_cnt = 2;
  Free(st);
  return TRUE;
}

/* The next entries of a live doc, to the next text to read (TRUE,
 * cur_buf_ptr set) or a char or token to give (*_ch); FALSE at its end. */
static Bool lex_doc_next(CCmpCtrl *cc, CLexFile *tmpf, I64 *_ch) {
  CDoc *doc = tmpf->doc;
  CDocEntry *doc_e = (CDocEntry *)tmpf->cur_entry->next;
  U8 *src;
  *_ch = -1;
  for (; doc_e != (CDocEntry *)doc; doc_e = (CDocEntry *)doc_e->next) {
    tmpf->cur_entry = doc_e;
    switch (doc_e->type_u8) {
      case DOCT_TEXT:
        if (doc_e->de_flags & ~(DOCEF_TAG | DOCEF_DEFINE | DOCEF_TAG_CB | DOCG_BL_IV_UL | DOCEF_WORD_WRAP |
                                DOCEF_HIGHLIGHT | DOCEF_SKIP | DOCEF_FILTER_SKIP) &&
            LexDollar(cc, doc, doc_e) && *(src = cc->dollar_buf)) {
          tmpf->line_num = doc_e->y + 1;
          tmpf->buf_ptr = cc->cur_buf_ptr = src;
          return TRUE;
        }
        if (doc_e->tag && *(src = doc_e->tag)) {
          tmpf->buf_ptr = cc->cur_buf_ptr = src;
          return TRUE;
        }
        continue;
      case DOCT_NEW_LINE:
        tmpf->buf_ptr = cc->cur_buf_ptr = (U8 *)&lex_zeros;
        tmpf->line_start = (U8 *)doc_e->next;
        tmpf->line_num = doc_e->y + 2;   /* the new line is on the line before; y counts from 0 */
        cmp.compiled_lines++;
        *_ch = '\n';
        return TRUE;
      case DOCT_TAB:
        tmpf->buf_ptr = cc->cur_buf_ptr = (U8 *)&lex_zeros;
        tmpf->line_num = doc_e->y + 1;
        *_ch = '\t';
        return TRUE;
      case DOCT_INS_BIN:
        tmpf->buf_ptr = cc->cur_buf_ptr = (U8 *)&lex_zeros;
        tmpf->line_num = doc_e->y + 1;
        Free(cc->cur_str);
        cc->cur_str = NULL;
        cc->cur_str_len = 0;
        if (doc_e->bin_data) {
          U8 *ptr = MAlloc(doc_e->bin_data->size ? doc_e->bin_data->size : 1, NULL);
          if (doc_e->bin_data->data) memcpy(ptr, doc_e->bin_data->data, doc_e->bin_data->size);
          cc->cur_str = ptr;
          cc->cur_str_len = doc_e->bin_data->size;
        }
        *_ch = TK_INS_BIN;
        return TRUE;
      case DOCT_INS_BIN_SIZE:
        tmpf->buf_ptr = cc->cur_buf_ptr = (U8 *)&lex_zeros;
        cc->cur_i64 = doc_e->bin_data ? doc_e->bin_data->size : 0;
        tmpf->line_num = doc_e->y + 1;
        *_ch = TK_INS_BIN_SIZE;
        return TRUE;
      case DOCT_SHIFTED_Y:
        if (LexDollar(cc, doc, doc_e) && *(src = cc->dollar_buf)) {
          tmpf->line_num = doc_e->y + 1;
          tmpf->buf_ptr = cc->cur_buf_ptr = src;
          return TRUE;
        }
        tmpf->buf_ptr = cc->cur_buf_ptr = (U8 *)&lex_zeros;
        tmpf->line_num = doc_e->y + 1;
        *_ch = doc_e->attr < 0 ? TK_SUPERSCRIPT : doc_e->attr > 0 ? TK_SUBSCRIPT : TK_NORMALSCRIPT;
        return TRUE;
      case DOCT_MARKER:
      case DOCT_CURSOR:
        continue;
      default:
        if (LexDollar(cc, doc, doc_e) && *(src = cc->dollar_buf)) {
          tmpf->line_num = doc_e->y + 1;
          tmpf->buf_ptr = cc->cur_buf_ptr = src;
          return TRUE;
        }
        continue;
    }
  }
  tmpf->cur_entry = (CDocEntry *)doc->head.last;   /* taking the next stays at the end */
  return FALSE;
}

/* Start lexing a doc: one in memory, read entry by entry from doc_e
 * (default: its first) and column col, or else the file abs_filename.
 * tmpf, if given, is the lexer file to use (EdRICode). */
void LexAttachDoc(CCmpCtrl *cc, CLexFile *tmpf, CDoc *doc, U8 *abs_filename, CDocEntry *doc_e, I64 col) {
  if (!doc) {
    LexAttachFile(cc, abs_filename);
    return;
  }
  if (!tmpf) {
    LexBackupLastChar(cc);
    tmpf = LexFilePush(cc);
  }
  if (!doc_e) doc_e = (CDocEntry *)doc->head.next;
  tmpf->full_name = StrNew(doc->filename.name, NULL);
  tmpf->doc = doc;
  while (doc_e != (CDocEntry *)doc) {
    if (doct_src_code(doc_e->type_u8)) break;
    doc_e = (CDocEntry *)doc_e->next;
    col = doc_e->min_col;
  }
  if (doc_e != (CDocEntry *)doc) {
    if (col < (I64)doc_e->min_col) col = doc_e->min_col;
    if (col > (I64)doc_e->max_col) col = doc_e->max_col;
    tmpf->line_start = (U8 *)doc_e;
    tmpf->buf = NULL;
    tmpf->line_num = doc_e->y + 1;
    if (doc_e->type_u8 == DOCT_TEXT) {
      tmpf->cur_entry = doc_e;
      tmpf->buf_ptr = doc_e->tag;
    } else {
      tmpf->cur_entry = (CDocEntry *)doc_e->last;
      tmpf->buf_ptr = (U8 *)&lex_zeros;
    }
    tmpf->flags = LFSF_DOC;
  } else {
    col = 0;
    tmpf->buf = tmpf->buf_ptr = tmpf->line_start = CAlloc(1, NULL);
    tmpf->line_num = 1;
    tmpf->flags = 0;
  }
  cc->cur_buf_ptr = tmpf->buf_ptr + col;
  tmpf->last_U16 = 0;
}

static SrcBin *srcdoc_bin(SrcDoc *d, I64 num) {
  if (!d) return NULL;
  for (I64 i = 0; i < d->nbins; i++)
    if (d->bins[i].num == num) return &d->bins[i];
  return NULL;
}

/* Decode a DolDoc quoted string argument (escapes like a HolyC string). */
static U8 *doldoc_unquote(const U8 *s, const U8 *end, const U8 **_next) {
  U8 *res = MAlloc(end - s + 1, NULL), *d = res;
  if (*s == '"') s++;
  while (s < end && *s != '"') {
    if (*s == '\\' && s + 1 < end) {
      s++;
      switch (*s) {
        case 'n': *d++ = '\n'; break;
        case 't': *d++ = '\t'; break;
        case 'r': *d++ = '\r'; break;
        case 'd': *d++ = '$'; break;
        case '0': *d++ = 0; break;
        default: *d++ = *s;
      }
      s++;
    } else
      *d++ = *s++;
  }
  *d = 0;
  if (_next) *_next = s < end ? s + 1 : end;
  return res;
}

/* Find "NAME=" argument in a DolDoc command body; return pointer to value. */
static const U8 *doldoc_arg(const U8 *cmd, const U8 *end, const char *name) {
  I64 n = strlen(name);
  Bool inq = FALSE;
  for (const U8 *p = cmd; p < end; p++) {
    if (*p == '\\' && inq) { p++; continue; }
    if (*p == '"') { inq = !inq; continue; }
    if (!inq && *p == ',' && end - p > n + 1 && !memcmp(p + 1, name, n) && p[1 + n] == '=')
      return p + 2 + n;
  }
  return NULL;
}

/* MPrintQ(st,PRTF_DOLLAR) wrapped in single dollars. */
static U8 *doldoc_requote(const U8 *cmd, I64 len) {
  U8 *res = MAlloc(len * 4 + 4, NULL), *d = res;
  *d++ = '$';
  for (I64 i = 0; i < len; i++) {
    U8 ch = cmd[i];
    switch (ch) {
      case '$': *d++ = '\\'; *d++ = 'd'; break;
      case '\n': *d++ = '\\'; *d++ = 'n'; break;
      case '\r': *d++ = '\\'; *d++ = 'r'; break;
      case '\t': *d++ = '\\'; *d++ = 't'; break;
      case '"': case '\\': *d++ = '\\'; *d++ = ch; break;
      default:
        if (ch >= CH_SHIFT_SPACE && ch != 0x7F)
          *d++ = ch;
        else
          d += sprintf((char *)d, "\\x%02X", ch);
    }
  }
  *d++ = '$';
  *d = 0;
  return res;
}

/* The end (its other '$') of the DolDoc command that starts at src, or
 * NULL: then that '$' is just a dollar.  Files from other editors have such
 * ones ('$', or "^.*$" in a comment), and TempleOS loses the text from
 * there to the next '$'.  All that TempleOS writes has this form. */
static U8 *doldoc_cmd_end(U8 *src) {
  static const char names[] = " TX CR SR TB PB CU MK PT CL PL LM RM HD FO ID FG BG FD BD WW HL BK IV UL SX SY CM AN LK BT"
                              " DA CB LS MA MU HX TR SP IB IS SO HC ER"
                              " BLACK BLUE GREEN CYAN RED PURPLE BROWN LTGRAY DKGRAY LTBLUE LTGREEN LTCYAN LTRED LTPURPLE"
                              " YELLOW WHITE ";
  U8 *p = src + 1;
  char name[12] = " ";
  I64 n = 1;
  Bool quoted = FALSE;
  while (*p >= 'A' && *p <= 'Z' && n < 10) name[n++] = (char)*p++;
  name[n] = ' ';
  if (n == 1 || !strstr(names, name) || !*p || !strchr(",+-$", *p)) return NULL;
  for (; *p && *p != '$' && *p != '\n'; p++) {
    if (*p == '"')
      quoted = !quoted;
    else if (*p == '\\') {
      if (!quoted) return NULL;    /* "$LK,\"Text\"$": a command for when the string is printed */
      if (p[1] == '"' || p[1] == '\\') p++;
    }
  }
  return *p == '$' && !quoted ? p : NULL;
}

/* The bin of another file that v names, BP="FILE,NUM" or BP="FILE,TAG", as
 * DocBinPtrRst() finds it.  Its data is the caller's to free.  FALSE: there
 * is none. */
static Bool bin_elsewhere(const U8 *v, const U8 *end, SrcBin *b) {
  U8 *all = doldoc_unquote(v, end, NULL), *name = StrNew(all, NULL), *which = StrNew(all, NULL);
  StrLastRem(name, (U8 *)",", which);
  U8 *abs = FileNameAbs(name, 0);
  SrcDoc *d;
  U8 *text = lex_file_text(abs, NULL, &d);
  Bool found = FALSE;
  if (text) {
    I64 num = Str2I64(which, 10, NULL);
    for (U8 *s = text; num <= 0 && *which && (s = (U8 *)strchr((char *)s, '$')); s++) {
      U8 *e = doldoc_cmd_end(s);
      if (!e) continue;
      const U8 *tag = memchr(s, ',', e - s), *n = doldoc_arg(s + 1, e, "BI");
      if (n && tag[1] == '"') {
        U8 *t = doldoc_unquote(tag + 1, e, NULL);
        if (!StrCmp(t, which)) num = Str2I64(n, 10, NULL);
        Free(t);
      }
      s = e;
    }
    const SrcBin *from = srcdoc_bin(d, num);
    if (from) {
      *b = *from;
      b->data = MAlloc(b->size ? b->size : 1, NULL);
      memcpy(b->data, from->data, b->size);
      found = TRUE;
    }
    srcdoc_free(d);
    Free(text);
  }
  if (lint_on && !found) lint(114, "There is no bin \"%s\"", all);
  Free(abs);
  Free(which);
  Free(name);
  Free(all);
  return found;
}

/* Handle the DolDoc command from src to end.  Returns a char/token to
 * deliver, or -1 to continue reading. */
static I64 lex_doldoc_cmd(CCmpCtrl *cc, CLexFile *tmpf, U8 *src, U8 *end) {
  U8 *cmd = src + 1;
  I64 len = end - cmd;
  cc->cur_buf_ptr = end + 1;
  if (cc->flags & CCF_IN_QUOTES) {
    U8 *q = doldoc_requote(cmd, len);
    LexIncludeStr(cc, NULL, q, FALSE);
    cc->dollar_cnt = 2;
    return -1;
  }
  if (len >= 2 && cmd[0] == 'T' && cmd[1] == 'X') {
    const U8 *p = cmd + 2;
    while (p < end && *p != ',' ) p++;
    if (p < end) {
      p++;
      while (p < end && *p == ' ') p++;
      if (*p == '"') {
        U8 *tag = doldoc_unquote(p, end, NULL);
        if (*tag) {
          LexIncludeStr(cc, NULL, tag, FALSE);
          return -1;
        }
        Free(tag);
      }
    }
    return -1;
  }
  if (len >= 2 && cmd[0] == 'I' && (cmd[1] == 'B' || cmd[1] == 'S')) {
    const U8 *v = doldoc_arg(cmd, end, "BI"), *other = doldoc_arg(cmd, end, "BP");
    I64 num = v ? Str2I64(v, 10, NULL) : -1;
    SrcBin far = {0}, *b = !other ? srcdoc_bin((SrcDoc *)tmpf->doc, num) : bin_elsewhere(other, end, &far) ? &far : NULL;
    if (lint_on && v && !other && !b) lint(114, "The file has no bin %ld", (long)num);
    if (cmd[1] == 'B') {
      Free(cc->cur_str);
      cc->cur_str = NULL;
      cc->cur_str_len = 0;
      if (b) {
        cc->cur_str = MAlloc(b->size ? b->size : 1, NULL);
        memcpy(cc->cur_str, b->data, b->size);
        cc->cur_str_len = b->size;
      }
      Free(far.data);
      return TK_INS_BIN;
    } else {
      cc->cur_i64 = b ? b->size : 0;
      Free(far.data);
      return TK_INS_BIN_SIZE;
    }
  }
  return -1;
}

U8 *(*lex_cmd_line_pmt)(void);   /* set by the shell for CCF_PMT */

/* Chars that are nothing but themselves in a file: most.  While the lexer
 * is in a buffer, and nobody wants an echo, it can take them from there. */
static const U8 plain_char[256] = {
    [1 ... CH_CURSOR - 1] = 1, [CH_CURSOR + 1 ... '\t'] = 1, [11 ... 12] = 1, [14 ... CH_SHIFT_SPACE - 1] = 1,
    [' ' ... '#'] = 1, ['%' ... 255] = 1};
#define IN_BUF(cc) ((cc)->cur_buf_ptr && !((cc)->flags & CCF_USE_LAST_U16) && !((cc)->opts & OPTF_ECHO))

static inline I64 get_char(CCmpCtrl *cc) {
  if (__builtin_expect(IN_BUF(cc) && plain_char[*cc->cur_buf_ptr], 1)) return cc->last_U16 = *cc->cur_buf_ptr++;
  return LexGetChar(cc);
}

static I64 next_char(CCmpCtrl *cc) {
  for (;;) {
    U8 *src = cc->cur_buf_ptr, *end;
    CLexFile *tmpf = cc->lex_include_stk;
    I64 ch;
    if (src && (ch = *src)) {
      cc->cur_buf_ptr = src + 1;
      switch (ch) {
        case '$':
          if (tmpf->flags & LFSF_TEXT_DOC) {
            if (tmpf->flags & LFSF_PEND_DOLLAR)
              tmpf->flags &= ~LFSF_PEND_DOLLAR;
            else if (src[1] == '$')
              tmpf->flags |= LFSF_PEND_DOLLAR;
            else if ((end = doldoc_cmd_end(src))) {
              I64 r = lex_doldoc_cmd(cc, tmpf, src, end);
              if (r < 0) continue;
              cc->last_U16 = r;
              return r;
            } else if (lint_on)
              lint_lone_dollar(tmpf, src);
          }
          break;
        case CH_CURSOR:
          continue;
        case '\r':
          if (tmpf->flags & LFSF_TEXT_DOC) continue;
          break;
        case '\n':
          if (!(tmpf->flags & LFSF_DOC)) {   /* a live doc's lines are its entries' */
            tmpf->line_num++;
            cmp.compiled_lines++;
            tmpf->line_start = src + 1;
          }
          break;
        case CH_SHIFT_SPACE:
          ch = ' ';
          break;
      }
      cc->last_U16 = ch;
      return ch;
    }
    /* end of this buffer */
    if (tmpf->flags & LFSF_DOC) {
      I64 ch2;
      if (lex_doc_next(cc, tmpf, &ch2)) {
        if (ch2 < 0) continue;            /* text to read */
        cc->last_U16 = ch2;
        return ch2;
      }
    }
    if (lint_on && lint_holds(tmpf)) return cc->last_U16 = TK_EOF;
    const Bool ends = lint_on && tmpf->next && lint_file_end(tmpf);
    if (tmpf->next) {
      tmpf = LexFilePop(cc);
      cc->cur_buf_ptr = tmpf->buf_ptr;
      cc->flags &= ~CCF_USE_LAST_U16;
      cc->last_U16 = tmpf->last_U16;
      if (ends) {                          /* in the middle of something, which ends with it */
        if (cc->last_U16) cc->flags |= CCF_USE_LAST_U16;
        Lex(cc);
        throw_ex(CH8("Compiler"), TRUE);
      }
      if (cc->last_U16) return cc->last_U16;
      continue;
    }
    if (cc->flags & CCF_PMT && lex_cmd_line_pmt) {
      U8 *line = lex_cmd_line_pmt();
      if (line && strcmp((char *)line, "\n") && !cc->pmt_line++ && !strcmp((char *)line, "?\n") &&
          cc->flags & CCF_QUESTION_HELP) {
        renew(&line, StrNew((U8 *)"Help;;\n", NULL));
      }
      if (line) {
        Free(tmpf->buf);
        tmpf->buf = tmpf->buf_ptr = tmpf->line_start = cc->cur_buf_ptr = line;
        continue;
      }
    }
    cc->last_U16 = TK_EOF;
    return TK_EOF;
  }
}

I64 LexGetChar(CCmpCtrl *cc) {
  if (cc->flags & CCF_USE_LAST_U16) {
    cc->flags &= ~CCF_USE_LAST_U16;
    return cc->last_U16;
  }
  const I64 ch = next_char(cc);
  if (cc->opts & OPTF_ECHO && ch < 256 && Bt(char_bmp_printable, ch)) PutChars(ch);
  return ch;
}

void LexSkipEol(CCmpCtrl *cc) {
  I64 ch;
  do {
    if (IN_BUF(cc))
      while (plain_char[*cc->cur_buf_ptr]) cc->cur_buf_ptr++;
    ch = LexGetChar(cc);
  } while (Bt(char_bmp_non_eol, ch));
}

U8 *LexFirstRem(CCmpCtrl *cc, const U8 *marker, I64 *_len) {
  I64 cap = 64, len = 0, i;
  U8 *res = MAlloc(cap, NULL);
  while (TRUE) {
    i = LexGetChar(cc);
    if (!i || (i < 256 && strchr((const char *)marker, (int)i))) break;
    if (len + 1 >= cap) {
      U8 *n = MAlloc(cap * 2, NULL);
      memcpy(n, res, len);
      Free(res);
      res = n;
      cap *= 2;
    }
    res[len++] = i;
  }
  if (i) cc->flags |= CCF_USE_LAST_U16;
  res[len] = 0;
  if (_len) *_len = len;
  return res;
}

/* ------------------------------------------------------------ errors
 *
 * CExcept.HC.  LexExcept() and LexWarn() print as TempleOS does: a red
 * ERROR: or WARNING: with the callers in front (PrintErr()), the token,
 * a link to the file and line (which Fix goes to), and the line itself;
 * a warning inside a function names the function and links to it. */

void PrintErr_hc(U8 *fmt, I64 argc, I64 *argv);
void PrintWarn_hc(U8 *fmt, I64 argc, I64 *argv);
void AdamErr_hc(U8 *fmt, I64 argc, I64 *argv);
void PutFileLink(U8 *filename, U8 *full_name, I64 line, Bool plain_text);
U8 *LexPutLine(CCmpCtrl *cc, U8 *start);
void FixSet(U8 *filename, I64 line);
Bool IsRaw(void);
Bool Raw(Bool val);
I64 FlushMsgs(CTask *task);
void Dbg_hc(U8 *msg, I64 msg_num);

static void lex_print_err(const U8 *str) {
  I64 a = (I64)str;
  PrintErr_hc((U8 *)"%s", 1, &a);
}

static void lex_print_warn(const U8 *str) {
  I64 a = (I64)str;
  PrintWarn_hc((U8 *)"%s", 1, &a);
}

static void lex_adam_err(const char *fmt, I64 a, I64 b) {
  I64 argv[2] = {a, b};
  AdamErr_hc((U8 *)fmt, 2, argv);
}

/* The file being read: a #define's text and the text of a command line
 * report the file and line they are used in (TempleOS: ~/Tmp.DD.Z,1). */
static CLexFile *lex_pos_file(CCmpCtrl *cc) {
  CLexFile *f = cc->lex_include_stk;
  while (f && f->next && !(f->flags & (LFSF_DOC | LFSF_TEXT_DOC)) && f->next->full_name &&
         !StrCmp(f->full_name, f->next->full_name))
    f = f->next;
  return f;
}

void LexPutToken(CCmpCtrl *cc) {
  PutChars('"');
  if (cc->token == TK_IDENT || cc->token == TK_STR)
    Print((U8 *)"%s", cc->cur_str);
  else if (cc->token == TK_I64)
    Print((U8 *)"INT:%X", cc->cur_i64);
  else if (cc->token == TK_CHAR_CONST)
    Print((U8 *)"U8:%X", cc->cur_i64);
  else if (cc->token == TK_F64)
    Print((U8 *)"FLOAT:%e", f2i(cc->cur_f64));
  else if (cc->token == '\n')
    Print((U8 *)"<NEW_LINE>");
  else if (cc->token >= 0 && cc->token < 512 && Bt(char_bmp_displayable, cc->token))
    PutChars(cc->token);
  else
    Print((U8 *)"T:%X", cc->token);
  Print((U8 *)"\" ");
}

void LexPutPos(CCmpCtrl *cc) {
  LexPutToken(cc);
  CLexFile *f = lex_pos_file(cc);
  if (!f) return;
  FixSet(f->full_name, f->line_num);
  if (IsRaw())
    Print((U8 *)"%s,%d ", f->full_name, f->line_num);
  else {
    PutFileLink(f->full_name, NULL, f->line_num, FALSE);
    lex_adam_err("%s,%d\n", (I64)f->full_name, f->line_num);
    PutChars(' ');
  }
  LexPutLine(cc, f->line_start);
}

void LexExcept(CCmpCtrl *cc, const U8 *str) {
  if (lint_on) lint_except(cc, str);
#ifdef TOS_RT                   /* a program has no boot phase */
  const Bool boot = FALSE;
#else
  const Bool boot = !Bt(&sys_run_level, RLf_ADAM_SERVER);
#endif
  if (boot) {
    Raw(TRUE);
    Print((U8 *)"Note: Still in boot phase.\n");
  }
  if (str) lex_print_err(str);
  if (!IsRaw()) lex_adam_err("Task:%08X %s\n", (I64)Fs, (I64)(str ? str : (const U8 *)""));
  LexPutPos(cc);
  cc->error_cnt++;
  FlushMsgs(NULL);
  if (boot) Dbg_hc((U8 *)"Type \"Fix;\"", 0);
  throw_ex(CH8("Compiler"), TRUE);
}

/* PrintWarn() with up to four arguments. */
void cmp_print_warn(const char *fmt, I64 a, I64 b, I64 c, I64 d) {
  I64 argv[4] = {a, b, c, d};
  PrintWarn_hc((U8 *)fmt, 4, argv);
}

void UnusedExternWarning(CCmpCtrl *cc, CHashClass *tmpc) {
  if (lint_on) {
    lint(315, "Nothing used the extern of '%s'", tmpc->str);
    return;
  }
  cmp_print_warn("Unused extern '%s'\n", (I64)tmpc->str, 0, 0, 0);
  cc->warning_cnt++;
}

void ParenWarning(CCmpCtrl *cc) {
  if (Bt(&cc->opts, OPTf_WARN_PAREN) && !(cc->lex_include_stk->flags & LFSF_DEFINE))
    LexWarn(cc, (U8 *)"Unnecessary parenthesis ");
}

void LexWarn(CCmpCtrl *cc, const U8 *str) {
  if (lint_on) {
    lint_warned(cc, str);
    return;
  }
  if (str) lex_print_warn(str);
  if (cc->htc.fun) {
    Print((U8 *)"in fun '%s'.\n", cc->htc.fun->str);
    if (IsRaw())
      Print((U8 *)"%s\n", cc->htc.fun->src_link);
    else {
      Print((U8 *)"$LK,\"%s\"$\n", cc->htc.fun->src_link);
      lex_adam_err("%s\n", (I64)cc->htc.fun->src_link, 0);
    }
  } else
    LexPutPos(cc);
  cc->warning_cnt++;
}

/* ------------------------------------------------------------ members */

CMemberLst *MemberFind(const U8 *needle_str, CHashClass *haystack_class) {
  I64 i;
  const U8 first = needle_str ? *needle_str : 0;
  CMemberLst *tmpm;
  if (!haystack_class) return NULL;
  do {
    tmpm = haystack_class->member_lst_and_root;
    while (tmpm) {
      if (!(i = (I64)(tmpm->str ? *tmpm->str : 0) - first) && !(i = StrCmp(tmpm->str, needle_str))) {
        tmpm->use_cnt++;
        return tmpm;
      }
      if (i <= 0)
        tmpm = tmpm->left;
      else
        tmpm = tmpm->right;
    }
  } while ((haystack_class = haystack_class->base_class));
  return NULL;
}

CMemberLstMeta *MemberMetaFind(const U8 *needle_str, CMemberLst *m) {
  for (CMemberLstMeta *meta = m->meta; meta; meta = meta->next)
    if (!StrCmp(meta->str, needle_str)) return meta;
  return NULL;
}

I64 MemberMetaData(const U8 *needle_str, CMemberLst *m) {
  CMemberLstMeta *meta = MemberMetaFind(needle_str, m);
  return meta ? meta->user_data : 0;
}

I64 PrsKeyWord(CCmpCtrl *cc) {
  CHashGeneric *h;
  if (cc->token == TK_IDENT && (h = cc->hash_entry) && h->type & HTT_KEYWORD)
    return h->user_data0;
  return -1;
}

/* ------------------------------------------------------------ strings */

static I64 LexInStr(CCmpCtrl *cc, U8 *buf, I64 size, Bool *done) {
  I64 i = 0, j, k, ch;
  *done = TRUE;
  while (i < size - 1) {
    ch = LexGetChar(cc);
    if (!ch || ch == '"') {
      buf[i++] = 0;
      return i;
    } else if (ch == '\\') {
      switch (ch = LexGetChar(cc)) {
        case '0': buf[i++] = 0; break;
        case '\'': buf[i++] = '\''; break;
        case '`': buf[i++] = '`'; break;
        case '\\': buf[i++] = '\\'; break;
        case '"': buf[i++] = '"'; break;
        case 'd': buf[i++] = '$'; break;
        case 'n': buf[i++] = '\n'; break;
        case 'r': buf[i++] = '\r'; break;
        case 't': buf[i++] = '\t'; break;
        case 'x':
        case 'X':
          j = 0;
          for (k = 0; k < 2; k++) {
            ch = ToUpper(LexGetChar(cc));
            if (Bt(char_bmp_hex_numeric, ch)) {
              if (ch <= '9')
                j = (j << 4) + ch - '0';
              else
                j = (j << 4) + ch - 'A' + 10;
            } else {
              cc->flags |= CCF_USE_LAST_U16;
              break;
            }
          }
          buf[i++] = j;
          break;
        default:
          if (lint_on) lint_escape(cc, ch);
          cc->flags |= CCF_USE_LAST_U16;
          buf[i++] = '\\';
      }
    } else if (ch == '$') {
      buf[i++] = '$';
      if (cc->dollar_cnt)
        cc->dollar_cnt--;
      else if (LexGetChar(cc) != '$') {
        cc->dollar_cnt = 1;
        cc->flags |= CCF_USE_LAST_U16;
      }
    } else
      buf[i++] = ch;
  }
  *done = FALSE;
  return i;
}

/* A string can come in thousands of parts.  st, with len bytes and room for
 * *room, gets room for want: at first just that, then twice as much. */
static U8 *str_room(U8 *st, I64 len, I64 *room, I64 want) {
  if (want <= *room) return st;
  *room = st ? 2 * want : want;
  U8 *res = MAlloc(*room, NULL);
  if (st) memcpy(res, st, len);
  Free(st);
  return res;
}

/* When it is complete it takes no more than it needs. */
static U8 *str_fit(U8 *st, I64 len, I64 room) {
  if (len == room) return st;
  U8 *res = MAlloc(len, NULL);
  memcpy(res, st, len);
  Free(st);
  return res;
}

/* Lex TK_STRs into one combined string; _size includes the terminator.
 * With lex_next FALSE only a '\\' after the string continues it. */
U8 *LexExtStr(CCmpCtrl *cc, I64 *_size, Bool lex_next) {
  I64 len = cc->cur_str_len, room = len, len2;
  U8 *st = cc->cur_str, *st2;
  cc->cur_str = NULL;
  if (!st) { st = CAlloc(1, NULL); room = len = 1; }
  while (cc->token == TK_STR) {
    if (!lex_next && LexGetChar(cc) != '\\') {
      cc->flags |= CCF_USE_LAST_U16;
      break;
    }
    if (Lex(cc) == TK_STR) {
      len2 = cc->cur_str_len;
      st2 = cc->cur_str;
      cc->cur_str = NULL;
      st = str_room(st, len, &room, len + len2 - 1);
      memcpy(st + len - 1, st2, len2);
      len += len2 - 1;
      Free(st2);
    }
  }
  st = str_fit(st, len, room);
  if (_size) *_size = len;
  return st;
}

/* A define whose text leads to the same text again: looked for in deep ones only. */
static Bool define_endless(CCmpCtrl *cc, const U8 *text) {
  const CLexFile *f = cc->lex_include_stk;
  if ((f->depth + 2) % 4096) return FALSE;
  for (; f; f = f->next)
    if (f->flags & LFSF_DEFINE && !StrCmp(f->buf, text)) return TRUE;
  return FALSE;
}

/* tos lint: the #define that is being read never comes to its end.  Its name
 * is left, as that of nothing. */
static void define_drop(CCmpCtrl *cc) {
  while (cc->lex_include_stk->flags & LFSF_DEFINE && cc->lex_include_stk->next) {
    CLexFile *f = LexFilePop(cc);
    cc->cur_buf_ptr = f->buf_ptr;
    cc->flags &= ~CCF_USE_LAST_U16;
    if ((cc->last_U16 = f->last_U16)) cc->flags |= CCF_USE_LAST_U16;
  }
}

/* ------------------------------------------------------------ Lex */

static Bool skip_cond(CCmpCtrl *cc, LintPos at, I64 j, Bool stop_at_else);

/* cur_str gets an identifier, with its 0: n chars.  It has a block of its
 * own, which anybody can take; most often that is still there. */
static void cur_ident(CCmpCtrl *cc, const U8 *st, I64 n) {
  if (!cc->cur_str || (U64)(MSize(cc->cur_str) - n) > 128) renew(&cc->cur_str, MAlloc(MaxI64(n, 24), NULL));
  memcpy(cc->cur_str, st, n);
}

I64 Lex(CCmpCtrl *cc) {
  I64 i, j, k, l, ch, defs = 0;
  CHash *tmph;
  Bool str_done, neg_e, fix = fix_on(cc, FIX_FLOAT_LITERALS), nested;     /* nested: the token comes from a Lex() in here */
  LintPos hash, before;               /* tos lint: the #, and the end of the token before this one */
  U8 buf[STR_LEN];
  DecNum num;
  num.n = num.e = 0;
  IRQ_POLL();                         /* a file can be long, and a macro without end */
  cc->last_line_num = cc->lex_include_stk->line_num;
  if (lint_on) before = lint_token_ends(cc);
  while (TRUE) {
  lex_cont:
    nested = FALSE;
    if (IN_BUF(cc))
      while (*cc->cur_buf_ptr == ' ' || *cc->cur_buf_ptr == '\t') cc->cur_buf_ptr++;
    ch = get_char(cc);
    if (lint_on) lint_token(cc);
    switch (ch) {
      case 0:
        if (lint_on) lint_end = before;
        return cc->token = TK_EOF;
      case TK_SUPERSCRIPT: ch = '>'; goto lex_ident;
      case TK_SUBSCRIPT: ch = '<'; goto lex_ident;
      case TK_NORMALSCRIPT: ch = '='; goto lex_ident;
      case '@':
        if (cc->flags & CCF_KEEP_AT_SIGN) {
          cc->token = ch;
          goto lex_end;
        }
        /* fall through */
      case 'A' ... 'Z':
      case 'a' ... 'z':
      case '_':
      case 128 ... 255:
      lex_ident:
        i = 0;
        buf[i++] = ch;
        while (TRUE) {
          if (IN_BUF(cc)) {
            const U8 *s = cc->cur_buf_ptr;
            while (i < STR_LEN && plain_char[*s] && Bt(cc->char_bmp_alpha_numeric, *s)) buf[i++] = *s++;
            cc->cur_buf_ptr = (U8 *)s;
          }
          if (i >= STR_LEN) {
            if (!lint_on) LexExcept(cc, (U8 *)"Ident limited to STR_LEN chars at ");
            lint(104, "A name can't have more than %d characters", STR_LEN - 1);
            i--;                   /* the first of them are its name */
            do ch = get_char(cc);
            while (ch && ch < 256 && Bt(cc->char_bmp_alpha_numeric, ch));
            cc->flags |= CCF_USE_LAST_U16;
            break;
          } else if (!(ch = get_char(cc)))
            break;
          else if (ch < 256 && Bt(cc->char_bmp_alpha_numeric, ch))
            buf[i++] = ch;
          else if (ch == TK_SUPERSCRIPT)
            buf[i++] = '>';
          else if (ch == TK_SUBSCRIPT)
            buf[i++] = '<';
          else if (ch == TK_NORMALSCRIPT)
            buf[i++] = '=';
          else {
            cc->flags |= CCF_USE_LAST_U16;
            break;
          }
        }
        buf[i++] = 0;
        tmph = NULL;
        if (cc->htc.local_var_lst)
          cc->local_var_entry = MemberFind(buf, (CHashClass *)cc->htc.local_var_lst);
        else
          cc->local_var_entry = NULL;
        if (!cc->local_var_entry && cc->htc.hash_table_lst)
          tmph = HashFind(buf, cc->htc.hash_table_lst, cc->htc.hash_mask, 1);
        if (!tmph && obj_program && !cc->local_var_entry && cc->htc.hash_table_lst && obj_define(cc, buf))
          tmph = HashFind(buf, cc->htc.hash_table_lst, cc->htc.hash_mask, 1);
        j = tmph ? tmph->type : 0;
        if (j & HTT_DEFINE_STR && !(cc->flags & CCF_NO_DEFINES)) {
          if (++defs > 1000000 || define_endless(cc, ((CHashDefineStr *)tmph)->data) || (lint_on && lint_endless())) {
            cur_ident(cc, buf, i);
            cc->token = TK_IDENT;
            if (!lint_on) LexExcept(cc, (U8 *)"Endless #define at ");
            lint(208, "The #define of '%s' leads to itself", tmph->str);
            define_drop(cc);
            cc->hash_entry = NULL;
            cc->local_var_entry = NULL;
            goto lex_end;
          }
          U8 *text = lint_on ? lint_define(cc, tmph) : NULL;
          LexIncludeStr(cc, tmph->str, text ? text : StrNew(((CHashDefineStr *)tmph)->data, NULL), FALSE);
          cc->lex_include_stk->flags |= LFSF_DEFINE;
        } else {
          cc->hash_entry = (CHashGeneric *)tmph;
          cur_ident(cc, buf, i);
          cc->cur_str_len = i;
          cc->token = TK_IDENT;
          goto lex_end;
        }
        break;
      case '0' ... '9':
        i = ch - '0';
        dec_digit(&num, ch, FALSE);
        ch = ToUpper(get_char(cc));
        if (ch == 'X') {
          while (TRUE) {
            ch = ToUpper(get_char(cc));
            if (ch < 256 && Bt(char_bmp_hex_numeric, ch)) {
              if (ch <= '9')
                i = (i << 4) + ch - '0';
              else
                i = (i << 4) + ch - 'A' + 10;
            } else {
              cc->cur_i64 = i;
              cc->flags |= CCF_USE_LAST_U16;
              cc->token = TK_I64;
              goto lex_end;
            }
          }
        } else if (ch == 'B') {
          while (TRUE) {
            ch = get_char(cc);
            if (ch == '0')
              i = i << 1;
            else if (ch == '1')
              i = (i << 1) + 1;
            else {
              cc->cur_i64 = i;
              cc->flags |= CCF_USE_LAST_U16;
              cc->token = TK_I64;
              goto lex_end;
            }
          }
        }
        while (TRUE) {
          if (ch < 256 && Bt(char_bmp_dec_numeric, ch)) {
            i = i * 10 + ch - '0';
            dec_digit(&num, ch, FALSE);
          } else {
            if (ch == '.' || ch == 'e' || ch == 'E') break;
          lex_is_int:
            cc->cur_i64 = i;
            cc->flags |= CCF_USE_LAST_U16;
            cc->token = TK_I64;
            goto lex_end;
          }
          ch = get_char(cc);
        }
        if (ch == '.') {
          ch = get_char(cc);
          if (ch == '.') {
            cc->flags |= CCF_LAST_WAS_DOT;
            goto lex_is_int;
          }
        }
      lex_float_start:
        k = 0;
        while (TRUE) {
          if (ch < 256 && Bt(char_bmp_dec_numeric, ch)) {
            i = i * 10 + ch - '0';
            dec_digit(&num, ch, TRUE);
            k++;
          } else {
            if (ch == 'e' || ch == 'E') break;
            cc->cur_f64 = fix ? dec_f64(&num, 0) : x87_i64_mul(i, Pow10I64(-k));   /* the table: 1e2 is not 100.0 */
            cc->flags |= CCF_USE_LAST_U16;
            cc->token = TK_F64;
            goto lex_end;
          }
          ch = get_char(cc);
        }
        ch = get_char(cc);
        neg_e = FALSE;
        if (ch == '-') {
          neg_e = TRUE;
          ch = get_char(cc);
        } else if (fix && ch == '+' && cc->cur_buf_ptr && Bt(char_bmp_dec_numeric, *cc->cur_buf_ptr))
          ch = get_char(cc);       /* on TempleOS, 1e+5 is 1.0 then +5 */
        j = 0;
        while (TRUE) {
          if (ch < 256 && Bt(char_bmp_dec_numeric, ch))
            j = fix && j > 99999 ? j : j * 10 + ch - '0';
          else {
            if (fix)
              cc->cur_f64 = dec_f64(&num, neg_e ? -j : j);
            else if (neg_e)
              cc->cur_f64 = x87_i64_mul(i, Pow10I64(-j - k));
            else
              cc->cur_f64 = x87_i64_mul(i, Pow10I64(j - k));
            cc->flags |= CCF_USE_LAST_U16;
            cc->token = TK_F64;
            goto lex_end;
          }
          ch = get_char(cc);
        }
        break;
      case '"': {
        if (lint_on) lint_hold(102, "This string");
        cc->flags |= CCF_IN_QUOTES;
        U8 *buf2 = NULL;
        I64 room = i = 0;
        do {
          j = LexInStr(cc, buf, STR_LEN, &str_done);
          buf2 = str_room(buf2, i, &room, i + j);
          memcpy(buf2 + i, buf, j);
          i += j;
        } while (!str_done);
        renew(&cc->cur_str, str_fit(buf2, i, room));
        cc->cur_str_len = i;
        cc->flags &= ~CCF_IN_QUOTES;
        if (lint_on) lint_release(cc, !cc->last_U16);
        cc->token = TK_STR;
        goto lex_end;
      }
      case '\'':
        if (cc->flags & CCF_NO_CHAR_CONST) break;
        if (lint_on) lint_hold(103, "This character constant");
        k = 0;
        for (j = 0; j < 8; j++) {
          if (!(ch = get_char(cc)) || ch == '\'' || (lint_on && ch == '\n')) break;
          U8 v;
          if (ch == '\\') {
            switch (ch = get_char(cc)) {
              case '0': v = 0; break;
              case '\'': v = '\''; break;
              case '`': v = '`'; break;
              case '"': v = '"'; break;
              case '\\': v = '\\'; break;
              case 'd': v = '$'; break;
              case 'n': v = '\n'; break;
              case 'r': v = '\r'; break;
              case 't': v = '\t'; break;
              case 'x':
              case 'X':
                i = 0;
                for (l = 0; l < 2; l++) {
                  ch = ToUpper(get_char(cc));
                  if (ch < 256 && Bt(char_bmp_hex_numeric, ch)) {
                    if (ch <= '9')
                      i = (i << 4) + ch - '0';
                    else
                      i = (i << 4) + ch - 'A' + 10;
                  } else {
                    cc->flags |= CCF_USE_LAST_U16;
                    break;
                  }
                }
                v = i;
                break;
              default:
                if (lint_on) lint_escape(cc, ch);
                v = '\\';
                cc->flags |= CCF_USE_LAST_U16;
            }
          } else if (ch == '$') {
            ch = get_char(cc);
            v = '$';
            if (ch != '$') cc->flags |= CCF_USE_LAST_U16;
          } else
            v = ch;
          k |= (I64)v << (8 * j);
        }
        if (lint_on) lint_char_end(cc, ch);
        else if (ch != '\'' && (ch = get_char(cc)) && ch != '\'')
          LexExcept(cc, (U8 *)"Char const limited to 8 chars at ");
        cc->cur_i64 = k;
        cc->token = TK_CHAR_CONST;
        goto lex_end;
      case '#':
        if (cc->flags & CCF_KEEP_SIGN_NUM) {
          cc->token = ch;
          goto lex_end;
        }
        if (lint_on) hash = lint_pos;
        nested = TRUE;
        Lex(cc);
        tmph = cc->token == TK_IDENT ? (CHash *)cc->hash_entry : NULL;
        if (!tmph || !(tmph->type & HTT_KEYWORD)) {
          if (lint_on) goto lex_directive;
          goto lex_end;
        }
        switch (i = ((CHashGeneric *)tmph)->user_data0) {
          case KW_INCLUDE: {
            if (Lex(cc) != TK_STR) {
              if (lint_on && !lint_directive(cc, hash, 209, "#include needs a file name in \"\"")) break;
              goto lex_end;
            }
            if (lint_on) {
              lint_include(cc);
              break;
            }
            U8 *fbuf = ExtDft(cc->cur_str, (U8 *)"HC");
            U8 *buf2 = FileNameAbs(fbuf, 0);
            Free(fbuf);
            LexAttachFile(cc, buf2);
            Free(buf2);
            break;
          }
          case KW_DEFINE:
            cc->flags |= CCF_NO_DEFINES;
            Lex(cc);
            if (lint_on && (cc->token != TK_IDENT || lint_pos.line != hash.line)) {
              cc->flags &= ~CCF_NO_DEFINES;
              if (!lint_directive(cc, hash, 203, "#define needs a name")) break;
              goto lex_end;
            }
            if (cc->token == TK_IDENT) {
              if (lint_on) lint_define_name(cc);
              CHashDefineStr *d = (CHashDefineStr *)CAlloc(sizeof(CHashDefineStr), NULL);
              d->str = cc->cur_str;
              cc->cur_str = NULL;
              d->type = HTT_DEFINE_STR;
              /* HashSrcFileSet */
              d->src_link = MStrPrint((U8 *)"FL:%s,%d", cc->lex_include_stk->full_name,
                                      cc->lex_include_stk->line_num);
              if (cc->cur_help_idx && *cc->cur_help_idx) d->idx = StrNew(cc->cur_help_idx, NULL);
              do ch = get_char(cc);
              while (ch < 256 && Bt(char_bmp_non_eol_white_space, ch));
              I64 cap = 128, n = 0;
              U8 *body = MAlloc(cap, NULL);
#define DPUT(c) do { if (n + 2 >= cap) { U8 *nb = MAlloc(cap * 2, NULL); memcpy(nb, body, n); Free(body); body = nb; cap *= 2; } body[n++] = (c); } while (0)
              if (ch) {
                Bool in_str = FALSE;
                do {
                  if (ch == '\\') {
                    if ((ch = get_char(cc))) {
                      if (ch != '\r' && ch != '\n') {
                        DPUT('\\');
                        DPUT(ch);
                      } else if (ch == '\r' && get_char(cc) != '\n')
                        cc->flags |= CCF_USE_LAST_U16;
                    } else {
                      DPUT('\\');
                      break;
                    }
                  } else if (ch != '\n') {
                    if (ch == '"') in_str = !in_str;
                    DPUT(ch);
                  } else
                    break;
                  while ((ch = get_char(cc))) {
                    if (ch == '/') {
                      ch = get_char(cc);
                      if (ch == '/' && !in_str) {
                        do ch = get_char(cc);
                        while (ch < 256 && Bt(char_bmp_non_eol, ch));
                        break;
                      } else {
                        DPUT('/');
                        cc->flags |= CCF_USE_LAST_U16;
                      }
                    } else if (ch == '\\') {
                      if ((ch = get_char(cc))) {
                        if (ch == '"') {
                          DPUT('\\');
                          DPUT(ch);
                        } else {
                          cc->flags |= CCF_USE_LAST_U16;
                          ch = '\\';
                          break;
                        }
                      }
                    } else if (ch < 256 && Bt(char_bmp_non_eol, ch)) {
                      if (ch == '"') in_str = !in_str;
                      DPUT(ch);
                    } else
                      break;
                  }
                } while (ch == '\\');
              }
#undef DPUT
              body[n] = 0;
              d->data = body;
              d->cnt = -1;
              HashAdd((CHash *)d, cc->htc.define_hash_table);
            }
            cc->flags &= ~CCF_NO_DEFINES;
            break;
          case KW_ELSE:
            if (cc->flags & CCF_IN_IF) {
              cc->token = TK_ELSE;
              goto lex_end;
            }
          lex_else:
            if (lint_on && lint_cond(hash, COND_ELSE, FALSE)) break;
            if (skip_cond(cc, hash, 1, FALSE)) goto lex_end;
            break;
          case KW_IF:
            if (cc->flags & CCF_IN_IF) {
              cc->token = TK_IF;
              goto lex_end;
            }
          lex_if:
            cc->flags |= CCF_IN_IF;
            if (!Lex(cc)) {
              cc->flags &= ~CCF_IN_IF;
              goto lex_end;
            }
            i = lint_on ? lint_if(cc, hash) : LexExpression(cc);
            if (i) {
              cc->flags &= ~CCF_IN_IF;
              if (lint_on) {
                lint_cond(hash, COND_OPEN, lint_unknown);
                hash = lint_pos;
              }
              switch (cc->token) {
                case TK_IF: goto lex_if;
                case TK_IFDEF: goto lex_ifdef;
                case TK_IFNDEF: goto lex_ifndef;
                case TK_IFAOT: goto lex_ifaot;
                case TK_IFJIT: goto lex_ifjit;
                case TK_ELSE: goto lex_else;
                case TK_ENDIF:
                  if (lint_on) lint_cond(hash, COND_END, FALSE);
                  goto lex_cont;
                default: goto lex_end;
              }
            } else {
              cc->flags &= ~CCF_IN_IF;
              if (cc->token != TK_ENDIF && cc->token != TK_ELSE) {
                if (cc->token == TK_IF || cc->token == TK_IFDEF || cc->token == TK_IFNDEF ||
                    cc->token == TK_IFAOT || cc->token == TK_IFJIT)
                  j = 2;
                else
                  j = 1;
                if (skip_cond(cc, hash, j, TRUE)) goto lex_end;
              } else if (lint_on && cc->token == TK_ELSE)
                lint_cond(hash, COND_OTHER, FALSE);
            }
            break;
          case KW_IFDEF:
            if (cc->flags & CCF_IN_IF) {
              cc->token = TK_IFDEF;
              goto lex_end;
            }
          lex_ifdef:
            cc->flags |= CCF_NO_DEFINES;
            if (!Lex(cc)) {
              cc->flags &= ~CCF_NO_DEFINES;
              goto lex_end;
            }
            cc->flags &= ~CCF_NO_DEFINES;
            if (lint_on && cc->token != TK_IDENT) goto lex_no_name;
            if (cc->token != TK_IDENT) goto lex_end;
            if (cc->hash_entry || cc->local_var_entry) goto lex_in;
            if (skip_cond(cc, hash, 1, TRUE)) goto lex_end;
            break;
          lex_in:                  /* the branch is not skipped */
            if (lint_on) lint_cond(hash, COND_OPEN, FALSE);
            goto lex_cont;
          lex_no_name:
            lint_cond(hash, COND_OPEN, TRUE);
            if (!lint_directive(cc, hash, 201, "This needs a name")) break;
            goto lex_end;
          case KW_IFNDEF:
            if (cc->flags & CCF_IN_IF) {
              cc->token = TK_IFNDEF;
              goto lex_end;
            }
          lex_ifndef:
            cc->flags |= CCF_NO_DEFINES;
            if (!Lex(cc)) {
              cc->flags &= ~CCF_NO_DEFINES;
              goto lex_end;
            }
            cc->flags &= ~CCF_NO_DEFINES;
            if (lint_on && cc->token != TK_IDENT) goto lex_no_name;
            if (cc->token != TK_IDENT) goto lex_end;
            if (!cc->hash_entry && !cc->local_var_entry) goto lex_in;
            if (skip_cond(cc, hash, 1, TRUE)) goto lex_end;
            break;
          case KW_IFAOT:
            if (cc->flags & CCF_IN_IF) {
              cc->token = TK_IFAOT;
              goto lex_end;
            }
          lex_ifaot:
            if (cc->flags & CCF_AOT_COMPILE) goto lex_in;
            if (skip_cond(cc, hash, 1, TRUE)) goto lex_end;
            break;
          case KW_IFJIT:
            if (cc->flags & CCF_IN_IF) {
              cc->token = TK_IFJIT;
              goto lex_end;
            }
          lex_ifjit:
            if (!(cc->flags & CCF_AOT_COMPILE)) goto lex_in;
            if (skip_cond(cc, hash, 1, TRUE)) goto lex_end;
            break;
          case KW_ENDIF:
            if (cc->flags & CCF_IN_IF) {
              cc->token = TK_ENDIF;
              goto lex_end;
            }
            if (lint_on) lint_cond(hash, COND_END, FALSE);
            break;
          case KW_ASSERT:
            if (!Lex(cc)) goto lex_end;
            if (lint_on) lint_assert(cc, hash);
            else if (!LexExpression(cc)) LexWarn(cc, (U8 *)"Assert Failed ");
            goto lex_end;
          case KW_EXE:
            if (!Lex(cc)) goto lex_end;
#ifdef TOS_RT                   /* a program that has this for expressions only */
            if (!prs_stream_blk) LexExcept(cc, (U8 *)"No #exe in this program at ");
#endif
            prs_stream_blk(cc);
            goto lex_end;
          case KW_HELP_INDEX:
            if (Lex(cc) != TK_STR) goto lex_no_str;
            renew(&cc->cur_help_idx, LexExtStr(cc, NULL, FALSE));
            break;
          case KW_HELP_FILE: {
            if (Lex(cc) != TK_STR) goto lex_no_str;
            CHashSrcSym *hs = (CHashSrcSym *)CAlloc(sizeof(CHashSrcSym), NULL);
            U8 *fbuf = ExtDft(cc->cur_str, (U8 *)"DD");
            hs->str = FileNameAbs(fbuf, 0);
            Free(fbuf);
            hs->type = HTT_HELP_FILE | HTF_PUBLIC;
            hs->src_link = MStrPrint((U8 *)"FL:%s,%d", cc->lex_include_stk->full_name,
                                     cc->lex_include_stk->line_num);
            if (cc->cur_help_idx && *cc->cur_help_idx) hs->idx = StrNew(cc->cur_help_idx, NULL);
            HashAdd((CHash *)hs, cc->htc.glbl_hash_table);
            break;
          }
          lex_no_str:
            if (lint_on && !lint_directive(cc, hash, 201, "This needs a string")) break;
            goto lex_end;
          default:
            if (!lint_on) break;
          lex_directive:
            if (lint_directive(cc, hash, 201, NULL)) goto lex_end;
        }
        break;
      case '\n':
        if (!(cc->flags & CCF_KEEP_NEW_LINES)) break;
        /* fall through */
      case TK_INS_BIN:
      case TK_INS_BIN_SIZE:
        cc->token = ch;
        goto lex_end;
      case '.':
        if (cc->flags & CCF_KEEP_DOT) {
          cc->token = ch;
          goto lex_end;
        }
        if (cc->flags & CCF_LAST_WAS_DOT) {
          cc->flags &= ~CCF_LAST_WAS_DOT;
          goto lex_dot_dot;
        }
        ch = get_char(cc);
        if ('0' <= ch && ch <= '9') {
          i = 0;
          goto lex_float_start;
        } else if (ch == '.') {
        lex_dot_dot:
          cc->token = TK_DOT_DOT;
          if (get_char(cc) == '.')
            cc->token = TK_ELLIPSIS;
          else
            cc->flags |= CCF_USE_LAST_U16;
          goto lex_end;
        }
        cc->flags |= CCF_USE_LAST_U16;
        cc->token = '.';
        goto lex_end;
      case '!':
      case '$' ... '&':
      case '(' ... '-':
      case '/':
      case ':' ... '?':
      case '[':
      case ']' ... '^':
      case '{' ... '~':
      case '`':
        if (!(i = dual1[ch])) {
          if (ch == '$') {
            ch = get_char(cc);
            if (ch == '$') {
              cc->token = '$';
              goto lex_end;
            } else if (ch && lint_on) {
              lint_lost_code(cc);
              cc->flags |= CCF_USE_LAST_U16;
              goto lex_cont;
            } else if (ch) {
              do ch = get_char(cc);
              while (ch && ch != '$');
              if (!ch) {
                cc->token = TK_EOF;
                goto lex_end;
              } else
                goto lex_cont;
            } else {
              cc->flags |= CCF_USE_LAST_U16;
              cc->token = '$';
              goto lex_end;
            }
          } else {
            cc->token = ch;
            goto lex_end;
          }
        } else {
          j = get_char(cc);
          if ((i & 0xFFFF) == j) {
            i >>= 16;
            if (!i) { /* block comment, nests */
              if (lint_on) lint_hold(101, "This comment");
              j = 1;
              do {
                if (!(ch = get_char(cc))) goto comment_eof;
              lex_check_comment:
                if (ch == '*') {
                  if (!(ch = get_char(cc))) goto comment_eof;
                  if (ch == '/')
                    j--;
                  else
                    goto lex_check_comment;
                } else if (ch == '/') {
                  if (!(ch = get_char(cc))) goto comment_eof;
                  if (ch == '*')
                    j++;
                  else
                    goto lex_check_comment;
                }
              } while (j);
              if (lint_on) lint_release(cc, FALSE);
              goto lex_cont;
            comment_eof:
              if (lint_on) lint_release(cc, TRUE);
              return cc->token = TK_EOF;
            } else {
              cc->token = i;
              goto lex_end;
            }
          }
          if ((i = dual2[ch])) {
            if ((i & 0xFFFF) == j) {
              i >>= 16;
              if (!i) { /* line comment */
                LexSkipEol(cc);
                if (cc->flags & CCF_KEEP_NEW_LINES) {
                  cc->token = '\n';
                  goto lex_end;
                } else
                  goto lex_cont;
              } else {
                if (i == TK_SHL || i == TK_SHR) {
                  j = get_char(cc);
                  if (j == '=')
                    i = (i == TK_SHL) ? TK_SHL_EQU : TK_SHR_EQU;
                  else
                    cc->flags |= CCF_USE_LAST_U16;
                }
                cc->token = i;
                goto lex_end;
              }
            }
            if ((i = dual3[ch])) {
              if ((i & 0xFFFF) == j) {
                cc->token = i >> 16;
                goto lex_end;
              }
            }
          }
          cc->flags |= CCF_USE_LAST_U16;
          cc->token = ch;
          goto lex_end;
        }
      default:
        if (lint_on) lint_bad_char(ch);
        break;
    }
  }
lex_end:
  if (lint_on) {
    lint_end = before;
    if (!nested) lint_token_got(cc);
    else if (TK_IF <= cc->token && cc->token <= TK_ELSE) lint_pos = hash;
  }
  get_char(cc);
  cc->flags |= CCF_USE_LAST_U16;
  return cc->token;
}

/* Skip a false #if/#ifdef branch, to its #endif (or #else): so many are to
 * come, j.  TK_EOF: the file ends before that. */
static I64 lex_skip_cond(CCmpCtrl *cc, I64 j, Bool stop_at_else) {
  I64 ch, i;
  do {
    if ((ch = LexGetChar(cc))) {
      if (ch == '#') {
        if (!Lex(cc)) return TK_EOF;
        i = PrsKeyWord(cc);
        if (i == KW_IF || i == KW_IFDEF || i == KW_IFNDEF || i == KW_IFAOT || i == KW_IFJIT)
          j++;
        else if (i == KW_ENDIF)
          j--;
        else if (stop_at_else && i == KW_ELSE && j == 1)
          return TK_ELSE;
      }
    } else
      return cc->token = TK_EOF;
  } while (j);
  return TK_ENDIF;
}

/* TRUE at the end of the file.  at: the directive. */
static Bool skip_cond(CCmpCtrl *cc, LintPos at, I64 j, Bool stop_at_else) {
  if (!lint_on) return lex_skip_cond(cc, j, stop_at_else) == TK_EOF;
  lint_skipping(TRUE);
  const I64 end = lex_skip_cond(cc, j, stop_at_else);
  lint_skipping(FALSE);
  if (end == TK_ELSE) lint_cond(at, COND_OTHER, FALSE);
  else if (end == TK_EOF) lint_at(at, 202, "This has no #endif");
  return FALSE;
}

/* ------------------------------------------------------------ init */

static const struct { const char *name; I64 kw; } keywords[] = {
    {"include", KW_INCLUDE}, {"define", KW_DEFINE}, {"union", KW_UNION},
    {"catch", KW_CATCH}, {"class", KW_CLASS}, {"try", KW_TRY}, {"if", KW_IF},
    {"else", KW_ELSE}, {"for", KW_FOR}, {"while", KW_WHILE}, {"extern", KW_EXTERN},
    {"_extern", KW__EXTERN}, {"return", KW_RETURN}, {"sizeof", KW_SIZEOF},
    {"_intern", KW__INTERN}, {"do", KW_DO}, {"asm", KW_ASM}, {"goto", KW_GOTO},
    {"exe", KW_EXE}, {"break", KW_BREAK}, {"switch", KW_SWITCH}, {"start", KW_START},
    {"end", KW_END}, {"case", KW_CASE}, {"default", KW_DFT}, {"public", KW_PUBLIC},
    {"offset", KW_OFFSET}, {"import", KW_IMPORT}, {"_import", KW__IMPORT},
    {"ifdef", KW_IFDEF}, {"ifndef", KW_IFNDEF}, {"ifaot", KW_IFAOT}, {"ifjit", KW_IFJIT},
    {"endif", KW_ENDIF}, {"assert", KW_ASSERT}, {"reg", KW_REG}, {"noreg", KW_NOREG},
    {"lastclass", KW_LASTCLASS}, {"no_warn", KW_NO_WARN}, {"help_index", KW_HELP_INDEX},
    {"help_file", KW_HELP_FILE}, {"static", KW_STATIC}, {"lock", KW_LOCK},
    {"defined", KW_DEFINED}, {"interrupt", KW_INTERRUPT}, {"haserrcode", KW_HASERRCODE},
    {"argpop", KW_ARGPOP}, {"noargpop", KW_NOARGPOP},
};

#ifdef TOS_RT
RT_INIT(40, Lex) { lex_init(); }
#endif

void lex_init(void) {
  U32 *d = dual1;
  d['!'] = TK_NOT_EQU << 16 | '=';
  d['&'] = TK_AND_AND << 16 | '&';
  d['*'] = TK_MUL_EQU << 16 | '=';
  d['+'] = TK_PLUS_PLUS << 16 | '+';
  d['-'] = TK_DEREFERENCE << 16 | '>';
  d['/'] = '*';
  d[':'] = TK_DBL_COLON << 16 | ':';
  d['<'] = TK_LESS_EQU << 16 | '=';
  d['='] = TK_EQU_EQU << 16 | '=';
  d['>'] = TK_GREATER_EQU << 16 | '=';
  d['^'] = TK_XOR_EQU << 16 | '=';
  d['|'] = TK_OR_OR << 16 | '|';
  d['%'] = TK_MOD_EQU << 16 | '=';
  d = dual2;
  d['&'] = TK_AND_EQU << 16 | '=';
  d['+'] = TK_ADD_EQU << 16 | '=';
  d['-'] = TK_MINUS_MINUS << 16 | '-';
  d['/'] = '/';
  d['<'] = TK_SHL << 16 | '<';
  d['>'] = TK_SHR << 16 | '>';
  d['^'] = TK_XOR_XOR << 16 | '^';
  d['|'] = TK_OR_EQU << 16 | '=';
  d = dual3;
  d['-'] = TK_SUB_EQU << 16 | '=';
  d['/'] = TK_DIV_EQU << 16 | '=';
  for (size_t i = 0; i < ARRAY_LEN(keywords); i++) {
    CHashGeneric *h = CAlloc(sizeof(CHashGeneric), NULL);
    h->str = StrNew((U8 *)keywords[i].name, NULL);
    h->type = HTT_KEYWORD;
    h->user_data0 = keywords[i].kw;
    HashAdd((CHash *)h, asm_hash);           /* behind the names of every task and module */
  }
  cmp.dual_U16_tokens1 = dual1;
  cmp.dual_U16_tokens2 = dual2;
  cmp.dual_U16_tokens3 = dual3;
  cmp.asm_hash = asm_hash;
}
