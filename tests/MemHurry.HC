//test: what a task had is given back a moment after its end, on each CPU; when there is no memory, before anybody gets an 'OutMem'
//args: --cpus 3
//expect: CPU 0: given back 1
//expect: CPU 1: given back 1
//expect: CPU 2: given back 1
//expect: most of the memory each, one after the other: 30 of 30, quick 1
//expect: 3000 short ones: 3000
//expect: end
//rc: 0
//mem: 1000
//secs: 60
I64 ok=0;
U0 Big(I64 n)
{
  I64 i;
  U8 *st;
  try {
    for (i=0;i<n;i++) {
      st=MAlloc(1000000);
      st[0]=i;
    }
    lock ok++;
  } catch
    Fs->catch_except=TRUE;
}
U0 Short(I64)
{
  U8 *st=MAlloc(1000000);
  MemSet(st,1,20000);
  lock ok++;
}
I64 Mb() {return sys_data_bp->used_u8s/1000000;}
U0 Main()
{
  I64 i,before;
  F64 t0;
  CTask *t;
  for (i=0;i<3;i++) {
    before=Mb;
    t=Spawn(&Big,200,"Big",i);
    while (TaskValidate(t)) Sleep(1);
    t0=tS;
    while (Mb>before+20 && tS<t0+2) Sleep(1);
    "CPU %d: given back %d\n",i,Mb<=before+20;
  }
  ok=0;
  t0=tS;
  for (i=0;i<30;i++) {
    t=Spawn(&Big,300,"Big",i%3);
    while (TaskValidate(t)) Yield;
  }
  "most of the memory each, one after the other: %d of 30, quick %d\n",ok,tS-t0<10;
  ok=0;
  for (i=0;i<3000;i++) {
    t=Spawn(&Short,NULL,"Short",i%3);
    while (TaskValidate(t)) Yield;
  }
  "3000 short ones: %d\n",ok;
}
Main;
"end\n";
