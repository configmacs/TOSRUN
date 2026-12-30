/* asm.c --- the TempleOS x86-64 assembler, ported to C from
 * Compiler/AsmInit.HC, Asm.HC, AsmLib.HC, AsmResolve.HC and the asm
 * parts of CMain.HC (CmpJoin, CmpFixUpJITAsm).
 *
 * Registers, opcodes and asm keywords come from the native
 * ::/Compiler/OpCodes.DD.  An operand is an ordinary HolyC expression,
 * compiled and run with CCF_ASM_EXPRESSIONS set, which changes how
 * names read (prs_exp.c): a label gives its address and a name never
 * seen becomes a label not yet defined.  An expression naming one reads
 * the label's value through its hash entry, so its code is kept and run
 * again once the label is known.  A block is assembled at address 0 and
 * then copied to its place; the absolute addresses in it are noted, to
 * move with it.
 *
 * TOS runs TempleOS code in user mode.  CLI and STI stay what they
 * are: the host traps them and crash.c does them (nothing to hold off at
 * ring 0, a #GP at ring 3), about a microsecond each.  HLT assembles to
 * PAUSE: idle loops spin on it.
 */
#include "prs_int.h"

/* ------------------------------------------------------------ code buffer (AsmLib.HC) */

/* The block used last: most often it is the next one's, too. */
static __thread struct { CAOTCtrl *aotc; CAOTBinBlk *b; I64 num; } near_blk;

static U8 *aot_at(CAOTCtrl *aotc, I64 rip) {
  if (lint_on) {                                /* nobody looks at it */
    static U8 any[AOT_BIN_BLK_SIZE];
    return &any[rip & (AOT_BIN_BLK_SIZE - 1)];
  }
  const I64 num = rip >> AOT_BIN_BLK_BITS;
  if (near_blk.aotc != aotc || near_blk.num > num) {
    near_blk.aotc = aotc;
    near_blk.b = aotc->bin;
    near_blk.num = 0;
  }
  for (; near_blk.num < num; near_blk.num++) {
    CAOTBinBlk *b = near_blk.b;
    if (!b->next) {
      /* 16 MB more, and later as much for the code itself */
      if (near_blk.num % 256 == 255 && !host_mem_left(512 * sizeof(CAOTBinBlk))) throw_(CH8("OutMem"));
      b->next = need_mem(calloc(1, sizeof(CAOTBinBlk)));
    }
    near_blk.b = b->next;
  }
  return &near_blk.b->body[rip & (AOT_BIN_BLK_SIZE - 1)];
}

static void aot_store(CCmpCtrl *cc, U64 v, I64 n) {
  CAOTCtrl *aotc = cc->aotc;
  for (I64 i = 0; i < n; i++, v >>= 8) *aot_at(aotc, aotc->rip++) = (U8)v;
  if (aotc->rip > aotc->num_bin_U8s) aotc->num_bin_U8s = aotc->rip;
}

static void AOTStoreCodeU8(CCmpCtrl *cc, U8 b) { aot_store(cc, b, 1); }

/* n bytes from b, or n times (at most 8 bytes of) v. */
static void aot_store_bytes(CCmpCtrl *cc, const U8 *b, I64 n) {
  CAOTCtrl *aotc = cc->aotc;
  while (n > 0) {
    const I64 m = MinI64(n, AOT_BIN_BLK_SIZE - (aotc->rip & (AOT_BIN_BLK_SIZE - 1)));
    memcpy(aot_at(aotc, aotc->rip), b, m);
    aotc->rip += m;
    b += m;
    n -= m;
  }
  if (aotc->rip > aotc->num_bin_U8s) aotc->num_bin_U8s = aotc->rip;
}

static void aot_store_dup(CCmpCtrl *cc, U64 v, I64 size, I64 cnt) {
  CAOTCtrl *aotc = cc->aotc;
  U8 b[4096];
  I64 n;
  if (cnt <= 0) return;
  if (__builtin_mul_overflow(size, cnt, &n) || n > I32_MAX) throw_(CH8("OutMem"));
  for (I64 i = 0; i < (I64)sizeof b; i += size) memcpy(b + i, &v, size);
  for (; n > 0; n -= sizeof b) {
    aot_store_bytes(cc, b, MinI64(n, sizeof b));
    IRQ_POLL();
  }
  if (aotc->rip > aotc->num_bin_U8s) aotc->num_bin_U8s = aotc->rip;
}

static void aot_store_at(CCmpCtrl *cc, I64 rip, U64 v, I64 n) {
  CAOTCtrl *aotc = cc->aotc;
  for (I64 i = 0; i < n; i++, v >>= 8) *aot_at(aotc, rip + i) = (U8)v;
  if (rip + n > aotc->num_bin_U8s) aotc->num_bin_U8s = rip + n;
}

static void aot_bins_free(CAOTBinBlk *b) {
  near_blk.aotc = NULL;
  while (b) {
    CAOTBinBlk *n = b->next;
    free(b);
    b = n;
  }
}

static void undef_lst_del(CAsmUndefHash *h) {
  while (h) {
    CAsmUndefHash *n = h->next;
    Free(h);
    h = n;
  }
}

static void unresolved_del(CAsmUnresolvedRef *u) {
  while (u) {
    CAsmUnresolvedRef *n = u->next;
    Free(u->machine_code);
    undef_lst_del(u->asm_undef_hash);
    Free(u->str);
    Free(u);
    u = n;
  }
}

static void PrintWarnC(const U8 *fmt, I64 a, I64 b, I64 c) {
  I64 argv[3] = {a, b, c};
  PrintWarn_hc((U8 *)fmt, 3, argv);
}

/* ------------------------------------------------------------ expressions */

/* tos lint: it makes no code of an operand, and this is there instead: where
 * the operand is, and its value while the label in it that is still to come
 * counts as 0. */
typedef struct LintOp { LintPos at; I64 v; } LintOp;

/* IsLexExpression2Bin: compile one operand expression.  For tos build the
 * address of the symbol in it goes along with its abs_cnts, in externs,
 * which nobody looks at any more: LABEL-16 is no address in LABEL's
 * block. */
static U8 *asm_exp2bin(CCmpCtrl *cc) {
  cc->asm_undef_hash = NULL;
  memset(&cc->abs_cnts, 0, sizeof(cc->abs_cnts));
  cc->flags &= ~(CCF_UNRESOLVED | CCF_LOCAL);
  const LintPos at = lint_pos;
  U8 *mc = LexExpression2Bin(cc, NULL);
  if (cc->abs_cnts.externs) LexExcept(cc, (U8 *)"Extern Not Allowed at ");
  if (lint_on) {
    LintOp *op = MAlloc(sizeof *op, NULL);
    *op = (LintOp){at, lint_result};
    return (U8 *)op;
  }
  if (obj_on) cc->abs_cnts.externs = (U32)last_exp_var.of;
  return mc;
}

/* The value of what asm_exp2bin() gave. */
static I64 asm_value(CCmpCtrl *cc, U8 *mc) {
  if (obj_on) obj_ready(cc, code_obj);
  const I64 res = lint_on ? lint_result : hc_call_code(mc);
  Free(mc);
  return res;
}

I64 AsmLexExpression(CCmpCtrl *cc) {
  U8 *mc = asm_exp2bin(cc);
  if (cc->flags & CCF_UNRESOLVED) LexExcept(cc, (U8 *)"Undefined sym at ");
  return asm_value(cc, mc);
}

static void PrsAsmImm(CCmpCtrl *cc, CAsmArg *arg) {
  if (arg->imm_or_off_present) LexExcept(cc, (U8 *)"Already one immediate at ");
  arg->imm_or_off_present = TRUE;
  arg->num.local_asm_undef_hash = NULL;
  arg->num.glbl_asm_undef_hash = NULL;
  arg->num.machine_code = asm_exp2bin(cc);
  if (cc->flags & CCF_UNRESOLVED) {
    if (cc->flags & CCF_LOCAL)
      arg->num.local_asm_undef_hash = cc->asm_undef_hash;
    else
      arg->num.glbl_asm_undef_hash = cc->asm_undef_hash;
  } else {
    arg->num.i = asm_value(cc, arg->num.machine_code);
    arg->num.machine_code = NULL;
  }
  cc->asm_undef_hash = NULL;
}

/* ------------------------------------------------------------ operands (Asm.HC) */

static void PrsAsmArg(CCmpCtrl *cc, CAsmArg *arg, Bool rel) {
  CHashGeneric *tmph, *tmph1;
  CHashReg *tmpr;
  memset(arg, 0, sizeof(CAsmArg));
  arg->seg = REG_NONE;
  arg->reg1 = REG_NONE;
  arg->reg2 = REG_NONE;
  arg->scale = 1;
  while (TRUE) {
    if (cc->token == TK_IDENT) {
      if ((tmph = cc->hash_entry)) {
        if ((tmph->type & HTG_TYPE_MASK) == HTT_REG) {
          tmpr = (CHashReg *)tmph;
          arg->reg1_type = tmpr->reg_type;
          switch (tmpr->reg_type) {
            case REGT_R8: arg->size = 1; goto pa_reg;
            case REGT_R16: arg->size = 2; goto pa_reg;
            case REGT_R32: arg->size = 4; goto pa_reg;
            case REGT_R64:
              arg->size = 8;
            pa_reg:
              arg->reg1 = tmpr->reg_num;
              Lex(cc);
              return;
            case REGT_SEG:
              arg->seg = tmpr->reg_num;
              if (Lex(cc) != ':') {
                arg->just_seg = TRUE;
                return;
              }
              Lex(cc);   /* skip : */
              break;
            case REGT_FSTK:
            case REGT_MM:
            case REGT_XMM:
              arg->size = 8;
              arg->reg1 = tmpr->reg_num;
              Lex(cc);
              return;
          }
        } else {
          if (((tmph->type & HTG_TYPE_MASK) == HTT_CLASS || (tmph->type & HTG_TYPE_MASK) == HTT_INTERNAL_TYPE) &&
              (tmph1 = (CHashGeneric *)HashFind(cc->cur_str, cmp.asm_hash, HTT_ASM_KEYWORD, 1)))
            tmph = tmph1;
          if ((tmph->type & HTG_TYPE_MASK) == HTT_ASM_KEYWORD) {
            switch (tmph->user_data0) {
              case AKW_I8: case AKW_U8: arg->size = 1; break;
              case AKW_I16: case AKW_U16: arg->size = 2; break;
              case AKW_I32: case AKW_U32: arg->size = 4; break;
              case AKW_I64: case AKW_U64: arg->size = 8; break;
              default: LexExcept(cc, (U8 *)"syntax error at ");
            }
            Lex(cc);   /* skip keyword */
          } else
            goto pa_asm_direct_imm;
        }
      } else {
      pa_asm_direct_imm:
        PrsAsmImm(cc, arg);
        arg->num.abs_cnts = cc->abs_cnts;
        if (arg->size <= 1 && !rel && arg->num.abs_cnts.abs_addres & 1)
          arg->size = cc->aotc->seg_size == 16 ? 2 : 4;
        if (cc->token != '[') return;
      }
    } else if (cc->token == '[') {
      arg->indirect = TRUE;
      Lex(cc);   /* skip [ */
      while (cc->token && cc->token != ']') {
        if (cc->token == TK_IDENT) {
          if ((tmph = cc->hash_entry) && (tmph->type & HTG_TYPE_MASK) == HTT_REG &&
              REGT_R16 <= ((CHashReg *)tmph)->reg_type && ((CHashReg *)tmph)->reg_type <= REGT_R64) {
            tmpr = (CHashReg *)tmph;
            arg->reg2_type = tmpr->reg_type;
            if (arg->reg1 == REG_NONE) {
              if ((tmpr->reg_num & 7) == REG_RSP) {
                arg->reg1 = 4;
                arg->reg2 = tmpr->reg_num;
              } else
                arg->reg1 = tmpr->reg_num;
            } else
              arg->reg2 = tmpr->reg_num;
            Lex(cc);
          } else
            goto pa_asm_indirect_imm;
        } else if (cc->token == '*') {
          Lex(cc);
          if (cc->token != TK_I64) LexExcept(cc, (U8 *)"Expecting scale factor at ");
          arg->scale = cc->cur_i64;
          Lex(cc);   /* skip scale */
          if (arg->reg2 != REG_NONE) {
            I64 t = arg->reg1; arg->reg1 = arg->reg2; arg->reg2 = t;
            t = arg->reg1_type; arg->reg1_type = arg->reg2_type; arg->reg2_type = t;
          }
        } else if (cc->token == '+') {
          Lex(cc);   /* skip + */
        } else {
        pa_asm_indirect_imm:
          PrsAsmImm(cc, arg);
          arg->num.abs_cnts = cc->abs_cnts;
        }
      }
      if (cc->token != ']') LexExcept(cc, (U8 *)"Missing ']' at ");
      Lex(cc);   /* skip ] */
      return;
    } else
      goto pa_asm_direct_imm;
  }
}

