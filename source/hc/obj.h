/* obj.h --- what the compiler makes, kept so that tosrun -o can link it.
 *
 * With obj_on, everything the compiler puts in memory is noted as an
 * object: functions, statements, strings, variables, asm blocks and the
 * thunks to C functions, with the bytes it starts with and each place in
 * them that holds an address.  source/host/link.c takes from these, and
 * from TOSRUN's own C code, what a program needs. */
#ifndef TOSRUN_OBJ_H
#define TOSRUN_OBJ_H
#include "../tosrun.h"

enum {                             /* how a field holds an address */
  RF_ABS32, RF_ABS64, RF_REL32,    /* itself, or its distance from the field's end */
  RF_TASK, RF_CPU,                 /* the 32-bit offsets of Fs and Gs from the thread pointer */
  RF_IRQ, RF_IRQ_RET               /* a thunk's: of irq_missed; and tosrun_irq_ret, if the program has it */
};
enum { OB_CODE, OB_STR, OB_DATA, OB_THUNK, OB_ASM, OB_FUN_SLOT, OB_VAR_SLOT, OB_DFT };

typedef struct Obj Obj;
typedef struct ObjRef {
  U32 pos;                         /* where in the object */
  U8 kind;                         /* RF_ */
  U8 mem;                          /* the field is the address of a memory operand */
  Obj *obj;                        /* what it refers to; NULL: not an object, but TOSRUN's */
  I64 base, add;                   /* the address: that of the thing itself, and what is added */
} ObjRef;

struct Obj {
  U8 kind, freed, keep;            /* keep: not just an expression that runs once */
  U8 bad;                          /* it has an address in a form a program can't have */
  U8 labels;                       /* an asm block, or a function with one: others may refer into it */
  U8 program;                      /* part of the program, not of TempleOS */
  U8 told;                         /* there was a message about it */
  U8 has_asm;                      /* it may have privileged instructions, or data among its code */
  U32 idx;                         /* its place in objs[] */
  U32 seen;                        /* walk()'s */
  U8 *addr;                        /* where it is, or was, in memory */
  I64 size;
  U8 *bytes;                       /* what it starts with (malloc'd); NULL: zeros */
  ObjRef *refs;
  I64 nrefs, cap;
  void *sym;                       /* OB_FUN_SLOT: its CHashFun, OB_VAR_SLOT: its CHashGlblVar, OB_DFT: the class */
  char *name;                      /* the function's or variable's, for messages */
  char *file;                      /* the source file a function comes from; a string: the current folder then */
  Obj *live_as;                    /* the linker's */
  void *node;
};

/* What runs when the program starts, in this order: top level statements,
 * and values for variables that are only known then. */
enum { AGAIN_NO, AGAIN_YES, AGAIN_FILES };       /* FILES: if the program works with files */
typedef struct ObjInit {
  Obj *code;                       /* called with no arguments */
  Obj *var;                        /* NULL: a statement; or its result goes to var+off */
  I64 off;
  I32 size, conv;                  /* conv: 0, or RT_F64 to I64 (1), I64 to F64 (2) */
  char *file;
  I64 line;
  Bool program;                    /* part of the program, not of TempleOS */
  Bool nested;                     /* not from a file: a statement ran it (RegExe(), ExePutS()); or not Adam's */
  Bool done;                       /* it has run in this TOSRUN */
  Bool now;                        /* ... for obj_ready(): the program runs it too */
  U8 again;                        /* ... and is to run in the program too: AGAIN_ */
} ObjInit;

#ifdef TOSRUN_RT                   /* a program that has the compiler does not link others */
#define obj_on FALSE
#define obj_exe 0
static Bool obj_live __attribute__((unused));
#define obj_program FALSE
#define obj_is_address(v) FALSE
#else
extern Bool obj_on;
extern I64 obj_exe;                /* in #exe{}: all of it runs now, and only now */
extern Bool obj_live;              /* the expression has an inline function whose value is not always the same */
extern Bool obj_cpus;              /* the program gives a CPU other than its own something to do */
extern Bool obj_ac;                /* it may turn AutoComplete on */
extern Bool obj_cpus_now;          /* the size of something in it depends on how many CPUs there are now */
extern CTask *obj_task;            /* the one that compiles the program */
#define obj_program (obj_task && obj_task == Fs)     /* this is the program: its statements do not run */
#endif
extern Obj **objs;
extern I64 objs_num;
extern ObjInit **obj_inits;        /* they stay where they are: code that one of them runs may add more */
extern I64 obj_inits_num;

Obj *obj_new(I64 kind, void *addr, I64 size, const void *bytes);
Obj *obj_at(I64 addr);             /* the object that starts there now, or the asm block around it */
Obj *obj_around(I64 addr);         /* the object it is in */
#ifndef TOSRUN_RT
Bool obj_is_address(I64 v);        /* is v in TempleOS's memory, or in TOSRUN itself? */
#endif
extern __thread I64 obj_depth;     /* that many statements run */
ObjRef *obj_ref(Obj *o, I64 pos, I64 kind, Bool mem, I64 base, I64 add);
Obj *obj_slot(I64 kind, void *addr, void *sym, const U8 *name);
void obj_freed(void *addr);        /* Free() */
void obj_labels(Obj *o);           /* sets o->labels */
void obj_str(I64 addr);            /* a string at addr, if there is no object there */
void obj_name(Obj *o, CCmpCtrl *cc, const U8 *name);
ObjInit *obj_init_add(Obj *code, CCmpCtrl *cc);
Bool obj_stmt(CCmpCtrl *cc, Obj *code);      /* a top level statement; FALSE: it is not to run now */
void obj_exe_add(I64 n);           /* an #exe{} begins (1) or ends (-1) */
void obj_ready(CCmpCtrl *cc, Obj *code);     /* this code is to run now: what it reads gets its value */
void obj_exe_done(Obj *code);      /* #exe{} has run it */
Bool obj_define(CCmpCtrl *cc, const U8 *name);         /* nothing has this name; TRUE: that may have changed */

/* A default argument that is a pointer into TempleOS's memory (gr.dc): an
 * OB_DFT at its CMemberLst, whose one reference is to the variable to take
 * it from; or, without a class, to what the pointer is to. */
void obj_dft_add(void *member, I64 base, I64 addr, CHashClass *cls);
Obj *obj_dft(void *member);
#endif
