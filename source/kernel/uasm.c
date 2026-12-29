/* uasm.c --- the unassembler: ::/Compiler/UAsm.HC in C.
 *
 * Ui() decodes one instruction with the assembler's own table of forms
 * (cmp.asm_hash, loaded from ::/Compiler/OpCodes.DD by asm.c).
 * UAsmHashLoad() sorts the forms by their opcode bytes, and
 * InstEntryFind() binary searches them.
 *
 * HolyC binds & tighter than == and + -, and << >> tighter than all
 * three: a HolyC `RM1&7==4` is `(RM1&7)==4`, and `i<<1+1` is `(i<<1)+1`.
 * The C below has the parentheses that HolyC did not need.
 */
#include "../tosrun.h"
#include "kernel.h"
#include "../hc/hc.h"

void PrintWarn_hc(U8 *fmt, I64 argc, I64 *argv);
Bool IsRaw(void);
Bool PutSrcLink(U8 *addr, I64 cnt, U8 *buf);

static I64 InstEntriesCompare(CInst *tmpins1, CInst *tmpins2) {
  I64 i1, i2, j = 0, res, oc_cnt1 = tmpins1->opcode_cnt, oc_cnt2 = tmpins2->opcode_cnt;
  if (tmpins1->flags & IEF_STI_LIKE) oc_cnt1--;
  if (tmpins2->flags & IEF_STI_LIKE) oc_cnt2--;
  for (;;) {
    if (j < oc_cnt1 && j < oc_cnt2) {
      if ((res = (I64)tmpins1->opcode[j] - tmpins2->opcode[j])) return res;
      j++;
    } else {
      if ((res = oc_cnt1 - oc_cnt2)) return res;
      if (tmpins1->flags & IEF_STI_LIKE && tmpins2->flags & IEF_STI_LIKE)
        return (I64)tmpins1->opcode[j] - tmpins2->opcode[j];
      if ((res = (I64)(tmpins1->flags & IEF_STI_LIKE) - (tmpins2->flags & IEF_STI_LIKE))) return res;
      if ((res = (I64)tmpins1->slash_val - tmpins2->slash_val)) return res;
      if ((res = (I64)(tmpins1->flags & IEF_OP_SIZE32) - (tmpins2->flags & IEF_OP_SIZE32))) return res;
      i1 = Bt(&uasm.ins64_arg_mask, tmpins1->arg1) || Bt(&uasm.ins64_arg_mask, tmpins1->arg2);
      i2 = Bt(&uasm.ins64_arg_mask, tmpins2->arg1) || Bt(&uasm.ins64_arg_mask, tmpins2->arg2);
      if ((res = i1 - i2)) return res;
      if ((res = (I64)(tmpins1->flags & IEF_48_REX) - (tmpins2->flags & IEF_48_REX))) return res;
      i1 = tmpins1->arg2 == ARGT_IMM64 || tmpins1->arg2 == ARGT_UIMM64;
      i2 = tmpins2->arg2 == ARGT_IMM64 || tmpins2->arg2 == ARGT_UIMM64;
      return i1 - i2;
    }
  }
}

/* Many forms are equal to InstEntriesCompare(): MOV R8,IMM8 and MOV R8,UIMM8,
 * or XCHG with its arguments either way.  Which of them the unassembler shows
 * is a matter of how they are sorted, so this is QSortI64() step by step. */
static void ins_sort(CInst **base, I64 num) {
  CInst **left = base, **const end = base + num, **right = end - 1, *pivot = base[num / 2];
  do {
    while (left < end && InstEntriesCompare(*left, pivot) < 0) left++;
    while (right >= base && InstEntriesCompare(*right, pivot) > 0) right--;
    if (left <= right) {
      CInst *t = *left;
      *left++ = *right;
      *right-- = t;
    }
  } while (left <= right);
  const I64 i = right + 1 - base, j = end - left;
  if (1 < i && i < num) ins_sort(base, i);
  if (1 < j && j < num) ins_sort(left, j);
}