static I64 AsmMakeArgMask(CCmpCtrl *cc, CAsmArg *arg) {
  CAOTCtrl *aotc = cc->aotc;
  I64 res;
  if (arg->just_seg) {
    switch (arg->seg) {
      case 0: return 1LL << ARGT_ES | 1LL << ARGT_SREG;
      case 1: return 1LL << ARGT_CS | 1LL << ARGT_SREG;
      case 2: return 1LL << ARGT_SS | 1LL << ARGT_SREG;
      case 3: return 1LL << ARGT_DS | 1LL << ARGT_SREG;
      case 4: return 1LL << ARGT_FS | 1LL << ARGT_SREG;
      case 5: return 1LL << ARGT_GS | 1LL << ARGT_SREG;
    }
    return 0;
  }
  if (arg->reg1_type == REGT_FSTK)
    return arg->reg1 ? 1LL << ARGT_STI : 1LL << ARGT_ST0 | 1LL << ARGT_STI;
  res = cmp.size_arg_mask[arg->size];
  if (aotc->seg_size == 64) res &= 0xFF0FFFFFFFLL;

  if (arg->reg1 != REG_NONE && arg->imm_or_off_present && !arg->num.i &&
      !arg->num.glbl_asm_undef_hash && !arg->num.local_asm_undef_hash)
    arg->imm_or_off_present = FALSE;   /* zero displacement */

  if (arg->reg2 != REG_NONE || arg->scale != 1)
    return res & 0x0000FF0000LL;

  if (arg->indirect) {
    if (arg->imm_or_off_present)
      res &= 0x00FFFF0000LL;
    else
      res &= 0x000FFF0000LL;
  } else {
    if (arg->imm_or_off_present)
      res &= 0x000F000FFELL;
    else
      res &= 0x3F0FFFF000LL;
  }
  if (arg->seg != REG_NONE) res &= 0x00FFFF0000LL;
  if (arg->reg1 == REG_NONE) {
    I64 i = arg->num.i;
    if (arg->indirect)
      res &= 0x00FFFF0000LL;
    else if (i < 0) {
      if (i >= I8_MIN)
        res &= 0x8FE;
      else if (i >= I16_MIN)
        res &= 0x8EE;
      else if (i >= I32_MIN)
        res &= 0x8CE;
      else
        res &= 0x88E;
    } else {
      if (i <= I8_MAX)
        res &= 0xFFE;
      else if (i <= U8_MAX)
        res &= 0xFEE;
      else if (i <= I16_MAX)
        res &= 0xEEE;
      else if (i <= U16_MAX)
        res &= 0xECE;
      else if (i <= I32_MAX)
        res &= 0xCCE;
      else if (i <= (I64)U32_MAX)
        res &= 0xC8E;
      else
        res &= 0x88E;
    }
  } else {
    res &= 0x3F00FFF000LL;
    if (!arg->indirect) res &= 0xFFFF0FFFFFLL;   /* not M8-M64 */
  }
  switch (arg->reg1) {
    case REG_RAX: res &= ~0x3000000000LL; break;
    case REG_RCX: res &= ~0x2F00000000LL; break;
    case REG_RDX: res &= ~0x1F00000000LL; break;
    default: res &= ~0x3F00000000LL;
  }
  return res;
}

static void AsmUnresolvedAdd(CCmpCtrl *cc, U8 *machine_code, I64 type, I64 rip, I64 rel_rip,
                             CAsmUndefHash *local_asm_undef_hash, CAsmUndefHash *glbl_asm_undef_hash,
                             I64 line_num, Bool U8_avail) {
  CAsmUnresolvedRef *tmpu = MAlloc(sizeof(CAsmUnresolvedRef), NULL);
  tmpu->machine_code = machine_code;
  tmpu->type = type;
  tmpu->rip = rip;
  tmpu->rel_rip = rel_rip;
  tmpu->aot = cc->aot;
  tmpu->imm_flag = FALSE;
  tmpu->line_num = line_num;
  tmpu->U8_avail = U8_avail;
  tmpu->str = NULL;
  if (local_asm_undef_hash) {
    tmpu->asm_undef_hash = local_asm_undef_hash;
    tmpu->next = cc->aotc->local_unresolved;
    cc->aotc->local_unresolved = tmpu;
  } else {
    tmpu->asm_undef_hash = glbl_asm_undef_hash;
    tmpu->next = cc->aotc->glbl_unresolved;
    cc->aotc->glbl_unresolved = tmpu;
    if (glbl_asm_undef_hash->hash->type & HTF_IMPORT) {
      tmpu->str = StrNew(glbl_asm_undef_hash->hash->str, NULL);
      if (glbl_asm_undef_hash->hash->type & HTF_IMM) tmpu->imm_flag = TRUE;
    }
  }
}

/* The symbol whose address it is, for tos build. */
#define AAT_SYM(a) (*(U32 *)&(a)->pad[3])

static void aot_abs_add(CAOTCtrl *aotc, I64 type, U32 sym) {
  CAOTAbsAddr *tmpa = CAlloc(sizeof(CAOTAbsAddr), NULL);
  tmpa->next = aotc->abss;
  aotc->abss = tmpa;
  tmpa->rip = aotc->rip;
  tmpa->type = (U8)type;
  AAT_SYM(tmpa) = sym;
}

/* A CAOTAbsAddr.type: the address of something else, final already; noted
 * for tos build. */
#define AAT_NOTE 0x80

static LintPos ins_at;             /* tos lint: the instruction */

static Bool AsmStoreNum(CCmpCtrl *cc, CAsmNum2 *num2, I64 cnt, Bool U8_avail) {
  CAOTCtrl *aotc = cc->aotc;
  if (!num2->imm_flag) num2->num.i -= num2->rel;
  if (cnt > 1 && num2->imm_flag && !num2->num.local_asm_undef_hash && !num2->num.glbl_asm_undef_hash &&
      !(num2->num.abs_cnts.abs_addres & 1) && !(obj_on && (num2->num.abs_cnts.externs || obj_is_address(num2->num.i)))) {
    aot_store_dup(cc, num2->num.i, num2->U8_cnt, cnt);
    return TRUE;
  }
  for (I64 i = 0; i < cnt; i++) {
    if (!(i & 0xFFF)) IRQ_POLL();
    I64 n = num2->U8_cnt, iet, aat, lo, hi;
    switch (n) {
      case 1: iet = IET_REL_I8; aat = AAT_ADD_U8; lo = I8_MIN; hi = I8_MAX; break;
      case 2: iet = IET_REL_I16; aat = AAT_ADD_U16; lo = I16_MIN; hi = I16_MAX; break;
      case 4: iet = IET_REL_I32; aat = AAT_ADD_U32; lo = I32_MIN; hi = I32_MAX; break;
      case 8: iet = IET_REL_I64; aat = AAT_ADD_U64; lo = (I64)0x8000000000000000ULL; hi = 0x7FFFFFFFFFFFFFFFLL; break;
      default: continue;
    }
    Bool undef = num2->num.local_asm_undef_hash || num2->num.glbl_asm_undef_hash;
    const Bool vague = lint_on && !num2->imm_flag && !lint_asm_exact();
    if (undef)
      AsmUnresolvedAdd(cc, num2->num.machine_code, iet + num2->imm_flag, aotc->rip, num2->rel,
                       num2->num.local_asm_undef_hash, num2->num.glbl_asm_undef_hash,
                       cc->lex_include_stk->line_num, U8_avail);
    else if (!num2->imm_flag && !(lo <= num2->num.i && num2->num.i <= hi) && !vague) {
      if (!lint_on) LexExcept(cc, (U8 *)"Branch out of range at ");
      lint_at(ins_at, 902, "This jump goes too far for an I%ld", (long)n * 8);
    }
    U32 sym = num2->num.abs_cnts.externs;
    if (num2->imm_flag) {
      if (num2->num.abs_cnts.abs_addres & 1) aot_abs_add(aotc, aat, 0);
      else if (obj_on && !undef && (sym || obj_is_address(num2->num.i))) aot_abs_add(aotc, aat | AAT_NOTE, sym);
    } else {
      if (num2->num.abs_cnts.c_addres & 1) aot_abs_add(aotc, aat + 1, sym);   /* AAT_SUB_ */
    }
    aot_store(cc, num2->num.i, n);
    if (n > 1 && U8_avail && !undef && !num2->imm_flag && -124 <= num2->num.i && num2->num.i <= 123 && !vague) {
      if (lint_on) lint_at(ins_at, 903, "The jump is short enough for I8");
      else LexWarn(cc, (U8 *)"could use I8 displacement at ");
      return FALSE;
    }
  }
  return TRUE;
}

/* ------------------------------------------------------------ instructions */

static const U8 asm_seg_prefixes[6] = {0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65};

/* The forms of an opcode (CHashOpcode.ins runs past its declared [1]). */
static inline CInst *op_ins(CHashOpcode *o, I64 i) {
  return (CInst *)((U8 *)o + offsetof(CHashOpcode, ins)) + i;
}

