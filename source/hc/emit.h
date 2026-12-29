/* emit.h --- the code that is being made (emit.c), and the x86-64
 * instructions that gen.c puts into it.
 */
#ifndef TOSRUN_HC_EMIT_H
#define TOSRUN_HC_EMIT_H
#include "gen.h"

typedef struct Reloc { U32 pos; I64 target; } Reloc;
typedef struct Fix { U32 pos; U8 kind; Label *l; } Fix;
enum { FIX_JMP, FIX_JCC, FIX_CALL, FIX_ABS, FIX_SHORT };    /* rel32, rel32, rel32, an address of 32 bits, rel8 */
typedef struct DataRef { U32 pos; Bool tab; U32 off; } DataRef;

struct Code {
  U8 *buf;
  I64 len, cap;
  Reloc *rel;           /* rel32 fields: calls of what is elsewhere */
  I64 nrel, relcap;
  Fix *fix;             /* fields that refer to labels, in the order of their places */
  I64 nfix, fixcap;
  Label *labels;
  I64 *cst;             /* constants, and the tables of switches: they come behind the code */
  I64 ncst, cstcap;
  Label **tab;
  I64 ntab, tabcap;
  DataRef *data;        /* rel32 fields that refer to them */
  I64 ndata, datacap;
  ObjRef *ref;          /* with obj_on: the fields that hold addresses (obj.h) */
  I64 nref, refcap;
  I64 line_pending, line_last;     /* the debug lines (CDbgInfo): see code_line() */
  I64 *lines, nlines, linecap;
};

void code_grow(Code *c, I64 n);
void code_line(Code *c);
void code_note(Code *c, I64 pos, I64 kind, Bool mem, I64 base, I64 add);
void code_fix(Code *c, I64 pos, I64 kind, Label *l);
void code_rel(Code *c, I64 pos, I64 target);
void code_data(Code *c, I64 pos, Bool tab, I64 off);
I64 code_const(Code *c, I64 v);              /* where v is among the constants */

/* ------------------------------------------------------------ bytes */

/* Room for one instruction, or a few; where it goes. */
static inline U8 *ins(Code *c) {
  if (__builtin_expect(c->line_pending != 0, 0)) code_line(c);
  if (__builtin_expect(c->cap - c->len < 64, 0)) code_grow(c, 64);
  return c->buf + c->len;
}
static inline void done(Code *c, U8 *b) { c->len = b - c->buf; }
static inline U8 *put32(U8 *b, I64 v) { U32 x = (U32)v; memcpy(b, &x, 4); return b + 4; }

static inline void bytes(Code *c, const char *s, I64 n) {
  U8 *b = ins(c);
  memcpy(b, s, n);
  done(c, b + n);
}
/* BYTES("\x48\x99"): instructions as they are */
#define BYTES(c, s) bytes(c, s, sizeof(s) - 1)

/* ------------------------------------------------------------ operands */

static inline Bool fits32(I64 v) { return v == (I32)v; }
static inline Bool fits8(I64 v) { return v == (I8)v; }

/* A memory operand: [base+index*scale+disp].  of: disp is an address, in
 * the thing at of (or some bytes from it).  data: it is one of the
 * constants, at disp.  lea: only the address is wanted. */
typedef struct Mem { I8 base, index; U8 scale; Bool data, lea; I32 disp; I64 of; } Mem;

static inline Mem mem_reg(int base, I64 disp) { return (Mem){.base = (I8)base, .index = -1, .disp = (I32)disp}; }
static inline Mem mem_abs(I64 addr, I64 of) { return (Mem){.base = -1, .index = -1, .disp = (I32)addr, .of = of}; }

/* An opcode: one byte, or two with 0x0F first; a prefix; and the size. */
#define OP_W 0x10000            /* 64 bits */
#define OP_B 0x20000            /* its register is one of 8 bits: SIL, DIL .. need a REX */
#define OP_66 0x66000000u
#define OP_F2 0xF2000000u
#define OP_F3 0xF3000000u

