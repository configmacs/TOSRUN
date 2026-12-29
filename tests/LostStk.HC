//test: a task whose stack pointer leads nowhere: its fault is told and caught like any other, and only it ends
//expect: caught 1, on its stack 1
//expect: caught 2, on its stack 1
//expect: caught 9, on its stack 1
//expect: Fault Addr:12345670
//expect: ends 8, 0 left
//expect: deep 1, stack 1
//expect: alive
asm {
_BAD_RSP::
	MOV	RSP,0x12345678
	PUSH	RAX
	RET
_BAD_RBP::
	MOV	RBP,0x7FFFFFFFFFFF
	MOV	RSP,RBP
	PUSH	RAX
	RET
}
_extern _BAD_RSP U0 BadRsp();
_extern _BAD_RBP U0 BadRbp();
U0 Lose(I64 kind)
{
  if (kind&1) BadRsp; else BadRbp;
}
U0 Try(I64 kind)
{
  try {
    Lose(kind);
    "not here\n";
  } catch {
    "caught %d, on its stack %d\n",kind,ChkOnStk(&kind,Fs);
    Fs->catch_except=TRUE;
  }
}
U0 LostTask(I64 kind)
{
  Lose(kind);
  "not here\n";
}
I64 i,ends=0;
CTask *t[8];
for (i=1;i<10;i++) Try(i);
for (i=0;i<8;i++) t[i]=Spawn(&LostTask,i,"Lost",i&1);
for (i=0;i<8;i++) {DeathWait(&t[i]); ends++;}
for (i=0;i<8;i++) if (TaskValidate(t[i])) ends--;
"ends %d, %d left\n",ends,8-ends;

//A throw from a stack of CallStkGrow() puts the task back on its own.
I64 Deep(I64 n)
{
  if (!n) BadRsp;
  return Deep(n-1)+1;
}
I64 caught=0;
CTaskStk *stk=Fs->stk;
try CallStkGrow(0x1000000,0x20000,&Deep,20);
catch {
  caught++;
  Fs->catch_except=TRUE;
}
"deep %d, stack %d\n",caught,Fs->stk==stk;
"alive\n";