/* Fill in the r/m operand a (ModrM, SIB, displacement) of cur. */
static void asm_rm(CAOTCtrl *aotc, CAsmIns *cur, CAsmArg *a, Bool two_args) {
  Bool ModrM_complete = FALSE;
  if (!two_args && a->imm_or_off_present && a->indirect && a->reg1 == REG_NONE) {
    cur->ModrM = cur->ModrM + 5;
    memcpy(&cur->disp.num, &a->num, sizeof(CAsmNum));
    cur->disp.U8_cnt = 4;
    if (aotc->seg_size == 64) cur->disp.imm_flag = FALSE;
    return;
  }
  if (a->reg2 == REG_NONE && a->scale == 1) {
    if (two_args ? a->reg1 != REG_NONE : TRUE) {
      cur->ModrM |= a->reg1 & 7;
      if ((a->reg1 & 15) > 7) cur->REX |= 1;
      if (a->reg1 >= 20) cur->has_REX = TRUE;   /* RSPu8,RBPu8,RSIu8,RDIu8 */
    }
  } else {
    cur->ModrM |= 4;
    cur->has_SIB = TRUE;
    if (a->scale == 1)
      cur->SIB = 0;
    else if (a->scale == 2)
      cur->SIB = 0x40;
    else if (a->scale == 4)
      cur->SIB = 0x80;
    else if (a->scale == 8)
      cur->SIB = 0xC0;
    if (a->reg2 == REG_NONE) {
      ModrM_complete = TRUE;
      cur->SIB |= ((a->reg1 & 7) << 3) + REG_RBP;
      if ((a->reg1 & 15) > 7) cur->REX |= 2;
      if (a->reg1 >= 20) cur->has_REX = TRUE;
      memcpy(&cur->disp.num, &a->num, sizeof(CAsmNum));
      cur->disp.U8_cnt = 4;
    } else {
      cur->SIB |= ((a->reg1 & 7) << 3) + (a->reg2 & 7);
      if ((a->reg1 & 15) > 7) cur->REX |= 2;
      if (a->reg1 >= 20) cur->has_REX = TRUE;
      if ((a->reg2 & 15) > 7) cur->REX |= 1;
      if (a->reg2 >= 20) cur->has_REX = TRUE;
      if ((a->reg2 & 7) == REG_RBP && !a->imm_or_off_present && a->indirect) {
        cur->ModrM |= 0x40;
        cur->disp.U8_cnt = 1;
        ModrM_complete = TRUE;
      }
    }
  }
  if (!ModrM_complete) {
    if (two_args && a->imm_or_off_present && a->indirect && a->reg1 == REG_NONE) {
      cur->ModrM = (cur->ModrM & 0xF8) + 5;
      memcpy(&cur->disp.num, &a->num, sizeof(CAsmNum));
      cur->disp.U8_cnt = 4;
      if (aotc->seg_size == 64) cur->disp.imm_flag = FALSE;
    } else if (a->imm_or_off_present) {
      memcpy(&cur->disp.num, &a->num, sizeof(CAsmNum));
      if (!cur->disp.num.machine_code && I8_MIN <= cur->disp.num.i && cur->disp.num.i <= I8_MAX) {
        cur->ModrM |= 0x40;
        cur->disp.U8_cnt = 1;
      } else if (aotc->seg_size == 16) {
        cur->ModrM |= 0x80;
        cur->disp.U8_cnt = 2;
      } else {
        cur->ModrM |= 0x80;
        cur->disp.U8_cnt = 4;
      }
    } else if (!a->indirect) {
      cur->has_addr_prefix = FALSE;
      cur->ModrM |= 0xC0;
    } else if ((a->reg1 & 7) == REG_RBP) {
      cur->ModrM |= 0x40;
      cur->disp.U8_cnt = 1;
    }
  }
}

static Bool rex_needed(CAOTCtrl *aotc, CAsmIns *c, CInst *tmpins, CAsmArg *tmpa1, CAsmArg *tmpa2) {
  return aotc->seg_size == 64 && (c->REX & 0x40) == 0x40 && (c->REX != 0x40 || c->has_REX) &&
         (c->REX & 7 || !(tmpins->flags & IEF_REX_ONLY_R8_R15 ||
                          (tmpins->flags & IEF_REX_XOR_LIKE && tmpa1->reg1 == tmpa2->reg1 && (c->ModrM & 0xC0) == 0xC0)));
}

/* ------------------------------------------------------------ FS: and GS:
 *
 * FS:[x] and GS:[x] are in the CTask and the CCPU: Fs and Gs.  In a Linux
 * process FS belongs to the C library, and Fs and Gs are variables at
 * tls_off_task and tls_off_cpu from there.  So the address is calculated in
 * a register that the instruction doesn't use.  All registers and flags are
 * then as in TempleOS. */

#define AAT_FS 0x40                /* CAOTAbsAddr.type: tls_off_task, for tos build */
#define AAT_GS 0x41                /* tls_off_cpu */

static void asm_bytes(CCmpCtrl *cc, I64 n, const U8 *b) {
  for (I64 i = 0; i < n; i++) AOTStoreCodeU8(cc, b[i]);
}
#define ASM(...) asm_bytes(cc, sizeof((U8[]){__VA_ARGS__}), (U8[]){__VA_ARGS__})

static __thread struct { CAOTCtrl *aotc; I64 rip; } lock_ins;    /* a LOCK ends there */

static Bool has_seg(CAsmArg *a) { return a->seg != REG_NONE && !a->just_seg; }

/* The address of operand a of the instruction ins, which has the segment
 * seg, gets into a register that is saved before.  Returns which. */
__attribute__((noreturn)) static void no_inst(CCmpCtrl *cc) {
  if (!lint_on) LexExcept(cc, (U8 *)"Invalid inst at ");
  lint_at(ins_at, 902, "The instruction doesn't exist with these operands");
  throw_ex(CH8("Compiler"), TRUE);
}

static int asm_seg_addr(CCmpCtrl *cc, CAsmArg *a, CAsmArg *other, I64 seg) {
  static const U8 any[] = {REG_RSI, REG_RDI, REG_RBX, REG_R8};
  CAOTCtrl *aotc = cc->aotc;
  const int base = a->reg2 == REG_NONE ? -1 : a->reg2 & 15;
  const int index = a->reg1 == REG_NONE || (a->reg1 & 15) == REG_RSP ? -1 : a->reg1 & 15;
  U32 used = 0;
  if (base >= 0) used |= 1U << base;
  if (index >= 0) used |= 1U << index;
  if (other && other->reg1 != REG_NONE && !other->just_seg) {
    const Bool high = other->reg1_type == REGT_R8 && 4 <= other->reg1 && other->reg1 < 8;      /* AH CH DH BH */
    const int r = high ? other->reg1 & 3 : other->reg1 & 15;
    used |= 1U << r;
    if (r == REG_RSP) used = ~0U;                     /* not its value before the PUSH */
    if (high) used |= 1U << REG_R8;                   /* there is no such instruction */
  }
  int s = -1;
  for (size_t i = 0; i < ARRAY_LEN(any) && s < 0; i++)
    if (!(used >> any[i] & 1)) s = any[i];
  if (s < 0) no_inst(cc);
  const U8 hi = s >> 3, lo = s & 7;

  if (hi) ASM(0x41);
  ASM(0x50 | lo);                                 /* push s */
  ASM(0x64, 0x48 | hi << 2, 0x8B, lo << 3 | 4, 0x25);    /* mov s,fs:[off] */
  if (obj_on) aot_abs_add(aotc, seg == 4 ? AAT_FS : AAT_GS, 0);
  aot_store(cc, (U64)(I64)(seg == 4 ? tls_off_task : tls_off_cpu), 4);
  if (base == REG_RSP) ASM(0x48 | hi << 2 | hi << 1, 0x8D, 0x44 | lo << 3, lo << 3 | REG_RSP, 8);        /* lea s,[rsp+s+8] */
  else if (base >= 0) ASM(0x48 | hi << 2 | (base >> 3) << 1 | hi, 0x8D, 0x44 | lo << 3, (base & 7) << 3 | lo, 0);   /* lea s,[s+base] */
  ASM(0x48 | hi << 2 | (index > 7) << 1 | hi, 0x8D, 0x84 | lo << 3,                              /* lea s,[s+index*scale+x] */
      (index < 0 || !a->scale ? 0 : (__builtin_ctzll(a->scale) & 3) << 6) | (index < 0 ? REG_RSP : index & 7) << 3 | lo);
  CAsmNum2 n;                                     /* (a union: no initializer) */
  memset(&n, 0, sizeof n);
  n.num = a->num;
  n.U8_cnt = 4;
  n.imm_flag = TRUE;
  AsmStoreNum(cc, &n, 1, FALSE);
  return s;
}

/* PUSH FS:[x], POP FS:[x]; s has the address and was pushed. */
static Bool asm_seg_stack(CCmpCtrl *cc, CAsmIns *ins, int s) {
  const U8 op = (U8)ins->last_opcode_U8, sub = ins->ModrM >> 3 & 7, hi = s >> 3, lo = s & 7;
  if (ins->tmpins->opcode_cnt != 1 || (op != 0x8F && (op != 0xFF || sub < 2))) return FALSE;
  if (ins->has_operand_prefix || (op == 0xFF && sub != 6)) no_inst(cc);       /* CALL, JMP */
  if (op == 0xFF) {
    ASM(0x48 | hi << 2 | hi, 0x8B, lo << 3 | lo);            /* mov s,[s] */
    ASM(0x48 | hi << 2, 0x87, lo << 3 | REG_RSP, 0x24);          /* xchg [rsp],s */
    return TRUE;
  }
  ASM(0xFF, 0x74, 0x24, 0x08);                               /* push [rsp+8] */
  if (hi) ASM(0x41);
  ASM(0x8F, lo);                                             /* pop [s] */
  if (hi) ASM(0x41);
  ASM(0x58 | lo);                                            /* pop s */
  ASM(0x48, 0x8D, 0x64, 0x24, 0x08);                         /* lea rsp,[rsp+8] */
  return TRUE;
}

static void no_size(CCmpCtrl *cc) {
  if (lint_on) lint_at(ins_at, 903, "This could be of more than one size: write U8, U16, U32 or U64 before the operand");
  else PrintWarnC((U8 *)"no size specified at %s,%04d\n", (I64)cc->lex_include_stk->full_name, cc->lex_include_stk->line_num - 1, 0);
}

