//test: very long and deeply nested print formats, asm, DolDoc texts and paths
//expect: P1 fine
//expect: P2 fine
//expect: P4 fine
//expect: P5 fine
//expect: P6 fine
//expect: P7 fine
//expect: A1 fine
//expect: A2 fine
//expect: A3 fine
//expect: A4 fine
//expect: A5 fine
//expect: A6 fine
//expect: D1 fine
//expect: D2 fine
//expect: D3 fine
//expect: D4 fine
//expect: D5 fine
//expect: D6 fine
//expect: D7 fine
//expect: S2 fine
//expect: S3 fine
//expect: S4 fine
//expect: S5 fine
//expect: all done
U0 Try(U8 *name,U0 (*f)())
{
  try {(*f)(); "%s fine\n",name;}
  catch {"%s %c\n",name,Fs->except_ch; Fs->catch_except=TRUE;}
}
U0 P1() {U8 *s=MStrPrint("%1000000d",5); if (StrLen(s)!=1000000) throw('len'); Free(s);}
U0 P2() {U8 *s=MStrPrint("%-3000000s|","x"); if (StrLen(s)!=3000001) throw('len'); Free(s);}
U0 P4() {U8 *s=MStrPrint("%.100000f",1.5); Free(s);}
U0 P5() {U8 *s=MStrPrint("%300.200e %1000.500g %05000n",1e300,1e-300,1.0); Free(s);}
U0 P6() {U8 *s=MStrPrint("%h1000000c",'x'); Free(s);}
U0 P7()
{
  U8 *f=MAlloc(2000001),*s; I64 i;
  for (i=0;i<2000000;i+=2) {f[i]='%'; f[i+1]='%';}
  f[i]=0; s=MStrPrint(f); if (StrLen(s)!=1000000) throw('len'); Free(s); Free(f);
}
U8 *Rep(U8 *a,U8 *x,I64 n,U8 *b)
{
  I64 l=StrLen(x),i; U8 *r=MAlloc(StrLen(a)+n*l+StrLen(b)+1),*p=r;
  StrCpy(p,a); p+=StrLen(a);
  for (i=0;i<n;i++) {MemCpy(p,x,l); p+=l;}
  StrCpy(p,b); return r;
}
U0 A1() {U8 *a=Rep("asm {_AA1:: DU64 ","(",20000,"1"),*b=Rep(a,")",20000,";}\n"); ExePutS(b); Free(a); Free(b);}
U0 A2() {U8 *a=Rep("asm {_AA2:: DU64 1","+1",200000,";}\n"); ExePutS(a); Free(a);}
U0 A3() {U8 *a=Rep("asm {_AA3:: DU64 ","-",100000,"1;}\n"); ExePutS(a); Free(a);}
U0 A4() {U8 *a=Rep("asm {_AA4::\n","NOP\n",200000,"RET\n}\n"); ExePutS(a); Free(a);}
U0 A5() {U8 *a=Rep("asm {_AA5:: DU8 0","xyz",100000,";}\n"); ExePutS(a); Free(a);}
U0 A6() {U8 *a=Rep("asm {_AA6:: DU8 \"","long ",200000,"\";}\n"); ExePutS(a); Free(a);}
U0 D1() {U8 *a=Rep("","$TR,\"a\"$\n$ID,2$",20000,"end"); CDoc *d=DocNew; DocPrint(d,"%s",a); DocRecalc(d); DocDel(d); Free(a);}
U0 D2() {U8 *a=Rep("$TX,\"","x",1000000,"\"$"); CDoc *d=DocNew; DocPrint(d,"%s",a); DocRecalc(d); DocDel(d); Free(a);}
U0 D3() {U8 *a=Rep("$LK,\"a\",A=\"","FI:",300000,"\"$"); CDoc *d=DocNew; DocPrint(d,"%s",a); DocRecalc(d); DocDel(d); Free(a);}
U0 D4() {U8 *a=Rep("","$",1000001,""); CDoc *d=DocNew; DocPrint(d,"%s",a); DocRecalc(d); DocDel(d); Free(a);}
U0 D5() {U8 *a=Rep("$","TR,",200000,""); CDoc *d=DocNew; DocPrint(d,"%s",a); DocRecalc(d); DocDel(d); Free(a);}
U0 D6() {U8 *a=Rep("","word ",400000,""); CDoc *d=DocNew; DocPrint(d,"%s",a); DocRecalc(d); DocDel(d); Free(a);}
U0 D7() {U8 *a=Rep("","$MA,\"m\",LM=\"",50000,""); CDoc *d=DocNew; DocPrint(d,"%s",a); DocRecalc(d); DocDel(d); Free(a);}
U0 S2() {U8 *a=Rep("","/..",30000,""),*b=DirNameAbs(a); Free(b); Free(a);}
U0 S3() {U8 *a=Rep("","*",3000,"b"),*b=Rep("","a",3000,""); WildMatch(b,a); Free(a); Free(b);}
U0 S4() {U8 *a=Rep("","9",1000000,""); Str2I64(a); Str2F64(a); Str2Date(a); Free(a);}
U0 S5()
{//A path of 300,000 folders: each is looked at once.
  I64 i;
  U8 *s=MAlloc(600008),*r;
  F64 t0=tS;
  StrCpy(s,"C:/");
  for (i=0;i<300000;i++) {s[i*2+3]='A'+i%26; s[i*2+4]='/';}
  s[600002]=0;
  r=FileNameAbs(s);
  if (StrCmp(r,s)) throw('path');
  Free(r);
  StrCpy(s+599991,"../../..");
  r=DirNameAbs(s);
  if (StrLen(r)!=599984 || StrNCmp(r,s,599984)) throw('path');
  Free(r);
  Free(s);
  if (tS-t0>1) throw('slow');
}
Try("P1",&P1);
Try("P2",&P2);
Try("P4",&P4);
Try("P5",&P5);
Try("P6",&P6);
Try("P7",&P7);
Try("A1",&A1);
Try("A2",&A2);
Try("A3",&A3);
Try("A4",&A4);
Try("A5",&A5);
Try("A6",&A6);
Try("D1",&D1);
Try("D2",&D2);
Try("D3",&D3);
Try("D4",&D4);
Try("D5",&D5);
Try("D6",&D6);
Try("D7",&D7);
Try("S2",&S2);
Try("S3",&S3);
Try("S4",&S4);
Try("S5",&S5);
"all done\n";
