//test: a terminal's list of jobs written over: once, it goes on; for ever, it ends
//args: --cpus 2
//expect: tosrun: Unnamed Task: its jobs were written over: some are lost
//expect: it goes on: yes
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
  t->srv_ctrl.next_waiting=0x1234567890ABCDEF;
  Sleep(500);
  XTalkWait(t,"Fs->user_data=1234;\n");
  Say("it goes on",t->user_data==1234);
  b=Spawn(&Breaker,t,"Breaker",1);
  while (TaskValidate(t) && t->task_num==num && tS<end) Sleep(10);
  Say("it has ended",!TaskValidate(t) || t->task_num!=num);
  Kill(b);
}
Main;
