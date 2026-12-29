/* link.h --- shared by the parts of tosrun -o's linker: link.c, linkdata.c. */
#ifndef HOST_LINK_H
#define HOST_LINK_H
#include "../tosrun.h"
#include "../hc/obj.h"
#include <elf.h>

/* In the order they have in the program.  SEG_ABS: not in it, just a number. */
enum { SEG_RODATA, SEG_INIT, SEG_TDATA, SEG_TBSS, SEG_TEXT, SEG_HC, SEG_ASM, SEG_DATA, SEG_BSS, SEG_ABS, SEG_NUM };

/* Strings: HolyC's; C's, which are messages or a name; C's that are HolyC
 * code (HC_TEXT()). */
enum { TEXT_NONE, TEXT_HC, TEXT_C, TEXT_C_CODE };

typedef struct Sec Sec;
typedef struct Sym Sym;

typedef struct Rel {
  U32 pos;
  U8 type;                         /* R_X86_64_ */
  U8 weak;                         /* does not need what it refers to: gets 0 without */
  U8 tool;                         /* the same, but a call or a function's slot: tools_end() */
  Sec *to;                         /* NULL: sym */
  Sym *sym;
  I64 add;
} Rel;

struct Sec {
  const char *name, *file;
  U8 seg, live, hc;
  U8 hc_ref;                       /* C, and HolyC code refers to it */
  U8 text;                         /* TEXT_ */
  U8 read, names_read, fmt_read;   /* linkdata.c has read it, as text, as a file's name, as a format */
  I64 size, align;
  const U8 *bytes;                 /* NULL: zeros */
  Rel *rels;
  I64 nrels, cap;
  I64 va;
  Sec *why;                        /* what needed it first */
  Sec *next;                       /* waiting to be looked at */
  Obj *obj;
  struct Piece { I64 off; Sec *sec; } *pieces;     /* a section of strings: one for each */
  I64 npieces;
};

struct Sym {
  const char *name, *file;         /* file: for one that only its own file knows */
  Sec *sec;                        /* NULL: not defined */
  I64 val, size;
};

/* link.c */
extern Sec **secs;
extern I64 nsecs;
Sec *sec_new(const char *name, const char *file, I64 seg, I64 size, I64 align, const U8 *bytes);
Rel *rel_new(Sec *s, I64 pos, I64 type, Sec *to, Sym *sym, I64 add);
U8 *room(Sec *s, I64 n);
Sec *obj_sec(Obj *o);
Sec *addr_sec(I64 addr, I64 *off, Bool make);
Sec *sym_sec(const char *name);
Sec *hc_fun(const char *name);
void need(Sec *s, Sec *why);
void need_all(void);
void need_sym(const char *name);
Bool live(const char *name);
Sec *def_table(const char *name, I64 seg);

/* linkdata.c: what the program's strings speak of */
void data_start(void);
Bool data_round(void);             /* puts more into the program; FALSE: there was nothing new */
void data_end(void);
void tools_text(const U8 *s, I64 size);          /* link.c: a text of the program's own */
I64 unix2cdate(I64 secs, I64 nsec);
U8 *host_path(const U8 *abs);

#endif
