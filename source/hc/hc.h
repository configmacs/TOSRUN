/* hc.h --- the TOS HolyC compiler (internal declarations).
 *
 * The compiler keeps the TempleOS front-end interface: the lexer state
 * is a TempleOS CCmpCtrl, symbols are TempleOS CHash entries in task
 * hash tables, and types are CHashClass pointers where a pointer type
 * is the class entry plus one (PrsClassNew allocates PTR_STARS_NUM+1
 * entries).  HolyC code that calls Lex(), MemberFind(), HashFind() and
 * friends sees the structures it expects.
 *
 * Unlike TempleOS, the back end builds a small tree per statement and
 * emits x86-64 directly; Fs and Gs are plain globals instead of the FS
 * and GS segment registers.
 */
#ifndef TOS_HC_H
#define TOS_HC_H
#include "../tos.h"
#include "../kernel/kernel.h"
#include "obj.h"

/* ------------------------------------------------------------ lexer (lex.c) */

#define LFSF_PEND_DOLLAR 0x100   /* second '$' of a "$$" pair is next */
/* A file's text is DolDoc text, as a file holds it ($ commands inline),
 * and doc is its binary attachments (SrcDoc).  TempleOS's LFSF_DOC, a
 * CDoc read entry by entry (LexAttachDoc), keeps its meaning. */
#define LFSF_TEXT_DOC 0x200
#define LFSF_NAME_BELOW 0x400    /* a macro: full_name is that of the file below it */
#define LFSF_FROM_EXE 0x800      /* tos lint: the text that a #exe block made */

#include "check.h"

typedef struct SrcBin { U32 num, flags, size, use_cnt; U8 *data; } SrcBin;
typedef struct SrcDoc { I64 nbins; SrcBin *bins; } SrcDoc;   /* kept in CLexFile.doc */

CCmpCtrl *CmpCtrlNew(U8 *buf, I64 flags, U8 *filename);
void CmpCtrlDel(CCmpCtrl *cc);
I64 CmpCtrlSize(CCmpCtrl *cc);
I64 LexGetChar(CCmpCtrl *cc);
I64 Lex(CCmpCtrl *cc);
void LexPush(CCmpCtrl *cc);
void LexPopRestore(CCmpCtrl *cc);
void LexPopNoRestore(CCmpCtrl *cc);
void LexSkipEol(CCmpCtrl *cc);
U8 *LexFirstRem(CCmpCtrl *cc, const U8 *marker, I64 *_len);
void LexIncludeStr(CCmpCtrl *cc, const U8 *abs_filename, U8 *src, Bool actual_file);
void LexAttachFile(CCmpCtrl *cc, const U8 *abs_filename);
/* adam_patch.c */
#ifdef TOS_RT
#define adam_patch_file(name, src, size) (src)
#define adam_patch_decl(cc, name) ((void)0)
#define adam_patch_body(cc, name) ((void)0)
#else
U8 *adam_patch_file(const U8 *name, U8 *src, I64 *size);
void adam_patch_decl(CCmpCtrl *cc, const U8 *name);
void adam_patch_body(CCmpCtrl *cc, const U8 *name);
U8 *adam_patch_decls(void);
#endif
void LexAttachDoc(CCmpCtrl *cc, CLexFile *tmpf, CDoc *doc, U8 *abs_filename, CDocEntry *doc_e, I64 col);
U8 *LexExtStr(CCmpCtrl *cc, I64 *_size, Bool lex_next);
__attribute__((noreturn)) void LexExcept(CCmpCtrl *cc, const U8 *str);
void LexWarn(CCmpCtrl *cc, const U8 *str);
void cmp_print_warn(const char *fmt, I64 a, I64 b, I64 c, I64 d);   /* PrintWarn() */
extern U8 sys_heap_init_flag, sys_heap_init_val, sys_var_init_flag, sys_var_init_val;
void UnusedExternWarning(CCmpCtrl *cc, CHashClass *tmpc);
void ParenWarning(CCmpCtrl *cc);
void LexPutPos(CCmpCtrl *cc);
void LexPutToken(CCmpCtrl *cc);
I64 PrsKeyWord(CCmpCtrl *cc);
CMemberLst *MemberFind(const U8 *needle_str, CHashClass *haystack_class);
CMemberLstMeta *MemberMetaFind(const U8 *needle_str, CMemberLst *m);
I64 MemberMetaData(const U8 *needle_str, CMemberLst *m);
void lex_init(void);
U8 *lex_file_text(const U8 *abs_name, I64 *_size, SrcDoc **_doc);
void lex_doc_attach(CCmpCtrl *cc, I64 size);
extern CCmpGlbls cmp;
extern CUAsmGlbls uasm;

