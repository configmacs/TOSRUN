//test: a program that writes on and on past its memory faults before it gets to the system's
//expect: apart: 1
//expect: Fault Addr
//expect: frames go on: 1
U0 Runaway(I64)
{
  I64 *p=MAlloc(0x400000);
  while (TRUE) *p++=0x5555555555555555;
}
U8 *p=MAlloc(8);
CTask *t;
I64 n;
"apart: %d\n",p(I64)<adam_task->data_heap(I64)&&p(I64)<sys_winmgr_task->data_heap(I64);
t=Spawn(&Runaway,NULL,"Runaway");
DeathWait(&t);
n=winmgr.updates;
Sleep(500);
"frames go on: %d\n",winmgr.updates>n+5;
