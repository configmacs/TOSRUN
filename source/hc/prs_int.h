/* prs_int.h --- declarations shared by prs_exp.c and prs_stmt.c. */
#ifndef TOSRUN_PRS_INT_H
#define TOSRUN_PRS_INT_H
#include "hc.h"

#define CODE_TASK ((CTask *)cur_task->code_heap)
#define MODE0(m) ((m) & 0xFF)
#define MODE1(m) (((m) >> 8) & 0xFF)

void *palloc(Prs *p, I64 size);
Node *num_node(Prs *p, I64 v, CHashClass *c);
Node *fnum_node(Prs *p, F64 v);
Node *prs_call(Prs *p, CHashFun *f, Node *fp);
Node *prs_print_stmt(Prs *p);
CHashClass *prs_type(Prs *p, CHashClass **_tmpc1, I64 *_mode, CMemberLst *m, U8 **_ident,
                     CHashFun **_fun_ptr, CHashExport **_tmpex, CArrayDim *dim, I64 fsp_flags);
CHashClass *prs_class(Prs *p, I64 keyword, I64 fsp_flags, Bool is_extern);
CHashFun *prs_fun_join(Prs *p, CHashClass *ret, U8 *name, I64 fsp_flags);
I64 eval_expr(CCmpCtrl *cc, I64 *_type);       /* compile and run one expression */
void hash_src_file_set(CCmpCtrl *cc, CHashSrcSym *h, I64 line_offset);
Bool node_is_lval(Node *n);
GotoLbl *goto_find(Prs *p, const U8 *name);
GotoLbl *goto_new(Prs *p, U8 *name);          /* takes name */

#define SIZE_LIM (1LL << 61)       /* of anything (I64_MAX is a U64: no good for comparisons) */

/* a*b, for sizes: one that is no I64 fits in no memory either. */
static inline I64 size_mul(I64 a, I64 b) {
  I64 r;
  if (__builtin_mul_overflow(a, b, &r) || r > SIZE_LIM) throw_(CH8("OutMem"));
  return r;
}

static inline CHashClass *fwdc(CHashClass *c) { return OptClassFwd(c); }
static inline I64 rawt(CHashClass *c) { return OptClassFwd(c)->raw_type; }
static inline Bool isF(CHashClass *c) { return rawt(c) == RT_F64; }
static inline Bool isP(CHashClass *c) { return OptClassFwd(c)->ptr_stars_cnt != 0; }
static inline Bool isU(CHashClass *c) { I64 r = rawt(c); return r != RT_F64 && (r & RTF_UNSIGNED); }
/* Can one be set?  Not a class or union without a base type. */
static inline Bool can_set(CHashClass *c) { return isP(c) || Bt(&OptClassFwd(c)->flags, Cf_INTERNAL_TYPE); }
#endif
