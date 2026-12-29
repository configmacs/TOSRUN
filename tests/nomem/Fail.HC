//The operations of tests/nomem.py, each with its 1st, 2nd, 3rd ... allocation
//failing: Main(name,function,step).  An operation is a function OpNAME(), which
//answers TRUE if it came out right.  It must work any number of times, and leave
//nothing behind that is in its way the next time.
#define FAIL_MARK 0xFA11FA11	//See HOOK in nomem.py.
#define TEXT_SIZE 100000

Option(OPTf_WARN_UNUSED_VAR,OFF);

U8 *bytes=MAlloc(TEXT_SIZE+1);
U0 TextFill()
{
  I64 i;
  for (i=0;i<TEXT_SIZE;i++) bytes[i]='a'+(i*i>>5)%23;
  bytes[TEXT_SIZE]=0;
}
TextFill;

/* ------------------------------------------------------------ the compiler */

U8 *src_all=
"#define TWICE (2*THRICE)\n#define THRICE 3\n"
"class COp {I64 a,b; F64 f; U8 name[16]; COp *next;};\n"
"class COp2:COp {I32 x[3][4] format \"%d\" data 5; I64 (*fp)(I64 n);};\n"
"I64 union UOp {I8i i8[8]; I64i i;};\n"
"I64 OpG(I64 a=3,I64 b=4,...) {I64 i,s=a*b; for (i=0;i<argc;i++) s+=argv[i]; return s;}\n"
"F64 OpF(F64 x) {return Sin(x)*Sin(x)+Cos(x)*Cos(x);}\n"
"asm {\n_OP_ADD::\n MOV RAX,U64 8[RSP]\n ADD RAX,U64 16[RSP]\n JMP @@05\n NOP2\n@@05: RET1 16\n"
"OP_TBL:: DU32 1,2,3,4,OP_TBL; DU8 \"text\",0,7 DUP(3);\n ALIGN 8,OC_NOP\n}\n"
"_extern _OP_ADD I64 OpAdd(I64 a,I64 b);\n"
"I64 op_tbl[5]={1,2,3,4,5};\nU8 *op_strs[]={\"abc\",\"def\",\"ghi\"};\n"
"COp op_c={1,2,3.5,\"nm\",NULL};\n"
"I64 OpSw(I64 n) {I64 r=0; switch (n) {case 1: r=10; break; start: r=5; case 2: r+=20; break; "
"case 3...6: r+=30; break; end: case 100: r=7; break; default: r=9;} return r;}\n"
"I64 OpTry(I64 n) {I64 r=0; try {if (n) throw('Op1',TRUE); r=1;} catch {r=2; Fs->catch_except=TRUE;} return r;}\n"
"I64 OpGoto(I64 n) {I64 s=0;\nagain:\ns+=n--; if (n>0) goto again; return s;}\n"
"I64 OpAsm(I64 n) {I64 r;\n asm {\n MOV RAX,U64 &n[RBP]\n@@1: ADD RAX,2\n CMP RAX,100\n JB @@1\n MOV U64 &r[RBP],RAX\n}\n return r;}\n"
"I64 op_sum=0;\n"
"I64 OpAll()\n{\n  COp2 *c=CAlloc(sizeof(COp2)); UOp u; I64 reg i,s=0; U8 *st; static I64 st_cnt=5,st_tbl[3]={1,2,3};\n"
"  c->x[1][2]=7; c->fp=&OpGoto; u.i=0x0102030405060708;\n"
"  for (i=0;i<8;i++) s+=u.i8[i];\n  s+=c->x[1][2]+(*c->fp)(4)+OpG+OpG(1,2,3,4)+OpAdd(5,6)+TWICE;\n"
"  s+=OpSw(1)+OpSw(2)+OpSw(4)+OpSw(100)+OpSw(-5)+OpTry(0)+OpTry(1)+op_tbl[3]+op_strs[1][1]+op_c.b+st_cnt+st_tbl[2]+OpAsm(5);\n"
"  if (0.99<OpF(2.0)<1.01 && !StrCmp(op_c.name,\"nm\")) s+=1000;\n"
"  st=MStrPrint(\"%d %s\",s,\"x\" \"y\"); s+=StrLen(st); Free(st); Free(c); lock s++; return s;\n}\n"
"#if 1\n#exe {StreamPrint(\"op_sum=OpAll+%d;\\n\",1+1);}\n#else\nsyntax error\n#endif\n"
"#define OPLAST 5\n#ifdef OPLAST\nop_sum+=OPLAST;\n#endif\n";
FileWrite("B:/All.HC",src_all,StrLen(src_all));
I64 all_sum=0;
Bool OpCompile()
{
  I64 r;
  ExeFile("B:/All.HC");
  r=ExePutS("op_sum;");
  if (!all_sum) all_sum=r;
  return r==all_sum && r>1000;
}
Bool OpLine()
{
  return ExePutS("I64 LineF(I64 n) {I64 i,s=0; for (i=0;i<n;i++) s+=i*i; return s;} LineF(10);")==285;
}
U8 *src_bad=
"x_y+5;\0"
"I64 BadF(I64 a) {return a+;}\0"
"I64 BadG() {goto nowhere; return 1;}\0"
"I64 BadG() {I64 a; a=1; {switch (a) {case 1: case 1: ;}} return a;}\0"
"class CBadC {I64 a; U8 *b}\0"
"class CBadD {I64 a; I64 a;};\0"
"asm {\n MOV RAX,[RBX\n}\0"
"asm {\n JMP BAD_LABEL\n MOV EAX,5+@@7\n}\0"
"I64 BadH() {asm {\n JMP I8 @@9\n DU8 300 DUP(0);\n@@9:\n} return 1;}\0"
"#include \"NoSuchFile\"\n\0"
"\"text without an end\0"
"I64 bad_tbl[3]={1,2,3\0"
"#define BAD_A BAD_A+1\nBAD_A;\0"
"5+(6*7;\0"
"#if 5\n1;\0"
"U8 *bad_st=\"abc\"+;\0"
"I64 BadI(I64 a=q_w) {return a;}\0"
"try {throw('Bad',TRUE);} catch {Fs->catch_except=TRUE; x_y;}\0";
Bool OpErrors()
{
  I64 i;
  U8 *st=src_bad;
  while (*st) {
    ExePutS(st);
    st+=StrLen(st)+1;
  }
  return ExePutS("2+3;")==5;
}
U0 FileText(U8 *name,U8 *st) {FileWrite(name,st,StrLen(st));}
FileText("B:/Inc1.HC","I64 inc1=1;\n#include \"B:/Inc2\"\ninc1+=inc2;\n");
FileText("B:/Inc2.HC.Z","I64 inc2=10;\n#exe {\n#include \"B:/Inc3\"\nStreamPrint(\"inc2+=%d;\\n\",inc3);}\ninc2++;\n");
FileText("B:/Inc3.HC","#help_index \"Inc\"\nI64 inc3=100;\n#define INC_D 1000\ninc3+=INC_D;\n");
Bool OpInclude()
{
  ExePutS("#include \"B:/Inc1\"\n");
  return ExePutS("inc1;")==1112;
}
FileText("B:/Doc.HC.Z","I64 doc_n=1;$$LK,\"link\",A=\"FI:B:/Inc1.HC\"$$\n"
"U8 *doc_st=\"$$$$ and $$RED$$red$$FG$$ and $$LK,\\\"Print\\\",A=\\\"MN:Print\\\"$$\";\ndoc_n+=StrLen(doc_st);\n");
Bool OpDolDoc()
{//Source with DolDoc in it, and one from a document.
  CDoc *doc=DocNew;
  I64 n;
  ExeFile("B:/Doc.HC.Z");
  n=ExePutS("doc_n;");
  DocPrint(doc,"I64 doc_m=5;\n$$RED$$doc_m+=6;$$FG$$\n");
  ExeDoc(doc);
  DocDel(doc);
  return n>20 && ExePutS("doc_m;")==11;
}
Bool OpExe()
{
  I64 n;
  FileText("B:/Exe.HC","#exe {StreamPrint(\"I64 exe_n=%d;\",StreamExePrint(\"%d;\",7));}\nU8 exe_buf[70000],*exe_dir=#exe {StreamDir;};\n"
	"asm {\nEXE_TBL:: DU8 70000 DUP(1);\n}\n_extern EXE_TBL U8 exe_tbl[70000];\nexe_n+=exe_tbl[69999];\n");
  ExeFile("B:/Exe.HC");
  n=ExePrint("%d+%d;",2,3)+ExePrint2("exe_n;");
  return n==5+8;
}
Bool OpLex()
{
  CCmpCtrl *cc=CmpCtrlNew(StrNew("one \"two three\" 45 6.5 'a' /*c*/ += OP_X"));
  I64 n=0;
  while (Lex(cc)) n++;
  CmpCtrlDel(cc);
  cc=CmpCtrlNew(StrNew("2*(3+4) 1.5+1 {5,6} rest of it END x"));
  Lex(cc);
  if (LexExpressionI64(cc)!=14 || LexExpressionF64(cc)!=2.5) n=0;
  LexPush(cc);
  Free(LexFirstRem(cc,"END"));
  LexPopRestore(cc);
  CmpCtrlDel(cc);
  return n==7;
}
Bool OpUnasm()
{
  I64 old=Fs->display_flags;
  Un(&OpLex,30);
  Uf("PopUpNoYes");
  return old==Fs->display_flags;
}