static CInst *InstEntryFind(U8 *rip, I64 opsize, I64 seg_size) {   /* binary search */
  I64 i = 0, j, n, m, k, arg1, arg2, o1, o2, oc_cnt;
  CInst *tmpins, **table;
  if (seg_size == 64) {
    table = uasm.table_64;
    j = uasm.table_64_entries - 1;
  } else {
    table = uasm.table_16_32;
    j = uasm.table_16_32_entries - 1;
  }
  for (;;) {
    k = (i + j) >> 1;
    tmpins = table[k];
    m = 0;
    n = 0;
    for (;;) {
      arg1 = tmpins->arg1;
      arg2 = tmpins->arg2;
      oc_cnt = tmpins->opcode_cnt;
      if (tmpins->flags & IEF_STI_LIKE) oc_cnt--;
      if (n < oc_cnt) {
        o1 = rip[n];
        if (n == tmpins->opcode_cnt - 1 && tmpins->flags & IEF_PLUS_OPCODE) o1 &= -8;
        o2 = tmpins->opcode[n++];
        if ((m = o1 - o2)) goto ief_compare_done;
        continue;
      }
      switch (tmpins->uasm_slash_val) {
        case 0 ... 7:
          if (!(m = ((rip[n] >> 3) & 7) - tmpins->slash_val)) {
            if ((Bt(&uasm.mem_arg_mask, arg1) || Bt(&uasm.mem_arg_mask, arg2)) && (rip[n] & 0xC0) == 0xC0) {
              m = 1;
              goto ief_compare_done;
            }
            if (opsize == 16) {
              if (tmpins->flags & IEF_OP_SIZE32) {
                m = -1;
                goto ief_compare_done;
              }
            } else {
              if (tmpins->flags & IEF_OP_SIZE16) {
                m = 1;
                goto ief_compare_done;
              }
            }
            if (opsize == 64 || arg1 == ARGT_M64 || arg2 == ARGT_M64) {
              if (!Bt(&uasm.ins64_arg_mask, arg1) && !Bt(&uasm.ins64_arg_mask, arg2) &&
                  !(tmpins->flags & IEF_48_REX))
                m = 1;
            } else {
              if (Bt(&uasm.ins64_arg_mask, arg1) || Bt(&uasm.ins64_arg_mask, arg2) || tmpins->flags & IEF_48_REX)
                m = -1;
            }
          } else if ((Bt(&uasm.mem_arg_mask, arg1) || Bt(&uasm.mem_arg_mask, arg2)) && (rip[n] & 0xC0) == 0xC0)
            m = 1;
          goto ief_compare_done;
        case SV_I_REG:
          m = (rip[n] >> 3) - (tmpins->opcode[tmpins->opcode_cnt - 1] >> 3);
          goto ief_compare_done;
        case SV_STI_LIKE:
          if (!(m = (rip[n] >> 3) - (tmpins->opcode[tmpins->opcode_cnt - 1] >> 3)))
            m = (I64)rip[n] - tmpins->opcode[tmpins->opcode_cnt - 1];
          goto ief_compare_done;
        case SV_R_REG:
        case SV_NONE:
          m = 0;
          if (opsize == 16) {
            if (tmpins->flags & IEF_OP_SIZE32) {
              m = -1;
              goto ief_compare_done;
            }
          } else {
            if (tmpins->flags & IEF_OP_SIZE16) {
              m = 1;
              goto ief_compare_done;
            }
          }
          if (opsize == 64 || arg1 == ARGT_M64 || arg2 == ARGT_M64) {
            if (!Bt(&uasm.ins64_arg_mask, arg1) && !Bt(&uasm.ins64_arg_mask, arg2) &&
                !(tmpins->flags & IEF_48_REX) &&
                !(arg2 == ARGT_NONE &&
                  ((ARGT_UIMM8 <= arg1 && arg1 <= ARGT_UIMM64) || (ARGT_IMM8 <= arg1 && arg1 <= ARGT_IMM64))))
              m = 1;
            else if (tmpins->arg2 == ARGT_IMM64 || tmpins->arg2 == ARGT_UIMM64) {
              if (arg2 != ARGT_IMM64 && arg2 != ARGT_UIMM64) m = 1;
            } else if (arg2 == ARGT_IMM64 || arg2 == ARGT_UIMM64)
              m = -1;
          } else {
            if (Bt(&uasm.ins64_arg_mask, arg1) || Bt(&uasm.ins64_arg_mask, arg2) || tmpins->flags & IEF_48_REX)
              m = -1;
          }
          goto ief_compare_done;
        default:          /* HolyC's switch [] has no default: not reached */
          m = 0;
          goto ief_compare_done;
      }
    }
  ief_compare_done:
    if (m > 0) {
      if (k == i) {
        k = j;
        break;
      } else
        i = k;
    } else if (m < 0) {
      if (k - i <= 1) {
        k = i;
        break;
      } else
        j = k;
    } else
      break;
  }
  return table[k];
}