static Bool PrsAsmInst(CCmpCtrl *cc, CHashOpcode *tmpo, I64 argcnt) {
  CAOTCtrl *aotc = cc->aotc;
  I64 arg1, arg2, om, arg1mask, arg2mask;
  CAsmArg *tmpa1 = &aotc->arg1, *tmpa2 = &aotc->arg2;
  Bool U8_avail = FALSE, found_second_possible = FALSE;
  CInst *tmpins;
  CAsmIns cur, best;

  memset(&cur, 0, sizeof cur);
  memset(&best, 0, sizeof best);
  best.U8_cnt = 255;
  arg1mask = argcnt > 0 ? AsmMakeArgMask(cc, &aotc->arg1) : 1;
  arg2mask = argcnt > 1 ? AsmMakeArgMask(cc, &aotc->arg2) : 1;
  for (I64 i = 0; i < tmpo->inst_entry_cnt; i++) {
    tmpins = op_ins(tmpo, i);
    if (tmpins->arg1 == ARGT_REL8 || tmpins->arg2 == ARGT_REL8) U8_avail = TRUE;
    if (!((arg1mask >> tmpins->arg1) & 1) || !((arg2mask >> tmpins->arg2) & 1) ||
        (tmpins->flags & IEF_NOT_IN_64_BIT && aotc->seg_size == 64))
      continue;
    memset(&cur, 0, sizeof cur);
    cur.tmpins = tmpins;
    cur.is_dft = (tmpins->flags & IEF_DFT) != 0;
    if (aotc->seg_size == 64) cur.REX = tmpins->flags & IEF_48_REX ? 0x48 : 0x40;
    cur.disp.imm_flag = TRUE;
    cur.imm.imm_flag = TRUE;
    om = tmpins->opcode_modifier;
    arg1 = tmpins->arg1;
    arg2 = tmpins->arg2;
    tmpa1 = &aotc->arg1;
    tmpa2 = &aotc->arg2;
    cur.last_opcode_U8 = tmpins->opcode[tmpins->opcode_cnt - 1];

    if (tmpins->slash_val < 8) {
      cur.ModrM |= tmpins->slash_val << 3;
      cur.has_ModrM = TRUE;
    }
    if ((aotc->seg_size == 16 && tmpins->flags & IEF_OP_SIZE32) ||
        (aotc->seg_size != 16 && tmpins->flags & IEF_OP_SIZE16))
      cur.has_operand_prefix = TRUE;

    if (om == OM_IB)
      cur.imm.U8_cnt = 1;
    else if (om == OM_IW)
      cur.imm.U8_cnt = 2;
    else if (om == OM_ID)
      cur.imm.U8_cnt = 4;
    if (om == OM_CB) {
      cur.imm.U8_cnt = 1;
      cur.imm.imm_flag = FALSE;
    } else if (om == OM_CW) {
      cur.imm.U8_cnt = 2;
      cur.imm.imm_flag = FALSE;
    } else if (om == OM_CD) {
      cur.imm.U8_cnt = 4;
      cur.imm.imm_flag = FALSE;
    }

    if (argcnt == 1) {
      if (best.U8_cnt != 255 && !found_second_possible && !best.is_dft) {
        found_second_possible = TRUE;
        if (!aotc->arg1.size) no_size(cc);
      }
      if (tmpins->flags & IEF_PLUS_OPCODE) {
        if (tmpins->slash_val == SV_R_REG) {
          cur.last_opcode_U8 |= tmpa1->reg1 & 7;
          if ((tmpa1->reg1 & 15) > 7) cur.REX |= 1;
          if (tmpa1->reg1 >= 20) cur.has_REX = TRUE;
        } else if (tmpa1->reg1_type == REGT_FSTK)   /* SV_I_REG */
          cur.last_opcode_U8 += tmpa1->reg1;
      }
      if (arg1 == ARGT_R64 || arg1 == ARGT_RM64 || arg1 == ARGT_M64) cur.REX |= 8;
      if ((ARGT_RM8 <= arg1 && arg1 <= ARGT_RM64) || (ARGT_M8 <= arg1 && arg1 <= ARGT_M64)) {
        if (aotc->seg_size == 16) cur.has_addr_prefix = TRUE;
        cur.has_ModrM = TRUE;
        asm_rm(aotc, &cur, tmpa1, FALSE);
      } else if ((ARGT_REL8 <= arg1 && arg1 <= ARGT_REL32) || (ARGT_IMM8 <= arg1 && arg1 <= ARGT_IMM64) ||
                 (ARGT_UIMM8 <= arg1 && arg1 <= ARGT_UIMM64)) {
        if (arg1 == ARGT_IMM64 || arg2 == ARGT_UIMM64) cur.REX |= 8;
        memcpy(&cur.imm.num, &tmpa1->num, sizeof(CAsmNum));
      }
    } else if (argcnt == 2) {
      if (best.U8_cnt != 255 && !found_second_possible && !best.is_dft) {
        found_second_possible = TRUE;
        if (!aotc->arg1.size && !aotc->arg2.size) no_size(cc);
      }
      if (tmpins->flags & IEF_PLUS_OPCODE) {
        if (tmpins->slash_val == SV_R_REG) {
          if (ARGT_AL <= arg1 && arg1 <= ARGT_RAX) {
            cur.last_opcode_U8 |= tmpa2->reg1 & 7;
            if ((tmpa2->reg1 & 15) > 7) cur.REX |= 1;
            if (tmpa2->reg1 >= 20) cur.has_REX = TRUE;
          } else {
            cur.last_opcode_U8 |= tmpa1->reg1 & 7;
            if ((tmpa1->reg1 & 15) > 7) cur.REX |= 1;
            if (tmpa1->reg1 >= 20) cur.has_REX = TRUE;
          }
        } else {   /* SV_I_REG */
          if (tmpa1->reg1_type == REGT_FSTK) cur.last_opcode_U8 |= tmpa1->reg1;
          if (tmpa2->reg1_type == REGT_FSTK) cur.last_opcode_U8 |= tmpa2->reg1;
        }
      }
      if (arg1 == ARGT_RM64 || arg2 == ARGT_RM64 || arg1 == ARGT_M64 || arg2 == ARGT_M64 ||
          arg1 == ARGT_R64 || arg2 == ARGT_R64)
        cur.REX |= 8;
      if ((ARGT_RM8 <= arg1 && arg1 <= ARGT_RM64) || (ARGT_RM8 <= arg2 && arg2 <= ARGT_RM64) ||
          (ARGT_M8 <= arg1 && arg1 <= ARGT_M64) || (ARGT_M8 <= arg2 && arg2 <= ARGT_M64)) {
        if (aotc->seg_size == 16) cur.has_addr_prefix = TRUE;
        cur.has_ModrM = TRUE;
        if ((ARGT_RM8 <= arg2 && arg2 <= ARGT_RM64) || (ARGT_M8 <= arg2 && arg2 <= ARGT_M64)) {
          tmpa1 = &aotc->arg2;
          tmpa2 = &aotc->arg1;
        }
        if (tmpins->slash_val == SV_R_REG) {
          if (tmpa2->just_seg)
            cur.ModrM |= tmpa2->seg << 3;
          else if (tmpa2->reg1 == REG_NONE) {
            cur.ModrM |= (tmpa1->reg1 & 7) << 3;
            if ((tmpa1->reg1 & 15) > 7) cur.REX |= 4;
            if (tmpa1->reg1 >= 20) cur.has_REX = TRUE;
          } else {
            cur.ModrM |= (tmpa2->reg1 & 7) << 3;
            if ((tmpa2->reg1 & 15) > 7) cur.REX |= 4;
            if (tmpa2->reg1 >= 20) cur.has_REX = TRUE;
          }
        }
        asm_rm(aotc, &cur, tmpa1, TRUE);
      } else if (ARGT_MOFFS8 <= arg1 && arg1 <= ARGT_MOFFS64) {
        memcpy(&cur.disp.num, &tmpa1->num, sizeof(CAsmNum));
        cur.disp.U8_cnt = aotc->seg_size == 16 ? 2 : 4;
        cur.has_addr_prefix = FALSE;
      } else if (ARGT_MOFFS8 <= arg2 && arg2 <= ARGT_MOFFS64) {
        memcpy(&cur.disp.num, &tmpa2->num, sizeof(CAsmNum));
        cur.disp.U8_cnt = aotc->seg_size == 16 ? 2 : 4;
        cur.has_addr_prefix = FALSE;
      } else if ((ARGT_IMM8 <= arg1 && arg1 <= ARGT_IMM64) || (ARGT_UIMM8 <= arg1 && arg1 <= ARGT_UIMM64)) {
        memcpy(&cur.imm.num, &tmpa1->num, sizeof(CAsmNum));
        if (arg1 == ARGT_IMM8 || arg1 == ARGT_UIMM8)
          cur.imm.U8_cnt = 1;
        else if (arg1 == ARGT_IMM16 || arg1 == ARGT_UIMM16)
          cur.imm.U8_cnt = 2;
        else if (arg1 == ARGT_IMM32 || arg1 == ARGT_UIMM32)
          cur.imm.U8_cnt = 4;
        else {
          cur.imm.U8_cnt = 8;
          cur.REX |= 8;
        }
      }
      if ((ARGT_IMM8 <= arg2 && arg2 <= ARGT_IMM64) || (ARGT_UIMM8 <= arg2 && arg2 <= ARGT_UIMM64)) {
        memcpy(&cur.imm.num, &tmpa2->num, sizeof(CAsmNum));
        if (arg2 == ARGT_IMM8 || arg2 == ARGT_UIMM8)
          cur.imm.U8_cnt = 1;
        else if (arg2 == ARGT_IMM16 || arg2 == ARGT_UIMM16)
          cur.imm.U8_cnt = 2;
        else if (arg2 == ARGT_IMM32 || arg2 == ARGT_UIMM32) {
          cur.imm.U8_cnt = 4;
          if (tmpins->flags & IEF_REX_ONLY_R8_R15 && arg2 == ARGT_UIMM32) cur.REX &= ~8;
        } else {
          cur.imm.U8_cnt = 8;
          cur.REX |= 8;
        }
      }
    }
    cur.U8_cnt = tmpins->opcode_cnt + cur.disp.U8_cnt + cur.imm.U8_cnt;
    if (cur.has_ModrM) cur.U8_cnt++;
    if (cur.has_SIB) cur.U8_cnt++;
    if (rex_needed(aotc, &cur, tmpins, tmpa1, tmpa2)) cur.U8_cnt++;
    if (cur.U8_cnt < best.U8_cnt &&
        !(tmpins->flags & IEF_DONT_SWITCH_MODES && (cur.has_addr_prefix || cur.has_operand_prefix)))
      memcpy(&best, &cur, sizeof(CAsmIns));
  }
  if (best.U8_cnt < 255) {
    tmpins = best.tmpins;
    if (tmpins->opcode_cnt == 1 && !tmpins->arg1) {
      switch (tmpins->opcode[0]) {
        case 0xF4:   /* HLT */
          AOTStoreCodeU8(cc, 0xF3);
          AOTStoreCodeU8(cc, 0x90);
          return TRUE;
      }
    }
    CAsmArg *a = argcnt > 1 && has_seg(&aotc->arg2) ? &aotc->arg2 : argcnt > 0 && has_seg(&aotc->arg1) ? &aotc->arg1 : NULL;
    int via = -1;
    if (a && (a->seg == 4 || a->seg == 5) && aotc->seg_size == 64 && best.has_ModrM && !(lint_on && MODULE(cc))) {
      const Bool lock = lock_ins.aotc == aotc && lock_ins.rip == aotc->rip;
      if (lock) aot_store_at(cc, aotc->rip - 1, OC_NOP, 1);
      via = asm_seg_addr(cc, a, argcnt < 2 ? NULL : a == &aotc->arg1 ? &aotc->arg2 : &aotc->arg1, a->seg);
      if (asm_seg_stack(cc, &best, via)) return TRUE;
      best.REX = (best.REX & ~3) | via >> 3;
      best.ModrM = (best.ModrM & 0x38) | (via & 7);
      best.has_SIB = best.has_addr_prefix = FALSE;
      best.disp.U8_cnt = 0;
      if (lock) AOTStoreCodeU8(cc, 0xF0);
    } else if (a)
      AOTStoreCodeU8(cc, asm_seg_prefixes[a->seg]);
    if (best.has_operand_prefix) AOTStoreCodeU8(cc, OC_OP_SIZE_PREFIX);
    if (best.has_addr_prefix || (aotc->seg_size == 16 && cur.has_SIB)) AOTStoreCodeU8(cc, OC_ADDR_SIZE_PREFIX);
    if (rex_needed(aotc, &best, tmpins, tmpa1, tmpa2)) AOTStoreCodeU8(cc, (U8)best.REX);
    for (I64 j = 0; j < tmpins->opcode_cnt - 1; j++) AOTStoreCodeU8(cc, tmpins->opcode[j]);
    AOTStoreCodeU8(cc, (U8)best.last_opcode_U8);
    if (best.has_ModrM) AOTStoreCodeU8(cc, (U8)best.ModrM);
    if (best.has_SIB) AOTStoreCodeU8(cc, (U8)best.SIB);
    if (best.disp.U8_cnt) {
      best.disp.rel = aotc->rip + best.disp.U8_cnt + best.imm.U8_cnt;
      if (!AsmStoreNum(cc, &best.disp, 1, U8_avail)) return FALSE;
    }
    if (best.imm.U8_cnt) {
      best.imm.rel = aotc->rip + best.imm.U8_cnt;
      if (!AsmStoreNum(cc, &best.imm, 1, U8_avail)) return FALSE;
    }
    if (tmpins->flags & IEF_ENDING_ZERO) AOTStoreCodeU8(cc, 0);   /* ENTER */
    if (via >= 0) {                                               /* pop it */
      if (via > 7) AOTStoreCodeU8(cc, 0x41);
      AOTStoreCodeU8(cc, 0x58 | (via & 7));
    }
    if (best.last_opcode_U8 == 0xF0 && tmpins->opcode_cnt == 1) {
      lock_ins.aotc = aotc;
      lock_ins.rip = aotc->rip;
    }
    return TRUE;
  }
  no_inst(cc);
}