/* ------------------------------------------------------------ files */

Bool FileIs(U8 *name,U8 *want,I64 want_size)
{
  I64 size;
  U8 *b=FileRead(name,&size);
  Bool res=b && size==want_size && !MemCmp(b,want,size);
  Free(b);
  return res;
}
Bool op_moves=FALSE;	//This operation is in different folders.
Bool FilesIn(U8 *top)
{
  Bool res=TRUE;
  I64 i;
  U8 name[32];
  op_moves=TRUE;
  Cd(top);
  DirMk("D1"); DirMk("D1/D2");
  FileWrite("D1/D2/T.TXT.Z",bytes,TEXT_SIZE);
  if (!FileIs("D1/D2/T.TXT.Z",bytes,TEXT_SIZE)) res=FALSE;
  for (i=0;i<7;i++) {//A directory has a block for eight entries, and then two.
    StrPrint(name,"D1/D2/%d.TXT",i);
    FileWrite(name,bytes,i*300);
  }
  if (!FileIs("D1/D2/6.TXT",bytes,1800)) res=FALSE;
  CopyTree("D1","D3");
  if (!FileFind("D3/D2/T.TXT.Z")) res=FALSE;
  Move("D3/D2/T.TXT.Z","D3/U.TXT");
  if (!FileIs("D3/U.TXT",bytes,TEXT_SIZE)) res=FALSE;
  Copy("D3/U.TXT","D3/V.TXT.Z");
  if (!FileIs("D3/V.TXT.Z",bytes,TEXT_SIZE)) res=FALSE;
  Del("D3/*.TXT*");
  if (FileFind("D3/U.TXT")) res=FALSE;
  DelTree("D1"); DelTree("D3");
  if (IsDir("D1")||IsDir("D3")) res=FALSE;
  return res;
}
Bool OpFiles() {return FilesIn("B:/");}
Bool OpHostFiles() {return FilesIn("D:/");}
Bool OpFind()
{
  CDirEntry *de=FilesFind("::/Demo/*.HC*",FUF_RECURSE|FUF_FLATTEN_TREE),*e;
  I64 n=0;
  for (e=de;e;e=e->next) n++;
  DirTreeDel(de);
  return n>150;
}
Bool BlkFileIn(U8 *name)
{
  U8 *b=MAlloc(BLK_SIZE*4);
  CFile *f;
  Bool res;
  Del(name,,,FALSE);
  f=FOpen(name,"w",8);
  FBlkWrite(f,bytes,0,4); FBlkWrite(f,bytes+BLK_SIZE*4,,4);
  FClose(f);
  f=FOpen(name,"r");
  FBlkRead(f,b,2,4);
  res=FSize(f)>=BLK_SIZE*8 && !MemCmp(b,bytes+BLK_SIZE*2,BLK_SIZE*4);
  FClose(f);
  Free(b);
  Del(name,,,FALSE);
  return res;
}
Bool OpBlkFile() {return BlkFileIn("B:/Blk.DATA");}
Bool OpHostBlkFile() {return BlkFileIn("D:/Blk.DATA");}
Bool Same(U8 *st,U8 *want)
{
  Bool res=st && !StrCmp(st,want);
  Free(st);
  return res;
}
Bool OpNames()
{
  U8 *a,*b;
  I64 line;
  CDirContext *c;
  Bool res=TRUE;
  op_moves=TRUE;
  Cd("::/Demo");
  if (!Same(DirCur,"C:/Demo") || !Same(FileNameAbs("Print.HC"),"C:/Demo/Print.HC")) res=FALSE;
  if (!Same(DirNameAbs("../Doc"),"C:/Doc") || !Same(DirFile("C:/Demo/Snd","X","HC"),"C:/Demo/Snd/X.HC")) res=FALSE;
  Cd("B:/N1/N2",TRUE);
  if (!Same(DirCur,"B:/N1/N2")) res=FALSE;
  Cd("..");
  c=DirContextNew("N3/*.HC",TRUE,TRUE);
  if (!c || StrCmp(c->mask,"*.HC")) res=FALSE;
  DirContextDel(c);
  Cd("B:/");
  DelTree("B:/N1");
  if (!Same(ExtChg("x.y","ZZ"),"x.ZZ") || !Same(ExtDft("x","ZZ"),"x.ZZ")) res=FALSE;
  if (!Same(ToggleZorNotZ("x.HC"),"x.HC.Z") || !Same(ToggleZorNotZ("x.HC.Z"),"x.HC")) res=FALSE;
  ToFileLine("::/Demo/Print.HC,17",&a,&line);
  if (line!=17 || !StrFind("Print",a)) res=FALSE;
  Free(a);
  Free(b=FileNameTmpTxt);
  HomeSet("::/Home");
  return res;
}
Bool OpDir()
{
  I64 n;
  Silent;
  n=Dir("::/Demo/Snd/*",TRUE);
  Dir("::/Demo/Print.HC");
  DrvRep;
  Silent(OFF);
  return n>2;
}
Bool ResidentIn(U8 *name)
{//A file that also stays in memory.
  Bool res;
  FileWrite(name,bytes,5000,0,RS_ATTR_RESIDENT);
  res=FileIs(name,bytes,5000);
  FileWrite(name,bytes+100,6000,0,RS_ATTR_RESIDENT);
  if (!FileIs(name,bytes+100,6000)) res=FALSE;
  Del(name,,,FALSE);
  return res;
}
Bool OpResident() {return ResidentIn("B:/Res.TXT");}
Bool OpHostResident() {return ResidentIn("D:/Res.TXT");}
Bool OpDrives()
{
  Bool res;
  op_moves=TRUE;	//to B:
  res=!DskChk('B');
  DskChg('B');
  if (Let2BlkDevType('B')!=BDT_RAM || Drv2Let!='B') res=FALSE;
  return res;
}
Bool OpMount()
{//A: comes, is formatted, and goes.
  Bool res;
  CBlkDev *bd=BlkDevNextFreeSlot('A',BDT_RAM);
  op_moves=TRUE;	//to A:, by Fmt()
  bd->max_blk=0x1FF;
  bd->drv_offset=19<<2+(DVD_BLK_SIZE*2+DVD_BOOT_LOADER_SIZE)/BLK_SIZE;
  BlkDevAdd(bd,,TRUE,TRUE);
  FileWrite("A:/X.TXT",bytes,5000);
  res=FileIs("A:/X.TXT",bytes,5000);
  Fmt('A',,FALSE,FSt_REDSEA);
  if (FileFind("A:/X.TXT")) res=FALSE;
  Cd("B:/");
  Unmount('A');
  if (Let2Drv('A',FALSE)) res=FALSE;
  return res;
}
Bool OpIso()
{//A drive in a file on B:
  I64 let;
  Bool res;
  for (let='M';let<='S';let++)
    if (Let2Drv(let,FALSE)) Unmount(let);	//An exception left it.
  Silent;
  DirMk("B:/Iso"); DirMk("B:/Iso/Sub");
  FileWrite("B:/Iso/Sub/T.TXT",bytes,5000);
  RedSeaISO("B:/T.ISO.C","B:/Iso");
  let=MountFile("B:/T.ISO.C");
  res=let=='M' && FileIs("M:/Sub/T.TXT",bytes,5000);
  Unmount(let);
  Del("B:/T.ISO.C");
  Silent(OFF);
  return res;
}

