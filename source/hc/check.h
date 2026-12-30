/* check.h --- what the compiler tells the linter (tos lint).
 *
 * The linter is this compiler in a mode of its own, lint_on: it reads the
 * sources in the same way, but makes no code, runs nothing, and doesn't end
 * at the first error.  Where the compiler has something to say it says it
 * here, with the number of a rule (check.c has them), and the linter goes on:
 *
 * - after a soft error as if it were none: what is unknown has the class
 *   lint_any, about which nothing more is said;
 * - after others with the next statement: lint_stmt() catches the exception.
 *
 * Programs of tos build have none of this: lint_on is 0 there. */
#ifndef TOS_CHECK_H
#define TOS_CHECK_H

/* A source file that the linter has read. */
typedef struct LintFile {
  struct LintFile *next;
  char *name;             /* as findings name it */
  I64 dev, ino;           /* which file of the host it is */
  Bool wanted;            /* its findings are asked for */
  Bool inside;            /* it is #included by such a file: its errors are told, as TempleOS would end there */
  Bool seen;              /* it was compiled */
  Bool cut;               /* something in it has no end: nothing more is said about it */
} LintFile;

typedef struct LintPos { LintFile *file; I64 line, col; } LintPos;     /* both count from 1; col: bytes */

enum { LINT_ERROR, LINT_WARNING, LINT_NOTE };
typedef struct LintRule { int num, severity; const char *name, *text; Bool off; } LintRule;       /* off: only with --enable */
extern const LintRule lint_rules[];
extern const int lint_nrules;
const LintRule *lint_rule(int num);

typedef struct LintFinding { LintPos at; const LintRule *rule; I64 order; char *msg; } LintFinding;       /* msg NULL: it was taken back */
extern LintFinding *lint_finds;
extern I64 lint_nfinds;

#ifdef TOS_RT
#define lint_on 0
#else
extern Bool lint_on;
#endif

extern Bool lint_alone;              /* --no-tree: TempleOS's names aren't known */
void lint_init(void);
void lint_compile(CCmpCtrl *cc, LintFile *file);

/* A finding, at the token that the compiler is at, or somewhere else. */
__attribute__((format(printf, 2, 3))) void lint(int rule, const char *fmt, ...);
__attribute__((format(printf, 3, 4))) void lint_at(LintPos at, int rule, const char *fmt, ...);
void lint_soft(CCmpCtrl *cc, int rule, const char *msg);
__attribute__((noreturn)) void lint_throw(CCmpCtrl *cc, int rule, const char *msg);
__attribute__((noreturn)) void lint_except(CCmpCtrl *cc, const U8 *str);     /* LexExcept() */
void lint_warned(CCmpCtrl *cc, const U8 *str);                               /* LexWarn() */

/* An error, with the compiler's message: that ends there.  ERR(): the linter
 * goes on with the next statement; SOFT(): right here. */
#define ERR(cc, rule, msg) (lint_on ? lint_throw(cc, rule, msg) : LexExcept(cc, (U8 *)(msg)))
#define SOFT(cc, rule, msg) (lint_on ? lint_soft(cc, rule, msg) : LexExcept(cc, (U8 *)(msg)))

/* Where the compiler is. */
extern LintPos lint_pos;             /* the token it is at */
extern LintPos lint_end;             /* behind the one before that */
extern LintPos lint_name;            /* the name that is being declared */
extern LintPos lint_word;            /* the keyword that began the statement */
extern LintPos lint_op;              /* the operator whose operands were read last */
extern LintPos lint_pre;             /* the ++ or -- before the operand that is being read */
extern LintPos lint_fun_at;          /* the name of the function whose arguments are next */

/* What it can't know: the class of an undefined name, and the value of what
 * would have to run. */
extern CHashClass *lint_any;
Bool lint_is_any(CHashClass *c);
#define is_any(c) (lint_on && lint_is_any(c))
extern I64 lint_result;              /* the value of the last expression */
extern Bool lint_unknown;            /* or is that unknown? */
#define LINT_ARGS_UNKNOWN (1 << 30)  /* in a function's flags: there was an error in its arguments */

