//test: extern of a system symbol without an address here: undefined, not a call of address 0
//rc: 0
//expect-re: not there: .*Undefined extern function: .*PrsType
//expect: exception: UndefExt
//expect: defined later: 42
//expect: a real one: 1234
extern CHashClass *PrsType(CCmpCtrl *cc,CHashClass **_tmpc1,I64 *_mode,
	CMemberLst *_tmpm,U8 **_ident,CHashFun **_fun_ptr,
	CExternUsage **tmpex,CArrayDim *tmpad,I64 fu_flags);
extern U32 Bcd2Bin(U32 b);
U0 F()
{
  "not there: ";
  try
    PrsType(NULL,NULL,NULL,NULL,NULL,NULL,NULL,NULL,0);
  catch {
    "exception: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
}
F;
extern I64 PrsKeyWord(U8 *st);
I64 G() {return PrsKeyWord("x");}
I64 PrsKeyWord(U8 *st) {return StrLen(st)+41;}
"defined later: %d\n",G;
"a real one: %d\n",Bcd2Bin(0x1234);
