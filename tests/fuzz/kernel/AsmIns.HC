I64 (*tput)(U8 *st,U8 *filename=NULL,I64 ccf_flags=0,CLexHashTableContext *htc=NULL)=&ExePutS;
CHashTable *tosrun_asm=Fs->hash_table;
#include "::/Dif/Orc"
//Random instructions of all forms, by both assemblers
CHashOpcode *ops[2048]; I64 ops_num=0;
U0 Ops() {
  I64 i; CHashOpcode *o;
  for (i=0;i<=cmp.asm_hash->mask;i++) for (o=cmp.asm_hash->body[i];o;o=o->next) if (o->type==HTT_OPCODE && StrCmp(o->str,"HLT")) ops[ops_num++]=o;
  "%d opcodes\n",ops_num;
}
U8 *rnames[4]={"AL\0CL\0DL\0BL\0AH\0CH\0DH\0BH\0R8u8\0R9u8\0R10u8\0R11u8\0R12u8\0R13u8\0R14u8\0R15u8\0RSPu8\0RBPu8\0RSIu8\0RDIu8\0",
  "AX\0CX\0DX\0BX\0SP\0BP\0SI\0DI\0R8u16\0R9u16\0R10u16\0R11u16\0R12u16\0R13u16\0R14u16\0R15u16\0",
  "EAX\0ECX\0EDX\0EBX\0ESP\0EBP\0ESI\0EDI\0R8u32\0R9u32\0R10u32\0R11u32\0R12u32\0R13u32\0R14u32\0R15u32\0",
  "RAX\0RCX\0RDX\0RBX\0RSP\0RBP\0RSI\0RDI\0R8\0R9\0R10\0R11\0R12\0R13\0R14\0R15\0"};