void UAsmHashLoad(void) {
  CHashOpcode *tmph;
  CInst *tmpins;
  I64 i, j1, j2, k;

  uasm.ins64_arg_mask = 0x0880888880 + (1LL << ARGT_ST0) + (1LL << ARGT_STI);
  uasm.signed_arg_mask = (1LL << ARGT_REL8) + (1LL << ARGT_REL16) + (1LL << ARGT_REL32) + (1LL << ARGT_IMM8) +
                         (1LL << ARGT_IMM16) + (1LL << ARGT_IMM32) + (1LL << ARGT_IMM64);
  uasm.mem_arg_mask = (1LL << ARGT_M8) + (1LL << ARGT_M16) + (1LL << ARGT_M32) + (1LL << ARGT_M64);

  uasm.table_16_32_entries = uasm.table_64_entries = 0;
  for (i = 0; i <= cmp.asm_hash->mask; i++)
    for (tmph = (CHashOpcode *)cmp.asm_hash->body[i]; tmph; tmph = (CHashOpcode *)tmph->next)
      if (tmph->type == HTT_OPCODE && !(tmph->oc_flags & OCF_ALIAS)) {
        tmpins = (CInst *)&tmph->ins;
        for (k = 0; k < tmph->inst_entry_cnt; k++, tmpins++) {
          uasm.table_16_32_entries++;
          if (!(tmpins->flags & IEF_NOT_IN_64_BIT)) uasm.table_64_entries++;
        }
      }

  j1 = j2 = 0;
  uasm.table_16_32 = MAlloc(uasm.table_16_32_entries * sizeof(U8 *), NULL);
  uasm.table_64 = MAlloc(uasm.table_64_entries * sizeof(U8 *), NULL);
  for (i = 0; i <= cmp.asm_hash->mask; i++)
    for (tmph = (CHashOpcode *)cmp.asm_hash->body[i]; tmph; tmph = (CHashOpcode *)tmph->next)
      if (tmph->type == HTT_OPCODE && !(tmph->oc_flags & OCF_ALIAS)) {
        tmpins = (CInst *)&tmph->ins;
        for (k = 0; k < tmph->inst_entry_cnt; k++, tmpins++) {
          uasm.table_16_32[j1++] = tmpins;
          if (!(tmpins->flags & IEF_NOT_IN_64_BIT)) uasm.table_64[j2++] = tmpins;
        }
      }
  if (j1) ins_sort(uasm.table_16_32, j1);
  if (j2) ins_sort(uasm.table_64, j2);
}

/* The define list that names a register of this size. */
static U8 *reg_lst(I64 size, I64 REX) {
  switch (size) {
    case 8: return (U8 *)(REX != -1 ? "ST_U8_REX_REGS" : "ST_U8_REGS");
    case 16: return (U8 *)"ST_U16_REGS";
    case 32: return (U8 *)"ST_U32_REGS";
    case 64: return (U8 *)"ST_U64_REGS";
  }
  return NULL;
}

/* TempleOS calculates with the x87, and its table of opcodes has no SSE2.
 * These are the ones that TOSRUN's compiler makes (hc/gen.c, exe.c): behind the
 * prefix pfx, or none, and a REX, 0F op.  In 64-bit code only. */
