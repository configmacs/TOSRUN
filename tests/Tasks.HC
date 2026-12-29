//test: Spawn on other CPUs, Sleep, DeathWait, Kill
//args: --cpus 4
//expect: spawned; waiting
//expect: all tickers done: 4
//expect: spinner alive: 1 on CPU 1
//expect: spinner after Kill: 0
// Tasks on other CPUs: Spawn with a target CPU, Sleep, Yield, Kill.
I64 done_cnt=0;

U0 Ticker(I64 id)
{
  I64 i;
  for (i=0;i<3;i++) {
    "task %d on CPU %d tick %d\n",id,Gs->num,i;
    Sleep(20);
  }
  lock {done_cnt++;}
}

U0 Spinner(I64)
{
  while (TRUE)
    Yield;
}

CTask *t[8];
I64 i;
for (i=0;i<4;i++)
  t[i]=Spawn(&Ticker,i,"Ticker",i%mp_cnt);
CTask *sp=Spawn(&Spinner,NULL,"Spinner",1);
"spawned; waiting\n";
for (i=0;i<4;i++)
  DeathWait(&t[i]);
"all tickers done: %d\n",done_cnt;
"spinner alive: %d on CPU %d\n",TaskValidate(sp),sp->gs->num;
Kill(sp);
Sleep(50);
"spinner after Kill: %d\n",TaskValidate(sp);
