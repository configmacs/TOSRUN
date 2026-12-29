//test: what a program gave the system goes on working after its end (key device, wall paper, interrupt handler, task, job), and then its memory is freed
//args: --cpus 2
//expect: gone: 1
//expect: still called: 1 1 1 1 1
//expect: memory back: 1
I64 calls[5];
Bool stop=FALSE;
CKeyDevEntry *kd;
U8 *src=
"Bool KDKey(I64,I64) {calls[0]++; return FALSE;}\n"
"Bool KDStr(U8 *) {calls[0]++; return FALSE;}\n"
"U0 Wall(CTask *) {calls[1]++;}\n"
"interrupt U0 Int() {calls[2]++; *(dev.uncached_alias+LAPIC_EOI)(U32 *)=0;}\n"
"U0 Orphan(I64) {while (!stop) {calls[3]++; Sleep(10);}}\n"
"I64 Job(U8 *) {while (!stop) {calls[4]++; Sleep(10);} return 0;}\n"
"U8 *big=CAlloc(20000000);\n"
"kd=KeyDevAdd(&KDKey,&KDStr,0x20000000,TRUE);\n"
"gr.fp_wall_paper=&Wall;\n"
"IntEntrySet(I_USER,&Int);\n"
"Spawn(&Orphan,NULL,\"Orphan\");\n"
"JobQue(&Job,NULL,1);\n"
"Sleep(50);\n";

U0 Prog(U8 *st)
{
  ExePutS(st);
}

I64 Used() {return sys_code_bp->used_u8s+sys_data_bp->used_u8s;}

U0 Main()
{
  I64 i,used;
  CTask *t;
  U0 (*old_wall)(CTask *task);
  U8 *old_int=IntEntryGet(I_USER);
  old_wall=gr.fp_wall_paper;
  used=Used;
  t=Spawn(&Prog,src,"Prog",,Fs);
  DeathWait(&t);
  Sleep(2500);
  "gone: %d\n",!TaskValidate(t);
  MemSet(calls,0,sizeof(calls));
  MPInt(I_USER,0);
  "x\b";
  Sleep(300);
  "still called:";
  for (i=0;i<5;i++) " %d",calls[i]>0;
  "\n";
  stop=TRUE;
  KeyDevRem(kd);
  gr.fp_wall_paper=old_wall;
  IntEntrySet(I_USER,old_int);
  for (i=0;i<40 && Used>used+10000000;i++) Sleep(100);
  "memory back: %d\n",Used<used+10000000;
}
Main;