typedef struct SseInst {
  U8 pfx, op, store;               /* store: the register is what goes to the r/m */
  U8 rm_xmm, reg_xmm;              /* else they are of 64 bits, with REX.W, or of 32 */
  char name[10];
} SseInst;
static const SseInst sse_insts[] = {
    {0xF2, 0x10, 0, 1, 1, "MOVSD"},    {0xF2, 0x11, 1, 1, 1, "MOVSD"},   {0, 0x28, 0, 1, 1, "MOVAPS"},
    {0, 0x54, 0, 1, 1, "ANDPS"},       {0, 0x57, 0, 1, 1, "XORPS"},      {0x66, 0x2E, 0, 1, 1, "UCOMISD"},
    {0xF2, 0x58, 0, 1, 1, "ADDSD"},    {0xF2, 0x59, 0, 1, 1, "MULSD"},   {0xF2, 0x5C, 0, 1, 1, "SUBSD"},
    {0xF2, 0x5E, 0, 1, 1, "DIVSD"},    {0xF2, 0x2A, 0, 0, 1, "CVTSI2SD"}, {0xF2, 0x2C, 0, 1, 0, "CVTTSD2SI"},
    {0x66, 0x6E, 0, 0, 1, "MOVQ"},     {0x66, 0x7E, 1, 0, 1, "MOVQ"},      {0xF3, 0x7E, 0, 1, 1, "MOVQ"},
};

static const SseInst *sse_find(U8 pfx, const U8 *op) {
  for (size_t i = 0; op[0] == 0x0F && i < sizeof sse_insts / sizeof *sse_insts; i++)
    if (sse_insts[i].pfx == pfx && sse_insts[i].op == op[1]) return &sse_insts[i];
  return NULL;
}

#define FETCH(type) ({ I64 _v = *(type *)rip; rip += sizeof(type); _v; })

static const U8 fixed_regs[] = "AL\0AX\0EAX\0RAX\0CL\0DX\0 \0 \0SS\0DS\0ES\0FS\0GS\0CS\0ST0\0";