static inline U8 *put_op(U8 *b, U32 op, int reg, int index, int base, Bool force) {
  if (op >> 24) *b++ = (U8)(op >> 24);
  const int rex = (op & OP_W ? 8 : 0) | (reg & 8) >> 1 | (index > 0 ? (index & 8) >> 2 : 0) | (base > 0 ? base >> 3 : 0);
  if (rex || force || (op & OP_B && reg >= 4)) *b++ = (U8)(0x40 | rex);
  if (op & 0xFF00) *b++ = 0x0F;
  *b++ = (U8)op;
  return b;
}

/* op reg,mem or op mem,reg; with isize bytes of a constant. */
static inline void op_m(Code *c, U32 op, int reg, Mem m, int isize, I64 imm) {
  U8 *b = ins(c);
  if (m.index >= 0 && m.base < 0 && m.scale <= 1) {
    m.base = m.index;
    m.index = -1;
  }
  const int sib = (m.scale == 8 ? 0xC0 : m.scale == 4 ? 0x80 : m.scale == 2 ? 0x40 : 0) | (m.index & 7) << 3;
  b = put_op(b, op, reg, m.index, m.base, FALSE);
  reg = (reg & 7) << 3;
  if (m.data) {
    *b++ = (U8)(reg | 5);
    code_data(c, b - c->buf, FALSE, m.disp);
    b = put32(b, -isize);
  } else if (m.base < 0) {
    *b++ = (U8)(reg | 4);
    *b++ = (U8)(m.index < 0 ? 0x25 : sib | 5);
    if (m.of) code_note(c, b - c->buf, RF_ABS32, m.index < 0 && !m.lea, m.of, m.disp - m.of);
    b = put32(b, m.disp);
  } else {
    const int mod = m.of || !fits8(m.disp) ? 0x80 : m.disp || (m.base & 7) == RBP ? 0x40 : 0;
    if (m.index >= 0) {
      *b++ = (U8)(mod | reg | 4);
      *b++ = (U8)(sib | (m.base & 7));
    } else {
      *b++ = (U8)(mod | reg | (m.base & 7));
      if ((m.base & 7) == RSP) *b++ = 0x24;
    }
    if (m.of) code_note(c, b - c->buf, RF_ABS32, FALSE, m.of, m.disp - m.of);
    if (mod == 0x80) b = put32(b, m.disp);
    else if (mod) *b++ = (U8)m.disp;
  }
  memcpy(b, &imm, 8);
  done(c, b + isize);
}

/* The same with a register, rm, for the memory. */
static inline void op_r(Code *c, U32 op, int reg, int rm, int isize, I64 imm) {
  U8 *b = put_op(ins(c), op, reg, -1, rm, op & OP_B && rm >= 4);
  *b++ = (U8)(0xC0 | (reg & 7) << 3 | (rm & 7));
  memcpy(b, &imm, 8);
  done(c, b + isize);
}

/* The opcode for numbers of this size, of the one for 32 bits. */
static inline U32 op_size(U32 op, I64 size) {
  return size == 1 ? (op - 1) | OP_B : size == 2 ? op | OP_66 : size == 4 ? op : op | OP_W;
}

/* ------------------------------------------------------------ moves */

static inline void mov_rr(Code *c, int dst, int src) { if (dst != src) op_r(c, 0x89 | OP_W, src, dst, 0, 0); }

static inline void mov_ri(Code *c, int r, I64 v) {
  if (!v) op_r(c, 0x31, r, r, 0, 0);                         /* xor r32,r32 */
  else if (v < 0 && fits32(v)) op_r(c, 0xC7 | OP_W, 0, r, 4, v);
  else {
    U8 *b = ins(c);
    const Bool big = (U64)v >> 32 != 0;
    if (big || r & 8) *b++ = (U8)(0x40 | big << 3 | r >> 3);
    *b++ = (U8)(0xB8 | (r & 7));
    memcpy(b, &v, 8);
    done(c, b + (big ? 8 : 4));
  }
}
/* The address v, in the thing at of. */
static inline void mov_ra(Code *c, int r, I64 v, I64 of) {
  if (of && v > 0 && fits32(v)) {
    U8 *b = ins(c);
    if (r & 8) *b++ = 0x41;
    *b++ = (U8)(0xB8 | (r & 7));
    code_note(c, b - c->buf, RF_ABS32, FALSE, of, v - of);
    done(c, put32(b, v));
  } else
    mov_ri(c, r, v);
}