/* DU8 DU16 DU32 DU64 */
static void PrsAsmDefine(CCmpCtrl *cc, I64 U8_cnt) {
  CAsmNum2 num2;
  memset(&num2, 0, sizeof num2);
  num2.U8_cnt = U8_cnt;
  while (cc->token && cc->token != ';') {
    num2.num.local_asm_undef_hash = NULL;
    num2.num.glbl_asm_undef_hash = NULL;
    if (cc->token == TK_STR) {
      aot_store_bytes(cc, cc->cur_str, cc->cur_str_len - 1);
      Lex(cc);   /* skip string */
    } else {
      Bool is_dup = FALSE;
      I64 i = 0, dup_val = 0;
      num2.num.machine_code = asm_exp2bin(cc);
      if (cc->flags & CCF_UNRESOLVED) {
        if (cc->flags & CCF_LOCAL)
          num2.num.local_asm_undef_hash = cc->asm_undef_hash;
        else
          num2.num.glbl_asm_undef_hash = cc->asm_undef_hash;
        cc->asm_undef_hash = NULL;
      } else {
        i = asm_value(cc, num2.num.machine_code);
        num2.num.machine_code = NULL;
      }
      if (cc->token == TK_IDENT && cc->hash_entry && cc->hash_entry->type & HTT_ASM_KEYWORD &&
          cc->hash_entry->user_data0 == AKW_DUP) {
        is_dup = TRUE;
        if (Lex(cc) != '(') LexExcept(cc, (U8 *)"Expecting '(' at ");
        Lex(cc);   /* skip ( */
        dup_val = AsmLexExpression(cc);   /* its abs_cnts count, as TempleOS */
        if (cc->token != ')') LexExcept(cc, (U8 *)"Expecting ')' at ");
        Lex(cc);   /* skip ) */
      }
      num2.rel = 0;
      num2.imm_flag = TRUE;
      num2.num.abs_cnts = cc->abs_cnts;
      if (is_dup) {
        if (num2.num.local_asm_undef_hash || num2.num.glbl_asm_undef_hash)
          LexExcept(cc, (U8 *)"Undefined DUP cnt at ");
        num2.num.i = dup_val;
        AsmStoreNum(cc, &num2, i, FALSE);
      } else {
        num2.num.i = i;
        AsmStoreNum(cc, &num2, 1, FALSE);
      }
    }
    if (cc->token == ',') Lex(cc);
  }
  if (cc->token != ';') LexExcept(cc, (U8 *)"Missing ';' at");
  Lex(cc);
}

static void PrsBinFile(CCmpCtrl *cc) {
  I64 size = 0;
  if (cc->token != TK_STR) LexExcept(cc, (U8 *)"Expecting string at ");
  U8 *st = ExtDft(cc->cur_str, (U8 *)"BIN");
  U8 *buf = FileRead(st, &size, NULL);
  if (lint_on && !buf) lint(204, "There is no file \"%s\"", st);
  Free(st);
  aot_store_bytes(cc, buf, size);
  Free(buf);
  if (Lex(cc) != ';') LexExcept(cc, (U8 *)"Missing ';' at");
  Lex(cc);
}

/* Where a block finds the names it uses, and where its :: labels go. */
static CHashTable *asm_names(CCmpCtrl *cc) { return MODULE(cc) ? cc->htc.glbl_hash_table : Fs->hash_table; }

/* ------------------------------------------------------------ resolving (AsmResolve.HC) */

static LintPos ref_at(CAsmUnresolvedRef *u) { return ((LintOp *)u->machine_code)->at; }

static void AsmResolve(CCmpCtrl *cc, CAsmUnresolvedRef *tmpu, U8 *label, Bool undefined) {
  I64 res = lint_on ? ((LintOp *)tmpu->machine_code)->v + tmpu->asm_undef_hash->hash->val : hc_call_code(tmpu->machine_code);
  if (lint_on && tmpu->asm_undef_hash->next) return;       /* two labels */
  if (undefined) {
    for (CAsmUndefHash *tmpauh = tmpu->asm_undef_hash; tmpauh; tmpauh = tmpauh->next)
      if (tmpauh->hash->type & HTF_UNRESOLVED) {
        CAOTImportExport *tmpie = CAlloc(sizeof(CAOTImportExport), NULL);
        tmpie->next = tmpauh->hash->ie_lst;
        tmpauh->hash->ie_lst = tmpie;
        tmpie->rip = tmpu->rip;
        tmpie->aot = cc->aot;
        tmpie->type = (U8)tmpu->type;
      }
  } else if (!(tmpu->type & IEF_IMM_NOT_REL)) {
    if (lint_on && !lint_asm_exact()) return;
    res -= tmpu->rel_rip;
    if ((tmpu->type == IET_REL_I8 && !(I8_MIN <= res && res <= I8_MAX)) ||
        (tmpu->type == IET_REL_I16 && !(I16_MIN <= res && res <= I16_MAX))) {
      if (lint_on) {
        lint_at(ref_at(tmpu), 902, "'%s' is too far away for this jump", label ? (char *)label : "");
        return;
      }
      PrintErr((U8 *)"Branch out of range at line:%04d %s\n", tmpu->line_num, label ? label : (U8 *)"");
      LexExcept(cc, NULL);
    }
    const Bool shorter = tmpu->U8_avail && tmpu->type > IET_IMM_U8 && -124 <= res && res <= 123;
    if (shorter && lint_on) lint_at(ref_at(tmpu), 903, "The jump to '%s' is short enough for I8", label ? (char *)label : "");
    else if (shorter)
      PrintWarnC((U8 *)"could use I8 displacement at line:%04d %s %s\n", tmpu->line_num,
                 (I64)(cc->aotc->last_label ? cc->aotc->last_label : (U8 *)""), (I64)(label ? label : (U8 *)""));
  }
  I64 n = tmpu->type >= IET_REL_I64 ? 8 : tmpu->type >= IET_REL_I32 ? 4 : tmpu->type >= IET_REL_I16 ? 2 : 1;
  aot_store_at(cc, tmpu->rip, res, n);
}

static void AOTLocalsResolve(CCmpCtrl *cc) {
  CAOTCtrl *aotc = cc->aotc;
  CAsmUnresolvedRef *tmpu = aotc->local_unresolved, *tmpu1;
  U8 *label = NULL;
  while (tmpu) {
    tmpu1 = tmpu->next;
    for (CAsmUndefHash *tmpauh = tmpu->asm_undef_hash; tmpauh; tmpauh = tmpauh->next) {
      if (tmpauh->hash->type & HTF_UNRESOLVED && lint_on)
        lint_no_label(ref_at(tmpu), tmpauh->hash->str, "There is no label '%s' before the next label with ::");
      else if (tmpauh->hash->type & HTF_UNRESOLVED) {
        PrintErr((U8 *)"Undefined sym at line:%04d %s %s\n", tmpu->line_num,
                 aotc->last_label ? aotc->last_label : (U8 *)"", tmpauh->hash->str);
        LexExcept(cc, NULL);
      }
      label = tmpauh->hash->str;
    }
    AsmResolve(cc, tmpu, label, FALSE);
    Free(tmpu->machine_code);
    undef_lst_del(tmpu->asm_undef_hash);
    Free(tmpu);
    aotc->local_unresolved = tmpu = tmpu1;
  }
  CHashTable *old = cc->htc.local_hash_table, *t = HashTableNew(16, NULL);
  t->next = cc->htc.glbl_hash_table;
  cc->htc.hash_table_lst = cc->htc.local_hash_table = t;
  HashTableDel(old);
}

static void AOTGlblsResolve(Prs *p, CCmpCtrl *cc, CAOT *tmpaot) {
  CAOTCtrl *aotc = cc->aotc;
  CAsmUnresolvedRef *tmpu = aotc->glbl_unresolved, *tmpu1;
  while (tmpu) {
    U8 *label = NULL;
    Bool undefined = FALSE;
    tmpu1 = tmpu->next;
    for (CAsmUndefHash *tmpauh = tmpu->asm_undef_hash; tmpauh; tmpauh = tmpauh->next) {
      CHashExport *tmpex = tmpauh->hash;
      if (tmpex->type & HTF_UNRESOLVED) {
        CHashFun *tmpf;
        if (tmpex->type & HTT_EXPORT_SYS_SYM && !(tmpex->type & HTF_IMPORT) &&
            (tmpf = (CHashFun *)HashFind(tmpex->str, cc->htc.hash_table_lst, HTT_FUN, 1)) &&
            !Bt(&tmpf->flags, Cf_EXTERN)) {
          tmpex->val = (I64)tmpf->exe_addr;
          tmpex->type &= ~HTF_UNRESOLVED;
          label = tmpex->str;
        } else {
          if (!(tmpex->type & HTF_IMPORT)) {
            if (cc->htc.local_var_lst) {   /* a goto label of the function */
              tmpex->type |= HTF_GOTO_LABEL;
              tmpex->use_cnt++;
              if (lint_on) lint_asm_goto(p, tmpex->str, ref_at(tmpu));
            } else if (lint_on && MODULE(cc))
              lint_asm_later(tmpex, ref_at(tmpu));
            else if (lint_on)
              lint_no_label(ref_at(tmpu), tmpex->str, "'%s' is not defined");
            else {
              PrintErr((U8 *)"Undefined sym at line:%04d %s\n", tmpu->line_num, tmpex->str);
              LexExcept(cc, NULL);
            }
          } else if (lint_on) {
            if (undefined) lint_at(ref_at(tmpu), 902, "An operand can have one import");
            else if (!MODULE(cc) && !HashFind(tmpex->str, asm_names(cc), HTG_ALL - HTT_IMPORT_SYS_SYM, 1))
              lint_no_label(ref_at(tmpu), tmpex->str, "'%s' is imported, but nothing has defined it");
          } else if (undefined) {
            PrintErr((U8 *)"Two imports in same expression not allowed at line:%04d %s\n", tmpu->line_num,
                     tmpex->str);
            LexExcept(cc, NULL);
          }
          undefined = TRUE;
        }
      } else
        label = tmpex->str;
    }
    AsmResolve(cc, tmpu, label, undefined);
    Free(tmpu->machine_code);
    undef_lst_del(tmpu->asm_undef_hash);
    Free(tmpu->str);
    Free(tmpu);
    aotc->glbl_unresolved = tmpu = tmpu1;
  }

  CHashTable *t = cc->htc.glbl_hash_table;
  if (lint_on && MODULE(cc)) return;            /* they are where they belong */
  for (I64 i = 0; i <= t->mask; i++)
    for (CHashExport *tmpex = (CHashExport *)t->body[i]; tmpex; tmpex = (CHashExport *)tmpex->next) {
      if (tmpex->type & (HTF_IMPORT | HTF_GOTO_LABEL)) {
        CAOTImportExport *tmpie;
        if (tmpex->use_cnt && (tmpie = tmpex->ie_lst)) {
          if (tmpex->type & HTF_GOTO_LABEL) tmpie->flags |= IEF_GOTO_LABEL;
          tmpie->str = StrNew(tmpex->import_name ? tmpex->import_name : tmpex->str, NULL);
          do {
            CAOTImportExport *tmpie1 = tmpie->next;
            QueIns(tmpie, tmpaot->last_ie);
            tmpie = tmpie1;
          } while (tmpie);
          tmpex->ie_lst = NULL;
        }
      } else if (tmpex->type & HTF_EXPORT) {
        if (tmpex->type & HTF_UNRESOLVED && !lint_on) {
          PrintErr((U8 *)"Undefined sym at %s\n", tmpex->str);
          LexExcept(cc, NULL);
        }
        CAOTImportExport *tmpie = CAlloc(sizeof(CAOTImportExport), NULL);
        tmpie->type = IET_REL32_EXPORT;
        tmpie->rip = tmpex->val;
        tmpie->aot = cc->aot;
        if (tmpex->type & HTF_IMM) tmpie->type++;
        tmpie->str = StrNew(tmpex->str, NULL);
        tmpie->src_link = tmpex->src_link ? StrNew(tmpex->src_link, NULL) : NULL;
        QueIns(tmpie, tmpaot->last_ie);
      }
    }
}

/* ------------------------------------------------------------ blocks */

