//test: the unassembler: NOPs as TempleOS shows them, names of interrupts, more prefixes than an instruction can have, which of equal forms
//expect-re: &Nops\+0x[0-9A-F]+ 90 +XCHG\s+U32 EAX,U32 EAX
//expect-re: &Nops\+0x[0-9A-F]+ 6690 +XCHG\s+U16 AX,U16 AX
//expect-re: &Nops\+0x[0-9A-F]+ 488D2424 +LEA\s+U64 RSP,U64 \[RSP\]
//expect-re: &Nops\+0x[0-9A-F]+ EB00 +JMP\s+I8 &Nops\+0x
//expect-re: &Nops\+0x[0-9A-F]+ 4891 +XCHG\s+U64 RCX,U64 RAX
//expect-re: CD03 +INT\s+U8 03 Breakpoint
//expect: 5 of 15 bytes
//expect: forms: ok
U0 Nops()
{
  asm {
    NOP
    NOP2
    LEA RSP,0[RSP]
    JMP @@05
@@05:
    XCHG RAX,RCX
  }
}
U8 *nops=&Nops;
while (nops[0]!=0x90 || nops[1]!=0x66 || nops[2]!=0x90) nops++;
Un(nops,0x18);

U8 int3[4]={0xCD,3,0x90,0x90};
Un(int3,2);
U0 Prefixes()
{
  U8 *b=MAlloc(128);
  MemSet(b,0x66,128);
  "%d of 15 bytes\n",Un(b,64);
  Free(b);
}
Prefixes;

//The answers of TempleOS's own unassembler, where the order of equal forms or the name of a fixed register matters.
I64 bad=0;
U0 Chk(U8 *hex,U8 *want)
{
  U8 b[32],st[4],out[1024],*rip=b; I64 i;
  MemSet(b,0x90,32);
  st[2]=0;
  for (i=0;hex[2*i];i++) {st[0]=hex[2*i]; st[1]=hex[2*i+1]; b[i]=Str2I64(st,16);}
  Ui(out,&rip,64,,TRUE);
  if (StrCmp(out,want) || rip-b!=i) {bad++; "%s: %d bytes, %Q instead of %Q\n",hex,rip-b,out,want;}
}
Chk("1E","PUSH\tDS\n");
Chk("16","PUSH\tSS\n");
Chk("0FA0","PUSH\tFS\n");
Chk("DFE5","FCOMIP\tST0\n");
Chk("B23C","MOV\tU8 DL,U8 3C\n");
Chk("E4D2","IN\tU8 AL,I8 D2\n");
Chk("BC50CF19BE","MOV\tU32 ESP,I32 BE19CF50\n");
Chk("2E40C11245","RCL\tU32 CS:[RDX],I8 45\n");
Chk("662E93","XCHG\tU16 AX,U16 BX\n");
Chk("4A87EA","XCHG\tU64 RBP,U64 RDX\n");
Chk("146B","ADC\tU8 AL,U8 6B\n");
Chk("42697EDF1BB92634","IMUL2\tU32 DF[RSI],I32 3426B91B\n");
//SSE2, which TOSRUN's compiler calculates F64s with
Chk("F20F1045F8","MOVSD\tXMM0,U64 F8[RBP]\n");
Chk("F2440F114D10","MOVSD\tU64 10[RBP],XMM9\n");
Chk("F2420F1104F3","MOVSD\tU64 [RBX+R14*8],XMM0\n");
Chk("0F28CA","MOVAPS\tXMM1,XMM2\n");
Chk("0F57C0","XORPS\tXMM0,XMM0\n");
Chk("0F54CA","ANDPS\tXMM1,XMM2\n");
Chk("660F2E45F8","UCOMISD\tXMM0,U64 F8[RBP]\n");
Chk("66410F2EC1","UCOMISD\tXMM0,XMM9\n");
Chk("F20F58C1","ADDSD\tXMM0,XMM1\n");
Chk("F20F59C1","MULSD\tXMM0,XMM1\n");
Chk("F20F5CC1","SUBSD\tXMM0,XMM1\n");
Chk("F20F5E4008","DIVSD\tXMM0,U64 08[RAX]\n");
Chk("F2480F2ACE","CVTSI2SD\tXMM1,U64 RSI\n");
Chk("F24C0F2C75F8","CVTTSD2SI\tU64 R14,U64 F8[RBP]\n");
Chk("66480F6EC0","MOVQ\tXMM0,U64 RAX\n");
Chk("66490F7EC3","MOVQ\tU64 R11,XMM0\n");
Chk("660F7ED1","MOVD\tU32 ECX,XMM2\n");
Chk("F30F7E4510","MOVQ\tXMM0,U64 10[RBP]\n");
//All of a function with F64s: it ends with its RET1
F64 Floats(F64 a,F64 *p,I64 i)
{
  F64 b=a*2.5+p[1];
  if (b<0.0) b=-b;
  if (a==b) b=Sqrt(a);
  b-=i; b/=3.0; i=b; p[i]=Abs(b);
  return b+i;
}
U0 Whole()
{
  U8 *r=&Floats,*e=r+MSize(r),*st,*last,out[1024];
  I64 n=0;
  last=StrNew("");
  while (r<e && StrNCmp(last,"RET",3)) {
    Ui(out,&r,64,,TRUE);
    if (StrMatch("LOCK",out) || StrMatch("WBINVD",out) || StrMatch("CR4",out)) {bad++; "in Floats(): %s",out;}
    if (StrMatch("XMM",out)) n++;
    Free(last);
    last=StrNew(out);
  }
  if (n<12 || StrCmp(last,"RET1\tI16 0018\n")) {bad++; "%d with XMM registers, then %Q\n",n,last;}
}
Whole;
if (!bad) "forms: ok\n";