/* r = the number of size bytes at m */
static inline void mov_rm(Code *c, int r, Mem m, I64 size, Bool sgn) {
  static const U32 z[] = {0, 0x0FB6, 0x0FB7, 0, 0x8B}, s[] = {0, 0x0FBE | OP_W, 0x0FBF | OP_W, 0, 0x63 | OP_W};
  op_m(c, size > 4 ? 0x8B | OP_W : sgn ? s[size] : z[size], r, m, 0, 0);
}
static inline void mov_mr(Code *c, Mem m, int r, I64 size) { op_m(c, op_size(0x89, size), r, m, 0, 0); }
static inline void mov_mi(Code *c, Mem m, I64 v, I64 size) { op_m(c, op_size(0xC7, size) & ~OP_B, 0, m, size > 4 ? 4 : (int)size, v); }

/* r = the low size bytes of s, as a number */
static inline void extend(Code *c, int r, int s, I64 size, Bool sgn) {
  switch (size) {
    case 1: op_r(c, (sgn ? 0x0FBE | OP_W : 0x0FB6) | OP_B, r, s, 0, 0); break;
    case 2: op_r(c, sgn ? 0x0FBF | OP_W : 0x0FB7, r, s, 0, 0); break;
    case 4: op_r(c, sgn ? 0x63 | OP_W : 0x8B, r, s, 0, 0); break;
    default: mov_rr(c, r, s);
  }
}

static inline void lea(Code *c, int r, Mem m) {
  m.lea = TRUE;
  if (m.base < 0 && m.index < 0) mov_ra(c, r, m.disp, m.of);
  else if (m.index < 0 && !m.disp && !m.of) mov_rr(c, r, m.base);
  else op_m(c, 0x8D | OP_W, r, m, 0, 0);
}

static inline void push_r(Code *c, int r) {
  U8 *b = ins(c);
  if (r & 8) *b++ = 0x41;
  *b++ = (U8)(0x50 | (r & 7));
  done(c, b);
}
static inline void pop_r(Code *c, int r) {
  U8 *b = ins(c);
  if (r & 8) *b++ = 0x41;
  *b++ = (U8)(0x58 | (r & 7));
  done(c, b);
}
static inline void push_m(Code *c, Mem m) { op_m(c, 0xFF, 6, m, 0, 0); }
static inline void push_i(Code *c, I64 v, I64 of) {    /* fits32(v) */
  U8 *b = ins(c);
  if (fits8(v) && !of) {
    *b++ = 0x6A;
    *b++ = (U8)v;
  } else {
    *b++ = 0x68;
    if (of) code_note(c, b - c->buf, RF_ABS32, FALSE, of, v - of);
    b = put32(b, v);
  }
  done(c, b);
}

/* ------------------------------------------------------------ integers */

enum { ALU_ADD, ALU_OR, ALU_ADC, ALU_SBB, ALU_AND, ALU_SUB, ALU_XOR, ALU_CMP };
static inline void alu_rr(Code *c, int op, int dst, int src) { op_r(c, (op << 3 | 1) | OP_W, src, dst, 0, 0); }
static inline void alu_rm(Code *c, int op, int dst, Mem m) { op_m(c, (op << 3 | 3) | OP_W, dst, m, 0, 0); }
static inline void alu_mr(Code *c, int op, Mem m, int r, I64 size) { op_m(c, op_size(op << 3 | 1, size), r, m, 0, 0); }