/* ------------------------------------------------------------ texts */

Bool OpPrint()
{
  U8 *b=MStrPrint("%d %s %q %X %c %7.3f %D %T %z %h7d %P","-12"(I64),"abc","a\"b",255,'xy',3.14159,
	Now,Now,1,"NO\0YES\0",12345678,&OpNames),*c;
  Bool res=StrFind("abc",b) && StrFind("YES",b);
  c=MAlloc(StrLen(b)+2);
  StrCpy(c,"x");
  CatPrint(c,"%s",b);
  if (StrLen(c)!=StrLen(b)+1) res=FALSE;
  Free(b); Free(c);
  if (!Same(MStrPrint("%10d%*ts",5,7,"abc"),"         5    abc")) res=FALSE;
  if (!Same(MStrUtil("a \t b\n",SUF_REM_SPACES),"ab")) res=FALSE;
  if (!Same(StrUtil(StrNew(" a  b "),SUF_REM_LEADING|SUF_REM_TRAILING|SUF_SINGLE_SPACE),"a b")) res=FALSE;
  if (!Same(Tabs2Spaces("a\tb"),"a       b")) res=FALSE;
  if (!Same(MStrPrint("%$Q","a\"b"),"a\\\"b")) res=FALSE;
  U8 color_name[64];
  if (!Same(MStrUtil("  a",SUF_SCALE_INDENT,2.0),"    a") || Str2ColorU32("LTRED")!=LTRED || Str2ColorU16("BLUE")!=BLUE) res=FALSE;
  Color2Str(color_name,LTRED);
  Free(Char2KeyName('a')); Free(ScanCode2KeyName(SC_ESC));
  return res;
}
Bool OpScan()
{
  I64 i,d;
  F64 f;
  U8 buf[64],*st=buf;
  StrScan("77 abc 6.5 12/23/2026","%d %s %f %D",&i,&st,&f,&d);
  return i==77 && f==6.5 && d==Str2Date("12/23/2026") && !StrCmp(buf,"abc");
}
Bool OpDefs()
{
  U8 *st;
  DefineLoad("OP_DEF","one two");
  DefineLstLoad("ST_OPS","a\0b\0c\0");
  DefinePrint("OP_NUM","%d",55);
  st=Define("OP_NUM");
  return !StrCmp(Define("OP_DEF"),"one two") && !StrCmp(DefineSub(1,"ST_OPS"),"b") &&
	DefineMatch("c","ST_OPS")==2 && !StrCmp(st,"55");
}
Bool OpDoc()
{
  Bool res;
  U8 *b;
  CDoc *doc=DocNew("B:/Doc.DD",Fs),*doc2;
  DocPrint(doc,"$$RED$$Red$$FG$$ text\n$$LK,\"Link\",A=\"FI:::/Doc/Welcome.DD\"$$\n$$TR,\"Tree\"$$\n$$ID,2$$in it\n$$ID,-2$$");
  DocRecalc(doc);
  b=DocSave(doc);
  res=StrFind("Link",b) && StrFind("Tree",b);
  Free(b);
  DocWrite(doc);
  DocDel(doc);
  doc2=DocRead("B:/Doc.DD");
  if (!doc2 || !StrFind("Tree",b=DocSave(doc2))) res=FALSE;
  Free(b);
  DocDel(doc2);
  Del("B:/Doc.DD",,,FALSE);
  return res;
}
Bool OpWindow()
{//Texts of all kinds into the task's own window.
  "$$RED$$%s$$FG$$ %d\n","abc",5;
  'xyz\n';
  "" "%d\n",7;
  PutHex(255,4); PutKey('a'); PutS("abc\n");
  PrintWarn("%s\n","careful"); PrintErr("%s\n","wrong");
  PutFileLink("::/Demo/Print.HC"); PutDirLink("::/Demo");
  DocClear;
  return TRUE;
}

