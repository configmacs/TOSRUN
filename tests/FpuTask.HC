//test: the FPU's state is each task's own: values that its asm leaves on the x87 stack, and the exceptions that it wants to have
//expect: with one that keeps three: 1
//expect: it kept them: 1
//expect: with full ones: 1
//expect: with those that want exceptions: 1 0 37F
//expect: it gets its own: Fault
//expect: then as before: 1
//expect: at the end: 1
//rc: 0
asm {
_KEEP3::	//three values wait on the x87 stack while others run
	PUSH	RBP
	MOV	RBP,RSP
	SUB	RSP,8
	FLDPI
	FLD1
	FLDPI
	CALL	_YIELD
	CALL	_YIELD
	CALL	_YIELD
	FADDP	ST1,ST0
	FMULP	ST1,ST0
	FSTP	U64 -8[RBP]
	MOV	RAX,U64 -8[RBP]
	MOV	RSP,RBP
	POP	RBP
	RET
_FULL::		//eight, for good
	FLD1
	FLD1
	FLD1
	FLD1
	FLD1
	FLD1
	FLD1
	FLD1
	RET
_ONE::
	FLD1
	RET
}
_extern _KEEP3 F64 Keep3();
_extern _FULL U0 Full();
_extern _ONE U0 One();
I64 done,cw_bad;
F64 kept;
U0 Keeper(I64)
{
  I64 i;
  for (i=0;i<100;i++) kept=Keep3;
  done++;
}
U0 Filler(I64 n)
{
  I64 i;
  if (n==8) Full;
  else for (i=0;i<n;i++) One;
  while (TRUE) Yield;
}
U0 Wants(I64 cw)
{//it wants exceptions: they are its own
  Fldcw(cw);
  while (TRUE) {
    Yield;
    if (Fstcw!=cw) cw_bad++;
  }
}
F64 Calc()
{
  I64 i;
  F64 d=0;
  for (i=1;i<200;i++) {
    d+=Exp(i/50.0)+Ln(i)+Pow(1.01,i);
    Yield;
  }
  return d;
}
U0 Faults(I64)
{
  F64 d=3;
  I64 i;
  Fldcw(0x340);
  try for (i=0;i<100;i++) d=Exp(d/2);
  catch {
    "it gets its own: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  "then as before: %d\n",Exp(1.0)==2.718281828459045;
}
U0 Main()
{
  F64 right=Calc,d;
  CTask *t[4];
  Spawn(&Keeper,NULL,"Keeper",,Fs);
  d=Calc;
  "with one that keeps three: %d\n",d==right;
  while (!done) Yield;
  "it kept them: %d\n",kept==(pi+1)*pi;
  t[0]=Spawn(&Filler,8,"Filler",,Fs);
  t[1]=Spawn(&Filler,5,"Filler",,Fs);
  d=Calc;
  "with full ones: %d\n",d==right;
  t[2]=Spawn(&Wants,0x360,"Wants",,Fs);
  t[3]=Spawn(&Wants,0x43,"Wants",,Fs);
  d=Calc;
  "with those that want exceptions: %d %d %X\n",d==right,cw_bad,Fstcw;
  Spawn(&Faults,NULL,"Faults",,Fs);
  Sleep(50);
  d=Calc;
  "at the end: %d\n",d==right;
}
Main;
