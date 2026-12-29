//test: flags that do nothing in TempleOS, but would do harm here: AC (alignment check) and DF
//expect: ac: 1122334455667788 5 text
//expect: a fault with it: caught
//expect: df: 1122334455667788 5 text
//expect: Std: abcdef 6
//expect: a fault with it: caught
//expect: cpu 1: 5 text
//expect: over
U0 AcOn()
{
  asm {
	PUSHFD
	OR	U32 [RSP],0x40000
	POPFD
  }
}
asm {
_STD_AND_BACK::
	STD
	RET
}
_extern _STD_AND_BACK U0 StdAndBack();

U0 Use(U8 *st)
{//Unaligned, in HolyC code and in C code, and blocks to copy
  U8 *a=CAlloc(10000),*b=MAlloc(10000),buf[64];
  I64 *p=a+3,i;
  *p=0x1122334455667788;
  MemCpy(b+1,a+1,9000);
  MemSet(a,0,5000);
  p=b+3;
  for (i=20;i<9000;i++)
    if (b[i]) "%d ",i;
  StrCpy(buf+1,"text");
  "%s: %X %d %s\n",st,*p,5,buf+1;
  Free(a); Free(b);
}

U0 Fault(I64 std)
{
  I64 *p=NULL;
  try {
    if (std) StdAndBack; else AcOn;
    *p=1;
  } catch {
    Fs->catch_except=TRUE;
    "a fault with it: caught\n";
  }
}

U0 Other(I64)
{
  AcOn;
  StdAndBack;
  "cpu 1: %d %s\n",5,"text";
  Fs->user_data=0;
}

U0 Main()
{
  CTask *task;
  U8 buf[16];
  AcOn; Use("ac");
  Fault(FALSE);
  StdAndBack; Use("df");
  StdAndBack; MemCpy(buf,"abcdef",7);
  StdAndBack; "Std: %s %d\n",buf,StrLen(buf);
  Fault(TRUE);
  task=Spawn(&Other,NULL,"Other",1);
  while (TaskValidate(task)) Sleep(5);
  "over\n";
}
Main;
