//test: a text that is too long for its buffer on a task's stack doesn't get into the next task's
//expect: the neighbours live: 8 of 8
//expect: over by 5000:
//expect: the neighbours live: 8 of 8
//expect: over by 70000:
//expect: the neighbours live: 8 of 8
//expect: over by 300000:
//expect: the neighbours live: 8 of 8
//expect: popped too much:
//expect: the neighbours live: 8 of 8
//expect: in a stack of CallStkGrow():
//expect: the neighbours live: 8 of 8
//expect: a new task: 42
//expect: end
//rc: 0
#define NUM 8
CTask *t[NUM];
I64 fine[NUM],ask=0,len=0,told=0;
U0 Neighbour(I64 i)
{
  I64 k,data[100],n=0;
  for (k=0;k<100;k++) data[k]=i*1000+k;
  while (TRUE) {
    if (n!=ask) {
      n=ask;
      for (k=0;k<100;k++) if (data[k]!=i*1000+k) break;
      fine[i]=k==100;
    }
    Sleep(1);
  }
}
U0 Chk()
{
  I64 i,n=0;
  MemSet(fine,0,sizeof(fine));
  ask++;
  Sleep(30);
  for (i=0;i<NUM;i++) if (TaskValidate(t[i])) n+=fine[i];
  "the neighbours live: %d of %d\n",n,NUM;
}
U0 Copy(U8 *st) {U8 buf[100]; StrCpy(buf,st);}
U0 Long(I64)
{
  U8 *st=CAlloc(len+1);
  MemSet(st,'x',len);
  Silent;
  Copy(st);
}
I64 Deep(U8 *st) {Copy(st); return 0;}
U0 Grown(I64)
{
  U8 *st=CAlloc(5001);
  MemSet(st,'x',5000);
  Silent;
  CallStkGrow(0x7FFFFFFF,0x10000,&Deep,st);
}
asm {
_POP_ALL::
@@05:	POP	RAX
	MOV	U64 [RSP],0
	JMP	@@05
}
_extern _POP_ALL U0 PopAll();
U0 Pop(I64) {Silent; PopAll;}
U0 Run(U0 (*f)(I64))
{
  CTask *b=Spawn(f,NULL,"Bad");
  F64 t0=tS;
  while (TaskValidate(b) && tS<t0+5) Sleep(1);
  Chk;
}
U0 Ans(I64) {told=42;}
U0 Main()
{
  I64 i;
  //among those that are there, and those that come and go
  for (i=0;i<NUM;i++) {t[i]=Spawn(&Neighbour,i,"Neighbour"); if (i&1) Spawn(&Ans,NULL,"Gone");}
  Sleep(300);
  Chk;
  "over by 5000: "; len=5000; Run(&Long);
  "over by 70000: "; len=70000; Run(&Long);
  "over by 300000: "; len=300000; Run(&Long);
  "popped too much: "; Run(&Pop);
  "in a stack of CallStkGrow(): "; Run(&Grown);
  told=0;
  Spawn(&Ans,NULL,"Ans");
  Sleep(30);
  "a new task: %d\n",told;
}
Main;
"end\n";