static void asm_label_goto(Prs *p, CCmpCtrl *cc, U8 *name) {
  /* An asm label in a function is a goto label too. */
  GotoLbl *g = goto_find(p, name);
  if (!g)
    g = goto_new(p, StrNew(name, NULL));
  else if (g->defined)
    LexExcept(cc, (U8 *)"Duplicate goto label at ");
  g->defined = TRUE;
  g->use_cnt++;          /* no warning for an unused asm label */
  if (lint_on) lint_label(g, lint_pos);
  AsmLbl *al = palloc(p, sizeof *al);      /* asm_emit() takes them */
  *al = (AsmLbl){p->asm_lbls, g->l, cc->aotc->rip};
  p->asm_lbls = al;
}

/* A label, an instruction, or a keyword with what belongs to it. */
static void asm_line(Prs *p) {
  CCmpCtrl *cc = p->cc;
  CAOTCtrl *aotc = cc->aotc;
  I64 i, j, k, argcnt;
  CHashOpcode *tmpo;
  CHashExport *tmpex;
  if (lint_on && cc->token == TK_IDENT && lint_same_label(cc, cc->hash_entry)) cc->hash_entry = NULL;
  if (cc->token == TK_IDENT && cc->hash_entry) {
    CHashGeneric *h = cc->hash_entry;
    if (h->type & HTT_ASM_KEYWORD) {
      i = h->user_data0;
      Lex(cc);   /* skip keyword */
      switch (i) {
        case AKW_IMPORT:
          while (cc->token && cc->token != ';') {
            if (cc->token != TK_IDENT) LexExcept(cc, (U8 *)"Expecting identifier at ");
            tmpex = CAlloc(sizeof(CHashExport), NULL);
            tmpex->str = cc->cur_str;
            cc->cur_str = NULL;
            tmpex->type = HTT_EXPORT_SYS_SYM | HTF_UNRESOLVED;
            HashAdd((CHash *)tmpex, cc->htc.glbl_hash_table);
            tmpex->type |= HTF_IMPORT;
            if (Lex(cc) == ',') Lex(cc);   /* skip , */
          }
          if (cc->token != ';') LexExcept(cc, (U8 *)"Missing ';' at");
          Lex(cc);   /* skip ; */
          break;
        case AKW_ORG:
          if (cc->htc.local_var_lst) LexExcept(cc, (U8 *)"ORG not allowed in fun asm blk ");
          if (aotc->org != (I64)INVALID_PTR) LexExcept(cc, (U8 *)"Just one org allowed ");
          if (aotc->rip) LexExcept(cc, (U8 *)"ORG must be at beginning ");
          aotc->org = AsmLexExpression(cc);
          break;
        case AKW_ALIGN:
          if (cc->htc.local_var_lst) LexExcept(cc, (U8 *)"ALIGN not allowed in fun asm blk ");
          i = AsmLexExpression(cc);
          if (!i || (i & (i - 1))) LexExcept(cc, (U8 *)"ALIGN must be power of two at ");
          if (i > 8 && !MODULE(cc)) LexExcept(cc, (U8 *)"In JIT mode, max ALIGN is 8 ");
          j = __builtin_ctzll(i);
          if (j > aotc->max_align_bits) aotc->max_align_bits = j;
          i = (aotc->rip + i - 1) / i * i;
          if (cc->token != ',') LexExcept(cc, (U8 *)"Expecting ',' at ");
          Lex(cc);
          k = AsmLexExpression(cc);
          for (j = aotc->rip; j < i; j++) AOTStoreCodeU8(cc, (U8)k);
          break;
        case AKW_DU8: PrsAsmDefine(cc, 1); break;
        case AKW_DU16: PrsAsmDefine(cc, 2); break;
        case AKW_DU32: PrsAsmDefine(cc, 4); break;
        case AKW_DU64: PrsAsmDefine(cc, 8); break;
        case AKW_BINFILE: PrsBinFile(cc); break;
        case AKW_LIST: aotc->lst = TRUE; break;
        case AKW_NOLIST: aotc->lst = FALSE; break;
        case AKW_USE16: aotc->seg_size = 16; break;
        case AKW_USE32: aotc->seg_size = 32; break;
        case AKW_USE64: aotc->seg_size = 64; break;
        default: LexExcept(cc, (U8 *)"Syntax error at ");
      }
    } else if (h->type & HTT_OPCODE) {
      tmpo = (CHashOpcode *)h;
      if (lint_on) ins_at = lint_pos;
      Lex(cc);   /* skip opcode */
      argcnt = 0;
      CInst *ins0 = op_ins(tmpo, 0);
      if (ins0->arg1) {
        argcnt++;
        PrsAsmArg(cc, &aotc->arg1, ARGT_REL8 <= ins0->arg1 && ins0->arg1 <= ARGT_REL32);
        if (ins0->arg2) {
          argcnt++;
          if (cc->token != ',') LexExcept(cc, (U8 *)"Expecting ',' at ");
          Lex(cc);   /* skip , */
          PrsAsmArg(cc, &aotc->arg2, ARGT_REL8 <= ins0->arg2 && ins0->arg2 <= ARGT_REL32);
        }
      }
      PrsAsmInst(cc, tmpo, argcnt);
    } else if (h->type & HTT_EXPORT_SYS_SYM) {
      tmpex = (CHashExport *)h;
      if (Btr(&tmpex->type, HTf_UNRESOLVED)) {
        if (tmpex->type & HTF_LOCAL) {
          tmpex->val = aotc->rip;
          if (Lex(cc) != ':') LexExcept(cc, (U8 *)"Expecting ':' at ");
          Lex(cc);
        } else {
          if (tmpex->type & HTF_IMPORT) LexExcept(cc, (U8 *)"attempt to define import at ");
          tmpex->val = aotc->rip;
          U8 *next_last_label = tmpex->str;
          if (cc->htc.local_var_lst) asm_label_goto(p, cc, tmpex->str);
          Lex(cc);   /* skip name */
          if (cc->token != ':' && cc->token != TK_DBL_COLON) LexExcept(cc, (U8 *)"Expecting ':' at ");
          if (cc->token == TK_DBL_COLON) {
            tmpex->type |= HTF_EXPORT;
            hash_src_file_set(cc, (CHashSrcSym *)tmpex, 0);
            AOTLocalsResolve(cc);
            aotc->last_label = next_last_label;
          }
          Lex(cc);
        }
      } else if (tmpex->val == aotc->rip) {
        Lex(cc);   /* skip name */
        if (cc->token != ':' && cc->token != TK_DBL_COLON) LexExcept(cc, (U8 *)"Expecting ':' at ");
        Lex(cc);
      } else
        LexExcept(cc, (U8 *)"Redefinition at ");
    } else
      LexExcept(cc, (U8 *)"Syntax error at ");
  } else if (cc->token == TK_IDENT) {   /* a new label */
    tmpex = CAlloc(sizeof(CHashExport), NULL);
    tmpex->str = cc->cur_str;
    cc->cur_str = NULL;
    tmpex->type = HTT_EXPORT_SYS_SYM;
    tmpex->val = aotc->rip;
    if (lint_on) ins_at = lint_pos;
    Lex(cc);   /* skip name */
    if (lint_on && cc->token != ':' && cc->token != TK_DBL_COLON) {
      lint_no_ins(ins_at, tmpex->str);
      HashDel((CHash *)tmpex);
      throw_ex(CH8("Compiler"), TRUE);
    }
    if (cc->token != ':' && cc->token != TK_DBL_COLON) {
      HashDel((CHash *)tmpex);
      LexExcept(cc, (U8 *)"Expecting ':' at ");
    }
    if (tmpex->str[0] == '@' && tmpex->str[1] == '@') {
      if (cc->token == TK_DBL_COLON) LexExcept(cc, (U8 *)"No local glbl exports at ");
      HashAdd((CHash *)tmpex, cc->htc.local_hash_table);
    } else
      HashAdd((CHash *)tmpex, cc->htc.glbl_hash_table);
    if (cc->htc.local_var_lst) asm_label_goto(p, cc, tmpex->str);
    if (cc->token == TK_DBL_COLON) {
      tmpex->type |= HTF_EXPORT;
      hash_src_file_set(cc, (CHashSrcSym *)tmpex, 0);
      AOTLocalsResolve(cc);
      aotc->last_label = tmpex->str;
    }
    Lex(cc);
  } else if (cc->token == ';')
    Lex(cc);
  else
    LexExcept(cc, (U8 *)"Syntax error at ");
}

static void PrsAsmBlk(Prs *p, I64 cmp_flags) {
  CCmpCtrl *cc = p->cc;
  const I64 old_flags = cc->flags & CCF_ASM_EXPRESSIONS;
  cc->aotc->seg_size = 64;
  cc->flags |= CCF_ASM_EXPRESSIONS;
  if (cmp_flags & CMPF_ONE_ASM_INS) {
    if (lint_on) lint_asm_block(FALSE);
  } else {
    if (cc->token != '{') LexExcept(cc, (U8 *)"Expecting '{' at ");
    if (lint_on) lint_asm_block(TRUE);
    Lex(cc);
  }
  while (cc->token && cc->token != '}') {
    if (lint_on) lint_asm(p, asm_line);
    else asm_line(p);
    if (cmp_flags & CMPF_ONE_ASM_INS &&
        (cc->token != TK_IDENT || !cc->hash_entry || !(cc->hash_entry->type & (HTT_OPCODE | HTT_ASM_KEYWORD))))
      break;
  }
  AOTLocalsResolve(cc);
  cc->aotc->lst = FALSE;
  cc->flags = (cc->flags & ~CCF_ASM_EXPRESSIONS) | old_flags;
}

/* CmpJoin for an asm block, JIT: assemble at 0 into a fresh CAOT.  With
 * CMPF_ONE_ASM_INS the opcode statements of a function, otherwise
 * "asm {...}" with the token on asm; the closing } is left. */
CAOT *asm_join(Prs *p, I64 cmp_flags) {
  CCmpCtrl *cc = p->cc;
  CAOTCtrl *volatile old_aot = cc->aotc;
  CAOT *volatile parent = cc->aot;
  CLexHashTableContext htc;
  CHashTable *volatile names = asm_names(cc);
  I64 volatile old_flags = cc->flags;
  CAOT *volatile res = CAlloc(sizeof(CAOT), NULL);
  res->parent_aot = parent;
  res->next_ie = res->last_ie = (CAOTImportExport *)&res->next_ie;
  CAOTCtrl *volatile aotc = CAlloc(sizeof(CAOTCtrl), NULL);
  cc->aot = res;
  cc->aotc = aotc;
  cc->aot_depth++;
  aotc->max_align_bits = 0;
  aotc->org = (I64)INVALID_PTR;
  const Bool shared = lint_on && MODULE(cc);     /* tos lint: a module's labels are known to all of it, and those still to come, too */
  if (shared && !(cmp_flags & CMPF_ONE_ASM_INS)) aotc->rip = lint_asm_base();

  memcpy(&htc, &cc->htc, sizeof htc);
  cc->htc.glbl_hash_table = cc->htc.local_hash_table = NULL;
  KTRY {
    if (shared) cc->htc.glbl_hash_table = names;
    else {
      cc->htc.glbl_hash_table = HashTableNew(cc->htc.fun ? 128 : 1024, NULL);
      cc->htc.glbl_hash_table->next = names;
    }
    cc->htc.hash_table_lst = cc->htc.local_hash_table = HashTableNew(16, NULL);
    cc->htc.local_hash_table->next = cc->htc.glbl_hash_table;
    cc->htc.local_var_lst = cc->htc.fun;   /* HolyC local vars */
    cc->htc.fun = NULL;
    aotc->bin = need_mem(calloc(1, sizeof(CAOTBinBlk)));
    if (!(cmp_flags & CMPF_ONE_ASM_INS)) Lex(cc);   /* skip asm */
    PrsAsmBlk(p, cmp_flags & CMPF_ONE_ASM_INS);
    AOTGlblsResolve(p, cc, res);
    if (lint_on) aotc->num_bin_U8s = 0;
    if (aotc->num_bin_U8s)
      res->buf = aotc->org == (I64)INVALID_PTR ? MAlloc(aotc->num_bin_U8s, CODE_TASK) : (U8 *)aotc->org;
  } KCATCH {
    unresolved_del(aotc->local_unresolved);
    unresolved_del(aotc->glbl_unresolved);
    HashTableDel(cc->htc.local_hash_table);
    if (!shared) HashTableDel(cc->htc.glbl_hash_table);
    memcpy(&cc->htc, &htc, sizeof htc);
    aot_bins_free(aotc->bin);
    Free(aotc);
    Free(res);
    cc->aot = parent;
    cc->aotc = old_aot;
    cc->aot_depth--;
    cc->flags = (cc->flags & ~CCF_ASM_EXPRESSIONS) | (old_flags & CCF_ASM_EXPRESSIONS);
    rethrow();
  } KEND
  HashTableDel(cc->htc.local_hash_table);
  if (!shared) HashTableDel(cc->htc.glbl_hash_table);
  memcpy(&cc->htc, &htc, sizeof htc);

  if (aotc->num_bin_U8s) {
    res->aot_U8s = aotc->num_bin_U8s;
    I64 j = 0, l = aotc->num_bin_U8s;
    for (CAOTBinBlk *b = aotc->bin; b && l > 0; b = b->next) {
      I64 n = l > AOT_BIN_BLK_SIZE ? AOT_BIN_BLK_SIZE : l;
      memcpy(res->buf + j, b->body, n);
      j += n;
      l -= n;
    }
  }
  aot_bins_free(aotc->bin);
  res->abss = aotc->abss;
  res->heap_glbls = aotc->heap_glbls;
  res->max_align_bits = aotc->max_align_bits;
  res->org = aotc->org;
  cc->aot = parent;
  Free(aotc);
  cc->aotc = old_aot;
  cc->aot_depth--;
  return res;
}