void Ui(U8 *buf, U8 **_rip, I64 seg_size, I64 *_jmp_dst, Bool just_ins) {   /* unassembles one inst */
  I64 i, disp = 0, imm, opsize, opadd, arg1, arg2, reloced_arg2, arg1_size = 0, arg2_size = 0,
      reloced_arg1_size, reloced_arg2_size, ModrM, SIB = -1, scale, r1, r2, Mod, RM1, RM2, REX = -1, REX_r = 0,
      REX_x = 0, REX_b = 0;
  Bool cont, size_pfx = FALSE;
  CInst *tmpins, *tmpins2, sse_ins;
  const SseInst *sse = NULL;
  CHashOpcode *tmpo;
  U8 *rip = *_rip, *ptr, *reloced_arg1_st, *reloced_arg2_st, *bin_data_area1, *bin_data_area2, line1[512], line2[512],
     buf2[512], arg1_st[512], arg2_st[512], seg_overrides[32];

  if (_jmp_dst) *_jmp_dst = -1;
  if (seg_size == 16) {
    opsize = 16;
    opadd = 16;
  } else if (seg_size == 32) {
    opsize = 32;
    opadd = 32;
  } else {
    opsize = 32;
    opadd = 64;
  }
  *arg1_st = 0;
  *arg2_st = 0;
  if (!mem_readable(rip, 16)) {    /* past mapped memory: show what is there */
  bytes_only:
    StrPrint(line1, (U8 *)"%24tp ", (I64)rip);
    for (i = 0; i < 16 && mem_readable(rip + i, 1); i++);
    if (!i) {
      CatPrint(line1, (U8 *)"??\n");
      rip++;
    } else {
      CatPrint(line1, (U8 *)"%02X\tDU8\t%02X\n", (I64)*rip, (I64)*rip);
      rip++;
    }
    strcpy((char *)buf, (char *)line1);
    *_rip = rip;
    return;
  }
  if (!IsRaw() && PutSrcLink(rip, 1, line1))
    CatPrint(line1, (U8 *)"\n");
  else
    *line1 = 0;

  StrPrint(line1 + strlen((char *)line1), (U8 *)"%24tp ", (I64)rip);
  bin_data_area1 = line1 + strlen((char *)line1);
  for (i = 0; i < 6; i++) CatPrint(line1, (U8 *)"%02X", (I64)rip[i]);
  CatPrint(line1, (U8 *)" ");

  StrPrint(line2, (U8 *)"%24tp ", (I64)(rip + 6));
  bin_data_area2 = line2 + strlen((char *)line2);
  for (i = 6; i < 12; i++) CatPrint(line2, (U8 *)"%02X", (I64)rip[i]);

  *seg_overrides = 0;
  cont = TRUE;
  for (;;) {
    switch (*rip) {
      case 0x2E: if (strlen((char *)seg_overrides) < 24) CatPrint(seg_overrides, (U8 *)"CS:"); break;
      case 0x36: if (strlen((char *)seg_overrides) < 24) CatPrint(seg_overrides, (U8 *)"SS:"); break;
      case 0x3E: if (strlen((char *)seg_overrides) < 24) CatPrint(seg_overrides, (U8 *)"DS:"); break;
      case 0x26: if (strlen((char *)seg_overrides) < 24) CatPrint(seg_overrides, (U8 *)"ES:"); break;
      case 0x64: if (strlen((char *)seg_overrides) < 24) CatPrint(seg_overrides, (U8 *)"FS:"); break;
      case 0x65: if (strlen((char *)seg_overrides) < 24) CatPrint(seg_overrides, (U8 *)"GS:"); break;
      case OC_OP_SIZE_PREFIX: opsize = opsize == 16 ? 32 : 16; size_pfx = TRUE; break;
      case OC_ADDR_SIZE_PREFIX: opadd = opadd == 16 ? 32 : 16; break;
      case 0x40 ... 0x4F:
        if (seg_size == 64) {
          REX = *rip;
          if (REX >= 0x48) opsize = 64;
          REX_b = Bt(&REX, 0) << 3;
          REX_x = Bt(&REX, 1) << 3;
          REX_r = Bt(&REX, 2) << 3;
          break;
        }       /* not a prefix outside 64-bit code */
        /* fall through */
      default:
        cont = FALSE;
    }
    if (!cont || rip - *_rip >= 14) break;       /* no inst has more than 15 bytes */
    rip++;
  }
  if (!mem_readable(rip, 20)) {
    rip = *_rip;
    goto bytes_only;
  }

  if (seg_size == 64) {
    const Bool rep = (*rip == 0xF2 || *rip == 0xF3) && REX == -1;
    const I64 rex = rep && (rip[1] & 0xF0) == 0x40 ? rip[1] : -1;
    ptr = rip + rep + (rex != -1);
    if ((sse = sse_find(rep ? *rip : size_pfx ? 0x66 : 0, ptr))) {
      rip = ptr;
      if (rex != -1) {
        REX = rex;
        REX_b = Bt(&REX, 0) << 3;
        REX_x = Bt(&REX, 1) << 3;
        REX_r = Bt(&REX, 2) << 3;
      }
      const U8 size = REX != -1 && REX & 8 ? 64 : 32, rm = sse->rm_xmm ? sse->pfx ? 64 : 128 : size, reg = sse->reg_xmm ? 0 : size;
      memset(&sse_ins, 0, sizeof sse_ins);
      sse_ins.opcode_cnt = 2;
      sse_ins.slash_val = SV_R_REG;
      sse_ins.arg1 = sse->store ? ARGT_RM64 : ARGT_XMM;
      sse_ins.arg2 = sse->store ? ARGT_XMM : ARGT_RM64;
      sse_ins.size1 = sse->store ? rm : reg;
      sse_ins.size2 = sse->store ? reg : rm;
    }
  }

  tmpins = sse ? &sse_ins : InstEntryFind(rip, opsize, seg_size);
  if (!sse && opsize == 32 && seg_size == 64) {
    tmpins2 = InstEntryFind(rip, 64, seg_size);
    if ((tmpins2 != tmpins && tmpins2->flags & IEF_REX_ONLY_R8_R15) ||
        (tmpins2->flags & IEF_REX_XOR_LIKE && ((rip[1] >> 3) & 7) == (rip[1] & 7)))
      tmpins = tmpins2;
  }

  rip += tmpins->opcode_cnt;
  tmpo = (CHashOpcode *)((U8 *)tmpins - tmpins->ins_entry_num * sizeof(CInst) - offsetof(CHashOpcode, ins));
  if (just_ins) *line1 = 0;
  CatPrint(line1, (U8 *)"%s", !sse ? (I64)tmpo->str : !sse->rm_xmm && sse->pfx == 0x66 && tmpins->size1 != 64 && tmpins->size2 != 64 ? (I64)"MOVD" : (I64)sse->name);

  arg1 = tmpins->arg1;
  arg2 = tmpins->arg2;

  if ((arg1_size = tmpins->size1))
    CatPrint(arg1_st, (U8 *)(Bt(&uasm.signed_arg_mask, arg1) ? "I%d " : "U%d "), arg1_size);
  if ((arg2_size = tmpins->size2))
    CatPrint(arg2_st, (U8 *)(Bt(&uasm.signed_arg_mask, arg2) ? "I%d " : "U%d "), arg2_size);

  if (tmpins->flags & IEF_PLUS_OPCODE) {
    rip--;
    RM1 = *rip++ - tmpins->opcode[tmpins->opcode_cnt - 1] + REX_b;
    if (ARGT_R8 <= arg1 && arg1 <= ARGT_R64) {
      if ((ptr = reg_lst(arg1_size, REX))) CatPrint(arg1_st, (U8 *)"%Z", RM1, (I64)ptr);
    } else {
      if ((ptr = reg_lst(arg2_size, REX))) CatPrint(arg2_st, (U8 *)"%Z", RM1, (I64)ptr);
    }
  }

#define IS_RM(a) ((ARGT_RM8 <= (a) && (a) <= ARGT_RM64) || (ARGT_M8 <= (a) && (a) <= ARGT_M64))
  if (IS_RM(arg1) || IS_RM(arg2)) {
    if (IS_RM(arg2)) {
      reloced_arg2 = arg1;
      reloced_arg1_size = arg2_size;
      reloced_arg2_size = arg1_size;
      reloced_arg1_st = arg2_st;
      reloced_arg2_st = arg1_st;
    } else {
      reloced_arg2 = arg2;
      reloced_arg1_size = arg1_size;
      reloced_arg2_size = arg2_size;
      reloced_arg1_st = arg1_st;
      reloced_arg2_st = arg2_st;
    }

    CatPrint(reloced_arg1_st, (U8 *)"%s", (I64)seg_overrides);
    ModrM = *rip++;
    Mod = (ModrM >> 6) & 3;
    RM1 = (ModrM & 7) + REX_b;
    RM2 = ((ModrM >> 3) & 7) + REX_r;
    if (Mod < 3 && (RM1 & 7) == 4) SIB = *rip++;
    if (Mod == 1) {
      disp = FETCH(U8);
      CatPrint(reloced_arg1_st, (U8 *)"%02X", disp);
    } else if (Mod == 2) {
      disp = FETCH(U32);
      CatPrint(reloced_arg1_st, (U8 *)"%08X", disp);
    }
    if (sse && sse->reg_xmm)
      CatPrint(reloced_arg2_st, (U8 *)"XMM%d", RM2);
    else if (tmpins->slash_val < 8)
      RM2 = -1;
    else {
      ptr = NULL;
      if (reloced_arg2 == ARGT_SREG) {
        if (RM2 <= 5) ptr = (U8 *)"ST_SEG_REGS";
      } else if (!(ARGT_IMM8 <= reloced_arg2 && reloced_arg2 <= ARGT_IMM64) &&
                 !(ARGT_UIMM8 <= reloced_arg2 && reloced_arg2 <= ARGT_UIMM64))
        ptr = reg_lst(reloced_arg2_size, REX);
      if (ptr) CatPrint(reloced_arg2_st, (U8 *)"%Z", RM2, (I64)ptr);
    }
    if ((RM1 & 7) == 5 && !Mod) {
      disp = FETCH(I32);
      if (seg_size == 64) {     /* RIP relative: from the end of the inst */
        disp += (I64)rip;
        if (reloced_arg2 == ARGT_IMM8 || reloced_arg2 == ARGT_UIMM8)
          disp++;
        else if (reloced_arg2 == ARGT_IMM16 || reloced_arg2 == ARGT_UIMM16)
          disp += 2;
        else if (reloced_arg2 == ARGT_IMM32 || reloced_arg2 == ARGT_UIMM32)
          disp += 4;
        else if (reloced_arg2 == ARGT_IMM64 || reloced_arg2 == ARGT_UIMM64)
          disp += 8;
      }
      CatPrint(reloced_arg1_st, (U8 *)"[%X]", disp);
      RM1 = -1;
    } else if (Mod < 3) {
      if ((RM1 & 7) == 4) {
        RM1 = -1;
        r1 = (SIB & 7) + REX_b;
        r2 = ((SIB >> 3) & 7) + REX_x;
        scale = 1 << ((SIB >> 6) & 3);
        ptr = (U8 *)(seg_size == 64 ? "ST_U64_REGS" : "ST_U32_REGS");
        if (r1 == REG_RBP && !Mod) {
          disp = FETCH(U32);
          CatPrint(reloced_arg1_st, (U8 *)"%08X[%Z*%d]", disp, r2, (I64)ptr, scale);
        } else if (r2 == 4)
          CatPrint(reloced_arg1_st, (U8 *)"[%Z]", r1, (I64)ptr);
        else
          CatPrint(reloced_arg1_st, (U8 *)"[%Z+%Z*%d]", r1, (I64)ptr, r2, (I64)ptr, scale);
      } else {
        ptr = (U8 *)(opadd == 16 ? "ST_U16_REGS" : opadd == 32 ? "ST_U32_REGS" : "ST_U64_REGS");
        CatPrint(reloced_arg1_st, (U8 *)"[%Z]", RM1, (I64)ptr);
      }
    } else if (sse && sse->rm_xmm)
      StrPrint(reloced_arg1_st, (U8 *)"XMM%d", RM1);
    else if ((ptr = reg_lst(reloced_arg1_size, REX)))
      CatPrint(reloced_arg1_st, (U8 *)"%s", (I64)DefineSub(RM1, ptr));
  }
#undef IS_RM

  switch (arg1) {
    case ARGT_IMM8:
    case ARGT_UIMM8:
      imm = FETCH(U8);
      CatPrint(arg1_st, (U8 *)"%02X", imm);
      if (tmpins->opcode[0] == 0xCD && (ptr = DefineSub(imm, (U8 *)"ST_INT_NAMES")))
        CatPrint(arg1_st, (U8 *)" %s", (I64)ptr);
      break;
    case ARGT_IMM16:
    case ARGT_UIMM16: CatPrint(arg1_st, (U8 *)"%04X", FETCH(U16)); break;
    case ARGT_IMM32:
    case ARGT_UIMM32: CatPrint(arg1_st, (U8 *)"%08X", FETCH(U32)); break;
    case ARGT_IMM64:
    case ARGT_UIMM64: CatPrint(arg1_st, (U8 *)"%016X", FETCH(I64)); break;
    case ARGT_REL8: disp = FETCH(I8); goto rel;
    case ARGT_REL16: disp = FETCH(I16); goto rel;
    case ARGT_REL32:
      disp = FETCH(I32);
    rel:
      disp += (I64)rip;
      if (IsDbgMode())
        CatPrint(arg1_st, (U8 *)"%p ", disp);
      else if (PutSrcLink((U8 *)disp, 512, buf2))
        CatPrint(arg1_st, (U8 *)"%s ", (I64)buf2);
      else
        CatPrint(arg1_st, (U8 *)"%P ", disp);
      if (_jmp_dst) *_jmp_dst = disp;
      break;
    case ARGT_MOFFS8 ... ARGT_MOFFS64:
      CatPrint(arg1_st, (U8 *)"%s", (I64)seg_overrides);
      if (arg1_size == 8)
        disp = FETCH(U8);
      else if (opadd == 16)
        disp = FETCH(U16);
      else
        disp = FETCH(U32);
      CatPrint(arg1_st, (U8 *)"[%X]", disp);
      break;
    case ARGT_AL ... ARGT_DX:
    case ARGT_SS ... ARGT_ST0: CatPrint(arg1_st, (U8 *)"%z", arg1 - ARGT_AL, (I64)fixed_regs); break;
    case ARGT_STI:
      rip--;
      CatPrint(arg1_st, (U8 *)"%Z", (I64)*rip++ - tmpins->opcode[tmpins->opcode_cnt - 1], (I64)"ST_FSTK_REGS");
      break;
  }

  switch (arg2) {
    case ARGT_IMM8:
    case ARGT_UIMM8: CatPrint(arg2_st, (U8 *)"%02X", FETCH(U8)); break;
    case ARGT_IMM16:
    case ARGT_UIMM16: CatPrint(arg2_st, (U8 *)"%04X", FETCH(U16)); break;
    case ARGT_IMM32:
    case ARGT_UIMM32: CatPrint(arg2_st, (U8 *)"%08X", FETCH(U32)); break;
    case ARGT_IMM64:
    case ARGT_UIMM64: CatPrint(arg2_st, (U8 *)"%016X", FETCH(I64)); break;
    case ARGT_MOFFS8 ... ARGT_MOFFS64:
      CatPrint(arg2_st, (U8 *)"%s", (I64)seg_overrides);
      if (arg2_size == 8)
        disp = FETCH(U8);
      else if (opadd == 16)
        disp = FETCH(U16);
      else
        disp = FETCH(U32);
      CatPrint(arg2_st, (U8 *)"[%X]", disp);
      break;
    case ARGT_AL ... ARGT_DX:
    case ARGT_SS ... ARGT_ST0: CatPrint(arg2_st, (U8 *)"%z", arg2 - ARGT_AL, (I64)fixed_regs); break;
    case ARGT_STI:
      rip--;
      CatPrint(arg2_st, (U8 *)"%Z", (I64)*rip++ - tmpins->opcode[tmpins->opcode_cnt - 1], (I64)"ST_FSTK_REGS");
      break;
  }
  if (tmpins->flags & IEF_ENDING_ZERO) rip++;

  if (*arg1_st) CatPrint(line1, (U8 *)"\t%s", (I64)arg1_st);
  if (*arg2_st) CatPrint(line1, (U8 *)",%s", (I64)arg2_st);
  CatPrint(line1, (U8 *)"\n");
  CatPrint(line2, (U8 *)"\n");
  if (!just_ins) {            /* blank the hex of bytes past the inst */
    for (i = rip - *_rip; i < 6; i++) {
      bin_data_area1[i * 2] = CH_SPACE;
      bin_data_area1[i * 2 + 1] = CH_SPACE;
    }
    for (i = rip - *_rip; i < 12; i++) {
      bin_data_area2[(i - 6) * 2] = CH_SPACE;
      bin_data_area2[(i - 6) * 2 + 1] = CH_SPACE;
    }
  }
  strcpy((char *)buf, (char *)line1);
  if (!just_ins && rip - *_rip > 6) CatPrint(buf, (U8 *)"%s", (I64)line2);
  *_rip = rip;
}

static void warn16(void) {
  PrintWarn_hc((U8 *)"16-bit unassembly is not well supported.\n", 0, NULL);
}

U8 *U(U8 *rip, I64 cnt, I64 seg_size) {      /* unassembles a num of insts */
  U8 buf[1024];
  if (seg_size == 16) warn16();
  Print((U8 *)"$HL,1$");
  for (I64 i = 0; i < cnt; i++) {
    Ui(buf, &rip, seg_size, NULL, FALSE);
    Print((U8 *)"%s", (I64)buf);
  }
  Print((U8 *)"$HL,0$");
  return rip;
}

I64 Un(U8 *rip, I64 cnt, I64 seg_size) {      /* unassembles a num of bytes */
  I64 i = 0;
  U8 buf[1024], *end_rip = rip + cnt;
  if (seg_size == 16) warn16();
  Print((U8 *)"$HL,1$");
  while (rip < end_rip) {
    Ui(buf, &rip, seg_size, NULL, FALSE);
    Print((U8 *)"%s", (I64)buf);
    i++;
  }
  Print((U8 *)"$HL,0$");
  return i;
}