/* The lexer. */
LintPos lint_token_ends(CCmpCtrl *cc);
void lint_token(CCmpCtrl *cc);
void lint_token_got(CCmpCtrl *cc);
void lint_hold(int rule, const char *what);
Bool lint_holds(CLexFile *f);
void lint_release(CCmpCtrl *cc, Bool eof);
void lint_skipping(Bool on);
Bool lint_file_end(CLexFile *f);
void lint_escape(CCmpCtrl *cc, I64 ch);
void lint_char_end(CCmpCtrl *cc, I64 ch);
void lint_lone_dollar(CLexFile *f, const U8 *at);
void lint_lost_code(CCmpCtrl *cc);
void lint_bad_char(I64 ch);
U8 *lint_define(CCmpCtrl *cc, CHash *h);
Bool lint_endless(void);
void lint_define_name(CCmpCtrl *cc);
Bool lint_directive(CCmpCtrl *cc, LintPos at, int rule, const char *msg);
void lint_include(CCmpCtrl *cc);
I64 lint_if(CCmpCtrl *cc, LintPos at);
void lint_assert(CCmpCtrl *cc, LintPos at);
enum { COND_OPEN, COND_OTHER, COND_ELSE, COND_END };
Bool lint_cond(LintPos at, int what, Bool both);
U8 *lint_file_read(const U8 *abs, I64 *_size, LintFile **_file);             /* host/lint.c */
CLexFile *lex_attach(CCmpCtrl *cc, const U8 *abs_filename, U8 *src, I64 size);       /* lex.c */

/* The text of #exe {StreamPrint(...);}. */
struct LintExe {
  U8 *text;
  I64 quote;                         /* the quotes that it ends in, or 0 */
  Bool unknown;                      /* not all of it is known, */
  LintPos at;                        /* because of this */
  I64 nested, catches, first_var, fun_errors, stmt_errors;             /* the function around the block */
  void *in_try;
};
void lint_exe_begin(struct LintExe *was);
U8 *lint_exe_end(struct LintExe *was);

/* The parser. */
struct Prs;
struct Node;
struct Label;
struct GotoLbl;
Bool lint_stmt(struct Prs *p, I64 try_cnt, struct Label *lb_break, I64 cmp_flags);
Bool prs_stmt2(struct Prs *p, I64 try_cnt, struct Label *lb_break, I64 cmp_flags);   /* prs_stmt.c */
void lint_stmt_begin(struct Prs *p);
void lint_no_semicolon(CCmpCtrl *cc);
enum { LINT_IS_LABEL, LINT_IS_TYPE, LINT_IS_CLASS, LINT_IS_EXP, LINT_IS_DONE, LINT_NEXT };
int lint_unknown_stmt(struct Prs *p, CHashExport **_type);
Bool lint_out_of_place(CCmpCtrl *cc, I64 keyword);
Bool lint_member_ends(CCmpCtrl *cc);
struct Node *lint_condition(struct Prs *p, I64 open, I64 close);
struct Node *lint_for_condition(struct Prs *p);
void lint_close(CCmpCtrl *cc, I64 close);
void lint_skip_parens(CCmpCtrl *cc);
void lint_skip_block(CCmpCtrl *cc);
void lint_skip_value(CCmpCtrl *cc);
void lint_skip_list(CCmpCtrl *cc);
I64 lint_peek(CCmpCtrl *cc);
Bool lint_starts_exp(CCmpCtrl *cc);
Bool lint_is_cast(CCmpCtrl *cc);
CHashClass *lint_type(CCmpCtrl *cc);
void lint_name_unknown(CCmpCtrl *cc);
Bool lint_is_text(CCmpCtrl *cc);
void lint_no_member(CCmpCtrl *cc, CHashClass *c);
void lint_no_value(struct Node *n, int rule, LintPos at);
void lint_too_many(CHashFun *f);
struct Node *lint_unknown_node(struct Prs *p);
I64 lint_value(struct Node *n);
void lint_var(CMemberLst *m);
void lint_no_warn(CMemberLst *m);
void lint_reg_var(const char *what, CMemberLst *m);
void lint_fun_begin(void);
Bool lint_fun_end(struct Prs *p, CHashFun *f, LintPos at);
void lint_block_begin(struct Prs *p, Bool is_catch);
void lint_block_end(Bool is_catch);
Bool lint_return(struct Prs *p);
void lint_goto(struct Prs *p, struct GotoLbl *g);
void lint_asm_goto(struct Prs *p, const U8 *name, LintPos at);
void lint_no_label(LintPos at, const U8 *name, const char *fmt);
void lint_no_ins(LintPos at, const U8 *name);
void lint_asm_name(const U8 *name);
Bool lint_same_label(CCmpCtrl *cc, void *entry);
void lint_asm_later(CHashExport *e, LintPos at);
I64 lint_asm_base(void);
void lint_asm_block(Bool in_braces);
Bool lint_asm_exact(void);
void lint_asm(struct Prs *p, void (*line)(struct Prs *p));
void lint_label(struct GotoLbl *g, LintPos at);
void lint_labels(struct Prs *p, Bool (*asm_uses)(struct Prs *p, const U8 *name));
void lint_called(struct Prs *p, CHashFun *f, struct Node *call, LintPos at);
void lint_ran(struct Prs *p, struct Node *n);

#endif