/* ------------------------------------------------------------ types (types.c) */

extern CHashClass *ht_types[RT_RTS_NUM];    /* internal types by RT_ code */
extern CHashClass *ht_u0, *ht_i64, *ht_u64, *ht_f64, *ht_u8, *ht_i8, *ht_bool,
    *ht_i16, *ht_u16, *ht_i32, *ht_u32;
#define ht_ptr_u8 (ht_u8 + 1)

CHashClass *cls_new(void);                 /* PrsClassNew */
CHashFun *fun_new(void);                   /* PrsFunNew */
static inline Bool cls_is_fun(CHashClass *c) { return (c->type & HTT_FUN) != 0; }
CHashClass *cls_ptr(CHashClass *c);        /* one more '*' */
CHashClass *cls_deref(CHashClass *c);      /* one less '*' */
CHashClass *cls_base(CHashClass *c);       /* no '*' */
static inline I64 cls_stars(CHashClass *c) { return c->ptr_stars_cnt; }
CHashClass *OptClassFwd(CHashClass *c);
I64 cls_raw(CHashClass *c);                /* RT_ code, RT_PTR for pointers */
Bool cls_is_f64(CHashClass *c);
Bool cls_is_int(CHashClass *c);            /* integers, incl. typed unions like I64 */
Bool cls_is_unsigned(CHashClass *c);
I64 cls_size(CHashClass *c);
I64 cls_val_size(CHashClass *c);           /* so many bytes of it are its value: 1, 2, 4 or 8 */
void types_init(CHashTable *root);
CMemberLst *member_new(void);
void member_add(CCmpCtrl *cc, CMemberLst *m, CHashClass *c, I64 mode);

/* ------------------------------------------------------------ parser/codegen */

typedef struct Node Node;
typedef struct Prs Prs;
typedef struct Label Label;

enum NodeKind {
  N_NUM, N_FNUM, N_STR, N_LOCAL, N_GLOBAL, N_DEREF, N_ADDR, N_FUNADDR,
  N_NEG, N_NOT, N_COM, N_BIN, N_CMP, N_CMPCHAIN, N_LAND, N_LOR, N_LXOR,
  N_ASSIGN, N_OPASSIGN, N_PREINC, N_PREDEC, N_POSTINC, N_POSTDEC,
  N_CALL, N_CAST, N_I2F, N_F2I, N_TOBOOL, N_INTRIN,
  N_COMMA, N_RIP
};

/* Lvalues are N_LOCAL (address RBP+ival), N_GLOBAL (address gaddr) and
 * N_DEREF (address a+ival).  An lvalue with dim!=NULL names an array:
 * its value is its address.  The value of a class or union is its first
 * 8 bytes (cls_val_size()). */
