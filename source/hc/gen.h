/* gen.h --- shared by gen.c, which makes the code, regs.c, which says what
 * is kept in registers, and emit.c. */
#ifndef TOSRUN_HC_GEN_H
#define TOSRUN_HC_GEN_H
#include "prs_int.h"

enum { RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15 };
#define BIT(r) (1u << (r))

enum StepKind { S_EXPR, S_VALUE, S_LEAVE, S_LABEL, S_JMP, S_COND, S_SWITCH, S_CALL, S_CALL_LABEL, S_PUSH_LABEL, S_RET, S_ASM };

/* A part of what a function or a statement does. */
typedef struct Step {
  struct Step *next;
  U8 kind;
  Bool sense;             /* S_COND: jump if it is true */
  Bool lock;              /* in lock {}: ++, --, op= on memory are atomic */
  Bool seen;              /* is_last(): then is known */
  Bool live;              /* flow.c: something gets to it */
  I64 line;
  I64 no;                 /* how many steps there are up to here that make code */
  Node *n;
  Label *l;
  union { void *addr; Switch *sw; AsmBlk *b; };
  struct Step *then;
  struct Step *to;        /* S_LABEL: the first step after it that is none (flow.c) */
} Step;

struct Label {
  Label *next;
  I64 pos;                /* in the code; -1 until placed */
  Step *at;               /* its S_LABEL */
  I64 step;               /* the number of that (regs.c) */
  Label *goal;            /* where a jump to it gets to (flow.c) */
};

/* A variable that is in a register, here or in TempleOS (regs.c). */
typedef struct Var {
  CMemberLst *m;
  I64 off;                /* where it is, or would be, from RBP */
  I8 treg;                /* its register in TempleOS, or 0 */
  I8 reg;                 /* its register, or 0: it is in memory */
  I8 areg;                /* asm statements expect it in this one, or -1: only for them it is there */
  Bool asked;             /* reg RSI x: it is in reg for asm, too */
  I8 xreg;                /* an F64's XMM register, or 0; for calls it goes to its place in memory */
  Bool set;               /* of such an F64: something changes it */
} Var;

void flow(Prs *p);        /* flow.c */

/* An array: its value is its address. */
static inline Bool by_address(Node *n) { return n->dim != NULL; }
#endif
