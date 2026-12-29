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
Bool Same2(U8 *a,U8 *b,I64 n) {//TRUE: the same but for addresses: values that differ by the distance of a and b
  I64 i,j,d=b-a,e; Bool ok;
  for (i=0;i<n;i++)
    if (a[i]!=b[i]) {
      ok=FALSE;
      for (j=MaxI64(i-3,0);j<=i && !ok;j++) {
        e=i;
        if (j+8<=n && *(b+j)(I64 *)-*(a+j)(I64 *)==d) {ok=TRUE; e=j+7;}
        else if (j+4<=n && (*(b+j)(I32 *)-*(a+j)(I32 *)-d)&0xFFFFFFFF==0) {ok=TRUE; e=j+3;}
        else if (j+4<=n && (*(b+j)(I32 *)-*(a+j)(I32 *)+d)&0xFFFFFFFF==0) {ok=TRUE; e=j+3;}
        else if (j+2<=n && j>=i-1 && (*(b+j)(I16 *)-*(a+j)(I16 *)-d)&0xFFFF==0) {ok=TRUE; e=j+1;}
        else if (j+2<=n && j>=i-1 && (*(b+j)(I16 *)-*(a+j)(I16 *)+d)&0xFFFF==0) {ok=TRUE; e=j+1;}
        else if (j==i && ((b[j]-a[j]-d)&255==0 || (b[j]-a[j]+d)&255==0)) ok=TRUE;
      }
      if (!ok) return FALSE;
      i=e;
    }
  return TRUE;
}
I64 bk; //the number of the block
U0 Expr(U8 *d,Bool lab=TRUE) {//for data
  if (lab && !RN(4)) {
    switch (RN(6)) {
      case 0: CatPrint(d,"_LB%d-_LA%d",bk,bk); break;
      case 1: CatPrint(d,"_LA%d",bk); break;
      case 2: CatPrint(d,"_LB%d",bk); break;
      case 3: CatPrint(d,"_LC%d-_LA%d+%d",bk,bk,RN(20)); break;
      case 4: CatPrint(d,"@@%d-_LA%d",RN(4),bk); break;
      case 5: CatPrint(d,"%c%c-_LA%d",'$','$',bk); break;
    }
  } else if (!RN(6)) CatPrint(d,"%z",RN(8),"'a'\0'ab'\05*3+1\0(1+2)*4\0sizeof(CTask)&0xFF\0~5\01<<5\0-(3+4)\0");
  else Imm(d,TRUE);
}
U0 Data(U8 *d) {
  I64 n=RN(4)+1,sz=8<<RN(4);
  CatPrint(d,"DU%d ",sz);
  while (n--) {
    switch (RN(6)) {
      case 0: CatPrint(d,"\"%z\"",RN(6),"abc\0\0a\\nb\0x\\0y\0hello world\0\\t\\d\0"); break;
      case 1: CatPrint(d,"%d DUP(",RN(9)); Expr(d,!RN(10)); CatPrint(d,")"); break;
      default: Expr(d);
    }
    if (n) CatPrint(d,",");
  }
  CatPrint(d,";\n");
}
U0 Line(U8 *d) {
  CHashOpcode *o; CInst *f;
  switch (RN(12)) {
    case 0: Data(d); return;
    case 1: Data(d); return;
    case 2: CatPrint(d,"ALIGN %d,%s\n",1<<RN(4),LstSub(RN(3),"OC_NOP\00\00xCC\0")); return;
    case 3: CatPrint(d,"%s @@%d\n",LstSub(RN(7),"JMP\0JMP I32\0CALL\0JE\0JNE I8\0LOOP\0JCXZ\0"),RN(4)); return;
    case 4: CatPrint(d,"%s _L%c%d\n",LstSub(RN(5),"JMP\0JMP I32\0CALL\0JE\0JNE I32\0"),'A'+RN(3),bk); return;
    case 5: CatPrint(d,"%s U%d %d*2+3\n",LstSub(RN(3),"PUSH\0ADD EAX,\0MOV AX,\0"),8<<RN(3),RN(500)); return;
  }
  o=ops[RN(ops_num)]; f=&o->ins[RN(o->inst_entry_cnt)];
  CatPrint(d,"%s ",o->str);
  if (f->arg1) {Arg(d,f->arg1); if (f->arg2) {CatPrint(d,","); Arg(d,f->arg2);}}
  CatPrint(d,"\n");
}
U0 TBlk(I64 n) {
  I64 k,i,j,m,r1,r2,n1,n2,both=0,none=0,bytes=0; U8 st[8192],*a1,*a2,*b1,*b2; CHashTable *old=Fs->hash_table;
  for (k=0;k<n;k++) {
    bk=k; StrPrint(la,"_LA%d",k); StrPrint(lb,"_LB%d",k);
    StrPrint(st,"asm {%z\n%s::\n",RN(8)," \0 USE16\0 USE32\0",la);
    m=RN(8)+1; j=RN(m);
    for (i=0;i<4 || i<m;i++) {if (i<4) CatPrint(st,"@@%d: ",i); if (i==j) CatPrint(st,"_LC%d:\n",k); if (i<m) Line(st);}
    CatPrint(st,"%s::\nUSE64\n}\n12345;",lb);
    Silent(TRUE);
    Fs->hash_table=tosrun_asm; r1=(*tput)(st); a1=Lab(la,tosrun_asm); b1=Lab(lb,tosrun_asm); Fs->hash_table=old;
    for (i=0;st[i];i++) if (st[i]=='_' && st[i+1]=='L' && (st[i+2]=='A' || st[i+2]=='B' || st[i+2]=='C')) st[i+1]='M';
    la[1]=lb[1]='M';
    r2=OPut(st); a2=Lab(la,o_hash); b2=Lab(lb,o_hash);
    Silent(FALSE);
    all_num++;
    if (r1!=r2) {if (Bad("only one compiles")) "TOSRUN %d, TempleOS %d: %s\n",r1,r2,st;}
    else if (r1==12345) {
      both++; n1=b1-a1; n2=b2-a2; bytes+=n1;
      if ((n1!=n2 || !Same2(a1,a2,n1)) && Bad("code")) {"%s\n  %P %P  TOSRUN      ",st,a1,a2; for (i=0;i<n1 && i<64;i++) "%02X ",a1[i]; "\n  TempleOS "; for (i=0;i<n2 && i<64;i++) "%02X ",a2[i]; "\n";}
    } else none++;
  }
  "%d compiled by both (%d bytes), %d by none\n",both,bytes,none;
}
Ops; lim_left=12; RSeed(5); TBlk(3000); Sum;