struct Node {
  U8 kind;
  U8 paren;               /* came from (...): no comparison chaining */
  U8 is_addr;             /* N_NUM: an address, that of the thing at base plus something */
  U8 r2;                  /* TempleOS's raw type in its last pass, if it is not that of cls, and RT_AS_IS (prs_exp.c) */
  U8 szof;                /* an integer term before + or - (prs_exp.c) */
  U8 late;                /* a constant only since TempleOS's last pass (prs_exp.c) */
  U8 by_ref;              /* an lvalue TempleOS comes to by way of its address: 1: *&x, 2: with a constant added, (&x)->b */
  U8 recast;              /* (x)(I8), whose value goes through a register: a typecast after ) is an instruction there */
  U8 amp;                 /* a pointer that is the address of something: &*p, &p[i] */
  U8 part;                /* an array that is part of one: a[1] of I64 a[2][3] */
  I32 op;                 /* IC_ code for N_BIN/N_CMP/N_OPASSIGN/N_INTRIN */
  U8 cmpmode, brmode;     /* N_CMP: 0 signed, 1 unsigned, 2 F64; as a value, and right in a condition (prs_exp.c) */
  CHashClass *cls;        /* value class (element class for arrays) */
  CHashClass *c0, *c1;    /* the classes TempleOS's parser and its first pass give it, if they are others (prs_exp.c) */
  CArrayDim *dim;         /* array dimension still to index, or NULL */
  Node *a, *b;
  Node **args;            /* call arguments / chain operands */
  I32 *ops;               /* N_CMPCHAIN operators */
  U8 *modes, *brmodes;    /* N_CMPCHAIN: each one's cmpmode and brmode */
  I32 nargs, nfixed;      /* nfixed: fixed args before varargs */
  I64 ival;               /* constant, RBP offset, extra offset, stride */
  F64 fval;
  U8 *str;                /* string constant (persistent) */
  CMemberLst *var;        /* N_LOCAL */
  U8 *gaddr;              /* N_GLOBAL absolute address */
  I64 base;               /* N_GLOBAL, an N_NUM with is_addr: where the thing it is in starts */
  CHashFun *fun;          /* N_CALL direct / N_FUNADDR */
  CHashFun *fsig;         /* function pointer signature (call through it) */
  /* What gen.c's look() finds out: */
  U8 need;                /* so many registers it takes to calculate it */
  Bool bf;                /* its right side is calculated first (N_ASSIGN: the value, and then the address) */
  enum { XMM_NO = 1, XMM_YES } xmm : 8;       /* in_xmm()'s answer; 0: not asked yet */
  Bool eff;               /* it changes something, or calls something */
  Bool mem;               /* it reads memory */
  U8 rvar, tvar;          /* N_LOCAL: the register it is in here, and in TempleOS; 0: none */
  U8 xvar;                /* the XMM register an F64 is in here */
  U32 rd, wr;             /* the registers of variables that it reads, and that it changes; from bit 16 on the XMM registers */
};

#define RT_AS_IS 0x80     /* in r2: the class is a union, such as U64, and not the type in it, U64i */
/* The raw type of a value: what makes /, % and >> unsigned. */
static inline I64 node_raw(Node *n) { return n->r2 ? n->r2 & ~RT_AS_IS : OptClassFwd(n->cls)->raw_type; }

/* parser (prs.c) */
Node *node_new(Prs *p, I64 kind);
Node *prs_expr(Prs *p);                     /* full expression */
/* PrsExpression(): *_max_prec gets the expression's highest operator,
 * for the parenthesis warning; end_exp for an expression statement (its
 * value unused: no "U0 Expression" warning). */
Node *prs_expr2(Prs *p, I64 *_max_prec, Bool end_exp);
/* TempleOS warns of these as it compiles what it has read (OptPass012's
 * pass 2): at the end of the function, or of the statement.  step: where
 * in p->steps it is. */
void pend_warn(Prs *p, const char *msg, I64 step);
void pend_warns_flush(Prs *p);
void assign_u0_check(Prs *p, CHashClass *dst, Node *rv);    /* "Assign U0" */
Node *node_rvalue(Prs *p, Node *n);
Node *conv_to(Prs *p, Node *n, CHashClass *to);
Bool prs_stmt(Prs *p, I64 try_cnt, Label *lb_break, I64 cmp_flags);
void prs_init_prs(Prs *p, CCmpCtrl *cc, CHashFun *fun);
void prs_free_prs(Prs *p);
void prs_mem_free(Prs *p);
void prs_task_gone(CTask *task);
U8 *prs_code_finish(Prs *p, I64 *_size);
void prs_trace(CCmpCtrl *cc, U8 *code, I64 size);
U8 *prs_str_const(const U8 *s, I64 len);
extern U8 *rt_untry_thunk, *rt_undef_extern;

/* code generation (gen.c) */
typedef struct Code Code;
Code *code_new(void);
void code_free(Code *c);
U8 *code_link(Code *c, CTask *mem_task, I64 *_size);
extern __thread Obj *code_obj;               /* with obj_on: the object of the code linked last */
typedef struct AsmLbl { struct AsmLbl *next; Label *l; I64 rip; } AsmLbl;    /* a label rip bytes into it */
typedef struct AsmBlk { struct AsmBlk *next; CAOT *aot; AsmLbl *lbls; Label *at; } AsmBlk;   /* asm in a function */
/* What a function or a top-level statement does is noted in order while it
 * is read.  gen_end() makes the code, when all of it is known. */
