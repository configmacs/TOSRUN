//test: Cmp() makes a module of one's own with TempleOS's compiler, and Load() runs it
//rc: 0
//expect: compiled, errors: 0
//expect: Unresolved Reference:Later
//expect: main of the module: 7
//expect: loaded: 1
//expect: one two 71 2999.75 499500 7 abc 5 2.500 1
//expect: 1 1 1
//expect: caught in the module
//expect:  2.255684547
//expect: 8*3+1 is 25
//expect: returns 210
//expect: FS in its asm: 1
//expect: its name: &ModTest+0x0000
//expect: in the table: 1, still missing: 0
//expect: a mistake: 1 errors
//expect: an exception in #exe{}: Oops
//expect: File not found
//expect: no such source: 0 errors
//expect: no such module: 0
//expect: not a module: BinModul
//expect: and after all that: 0 errors
//Its strings, F64s, tables, switches, globals on the data heap, try blocks,
//Fs and Gs, imports, exports, and an import that is defined only later.
//8*3+Tried(1): the 24 is in R9, and TempleOS's compiler knows of nothing in
//Tried() that changes R9.  It calls SysTry() and SysUntry() there.
U0 W(U8 *name,U8 *text) {FileWrite(name,text,StrLen(text));}
DirMk("::/Tmp");
W("::/Tmp/M1.HC.Z",
"#include \"::/Kernel/KernelA.HH\"\n"
"#include \"::/Compiler/CompilerA.HH\"\n"
"#exe {Option(OPTf_EXTERNS_TO_IMPORTS,ON);};\n"
"#include \"::/Kernel/KernelB.HH\"\n"
"#include \"::/Kernel/KernelC.HH\"\n"
"#include \"::/Compiler/CompilerB.HH\"\n"
"#exe {Option(OPTf_EXTERNS_TO_IMPORTS,OFF);};\n"
"import I64 Later(I64 x);\n"
"I64 counter=7;\n"
"U8 *names[3]={\"zero\",\"one\",\"two\"};\n"
"F64 fs[4]={1.5,2.25,3e3,-4.0};\n"
"class CP {I64 a; U8 b[8]; F64 f;};\n"
"#exe {Option(OPTf_GLBLS_ON_DATA_HEAP,ON);};\n"
"I64 onheap[1000];\n"
"CP p;\n"
"#exe {Option(OPTf_GLBLS_ON_DATA_HEAP,OFF);};\n"
"I64 Sw(I64 i) {switch (i) {case 1: return 10; case 2: return 20; case 5...9: return 59; case 300: return 3; default: return -1;}}\n"
"F64 Sum() {F64 s=0; I64 i; for (i=0;i<4;i++) s+=fs[i]; return s;}\n"
"I64 Tried(I64 noreg n) {I64 noreg s=0; try {s=n;} catch {s=2;} return s;}\n"
"I64 Behind(I64 noreg r) {return r*3+Tried(1);}\n"
"public I64 ModTest(I64 n)\n"
"{\n"
"  I64 i,r=0;\n"
"  CP *q=CAlloc(sizeof(CP));\n"
"  q->a=n; StrCpy(q->b,\"abc\"); q->f=n/2.0;\n"
"  for (i=0;i<1000;i++) onheap[i]=i;\n"
"  for (i=0;i<1000;i++) r+=onheap[i];\n"
"  \"%s %s %d %5.2f %d %d %s %d %5.3f %d\\n\",names[1],names[n%3],Sw(7)+Sw(1)+Sw(300)+Sw(4),Sum,r,counter++,q->b,q->a,q->f,mp_cnt>0;\n"
"  \"%d %d %d\\n\",Fs==Fs->addr,Gs->num==Fs->gs->num,Fs->hash_table!=NULL;\n"
"  try {throw('Mod');} catch {if (Fs->except_ch=='Mod') \"caught in the module\\n\"; Fs->catch_except=TRUE;}\n"
"  p.f=Sqrt(2.0)+Sin(1.0); \"%12.9f\\n\",p.f;\n"
"  \"8*3+1 is %d\\n\",Behind(8);\n"
"  Free(q);\n"
"  return Later(n)*2;\n"
"}\n"
"\"main of the module: %d\\n\",counter;\n"
"asm {\nMOD_ASM::\tXOR RAX,RAX\n\tMOV RAX,FS:CTask.addr[RAX]\n\tRET\n}\n"
);
"compiled, errors: %d\n",Cmp("::/Tmp/M1.HC.Z","::/Tmp/M1","::/Tmp/M1");
CBinFile *b=Load("::/Tmp/M1");
"loaded: %d\n",b!=NULL;
I64 Later(I64 x) {return x+100;}
extern I64 ModTest(I64 n);
"returns %d\n",ModTest(5);
extern CTask *MOD_ASM();
"FS in its asm: %d\n",MOD_ASM==Fs;
"its name: %P\n",&ModTest;
"in the table: %d, still missing: %d\n",HashFind("/Tmp/M1",Fs->hash_table,HTT_MODULE)!=NULL,
	HashFind("Later",Fs->hash_table,HTT_IMPORT_SYS_SYM)!=NULL;
U0 E(U8 *what,U8 *src)
{//What Cmp() says to a source with a mistake in it.
  I64 r;
  W("::/Tmp/E1.HC.Z",src);
  try {
    r=Cmp("::/Tmp/E1.HC.Z",,"::/Tmp/E1");
    "\n%s: %d errors\n",what,r;
  } catch {
    "\n%s: %c\n",what,Fs->except_ch;
    Fs->catch_except=TRUE;
  }
}
E("a mistake","I64 F( {\n");
E("an exception in #exe{}","#exe {throw('Oops',TRUE);}\n");
"no such source: %d errors\n",Cmp("::/Tmp/Nothing.HC.Z",,"::/Tmp/E3");
"no such module: %d\n",Load("::/Tmp/Nothing")!=NULL;
W("::/Tmp/Bad.BIN.Z","This is no module, whatever its name says it is.");
try
  Load("::/Tmp/Bad");
catch {
  "not a module: %c\n",Fs->except_ch;
  Fs->catch_except=TRUE;
}
"and after all that: %d errors\n",Cmp("::/Tmp/M1.HC.Z",,"::/Tmp/M1");