static inline void alu_ri(Code *c, int op, int r, I64 v) {   /* fits32(v) */
  if (fits8(v)) op_r(c, 0x83 | OP_W, op, r, 1, v);
  else op_r(c, op == ALU_AND && v >= 0 ? 0x81 : 0x81 | OP_W, op, r, 4, v);
}
static inline void alu_mi(Code *c, int op, Mem m, I64 v, I64 size) {       /* of 8 bytes: fits32(v) */
  if (size == 1) op_m(c, 0x80, op, m, 1, v);
  else if (fits8(size == 2 ? (I16)v : size == 4 ? (I32)v : v)) op_m(c, op_size(0x83, size), op, m, 1, v);
  else op_m(c, op_size(0x81, size), op, m, size == 2 ? 2 : 4, v);
}

/* The same with an address, that of the thing at of, or some bytes from it. */
static inline void alu_ra(Code *c, int op, int r, I64 v, I64 of) {
  op_r(c, 0x81 | OP_W, op, r, 4, v);
  code_note(c, c->len - 4, RF_ABS32, FALSE, of, v - of);
}
static inline void alu_ma(Code *c, int op, Mem m, I64 v, I64 of) {
  op_m(c, 0x81 | OP_W, op, m, 4, v);
  code_note(c, c->len - 4, RF_ABS32, FALSE, of, v - of);
}
static inline void mov_ma(Code *c, Mem m, I64 v, I64 of, I64 size) {
  op_m(c, size > 4 ? 0xC7 | OP_W : 0xC7, 0, m, 4, v);
  code_note(c, c->len - 4, RF_ABS32, FALSE, of, v - of);
}

/* r += v, or for the number at m, with any instruction: the carry flag may
 * be another one than that of an ADD of v. */
static inline Bool as_sub(I64 v) { return v == 128 || (v < 0 && v != -128 && v != I32_MIN); }   /* a SUB of -v is shorter, or looks better */
static inline void add_ri(Code *c, int r, I64 v) {
  if (v == 1) op_r(c, 0xFF | OP_W, 0, r, 0, 0);
  else if (v == -1) op_r(c, 0xFF | OP_W, 1, r, 0, 0);
  else if (as_sub(v)) alu_ri(c, ALU_SUB, r, -v);
  else if (v) alu_ri(c, ALU_ADD, r, v);
}
static inline void add_mi(Code *c, Mem m, I64 v, I64 size) {
  if (v == 1 || v == -1) op_m(c, op_size(0xFF, size) & ~OP_B, v < 0, m, 0, 0);
  else if (as_sub(v)) alu_mi(c, ALU_SUB, m, -v, size);
  else alu_mi(c, ALU_ADD, m, v, size);
}

static inline void test_rr(Code *c, int a, int b) { op_r(c, 0x85 | OP_W, b, a, 0, 0); }
static inline void test_ri(Code *c, int r, I64 v) {          /* fits32(v) */
  if (v >= 0 && v <= 0x7F && r < 4) op_r(c, 0xF6, 0, r, 1, v);
  else op_r(c, v >= 0 ? 0xF7 : 0xF7 | OP_W, 0, r, 4, v);
}
static inline void test_mi(Code *c, Mem m, I64 v, I64 size) {
  op_m(c, op_size(0xF7, size) & ~OP_B, 0, m, size > 4 ? 4 : (int)size, v);
}

enum { UN_NOT = 2, UN_NEG = 3, UN_MUL = 4, UN_IMUL = 5, UN_DIV = 6, UN_IDIV = 7 };    /* F7 /n */
static inline void un_r(Code *c, int op, int r) { op_r(c, 0xF7 | OP_W, op, r, 0, 0); }

enum { SH_L = 4, SH_R = 5, SH_AR = 7 };
static inline void shift_ri(Code *c, int op, int r, I64 n) {
  n &= 63;
  if (n == 1) op_r(c, 0xD1 | OP_W, op, r, 0, 0);
  else if (n) op_r(c, 0xC1 | OP_W, op, r, 1, n);
}
static inline void shift_rcl(Code *c, int op, int r) { op_r(c, 0xD3 | OP_W, op, r, 0, 0); }