/* ------------------------------------------------------------ pictures */

Bool OpGr()
{
  CDC *dc=DCNew(100,80,Fs),*dc2;
  U8 *sp,*sp2;
  I64 n;
  Bool res;
  dc->color=RED;
  GrLine(dc,3,4,90,70); GrCircle(dc,50,40,20); GrRect(dc,5,5,10,10);
  dc->color=BLUE;
  n=GrFloodFill(dc,55,30);
  DCDepthBufAlloc(dc);
  sp=DC2Sprite(dc);
  sp2=SpriteInterpolate(0.3,sp,sp);
  Sprite3(dc,20,20,0,sp2);
  GrPrint(dc,5,50,"%s","text");
  GRWrite("B:/Pic.GR",dc);
  dc2=GRRead("B:/Pic.GR");
  res=dc2 && GrPeek(dc2,55,30)==GrPeek(dc,55,30) && n==556;
  DCDel(dc2);
  Del("B:/Pic.GR",,,FALSE);
  Free(sp); Free(sp2);
  DCDel(dc);
  dc=DCAlias(,Fs);
  dc->flags|=DCF_TRANSFORMATION;
  Mat4x4RotX(dc->r,1.0);
  DCMat4x4Set(dc,dc->r);
  GrLine3(dc,1,2,3,4,5,6);
  DCDel(dc);
  return res;
}
Bool OpSpriteCode()
{
  CDC *dc=DCNew(16,10,Fs);
  U8 *sp,*b;
  CDoc *doc;
  Bool res;
  dc->color=RED;
  GrCircle(dc,8,5,3);
  sp=DC2Sprite(dc);
  doc=DocNew(,Fs);
  Sprite2Code(doc,sp);
  b=DocSave(doc);
  res=StrLen(b)>5;
  Free(b);
  DocDel(doc);
  Free(sp);
  DCDel(dc);
  return res;
}

