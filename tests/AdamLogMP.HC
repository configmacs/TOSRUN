//test: tasks on 4 CPUs AdamLog 200 times each (TaskExe to Adam from other CPUs, waiting for each job)
//args: --cpus 5
//expect: logged 800
//secs: 30
I64 logged;

U0 Logger(I64)
{
  I64 i;
  for (i=0;i<200;i++) {
    AdamLog("%d ",i);
    lock {logged++;}
  }
}

U0 Main()
{
  I64 i;
  F64 t0=tS;
  logged=0;
  for (i=1;i<=4;i++)
    Spawn(&Logger,NULL,"Logger",i);
  while (logged<800 && tS-t0<20)
    Sleep(10);
  "logged %d\n",logged;
}

Main;