Bool direct; U8 la[32],lb[32];
U0 Reg(U8 *d,I64 lg) {
  I64 n=16; if (!lg) n=20;
  if (!RN(4)) n=3;
  CatPrint(d,"%z",RN(n),rnames[lg]);
}
U0 Imm(U8 *d,Bool small=FALSE) {
  I64 v;
  switch (RN(8)) {
    case 0: v=RN(8); break;
    case 1: v=RN(300)-150; break;
    case 2: v=RN(70000)-35000; break;
    case 3: v=LstSub(0,"")(I64)&0; v=1<<RN(33); break;
    case 4: v=-(1<<RN(33)); break;
    case 5: v=(1<<RN(34))-1; break;
    default: v=RAny;
  }
  if (small && RN(4)) v=RN(300)-150;
  switch (RN(12)) {
    case 0: CatPrint(d,"0x%X",v); break;
    case 1: CatPrint(d,"%d",-v); break;
    case 2: CatPrint(d,"%d+%d",v-5,5); break;
    case 3: CatPrint(d,"%d*%d",v>>1,2); break;
    default: CatPrint(d,"%d",v);
  }
}
U0 Size(U8 *d,I64 lg) {
  if (!RN(12)) lg=RN(4);
  if (RN(10)) CatPrint(d,"%c%d ",'I'+(RN(2)*('U'-'I')),8<<lg);
}
//Not FS: and GS:, which are TOSRUN's own Fs and Gs here (tests/AsmFsGs.HC): it makes other code of them.
U0 Seg(U8 *d) {if (!RN(10)) CatPrint(d,"%z:",RN(4),"ES\0CS\0SS\0DS\0");}
U0 Mem(U8 *d,I64 lg) {
  I64 a=3; if (!RN(12)) a=RN(3)+1;
  Size(d,lg); Seg(d);
  if (!RN(8)) {CatPrint(d,"["); Imm(d,TRUE); CatPrint(d,"]"); direct=TRUE; return;}
  if (RN(3)) Imm(d,TRUE);
  CatPrint(d,"["); Reg(d,a);
  switch (RN(5)) {
    case 0: CatPrint(d,"*%d",1<<RN(4)); break;
    case 1: CatPrint(d,"*%d+",1<<RN(4)); Reg(d,a); break;
    case 2: CatPrint(d,"+"); Reg(d,a); if (RN(5)) CatPrint(d,"*%d",1<<RN(4)); break;
  }
  if (!RN(12)) {CatPrint(d,"+"); Imm(d,TRUE);}
  CatPrint(d,"]");
}
U0 Arg(U8 *d,I64 t) {
  if (!RN(25)) t=RN(ARGT_STI+1);
  switch (t) {
    case ARGT_REL8...ARGT_REL32: if (!RN(3)) CatPrint(d,"%z ",RN(4),"I8\0I16\0I32\0U8\0"); switch (RN(5)) {case 0: CatPrint(d,la); break; case 1: CatPrint(d,lb); break; case 2: CatPrint(d,"@@1"); break; case 3: CatPrint(d,"@@2"); break; case 4: CatPrint(d,"%s+3",la); break;} break;
    case ARGT_IMM8...ARGT_IMM64: Size(d,t-ARGT_IMM8); if (!RN(20)) CatPrint(d,"%s-%s",lb,la); else Imm(d); break;
    case ARGT_UIMM8...ARGT_UIMM64: Size(d,t-ARGT_UIMM8); Imm(d); break;
    case ARGT_R8...ARGT_R64: Reg(d,t-ARGT_R8); break;
    case ARGT_RM8...ARGT_RM64: if (RN(3)) Reg(d,t-ARGT_RM8); else Mem(d,t-ARGT_RM8); break;
    case ARGT_M8...ARGT_M64: Mem(d,t-ARGT_M8); break;
    case ARGT_MOFFS8...ARGT_MOFFS64: Size(d,t-ARGT_MOFFS8); Seg(d); CatPrint(d,"["); Imm(d); CatPrint(d,"]"); direct=TRUE; break;
    case ARGT_AL: CatPrint(d,"AL"); break;
    case ARGT_AX: CatPrint(d,"AX"); break;
    case ARGT_EAX: CatPrint(d,"EAX"); break;
    case ARGT_RAX: CatPrint(d,"RAX"); break;
    case ARGT_CL: CatPrint(d,"CL"); break;
    case ARGT_DX: CatPrint(d,"DX"); break;
    case ARGT_SREG: CatPrint(d,"%z",RN(6),"ES\0CS\0SS\0DS\0FS\0GS\0"); break;
    case ARGT_SS: CatPrint(d,"SS"); break;
    case ARGT_DS: CatPrint(d,"DS"); break;
    case ARGT_ES: CatPrint(d,"ES"); break;
    case ARGT_FS: CatPrint(d,"FS"); break;
    case ARGT_GS: CatPrint(d,"GS"); break;
    case ARGT_CS: CatPrint(d,"CS"); break;
    case ARGT_ST0: CatPrint(d,"ST0"); break;
    case ARGT_STI: CatPrint(d,"ST%d",RN(8)); break;
    default: CatPrint(d,"5");
  }
}
U8 *Lab(U8 *name,CHashTable *t) {CHashExport *e=HashFind(name,t,HTT_EXPORT_SYS_SYM); if (e) return e->val; return NULL;}
Bool Same(U8 *a,U8 *b,I64 n) {
  I64 i; Bool one=FALSE;
  for (i=0;i<n;i++)
    if (a[i]!=b[i]) {//an address relative to the code
      if (!direct || one) return FALSE;
      while (i>0 && a+i-1>=a && *(a+i)(I32 *)+a!=*(b+i)(I32 *)+b) i--;
      if (i+4>n || (*(a+i)(I32 *)+a)(I32)!=(*(b+i)(I32 *)+b)(I32)) return FALSE;
      i+=3; one=TRUE;
    }
  return TRUE;
}
U0 TAsm(I64 n) {
  I64 k,i,r1,r2,n1,n2,both=0,none=0; U8 st[1024],*a1,*a2,*b1,*b2; CHashOpcode *o; CInst *f;
  CHashTable *old=Fs->hash_table;
  for (k=0;k<n;k++) {
    if (k<ops_num*4) o=ops[k%ops_num]; else o=ops[RN(ops_num)];
    f=&o->ins[RN(o->inst_entry_cnt)]; direct=FALSE;
    StrPrint(la,"_LA%d",k); StrPrint(lb,"_LB%d",k);
    StrPrint(st,"asm {%z\n%s::\n@@1:\n %s ",RN(8)," \0 USE16\0 USE32\0",la,o->str);
    if (f->arg1 || !RN(40)) {Arg(st,f->arg1); if (f->arg2 || !RN(40)) {CatPrint(st,","); Arg(st,f->arg2);}}
    if (RN(2)) CatPrint(st,"\n"); else CatPrint(st,"; NOP\n");
    CatPrint(st,"@@2:\n%s::\nUSE64\n}\n12345;",lb);
    Silent(TRUE);
    Fs->hash_table=tosrun_asm; r1=(*tput)(st); a1=Lab(la,tosrun_asm); b1=Lab(lb,tosrun_asm); Fs->hash_table=old;
    for (i=0;st[i];i++) if (st[i]=='_' && st[i+1]=='L' && (st[i+2]=='A' || st[i+2]=='B')) st[i+1]='M';
    la[1]=lb[1]='M';
    r2=OPut(st); a2=Lab(la,o_hash); b2=Lab(lb,o_hash);
    Silent(FALSE);
    all_num++;
    if (r1!=r2) {if (Bad("only one compiles")) "TOSRUN %d, TempleOS %d: %Q\n",r1,r2,st;}
    else if (r1==12345) {
      both++; n1=b1-a1; n2=b2-a2;
      if ((n1!=n2 || !Same(a1,a2,n1)) && Bad("code")) {"%Q\n  TOSRUN      ",st; for (i=0;i<n1 && i<24;i++) "%02X ",a1[i]; "\n  TempleOS "; for (i=0;i<n2 && i<24;i++) "%02X ",a2[i]; "\n";}
    } else none++;
  }
  "%d compiled by both, %d by none\n",both,none;
}
Ops; lim_left=30; RSeed(5); TAsm(4000); Sum;
