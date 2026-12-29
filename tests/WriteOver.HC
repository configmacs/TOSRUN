//test: a program writes over CTasks, documents, symbols, dying tasks: only what it wrote over ends
//args: --cpus 2
//expect: tosrun: Own: its CTask was written over: it ends
//expect: tosrun: Syms: its symbols were written over: some are lost
//expect: tosrun: Text: its text was written over: some is lost
//expect: tosrun: Links: its CTask was written over: it ends
//expect: tosrun: Stack: its CTask was written over: it ends
//expect: tosrun: Zero: its CTask was written over: it ends
//expect: tosrun: Other: its CTask was written over: it ends
//expect: 11 tasks ended: 1
//expect: Adam and the window manager are right: 1
//expect: frames go on: 1
//expect: alive
//rc: 0
#define TASKS 11
CTask *t[TASKS];
I64 num[TASKS],n;
U0 Wait(I64) {while (TRUE) Sleep(10);}
U0 Own(I64)
{
  MemSet(Fs,0xFF,sizeof(CTask));
  while (TRUE) Yield;
}
U0 Text(I64)
{//Its document has a broken link, which it comes to when it prints.
  CDocEntry *doc_e;
  DocTermNew;
  "$$GREEN$$One$$FG$$\nTwo\nThree\n";
  doc_e=DocPut->head.next;
  doc_e->next->next=16;
  "Four\n";
  doc_e=8;
  doc_e->next=0;
}
U0 Syms(I64)
{
  CHashTable *h=Fs->hash_table;
  I64 i;
  for (i=0;i<=h->mask;i++) h->body[i]=24;
  ExePutS("NoSuchThing;\n");
  h=8;
  h->mask=0;
}
U0 Slave(I64) {}
U0 New(I64 i,U8 *fp,U8 *name,I64 cpu=0)
{
  t[i]=Spawn(fp,NULL,name,cpu,Fs);
  num[i]=t[i]->task_num;
}
Bool Gone(I64 i) {return !TaskValidate(t[i]) || t[i]->task_num!=num[i];}
I64 GoneCnt()
{
  I64 i,res=0;
  for (i=0;i<n;i++) if (Gone(i)) res++;
  return res;
}
U0 Main()
{
  I64 i,j;
  CJob *job;
  New(n++,&Own,"Own");
  New(n++,&Wait,"Links");
  New(n++,&Wait,"Stack");
  New(n++,&Wait,"Zero");
  New(n++,&Wait,"Other",1);
  New(n++,&Text,"Text");
  New(n++,&Syms,"Syms");
  New(n++,&Slave,"Dead");
  New(n++,&Wait,"Locked");
  New(n++,&Wait,"Sibling");
  New(n++,&Wait,"Parent");
  Sleep(100);
  t[1]->next_task=t[1]->last_task=0x1234567890;
  t[2]->rsp=16;
  MemSet(t[3],0,sizeof(CTask));
  Sleep(50);
  MemSet(t[4],0x55,sizeof(CTask));
  //Slave has ended: its memory is still there.
  MemSet(t[7],0xAA,sizeof(CTask));
  //A lock that nobody gives back, and jobs that are none.
  LBts(&t[8]->task_flags,TASKf_TASK_LOCK);
  LBts(&t[8]->srv_ctrl.flags,JOBCf_LOCKED);
  t[8]->srv_ctrl.next_waiting=8;
  Kill(t[8]);
  //The tree of tasks, which a task that ends goes by.
  t[9]->last_sibling_task=-1;
  Kill(t[9]);
  t[10]->next_child_task=t[10]->last_child_task=24;
  Kill(t[10]);
  for (i=0;i<900 && GoneCnt<n;i++) Sleep(10);
  "%d tasks ended: %d\n",n,GoneCnt==n;
  sys_winmgr_task->last_task=NULL;
  adam_task->addr=NULL;
  Sleep(50);
  "Adam and the window manager are right: %d\n",TaskValidate(adam_task) &&
	TaskValidate(sys_winmgr_task->last_task) && adam_task->addr==adam_task;
  j=winmgr.updates;
  for (i=0;i<800 && winmgr.updates<j+5;i++) Sleep(10);
  "frames go on: %d\n",winmgr.updates>=j+5;
}
Main;
"alive\n";
