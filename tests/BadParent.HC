//test: Spawn() with a parent that is no task: a fault in the one that calls it, and nothing is left of the new task; no lock either
//args: --cpus 2
//expect: NULL, cpu 0: ran 1, seen 1
//expect: Fs, cpu 0: ran 1, seen 1
//expect: a dead task, cpu 0: ran 1, seen 1
//expect: a block, cpu 0: ran 1, seen 1
//expect: freed memory, cpu 0: ran 1, seen 1
//expect: 16, cpu 0: Fault
//expect: no address, cpu 0: Fault
//expect: no memory, cpu 0: Fault
//expect: NULL, cpu 1: ran 1, seen 1
//expect: Fs, cpu 1: ran 1, seen 1
//expect: a dead task, cpu 1: ran 1, seen 1
//expect: a block, cpu 1: ran 1, seen 1
//expect: freed memory, cpu 1: ran 1, seen 1
//expect: 16, cpu 1: Fault
//expect: no address, cpu 1: Fault
//expect: no memory, cpu 1: Fault
//expect: tasks: 0 more, quick: 1
//expect: end
//rc: 0
I64 ran=0;
U0 T(I64) {ran++;}
U0 Try(CTask *parent,I64 cpu,U8 *what)
{
  CTask *t=NULL;
  ran=0;
  try t=Spawn(&T,NULL,"Child",cpu,parent);
  catch {
    "%s, cpu %d: %c\n",what,cpu,Fs->except_ch;
    Fs->catch_except=TRUE;
    return;
  }
  Sleep(20);
  "%s, cpu %d: ran %d, seen %d\n",what,cpu,ran,t!=NULL;
}
U0 Nothing(I64) {}
I64 Cnt() {I64 n=0; CTask *t=Fs; do {n++; t=t->next_task;} while (t!=Fs); return n;}
U0 Main()
{
  I64 i,n0,n1;
  F64 t0=tS;
  CTask *dead=Spawn(&Nothing,NULL,"Dead"),*blk=MAlloc(65536);
  U8 *gone=MAlloc(3000000);
  Free(gone);
  MemSet(blk,0x5A,65536);
  while (TaskValidate(dead)) Yield;
  n0=Cnt;
  for (i=0;i<2;i++) {
    Try(NULL,i,"NULL");
    Try(Fs,i,"Fs");
    Try(dead,i,"a dead task");
    Try(blk,i,"a block");
    Try(gone,i,"freed memory");
    Try(16,i,"16");
    Try(0x5A5A5A5A5A5A5A5A,i,"no address");
    Try(0x123456789000,i,"no memory");
  }
  Sleep(50);
  n1=Cnt;
  "tasks: %d more, quick: %d\n",n1-n0,tS<t0+3;
}
Main;
"end\n";
