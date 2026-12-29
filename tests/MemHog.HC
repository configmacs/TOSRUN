//test: a program that takes all the memory, and keeps it, gets 'OutMem': others go on, and new tasks start
//args: --cpus 3
//expect: it has all there is, OutMem: 1
//expect: tasks: 20, answers: 20
//expect: small blocks: 1, compiled: 5
//expect: a big one: OutMem
//expect: ended, and all is there again: 1
//rc: 0
//mem: 900
//secs: 60
I64 state=0,answers=0;
U0 Hog(I64)
{
  I64 n;
  U8 *st;
  try while (TRUE) MAlloc(1000000);
  catch Fs->catch_except=TRUE;
  try while (TRUE) MAlloc(1000);
  catch Fs->catch_except=TRUE;
  state=1+(Fs->except_ch=='OutMem');
  while (TRUE) {
    try MAlloc(100000);
    catch Fs->catch_except=TRUE;
    try MAlloc(40);
    catch Fs->catch_except=TRUE;
    Yield;
  }
}
U0 Little(I64)
{
  U8 *st=MAlloc(100000),*st2=MStrPrint("%d",12345);
  MemSet(st,1,100000);
  if (Str2I64(st2)==12345) lock answers++;
  Sleep(20);
}
U0 Main()
{
  CTask *t=Spawn(&Hog,NULL,"Hog",1);
  I64 i,n=0,before=sys_data_bp->used_u8s;
  U8 *st;
  Bool ok=TRUE;
  while (!state) Sleep(10);
  "it has all there is, OutMem: %d\n",state==2;
  for (i=0;i<20;i++) {
    if (Spawn(&Little,NULL,"Little",i%3)) n++;
    Sleep(20);
  }
  Sleep(100);
  "tasks: %d, answers: %d\n",n,answers;
  for (i=0;i<100;i++) {
    st=MAlloc(5000);
    MemSet(st,i,5000);
    ok&=st[4999]==i;
    Free(st);
  }
  "small blocks: %d, compiled: %d\n",ok,ExePutS("I64 A5() {return 5;} A5;");
  try {
    st=MAlloc(400000000);
    "a big one: %P\n",st;
  } catch {
    "a big one: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  Kill(t);
  for (i=0;i<200 && sys_data_bp->used_u8s>before+20000000;i++) Sleep(10);
  st=MAlloc(400000000);
  "ended, and all is there again: %d\n",st!=NULL;
}
Main;