/* ------------------------------------------------------------ lists and tables */

Bool OpHash()
{
  CHashTable *t=HashTableNew(256);
  CHashGeneric *h;
  I64 i,n=0;
  for (i=0;i<20;i++) {
    h=CAlloc(sizeof(CHashGeneric));
    h->str=MStrPrint("Name%d",i);
    h->type=HTT_KEYWORD;
    h->user_data0=i;
    HashAdd(h,t);
  }
  for (i=0;i<20;i++) {
    h=HashFind("Name7",t,HTT_KEYWORD);
    if (h && h->user_data0==7) n++;
  }
  HashLstAdd("LstA\0LstB\0",HTT_DICT_WORD,t);
  HashDefineLstAdd("ST_COLORS",HTT_KEYWORD,t);
  if (HashVal(HashFind("BLUE",t,HTT_KEYWORD))!=BLUE) n=0;
  HashTableDel(t);
  HashGenericAdd("OpGen",HTT_WORD,5,,,Fs);
  FramePtrAdd("OpFrame",7);
  FramePtrSet("OpFrame",8);
  if (FramePtr("OpFrame")!=8) n=0;
  FramePtrDel("OpFrame");
  return n==20;
}
I64 CmpBytes(U8 *a,U8 *b) {return MemCmp(a,b,100);}
Bool OpQueues()
{
  U8 *bytes_copy;
  CFifoU8 *f=FifoU8New(16);
  CFifoI64 *g=FifoI64New(16);
  CQueVectU8 *v=QueVectU8New(5);
  CQue *q=CAlloc(sizeof(CQue)),*q2;
  I64 i,n=0;
  U8 ch,**lst=NULL,**e,**lst2;
  QueInit(q);
  for (i=0;i<10;i++) {
    FifoU8Ins(f,i); FifoI64Ins(g,i);
    QueVectU8Put(v,5+i*3000,i);
    QueIns(CAlloc(sizeof(CQue)+8),q);
    e=CAlloc(24); *e=lst; lst=e;
  }
  FifoU8Rem(f,&ch); FifoU8Rem(f,&ch); n+=ch;
  FifoI64Rem(g,&i); n+=FifoI64Cnt(g);
  n+=QueVectU8Get(v,5+9000);
  q2=QueCopy(q); n+=QueCnt(q2);
  lst2=LinkedLstCopy(lst); n+=LinkedLstCnt(lst2);
  FifoU8Del(f); FifoI64Del(g); QueVectU8Del(v);
  QueDel(q,TRUE); QueDel(q2,TRUE);
  LinkedLstDel(lst); LinkedLstDel(lst2);
  QSort(bytes_copy=MAllocIdent(bytes),900,100,&CmpBytes);
  if (MemCmp(bytes_copy,bytes_copy+100,100)>0) n=0;
  Free(bytes_copy);
  return n==1+9+3+10+10;
}
Bool OpHeaps()
{
  CHeapCtrl *hc=HeapCtrlInit(,Fs,sys_data_bp);
  U8 *a=MAlloc(100,hc),*b=MAllocAligned(1000,64,,16),*c=CAllocAligned(3000000,4096),*d;
  Bool res;
  d=MAllocIdent(bytes);
  res=MSize(a)>=100 && b&63==16 && !(c&4095) && !c[2999999] && !MemCmp(d,bytes,TEXT_SIZE);
  Free(b); Free(c); Free(d);
  HeapCtrlDel(hc);
  return res;
}
Bool OpPack()
{
  CArcCompress *a=CompressBuf(bytes,TEXT_SIZE);
  U8 *b=ExpandBuf(a);
  Bool res=!MemCmp(b,bytes,TEXT_SIZE);
  CArcCtrl *c=ArcCtrlNew(FALSE);
  Free(a); Free(b);
  ArcCtrlDel(c);
  return res;
}

