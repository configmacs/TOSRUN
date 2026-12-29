//test: the same with somebody at the debugger, whose prompt is that one too
//args: --cpus 2 --type {WAIT:25000}
//expect: tosrun: Unnamed Task: its command line doesn't work any more: it ends
//expect: it has ended: yes
//rc: 0
//secs: 30
U0 Breaker(CTask *t)
{
  while (t->task_signature==TASK_SIGNATURE_VAL)
    t->srv_ctrl.next_waiting=0x1234567890ABCDEF;
}
U0 Say(U8 *what,Bool ok)
{
  if (ok) "%s: yes\n",what;
  else "%s: no\n",what;
}
U0 Main()
{
  CTask *t=User,*b;
  I64 num=t->task_num;
  F64 end=tS+20;
  Sleep(300);
  b=Spawn(&Breaker,t,"Breaker",1);
  while (TaskValidate(t) && t->task_num==num && tS<end) Sleep(10);
  Say("it has ended",!TaskValidate(t) || t->task_num!=num);
  Kill(b);
}
Main;
