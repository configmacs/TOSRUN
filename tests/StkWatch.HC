//test: programs that watch their stack: print and throw with 0x200 bytes left, CallStkGrow() with little left
//folder: D
//expect: fresh: 1
//expect: ERROR: Stk Overflow
//expect: caught MyStk, all of it used: 1
//expect: files found at each depth: 1
//expect: written and read at each depth, RedSea: 1
//expect: written and read at each depth, a Linux folder: 1
//expect: still at the first stack: 1
//expect: end
//rc: 0

I64 least=I64_MAX,deepest=0;
I64 Watch(I64 n)
{//As ::/Demo/WebLogDemo/WebLogRep.HC does it.
  I64 u=UnusedStk;
  if (u<least) least=u;
  if (u<0x200) {
    PrintErr("Stk Overflow\n");
    deepest=n;
    throw('MyStk');
  }
  return Watch(n+1)+1;
}
U0 InTask(U8 *)
{
  I64 u=UnusedStk;
  "fresh: %d\n",MEM_DFT_STK<=u<MEM_DFT_STK+0x1800;
  try Watch(0);
  catch {
    "caught %c, all of it used: %d\n",Fs->except_ch,0x100<=least<0x200 && deepest*0x20>MEM_DFT_STK/2;
    Fs->catch_except=TRUE;
  }
}
CTask *t=Spawn(&InTask,NULL,"Watch",,Fs);
DeathWait(&t);

//Every depth of a stack comes up here, with functions called there that
//need much more stack than the 0x100 bytes left.
I64 found=0,equal=0;
U8 *file="B:/Watch.TXT";
I64 Files(I64 n)
{
  if (FileFind("::/StartOS.HC.Z")) found++;
  if (n) return CallStkGrow(0x100,0x400,&Files,n-1)+1;
  return 0;
}
I64 Write(I64 n)
{
  U8 *st,*st2;
  FileWrite(file,&n,sizeof(I64));
  st=FileRead(file);
  st2=MStrPrint("%d",n);
  if (*st(I64 *)==Str2I64(st2)) equal++;
  Free(st);
  Free(st2);
  if (n) return CallStkGrow(0x100,0x400,&Write,n-1)+1;
  return 0;
}
CTaskStk *stk;
U0 Deeper(U8 *)
{
  I64 n;
  stk=Fs->stk;
  n=Files(20000);
  "files found at each depth: %d\n",n==20000 && found==20001;
  n=Write(9000);
  "written and read at each depth, RedSea: %d\n",n==9000 && equal==9001;
  equal=0;
  file="D:/Watch.TXT";
  n=Write(2000);
  "written and read at each depth, a Linux folder: %d\n",n==2000 && equal==2001;
  "still at the first stack: %d\n",stk==Fs->stk && !stk->next_stk;
}
t=Spawn(&Deeper,NULL,"Deeper",,Fs);
DeathWait(&t);
"end\n";
