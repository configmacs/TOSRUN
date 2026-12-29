//test: programs on two CPUs that catch their faults and do nothing else but fault: the others go on, and they can be ended
//args: --cpus 2
//expect: it faults: 1
//expect: frames go on: 1
//expect: ended: 1
//expect: ended, too: 1
//expect: alive
//rc: 0
I64 cnt[2];
U0 Faults(I64 i)
{
  U8 *p=8;
  while (TRUE) {
    try *p=1;
    catch {
      cnt[i]++;
      Fs->catch_except=TRUE;
    }
  }
}
Bool Ended(CTask *t,I64 num) {return !TaskValidate(t) || t->task_num!=num;}
U0 KillIt(CTask *t)
{
  Busy(300000);
  Kill(t,FALSE);
}
U0 Main()
{
  CTask *t;
  I64 i,n;
  t=Spawn(&Faults,1,"Faults1",1,Fs);
  for (i=0;i<800 && cnt[1]<5;i++) Sleep(10);
  "it faults: %d\n",cnt[1]>=5;
  n=winmgr.updates;
  for (i=0;i<800 && winmgr.updates<n+5;i++) Sleep(10);
  "frames go on: %d\n",winmgr.updates>=n+5;
  n=t->task_num;
  Kill(t,FALSE);
  for (i=0;i<800 && !Ended(t,n);i++) Sleep(10);
  "ended: %d\n",Ended(t,n);
  //On this CPU it keeps all others from running, until another CPU ends it.
  t=Spawn(&Faults,0,"Faults0",0,Fs); n=t->task_num;
  Spawn(&KillIt,t,"KillIt",1,Fs);
  while (!Ended(t,n)) Yield;
  "ended, too: %d\n",cnt[0]>0;
}
Main;
"alive\n";