void gen_expr(Prs *p, Node *n);              /* evaluate */
void gen_value(Prs *p, Node *n);             /* the same, its value in RAX */
void gen_leave(Prs *p, Node *n);             /* return n; or (NULL) return; */
Label *label_new(Prs *p);
void label_here(Prs *p, Label *l);
I64 label_pos(Label *l);                     /* in the finished code; -1: it is not in there */
void gen_jmp(Prs *p, Label *l);
struct Step *gen_cut(Prs *p, struct Step *s);        /* takes away what came after s, */
void gen_paste(Prs *p, struct Step *s);              /* and it comes now */
void gen_jz(Prs *p, Node *cond, Label *l);   /* jump if cond false */
void gen_jnz(Prs *p, Node *cond, Label *l);  /* jump if cond true */
void gen_call_label(Prs *p, Label *l);       /* call a local subroutine */
typedef struct Switch { Node *sel; I64 lo, range; Label **table, *dft; Bool nobound; } Switch;
Switch *gen_switch(Prs *p, Node *sel);       /* where it jumps from; the rest is filled in at its end */
void gen_push_label_addr(Prs *p, Label *l);
void gen_call_abs(Prs *p, void *addr);
void gen_ret(Prs *p);
void gen_asm(Prs *p, AsmBlk *b);
void gen_line(Prs *p, I64 line);             /* what follows is from this source line */
I64 code_lines(Code *c, I64 **_pairs);       /* (line, offset) pairs, first code of each line */
void gen_end(Prs *p);
I64 intrin_args(I64 ic);                     /* how many arguments an inline function takes */
Bool intrin_known(I64 ic);
void regs_choose(Prs *p);                    /* regs.c: before gen_end(); prints the warnings, too */
void regs_choose_now(Prs *p);                /* where TempleOS does so in the middle of a function */

/* A goto label: use_cnt counts the gotos to it (an asm label counts as
 * used), and one never used is warned about, as in TempleOS. */
typedef struct GotoLbl {
  struct GotoLbl *next;
  U8 *name;
  Label *l;
  Bool defined;
  I64 use_cnt;
  LintPos at;             /* tos lint: where it is, the try or catch block that is in, and the gotos before it */
  struct Block *blk;
  struct LintGoto *gotos;
} GotoLbl;
typedef struct SubSw { struct SubSw *next, *last; Label *lb_start, *lb_break; } SubSw;

/* A function or top-level statement being compiled. */
struct Prs {
  CCmpCtrl *cc;
  CHashFun *fun;          /* NULL for a top-level statement */
  Code *code;
  struct Step *steps, *last_step;   /* what it does (gen.c) */
  I64 step_cnt;           /* how many of them make code */
  I64 line;               /* the source line of the next one */
  Label *lb_start, *lb_return;
  GotoLbl *gotos;
  AsmBlk *asm_blks;       /* asm placed in this function, fixed up once linked */
  AsmLbl *asm_lbls;       /* the labels of the block that is being assembled */
  I64 ret_pop;            /* RET n */
  I64 pend_pre;           /* pending prefix ++ (1) or -- (-1) */
  Bool in_arg;            /* reading a function's argument, not one of "..." */
  struct PrsBlk *blks;    /* the memory of nodes etc., freed with the Prs: palloc() */
  U8 *mem, *mem_end;      /* what is left of the first one */
  struct IBuf *ibufs;     /* the initializers being read (prs_stmt.c) */
  struct Var *vars;       /* the variables in registers (regs.c) */
  I64 nvars;
  U16 busy, xbusy;        /* the registers that hold something just now (gen.c) */
  Bool carry;             /* it looks at the carry flag */
  Bool rsp_kept;          /* gen.c: every statement leaves RSP where it was */
  Bool has_asm;           /* the function has asm statements */
  Bool has_try;           /* it has a try */
  Bool has_code;          /* a top-level statement produced code */
  Node *last_expr;        /* top level: the last expression; its type is that of the statement's answer */
  CLexFile *fun_file;     /* the function's source, for its debug lines */
  I64 lock_cnt;           /* in lock {}: ++, --, op= on memory are atomic */
  struct ExpCtx *ec;      /* the expression being read (prs_exp.c) */
  struct PendWarn *pend_warns;      /* warnings TempleOS gives once it is all read */
  I64 min_line, max_line;
  U64 deep;               /* below this address the stack is nearly used up */
};

