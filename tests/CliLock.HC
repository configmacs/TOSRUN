//test: a break waits for the end of a section that has interrupts off
//args: --cpus 2
//expect: the lock was left 0 times
//expect: and in one below 0 times
//expect: one that never turns them on again ends too
//secs: 20
I64 crit_lock=0,crit_n=0;

U0 Crit(I64 deep)
{//Half of the time it has the lock.
  I64 i;
  PUSHFD
  CLI
  while (LBts(&crit_lock,deep))
    PAUSE
  if (deep) Crit(deep-1);
  for (i=0;i<300000;i++);
  LBtr(&crit_lock,deep);
  POPFD
  for (i=0;i<300000;i++);
  crit_n++;
}

U0 CritTask(I64 deep)
{
  while (TRUE) Crit(deep);
}

U0 HogTask(I64)
{
  PUSHFD
  CLI
  crit_n++;
  while (TRUE);
  POPFD
}

I64 Left(I64 deep)
{
  I64 i,n,res=0;
  CTask *t;
  for (i=0;i<16;i++) {
    n=crit_n;
    t=Spawn(&CritTask,deep,"Crit",1);
    while (crit_n<n+2) Sleep(1);
    Sleep(RandU16&7);
    Kill(t);
    if (crit_lock) res++;
    crit_lock=0;
  }
  return res;
}

U0 Main()
{
  CTask *t;
  I64 n;
  "the lock was left %d times\n",Left(0);
  "and in one below %d times\n",Left(1);
  n=crit_n;
  t=Spawn(&HogTask,0,"Hog",1);
  while (crit_n==n) Sleep(1);
  Kill(t);
  if (!TaskValidate(t)) "one that never turns them on again ends too\n";
}
if (crit_n<0) MPInt(I_USER);	//not done: with it a stand-alone program has interrupts
Main;
