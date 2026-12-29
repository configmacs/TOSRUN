//test: at a limit for a process's data the guards of ended stacks can be opened again, or stay out of the memory that others get
//mem: 900
//expect: 400 tasks, then all the memory
//expect: they ended: 400
//expect: fine: 1
//expect: tasks: 2000
//expect: grown: 300
//expect: fine: 1
//expect: end
//rc: 0
I64 go=0,ended=0,grown=0,*lst=NULL;
U0 T(I64) {lock ended++;}
U0 Wait(I64) {while (!go) Sleep(10); lock ended++;}
I64 G(I64 n) {if (n>0) return G(n-1); return 0;}
U0 Grow(I64) {CallStkGrow(0x7FFFFFFF,0x10000,&G,10); lock grown++;}
U0 Fill()
{//all that there is, in blocks of 1 MB
  I64 *p;
  try while (TRUE) {
      p=MAlloc(0x100000);
      *p=lst;
      lst=p;
    }
  catch Fs->catch_except=TRUE;
}
U0 Give(I64 n) {I64 *p; while (n-- && lst) {p=*lst; Free(lst); lst=p;}}
Bool Fine()
{//all kinds of blocks: zeroed, written to
  I64 i,k,n,m=0;
  U8 *b[2000];
  MemSet(b,0,sizeof(b));
  try
    for (k=0;k<6;k++) {
      for (i=0;i<2000;i++) {
	n=1000+(i*7919+k*104729)%300000;
	if (m+n>120000000) break;
	m+=n;
	b[i]=CAlloc(n);
	if (b[i][0] || b[i][n-1]) return FALSE;
	MemSet(b[i],i,n);
      }
      for (i=0;i<2000;i++) {Free(b[i]); b[i]=NULL;}
      m=0;
    }
  catch {"%c\n",Fs->except_ch; Fs->catch_except=TRUE; return FALSE;}
  return TRUE;
}
U0 Main()
{
  I64 i,k;
  F64 t0;
  for (i=0;i<400;i++) Spawn(&Wait,NULL,"W");
  "400 tasks, then all the memory\n";
  Fill;
  Give(20);
  Fill;
  go=1;
  t0=tS;
  while (ended<400 && tS<t0+10) Sleep(1);
  "they ended: %d\n",ended;
  Sleep(400);
  Give(100);
  "fine: %d\n",Fine;
  Fill;
  Give(150);
  ended=0;
  for (k=0;k<50;k++) {
    for (i=0;i<40;i++) Spawn(&T,NULL,"T");
    while (ended<40*(k+1)) Yield;
  }
  "tasks: %d\n",ended;
  for (i=0;i<300;i++) {Spawn(&Grow,NULL,"G"); while (grown<=i) Yield;}
  "grown: %d\n",grown;
  "fine: %d\n",Fine;
}
Main;
"end\n";