/* Whatever calls itself for each level of the source, or of a tree made
 * from it, looks if there still is enough stack, and goes on on a new one:
 *   if (DEEP(p)) return (T)deeper(p, f, x, y);     in T f(Prs *p, x, y) */
#define DEEP(p) __builtin_expect((U64)__builtin_frame_address(0) < (p)->deep, 0)
#define deeper(p, fn, ...) stk_go_on((void *)fn, (I64[6]){(I64)(p), __VA_ARGS__}, &(p)->deep)

/* asm.c */
void asm_init(void);                         /* AsmHashLoad */
#ifdef TOS_RT                   /* what a program compiles while it runs has no assembly */
#define asm_join(p, cmp_flags) (LexExcept((p)->cc, (U8 *)"No assembler in this program at "), (CAOT *)NULL)
#else
CAOT *asm_join(Prs *p, I64 cmp_flags);       /* assemble asm {} or opcode statements */
#endif
#ifdef TOS_RT
#define asm_fixup(cc, aot, p) ((void)(aot))
#else
void asm_fixup(CCmpCtrl *cc, CAOT *aot, Prs *p);  /* CmpFixUpJITAsm */
#endif
I64 AsmLexExpression(CCmpCtrl *cc);

/* module.c: TempleOS's own compiler, for Cmp(), and Load() */
/* TempleOS's own compiler is being read, to run here. */
#define MODULE(cc) (((cc)->flags & CCF_AOT_COMPILE) != 0)
/* A built-in patch (tos_fix[]): not in there, for that is to do what it does in TempleOS. */
static inline Bool fix_on(CCmpCtrl *cc, int fix) { return tos_fix[fix] && !MODULE(cc); }
#ifndef TOS_RT
I64 module_import(CHashFun *f, const U8 *name);    /* the address of what the running system has by this name; 0: nothing */
void module_task_gone(CTask *task);
/* There is something of this name now: a module that Load() has loaded may wait for it. */
extern I64 imports_pending;
void SysSymImportsResolve(U8 *name, I64 ld_flags);
static inline void imports_resolve(U8 *name) { if (imports_pending) SysSymImportsResolve(name, 0); }
#else
#define imports_resolve(name) ((void)0)
#endif

/* exe.c */
I64 ExePutS(U8 *buf, U8 *filename, I64 ccf_flags, CLexHashTableContext *htc);
I64 ExePutS_err(U8 *buf, U8 *filename, I64 ccf_flags, Bool *_err);
I64 ExePutFile_err(U8 *buf, I64 size, U8 *filename, Bool *_err);
I64 ExePutS2(U8 *buf, U8 *filename, I64 ccf_flags);
I64 ExeFile(U8 *name, I64 ccf_flags);
I64 ExeFile2(U8 *name, I64 ccf_flags);
I64 ExeCmdLine(CCmpCtrl *cc);
I64 LexExpression(CCmpCtrl *cc);
I64 LexExpressionI64(CCmpCtrl *cc);
F64 LexExpressionF64(CCmpCtrl *cc);
U8 *LexExpression2Bin(CCmpCtrl *cc, I64 *_type);
/* The last expression LexExpression2Bin() read, if that was just a variable,
 * or (cls is NULL) an address.  of: the thing whose address it is, or some
 * bytes before or behind it; 0: it is no address. */
typedef struct ExpVar { I64 base, addr; CHashClass *cls; I64 of; } ExpVar;
extern __thread ExpVar last_exp_var;
U8 *LexStmt2Bin(CCmpCtrl *cc, I64 *_type, I64 cmp_flags);
void prs_stream_blk(CCmpCtrl *cc);          /* #exe {} */
#ifdef TOS_RT
RT_WEAK(prs_stream_blk);                    /* ExeCmdLine() brings it */
#endif
I64 hc_call_code(U8 *code);                  /* Call() */
U8 *native_thunk_raw(void *fn, I64 nargs, const char *argtypes, char rettype, I64 pop_bytes);
U8 *undef_stub(CHashFun *f);                 /* body for an extern not yet defined */
U8 *c2hc(void *fn, const char *argtypes, char rettype);  /* HolyC-callable C function */
U8 *intrin_helper(I64 ic);
U8 *native_thunk_fun(CHashFun *f, void *fn);
Bool native_is_c(I64 addr);
void native_export(const char *name, void *addr, Bool is_c_fun);
void hc_init(void);
extern CHashTable *sys_hash_root;

#endif