/* ------------------------------------------------------------ tasks */

I64 kid_n=0;
U0 Kid(I64 k) {kid_n+=k;}
U0 KidWait(I64) {while (TRUE) Sleep(10);}
I64 KidJob(I64 k) {return k*2;}
Bool OpTasks()
{
  I64 old=kid_n;
  CTask *t=Spawn(&Kid,3,"Kid",mp_cnt-1);
  DeathWait(&t);
  t=Spawn(&KidWait,NULL,"Kid 2",,Fs);
  Kill(t);
  if (JobResGet(JobQue(&KidJob,21,mp_cnt-1,0))!=42) return FALSE;
  return kid_n==old+3;
}
Bool OpCrowd()
{//Those beside a task that can't be made live on.
  I64 i,n=0,ch=0,mark;
  CTask *t[3];
  Bool res=TRUE;
  try
    for (n=0;n<3;n++) t[n]=Spawn(&KidWait,NULL,"Crowd",,Fs);
  catch {
    ch=Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  mark=Fs->user_data;
  Fs->user_data=0;
  Sleep(1);
  for (i=0;i<n;i++) if (!TaskValidate(t[i])) res=FALSE; else Kill(t[i]);
  Fs->user_data=mark;
  if (!res) "@bad a task ended that had nothing to do with it\n";
  if (ch) throw(ch,TRUE);
  return res;
}
Bool OpTalk()
{
  CTask *t=User;
  I64 r;
  try {
    TaskWait(t);
    XTalkWait(t,"5+%d;\n",0);
    XTalkStr(t,"5;\n");
    r=JobResGet(TaskExe(t,Fs,StrNew("3+4;"),1<<JOBf_WAKE_MASTER));
    PostMsgWait(t,MSG_KEY_DOWN_UP,'a',0);
  } catch
    Kill(t);	//The exception goes on.
  Kill(t);
  if (Adam("8*9;\n")!=72) return FALSE;
  InStr("I64 in_str=5;\n");
  return r==7;
}
Bool KeyPut(I64,I64) {return FALSE;}
Bool KeyPutS(U8 *) {return FALSE;}
Bool OpKeys()
{
  I64 n=0;
  U8 *st;
  CKeyDevEntry *k=KeyDevAdd(&KeyPut,&KeyPutS,0x20000000,TRUE);
  KeyDevRem(k);
  In("abc\n");
  st=GetStr;
  if (!StrCmp(st,"abc")) n++;
  Free(st);
  CtrlAltCBSet('Y',&Kid,"Cmd /Nothing","Cmd /Nothing, shifted");
  CtrlAltCBSet('Y',NULL);
  KeyDescSet("%s","Cmd /Nothing");
  return n==1;
}
Bool OpReports()
{
  I64 off;
  U8 *a,*b;
  Bool res;
  CallerRep; StkRep; Dr; D(bytes,64); Dm(bytes,64); Da(Fs->stk);
  a=SrcEdLink(&Ed); b=SrcFileName(&Ed);	//Not our own functions: we are a child of Adam's.
  res=a && b && StrFind("DocEd",a) && StrFind("DocEd",b);
  Free(a); Free(b);
  FunSegFind(&Ed,&off);
  PutSrcLink(&Ed);
  BptS(&Ed); BptR(&Ed);
  RawPrint(0,"%s","raw");
  Silent;
  Who("OpP",Fs->parent_task->hash_table);
  ClassRep(Fs,"CTaskStk"); HashDepthRep; TaskRep; MemRep;
  Find("OpPack","B:/*.HC","-i");
  Silent(OFF);
  return res;
}
Bool OpExcept()
{
  I64 n=0;
  try {
    try throw('Op1');
    catch n++;
  } catch {
    n+=10;
    Fs->catch_except=TRUE;
  }
  try AdamLog("%s\n","logged");
  catch {
    n=0;
    if (Fs->except_ch!='OutMem') Fs->catch_except=TRUE;
  }
  return n==11;
}
Bool OpMenu()
{
  CMenuEntry *m;
  MenuPush("File {Abort(,CH_SHIFT_ESC);Exit(,CH_ESC);}Play {Restart(,'\\n');}");
  m=MenuEntryFind(Fs->cur_menu,"Play/Restart");
  MenuPop;
  SettingsPush; SettingsPop;
  return m!=0;
}
Bool OpOde()
{
  CMathODE *o=ODENew(3,1e-4,ODEF_HAS_MASSES);
  CMass *m=CAlloc(sizeof(CMass));
  QueIns(m,o->last_mass);
  QueRem(m); Free(m);
  ODEDel(o);
  return TRUE;
}
I64 StkDeep(I64 n)
{
  U8 b[4000];
  b[0]=n;
  if (n) return StkDeep(n-1)+b[0];
  return UnusedStk;
}
Bool OpStack()
{
  return CallStkGrow(0x100000,0x200000,&StkDeep,200)>0x40000;
}

/* ------------------------------------------------------------ */

class CRun {I64 n,state,right,left,ch; Bool (*fn)();};
U0 OpTask(CRun *r)
{
  U8 *dir=DirCur;
  Fs->win_inhibit=WIG_USER_TASK_DFT;
  DocTermNew;
  try {
    if (r->n) Fs->user_data=FAIL_MARK<<32+r->n;
    r->right=(*r->fn)();
    r->left=Fs->user_data&0xFFFFFFFF;
    Fs->user_data=0;
    r->state=1;
  } catch {
    Fs->user_data=0;
    Fs->catch_except=TRUE;
    r->ch=Fs->except_ch;
    r->state=2;
    if (!op_moves && StrCmp(DirCur+2,dir+2)) r->state=3;
  }
}
Bool OneRun(U8 *name,CRun *r,Bool (*fn)(),I64 n)
{//FALSE: it didn't come to its end.
  F64 t0=tS;
  I64 i;
  CTask *t;
  MemSet(r,0,sizeof(CRun));
  r->fn=fn; r->n=n; r->left=-1;
  t=Spawn(&OpTask,r,"Op",0);
  while (TaskValidate(t)) {
    if (tS-t0>5) {
      "@bad %s at %d: hangs;",name,n;
      for (i=0;i<12;i++) " %P",TaskCaller(t,i);
      '\n';
      Kill(t,FALSE);
      Sleep(300);
      return FALSE;
    }
    Yield;
  }
  return TRUE;
}
I64 AdamMem()
{
  DocRst(DocPut(adam_task),TRUE);	//Compile errors and AdamLog() are noted there.
  Sleep(600);	//What ended tasks leave comes back a little later.
  return adam_task->data_heap->used_u8s+adam_task->code_heap->used_u8s;
}
U0 Main(U8 *name,Bool (*fn)(),I64 step)
{//Step 0: some 1500 allocations of the operation, or all if it has fewer.
  CRun r;
  I64 n,thrown=0,went_on=0,bad=0,used;
  F64 t0;
  for (n=0;n<3;n++)
    if (!OneRun(name,&r,fn,0) || r.state!=1 || !r.right) {
      "@bad %s: doesn't work: state %d right %d %c\n",name,r.state,r.right,r.ch;
      return;
    }
  if (!step) {
    OneRun(name,&r,fn,I32_MAX);
    step=1+(I32_MAX-r.left)/1500;
  }
  used=AdamMem;
  t0=tS;
  for (n=1;bad<10;n+=step) {
    if (!OneRun(name,&r,fn,n)) bad++;
    else if (r.state==1 && r.left>0) break;
    else if (r.state==1) went_on++;
    else if (r.state==2 && r.ch=='OutMem') thrown++;
    else if (r.state==3) {
      "@bad %s at %d: the task is in another folder afterwards\n",name,n;
      bad++;
    } else {
      "@bad %s at %d: state %d exception '%c'\n",name,n,r.state,r.ch;
      bad++;
    }
    if (!HostHeapOk(adam_task->data_heap) || !HostHeapOk(adam_task->code_heap)) {
      "@bad %s at %d: Adam's heap\n",name,n;
      bad++;
    }
    if (!OneRun(name,&r,fn,0) || r.state!=1 || !r.right) {
      "@bad %s at %d: doesn't work afterwards: state %d right %d %c\n",name,n,r.state,r.right,r.ch;
      bad++;
    }
  }
  t0=tS-t0;
  used=AdamMem-used;
  if (used>1000*(thrown+went_on)) {
    "@bad %s: Adam's memory: %d more\n",name,used;
  }
  "@end %6d allocations, every %d: thrown %d, went on %d; Adam's memory %d; %.1f s\n",n-1,step,thrown,went_on,used,t0;
}