/* CmpFixUpJITAsm: the block is at tmpaot->buf+tmpaot->rip; move its
 * absolute addresses there, export its :: labels and fill in its
 * imports and goto labels (those of p's function).  Frees tmpaot. */
/* The field of size bytes at ptr holds the address v (or, if rel, the
 * distance to it): that of sym, or some bytes before or behind it. */
static void asm_note(Obj *o, U8 *ptr, I64 size, Bool rel, I64 v, I64 sym) {
  if (!o) return;
  I64 pos = ptr - o->addr;
  if (size < 4 || (rel && size == 8)) {
    o->bad = TRUE;
    return;
  }
  if (!sym) sym = v;
  Obj *to = sym >= (I64)o->addr && sym <= (I64)o->addr + o->size ? o : obj_around(sym);
  I64 base = to ? (I64)to->addr : v;
  if (rel && to == o) return;
  obj_ref(o, pos, rel ? RF_REL32 : size == 4 ? RF_ABS32 : RF_ABS64, FALSE, base, v - base);
}

void asm_fixup(CCmpCtrl *cc, CAOT *tmpaot, Prs *p) {
  I64 i = 0, rip2 = lint_on ? lint_asm_base() : (I64)tmpaot->buf + tmpaot->rip;
  U8 *str = NULL, *ptr;
  CAOTAbsAddr *tmpa, *tmpa1;
  CAOTImportExport *tmpie, *tmpie1, *head = (CAOTImportExport *)&tmpaot->next_ie;
  CHashExport *tmpex = NULL;
  Bool have = FALSE;
  Obj *o = !obj_on || !tmpaot->buf ? NULL : p ? code_obj : obj_new(OB_ASM, tmpaot->buf, tmpaot->aot_U8s, NULL);
  if (o) {
    o->has_asm = TRUE;
    if (!p) o->keep = TRUE;
  }

  for (tmpa = lint_on ? NULL : tmpaot->abss; tmpa; tmpa = tmpa1) {
    tmpa1 = tmpa->next;
    ptr = (U8 *)rip2 + tmpa->rip;
    switch (tmpa->type) {
      case AAT_ADD_U8: *(U8 *)ptr += rip2; break;
      case AAT_SUB_U8: *(U8 *)ptr -= rip2; break;
      case AAT_ADD_U16: *(U16 *)ptr += rip2; break;
      case AAT_SUB_U16: *(U16 *)ptr -= rip2; break;
      case AAT_ADD_U32: *(U32 *)ptr += rip2; break;
      case AAT_SUB_U32: *(U32 *)ptr -= rip2; break;
      case AAT_ADD_U64: *(I64 *)ptr += rip2; break;
      case AAT_SUB_U64: *(I64 *)ptr -= rip2; break;
    }
    if (o) switch (tmpa->type & ~AAT_NOTE) {
      case AAT_ADD_U32: asm_note(o, ptr, 4, FALSE, *(U32 *)ptr, tmpa->type & AAT_NOTE ? AAT_SYM(tmpa) : (I64)o->addr); break;
      case AAT_SUB_U32: asm_note(o, ptr, 4, TRUE, (I64)ptr + 4 + *(I32 *)ptr, AAT_SYM(tmpa)); break;
      case AAT_ADD_U64: asm_note(o, ptr, 8, FALSE, *(I64 *)ptr, tmpa->type & AAT_NOTE ? AAT_SYM(tmpa) : (I64)o->addr); break;
      case AAT_FS: obj_ref(o, ptr - o->addr, RF_TASK, FALSE, 0, 0); break;
      case AAT_GS: obj_ref(o, ptr - o->addr, RF_CPU, FALSE, 0, 0); break;
      default: o->bad = TRUE;
    }
    Free(tmpa);
  }
  for (tmpie = tmpaot->next_ie; tmpie != head; tmpie = tmpie1) {
    tmpie1 = tmpie->next;
    if (tmpie->str) {
      Free(str);
      str = tmpie->str;
    }
    switch (tmpie->type) {
      case IET_REL32_EXPORT:
      case IET_IMM32_EXPORT:
      case IET_REL64_EXPORT:
      case IET_IMM64_EXPORT:
        tmpex = CAlloc(sizeof(CHashExport), NULL);
        tmpex->str = str;
        str = NULL;
        tmpex->type = HTT_EXPORT_SYS_SYM | HTF_IMM;
        if (tmpie->type == IET_IMM32_EXPORT || tmpie->type == IET_IMM64_EXPORT)
          tmpex->val = tmpie->rip;
        else
          tmpex->val = tmpie->rip + rip2;
        tmpex->src_link = tmpie->src_link;
        tmpie->src_link = NULL;
        HashAdd((CHash *)tmpex, asm_names(cc));
        if (!MODULE(cc)) imports_resolve(tmpex->str);
        if (o) obj_labels(o);
        break;
      case IET_REL_I0 ... IET_IMM_I64:
        if (lint_on) break;
        if (tmpie->str) {   /* later entries of the same name keep i */
          have = FALSE;
          if (tmpie->flags & IEF_GOTO_LABEL) {
            GotoLbl *g = p ? goto_find(p, str) : NULL;
            if (!g || !g->defined || label_pos(g->l) < 0)
              Print((U8 *)"Unresolved Reference:%s\n", str);
            else {
              i = (I64)tmpaot->buf + label_pos(g->l);
              have = TRUE;
            }
          } else {
            CHash *h = HashFind(str, asm_names(cc), HTG_ALL - HTT_IMPORT_SYS_SYM, 1);
            if (!h)
              Print((U8 *)"Unresolved Reference:%s\n", str);
            else {
              if (h->type & HTT_FUN)
                i = (I64)((CHashFun *)h)->exe_addr;
              else if (h->type & HTT_GLBL_VAR)
                i = (I64)((CHashGlblVar *)h)->data_addr;
              else
                i = ((CHashExport *)h)->val;
              have = TRUE;
            }
          }
        }
        if (have) {
          ptr = (U8 *)rip2 + tmpie->rip;
          I64 d;
          switch (tmpie->type) {
            case IET_REL_I8:
              d = i - (I64)ptr - 1;
              if (!(I8_MIN <= d && d <= I8_MAX)) LexExcept(cc, (U8 *)"Branch out of range at ");
              *(U8 *)ptr = (U8)d;
              break;
            case IET_IMM_U8: *(U8 *)ptr = (U8)i; break;
            case IET_REL_I16:
              d = i - (I64)ptr - 2;
              if (!(I16_MIN <= d && d <= I16_MAX)) LexExcept(cc, (U8 *)"Branch out of range at ");
              *(U16 *)ptr = (U16)d;
              break;
            case IET_IMM_U16: *(U16 *)ptr = (U16)i; break;
            case IET_REL_I32:
              d = i - (I64)ptr - 4;
              if (!(I32_MIN <= d && d <= I32_MAX)) LexExcept(cc, (U8 *)"Branch out of range at ");
              *(U32 *)ptr = (U32)d;
              break;
            case IET_IMM_U32: *(U32 *)ptr = (U32)i; break;
            case IET_REL_I64: *(I64 *)ptr = i - (I64)ptr - 8; break;
            case IET_IMM_I64: *(I64 *)ptr = i; break;
          }
          if (o && (tmpie->type >= IET_REL_I32 || !(tmpie->flags & IEF_GOTO_LABEL)))
            asm_note(o, ptr, tmpie->type >= IET_REL_I64 ? 8 : tmpie->type >= IET_REL_I32 ? 4 : 1,
                     tmpie->type == IET_REL_I32 || tmpie->type == IET_REL_I64 || tmpie->type < IET_REL_I32, i, 0);
        }
        break;
    }
    Free(tmpie->src_link);
    Free(tmpie);
  }
  if (o && !p) {
    o->bytes = need_mem(malloc(o->size));
    memcpy(o->bytes, o->addr, o->size);
  }
  if (!p && tmpaot->buf) prs_trace(cc, tmpaot->buf + tmpaot->rip, tmpaot->aot_U8s);
  Free(str);
  Free(tmpaot);
}

/* ------------------------------------------------------------ opcode table (AsmInit.HC) */

static void AsmPrsInsFlags(CCmpCtrl *cc, CInst *tmpins) {
  I64 i;
  while (TRUE) {
    switch (cc->token) {
      case TK_IDENT:
        if ((i = LstMatch(cc->cur_str, (U8 *)"NO\0CB\0CW\0CD\0CP\0IB\0IW\0ID\0", 0)) >= 0) {
          tmpins->opcode_modifier = (U8)i;
          break;
        }
        return;
      case TK_I64:
        if (cc->cur_i64 == 16)
          tmpins->flags |= IEF_OP_SIZE16;
        else if (cc->cur_i64 == 32)
          tmpins->flags |= IEF_OP_SIZE32;
        else
          return;
        break;
      case '+':
        tmpins->flags |= IEF_PLUS_OPCODE;
        /* fall through */
      case '/':
        if (Lex(cc) == TK_I64 && cc->cur_i64 < 8)
          tmpins->slash_val = (U8)cc->cur_i64;
        else if (cc->token == TK_IDENT) {
          if (!StrCmp(cc->cur_str, (U8 *)"R"))
            tmpins->slash_val = SV_R_REG;
          else if (!StrCmp(cc->cur_str, (U8 *)"I"))
            tmpins->slash_val = SV_I_REG;
          else
            return;
        } else
          return;
        break;
      case '!': tmpins->flags |= IEF_DONT_SWITCH_MODES; break;
      case '&': tmpins->flags |= IEF_DFT; break;
      case '%': tmpins->flags |= IEF_NOT_IN_64_BIT; break;
      case '=': tmpins->flags |= IEF_48_REX; break;
      case '`': tmpins->flags |= IEF_REX_ONLY_R8_R15; break;
      case '^': tmpins->flags |= IEF_REX_XOR_LIKE; break;
      case '*': tmpins->flags |= IEF_STI_LIKE; break;
      case '$': tmpins->flags |= IEF_ENDING_ZERO; break;
      default: return;
    }
    Lex(cc);
  }
}