static inline void imul_rr(Code *c, int r, int s) { op_r(c, 0x0FAF | OP_W, r, s, 0, 0); }

/* bt, bts, btr, btc r,k */
enum { BIT_T = 4, BIT_S = 5, BIT_R = 6, BIT_C = 7 };
static inline void bit_ri(Code *c, int op, int r, I64 k) { op_r(c, 0x0FBA | OP_W, op, r, 1, k & 63); }

enum { CC_O = 0, CC_B = 2, CC_AE = 3, CC_E = 4, CC_NE = 5, CC_BE = 6, CC_A = 7, CC_S = 8, CC_P = 0xA, CC_NP = 0xB,
       CC_L = 0xC, CC_GE = 0xD, CC_LE = 0xE, CC_G = 0xF };
static inline void setcc(Code *c, int cc, int r) { op_r(c, (0x0F90 | cc) | OP_B, 0, r, 0, 0); }    /* its low 8 bits */
static inline void cmov_rr(Code *c, int cc, int r, int s) { op_r(c, (0x0F40 | cc) | OP_W, r, s, 0, 0); }

/* ------------------------------------------------------------ jumps and calls */

static inline void jmp_label(Code *c, Label *l) {
  U8 *b = ins(c);
  *b++ = 0xE9;
  code_fix(c, b - c->buf, FIX_JMP, l);
  done(c, put32(b, 0));
}
static inline void jcc_label(Code *c, int cc, Label *l) {
  U8 *b = ins(c);
  *b++ = 0x0F;
  *b++ = (U8)(0x80 | cc);
  code_fix(c, b - c->buf, FIX_JCC, l);
  done(c, put32(b, 0));
}
/* A jump over the next few bytes, among them no jump to a label, which
 * may become shorter: jump_here() is where it goes. */
static inline I64 jcc_short(Code *c, int cc) {
  U8 *b = ins(c);
  *b++ = (U8)(0x70 | cc);
  *b++ = 0;
  done(c, b);
  return c->len;
}
static inline I64 jmp_short(Code *c) {
  U8 *b = ins(c);
  *b++ = 0xEB;
  *b++ = 0;
  done(c, b);
  return c->len;
}
static inline void jump_here(Code *c, I64 from) { c->buf[from - 1] = (U8)(c->len - from); }

static inline void call_abs(Code *c, const void *target) {
  const I64 t = (I64)target;
  if (fits32(t)) {         /* all TOSRUN code is in the low region or the binary */
    U8 *b = ins(c);
    *b++ = 0xE8;
    code_rel(c, b - c->buf, t);
    done(c, put32(b, 0));
  } else {
    mov_ri(c, RDX, t);
    op_r(c, 0xFF, 2, RDX, 0, 0);
  }
}

/* ------------------------------------------------------------ F64s */

enum { SSE_ADD = 0x58, SSE_MUL = 0x59, SSE_SUB = 0x5C, SSE_DIV = 0x5E };
static inline void movq_xr(Code *c, int x, int r) { op_r(c, OP_66 | 0x0F6E | OP_W, x, r, 0, 0); }
static inline void movq_rx(Code *c, int r, int x) { op_r(c, OP_66 | 0x0F7E | OP_W, x, r, 0, 0); }
static inline void movsd_xm(Code *c, int x, Mem m) { op_m(c, OP_F2 | 0x0F10, x, m, 0, 0); }
static inline void movsd_mx(Code *c, Mem m, int x) { op_m(c, OP_F2 | 0x0F11, x, m, 0, 0); }
static inline void mov_xx(Code *c, int x, int y) { if (x != y) op_r(c, 0x0F28, x, y, 0, 0); }   /* movaps */
static inline void zero_x(Code *c, int x) { op_r(c, 0x0F57, x, x, 0, 0); }                      /* xorps */
#endif
