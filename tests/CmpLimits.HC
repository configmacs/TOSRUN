//test: what is too big, too much or declared wrongly is an error for the compiler, not the end of TOSRUN
//rc: 0
//expect: frame 100 KB: 3
//expect: frame 3 MB: 3
//expect-re: frame 5 GB: .*Local vars limited to 2 GB
//expect: array 2^64: OutMem
//expect: array 2^62: OutMem
//expect: array with values: OutMem
//expect: class: OutMem
//expect: locals: OutMem
//expect: static: OutMem
//expect: members of an array of arrays: OutMem
//expect: case range at the end: 20
//expect-re: case range too long: .*switch range error
//expect-re: double case: .*Duplicate case
//expect-re: list that ends too soon: .*Missing expression
//expect: DUP: 1
//expect: DUP of 100 MB: 100000000
//expect: DUP too much: OutMem
//expect: DUP less than none: 1
//expect: DUP of a label: 1
//expect: BINFILE: 1
//expect-re: 70 args: .*Too many args
//expect-re: _intern without args: .*Too few args
//expect-re: exe with an error: .*ERROR
//expect: exe after that: 12
//expect-re: undefined label in asm: .*Undefined sym
//expect: all is well
U0 T(U8 *what,U8 *code)
{//What code gives, or the exception.
  I64 r;
  "%s: ",what;
  try {
    r=ExePutS(code);
    "%d\n",r;
  } catch {
    "%c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
}

T("frame 100 KB",
"I64 CF1() {U8 a[100000]; a[0]=1; a[99999]=2; return a[0]+a[99999];} CF1;");
T("frame 3 MB",
"I64 CF2() {U8 a[3000000]; a[0]=1; a[2999999]=2; return a[0]+a[2999999];} CF2;");
T("frame 5 GB",
"I64 CF3() {U8 a[5000000000]; a[0]=1; return a[0];} CF3;");
T("array 2^64","U8 cg1[0x4000000000000000][4];");
T("array 2^62","U8 cg2[0x4000000000000000];");
T("array with values","U8 cg3[0x4000000000000000]={1};");
T("class","class CgX {I64 a[0x1000000000000000],b[0x1000000000000000];};");
T("locals","U0 CF4() {I64 a[0x300000000000000],b[0x300000000000000],"
"c[0x300000000000000]; a[0]=1;}");
T("static","U0 CF5() {static I64 a[0x1000000000000000]; a[0]=1;}");
T("members of an array of arrays",
"class CgY {U8 a[0x100000000]; }; CgY cg4[0x100000000][0x100000000];");
T("case range at the end",
"I64 CS1(I64 i) {switch (i) {"
"case 0x7FFFFFFFFFFFFFF0...0x7FFFFFFFFFFFFFFF: return 2;} return 0;}"
"CS1(0x7FFFFFFFFFFFFFFF)*10+CS1(5);");
T("case range too long",
"I64 CS2(I64 i) {switch (i) {"
"case -0x7FFFFFFFFFFFFFFF...0x7FFFFFFFFFFFFFFF: return 2;} return 0;}");
T("double case",
"I64 CS3(I64 i) {switch (i) {case 1: return 2; case 2: case 1: return 3;}"
"return 0;}");
T("list that ends too soon","I64 cg5[4]={1,2,;");
T("DUP",
"asm {CDU1:: DU16 100000 DUP(0x1234); DU32 3 DUP(0x55667788),9;}"
"I64 cdi,cds=0; for (cdi=0;cdi<100000;cdi++) cds+=CDU1(U16 *)[cdi];"
"cds==100000*0x1234 && CDU1(U8 *)[200000]==0x88 && CDU1(U8 *)[200011]==0x55 &&"
"CDU1(U8 *)[200012]==9 && !CDU1(U8 *)[200013];");
T("DUP of 100 MB",
"asm {CDU2:: DU8 100000000 DUP(7); CDU3:: DU8 1;} CDU3(U8 *)-CDU2(U8 *);");
T("DUP too much","asm {CDU4:: DU64 1000000000000000000 DUP(0);}");
T("DUP less than none",
"asm {CDU5:: DU8 0-5 DUP(1); DU8 0 DUP(1); CDU6:: DU8 1;}"
"CDU5(U8 *)==CDU6(U8 *);");
T("DUP of a label",
"asm {CDU7:: DU64 3 DUP(CDU7); CDU8:: DU64 3 DUP(CDU7+8);}"
"CDU7(I64 *)[2]==CDU7(I64) && CDU7(I64 *)[5]==CDU7(I64)+8 &&"
"CDU8(I64)-CDU7(I64)==24;");
FileWrite("~/CmpLimits.BIN","0123456789",10);
T("BINFILE",
"asm {CDU9:: BINFILE \"~/CmpLimits.BIN\"; DU8 '!';}"
"!MemCmp(CDU9(U8 *),\"0123456789!\",11);");
Del("~/CmpLimits.BIN");

U0 Many()
{//A function of the kernel's own, declared with 70 args
  U8 *st=StrNew("_extern _STRCMP I64 CMany("),*st2;
  I64 i;
  for (i=0;i<70;i++) {
    st2=MStrPrint("%sI64 a%d,",st,i);
    Free(st);
    st=st2;
  }
  st2=MStrPrint("%sI64 a70);",st);
  Free(st);
  T("70 args",st2);
  Free(st2);
}
Many;
T("_intern without args","_intern IC_BT Bool CBt(); CBt();");
T("exe with an error","#exe {StreamPrint(\"5;\"); 1+;} 6;");
T("exe after that","#exe {StreamPrint(\"5+\");} 7;");
T("undefined label in asm","asm {JMP CNoSuchLabel;}");
"all is well\n";