static U8 arg_size(I64 j) {
  if (j < 0) return 0;
  if ((cmp.size_arg_mask[1] >> j) & 1) return 8;
  if ((cmp.size_arg_mask[2] >> j) & 1) return 16;
  if ((cmp.size_arg_mask[4] >> j) & 1) return 32;
  if ((cmp.size_arg_mask[8] >> j) & 1) return 64;
  return 0;
}

/* Add h to the asm hash behind any entry already of its name (TempleOS
 * adds the internal types last, so U8 etc. read as types first). */
static void asm_hash_add(CHash *h) {
  CHash *last = NULL;
  for (CHash *t = *HashBucketFind(h->str, cmp.asm_hash); t; t = t->next)
    if (!StrCmp(t->str, h->str)) last = t;
  if (last)
    HashAddAfter(h, last, cmp.asm_hash);
  else
    HashAdd(h, cmp.asm_hash);
}

static void CmpLoadDefines(void) {
  DefineLstLoad((U8 *)"ST_RAW_TYPES", (U8 *)" \0 \0I0\0U0\0I8\0U8\0I16\0U16\0I32\0U32\0I64\0U64\0"
                                            "F32\0UF32\0F64\0UF64\0");
  DefineLstLoad((U8 *)"ST_NATURAL_TYPES", (U8 *)"I8\0U8\0I16\0U16\0I32\0U32\0I64\0U64\0F64\0String\0");
  DefineLstLoad((U8 *)"ST_INT_SIZE_TYPES", (U8 *)"I8\0U8\0I16\0U16\0I32\0U32\0I64\0U64\0");
  DefineLstLoad((U8 *)"ST_TY_TYPES", (U8 *)"NULL\0STK\0IMM\0REG\0DISP\0SIB\0RIP\0");
  DefineLstLoad((U8 *)"ST_U8_REGS", (U8 *)"AL\0CL\0DL\0BL\0AH\0CH\0DH\0BH\0"
                                          "R8u8\0R9u8\0R10u8\0R11u8\0R12u8\0R13u8\0R14u8\0R15u8\0");
  DefineLstLoad((U8 *)"ST_U8_REX_REGS", (U8 *)"AL\0CL\0DL\0BL\0RSPu8\0RBPu8\0RSIu8\0RDIu8\0"
                                              "R8u8\0R9u8\0R10u8\0R11u8\0R12u8\0R13u8\0R14u8\0R15u8\0");
  DefineLstLoad((U8 *)"ST_U16_REGS", (U8 *)"AX\0CX\0DX\0BX\0SP\0BP\0SI\0DI\0"
                                           "R8u16\0R9u16\0R10u16\0R11u16\0R12u16\0R13u16\0R14u16\0R15u16\0");
  DefineLstLoad((U8 *)"ST_U32_REGS", (U8 *)"EAX\0ECX\0EDX\0EBX\0ESP\0EBP\0ESI\0EDI\0"
                                           "R8u32\0R9u32\0R10u32\0R11u32\0R12u32\0R13u32\0R14u32\0R15u32\0");
  DefineLstLoad((U8 *)"ST_U64_REGS", (U8 *)"RAX\0RCX\0RDX\0RBX\0RSP\0RBP\0RSI\0RDI\0"
                                           "R8\0R9\0R10\0R11\0R12\0R13\0R14\0R15\0");
  DefineLstLoad((U8 *)"ST_MM_REGS", (U8 *)"MM0\0MM1\0MM2\0MM3\0MM4\0MM5\0MM6\0MM7\0");
  DefineLstLoad((U8 *)"ST_XMM_REGS", (U8 *)"XMM0\0XMM1\0XMM2\0XMM3\0XMM4\0XMM5\0XMM6\0XMM7\0");
  DefineLstLoad((U8 *)"ST_ARG_TYPES", (U8 *)"NONE\0REL8\0REL16\0REL32\0"
                                            "IMM8\0IMM16\0IMM32\0IMM64\0UIMM8\0UIMM16\0UIMM32\0UIMM64\0"
                                            "R8\0R16\0R32\0R64\0RM8\0RM16\0RM32\0RM64\0"
                                            "M8\0M16\0M32\0M64\0M1632\0M16N32\0M16N16\0M32N32\0"
                                            "MOFFS8\0MOFFS16\0MOFFS32\0MOFFS64\0"
                                            "AL\0AX\0EAX\0RAX\0CL\0DX\0 \0SREG\0"
                                            "SS\0DS\0ES\0FS\0GS\0CS\0ST0\0STI\0"
                                            "MM\0MM32\0MM64\0XMM\0XMM32\0XMM64\0XMM128\0XMM0\0");
  DefineLstLoad((U8 *)"ST_SEG_REGS", (U8 *)"ES\0CS\0SS\0DS\0FS\0GS\0");
  DefineLstLoad((U8 *)"ST_FSTK_REGS", (U8 *)"ST0\0ST1\0ST2\0ST3\0ST4\0ST5\0ST6\0ST7\0");
}

/* AsmHashLoad: registers, opcodes and asm keywords from OpCodes.DD.
 * Its KEYWORD lines are the HolyC keywords, which TOS has already. */
void asm_init(void) {
  CmpLoadDefines();
  cmp.size_arg_mask[0] = 0x3FF0FFFFFELL;
  cmp.size_arg_mask[1] = 0x1110111112LL;
  cmp.size_arg_mask[2] = 0x2220222224LL;
  cmp.size_arg_mask[4] = 0x0440444448LL;
  cmp.size_arg_mask[8] = 0x0880888880LL;

  I64 size = 0;
  U8 *buf = FileRead((U8 *)"::/Compiler/OpCodes.DD", &size, NULL);
  if (!buf) {
    tos_dbg("asm: ::/Compiler/OpCodes.DD not found: no assembler\n");
    return;
  }
  I64 size_max = offsetof(CHashOpcode, ins) + sizeof(CInst) * 32;
  CHashOpcode *tmpo_max = need_mem(malloc(size_max));
  CCmpCtrl *cc = CmpCtrlNew(buf, 0, (U8 *)"::/Compiler/OpCodes.DD.Z");
  cc->htc.hash_table_lst = NULL;
  KTRY {
    Lex(cc);
    while (cc->token) {
      if (cc->token != TK_IDENT) LexExcept(cc, (U8 *)"Expecting identifier at ");
      I64 i = LstMatch(cc->cur_str, (U8 *)"NONE\0R8\0R16\0R32\0R64\0SEG\0FSTK\0MM\0XMM\0OPCODE\0KEYWORD\0ASM_KEYWORD\0", 0);
      if (i <= 0) LexExcept(cc, (U8 *)"Unknown Stmt");
      Lex(cc);   /* skip statement keyword */
      if (cc->token != TK_IDENT) LexExcept(cc, (U8 *)"Expecting identifier at ");
      switch (i) {
        case REGT_R8 ... REGT_XMM: {
          CHashReg *tmpr = CAlloc(sizeof(CHashReg), adam_task);
          tmpr->str = StrNew(cc->cur_str, adam_task);
          Lex(cc);   /* skip name */
          if (cc->token != TK_I64) LexExcept(cc, (U8 *)"Expecting int at ");
          tmpr->type = HTT_REG;
          tmpr->reg_type = (U8)i;
          tmpr->reg_num = (U8)cc->cur_i64;
          asm_hash_add((CHash *)tmpr);
          Lex(cc);   /* skip int */
          break;
        }
        case 9: {   /* OPCODE */
          memset(tmpo_max, 0, size_max);
          tmpo_max->type = HTT_OPCODE;
          tmpo_max->inst_entry_cnt = 0;
          U8 *name = StrNew(cc->cur_str, adam_task);
          Lex(cc);   /* skip name */
          while (cc->token && cc->token != ';' && cc->token != ':') {
            if (tmpo_max->inst_entry_cnt >= 32) LexExcept(cc, (U8 *)"Too many forms at ");
            CInst *tmpins = op_ins(tmpo_max, tmpo_max->inst_entry_cnt);
            tmpins->ins_entry_num = (U8)tmpo_max->inst_entry_cnt++;
            tmpins->slash_val = SV_NONE;   /* not zero */
            while (cc->token == TK_I64) {
              if (tmpins->opcode_cnt < 4) tmpins->opcode[tmpins->opcode_cnt++] = (U8)cc->cur_i64;
              Lex(cc);
            }
            if (cc->token == ',')
              Lex(cc);
            else if (cc->token != ';')
              LexExcept(cc, (U8 *)"Expecting ',' at ");
            AsmPrsInsFlags(cc, tmpins);
            tmpins->uasm_slash_val = tmpins->slash_val;
            if (tmpins->flags & IEF_STI_LIKE && tmpins->slash_val != SV_I_REG) tmpins->uasm_slash_val = SV_STI_LIKE;
            tmpins->arg1 = tmpins->arg2 = tmpins->size1 = tmpins->size2 = 0;
            if (cc->token == TK_IDENT) {
              I64 j = DefineMatch(cc->cur_str, (U8 *)"ST_ARG_TYPES", 0);
              tmpins->arg1 = (U8)j;
              tmpins->size1 = arg_size(j);
              if (Lex(cc) == TK_IDENT) {
                j = DefineMatch(cc->cur_str, (U8 *)"ST_ARG_TYPES", 0);
                Lex(cc);
                tmpins->arg2 = (U8)j;
                tmpins->size2 = arg_size(j);
              }
            }
          }
          I64 sz = offsetof(CHashOpcode, ins) + sizeof(CInst) * tmpo_max->inst_entry_cnt;
          CHashOpcode *tmpo = MAlloc(sz, adam_task);
          memcpy(tmpo, tmpo_max, sz);
          tmpo->str = name;
          tmpo->use_cnt = 0;
          if (HashFind(name, cmp.asm_hash, HTT_OPCODE, 1)) LexExcept(cc, (U8 *)"Duplicate OPCODE entry ");
          asm_hash_add((CHash *)tmpo);
          if (cc->token == ':')   /* aliases */
            while (Lex(cc) == TK_IDENT) {
              CHashOpcode *tmpo2 = MAllocIdent(tmpo, adam_task);
              tmpo2->str = StrNew(cc->cur_str, adam_task);
              tmpo2->oc_flags |= OCF_ALIAS;
              if (HashFind(tmpo2->str, cmp.asm_hash, HTT_OPCODE, 1))
                LexExcept(cc, (U8 *)"Duplicate OPCODE ALIAS entry ");
              asm_hash_add((CHash *)tmpo2);
            }
          break;
        }
        case 10:   /* KEYWORD */
          Lex(cc);   /* skip name */
          if (cc->token != TK_I64) LexExcept(cc, (U8 *)"Expecting int at ");
          Lex(cc);   /* skip int */
          break;
        case 11: {   /* ASM_KEYWORD */
          CHashGeneric *tmph = CAlloc(sizeof(CHashGeneric), adam_task);
          tmph->str = StrNew(cc->cur_str, adam_task);
          Lex(cc);   /* skip name */
          if (cc->token != TK_I64) LexExcept(cc, (U8 *)"Expecting int at ");
          tmph->user_data0 = cc->cur_i64;
          tmph->type = HTT_ASM_KEYWORD;
          asm_hash_add((CHash *)tmph);
          Lex(cc);   /* skip int */
          break;
        }
      }
      if (cc->token != ';') LexExcept(cc, (U8 *)"Missing ';' at");
      Lex(cc);   /* skip ; */
    }
  } KCATCH {
    if (Fs->except_ch == CH8("OutMem")) {          /* half of the names would do harm: TOS doesn't start */
      free(tmpo_max);
      CmpCtrlDel(cc);
      rethrow();
    }
    tos_dbg("asm: error loading OpCodes.DD\n");
  } KEND
  free(tmpo_max);
  CmpCtrlDel(cc);
}
