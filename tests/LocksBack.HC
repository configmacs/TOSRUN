//test: an exception out of a function that has locked a document gives the lock back; the window manager's too
//expect: before: 0 0
//expect: in the catch: locked 0, break locked 0
//expect: its own lock: locked 1, mine 1
//expect: after it: locked 0
//expect: nested: 1 in the catch, 1 outside of it, then 0
//expect: other stack: 0
//expect: from another task: 0
//expect: the window manager threw
//expect: and this goes on
//secs: 30
CDoc *d=DocNew;
Bool Lk(CDoc *doc=NULL) {if (!doc) doc=d; return Bt(&doc->locked_flags,DOClf_LOCKED);}
Bool Brk() {return Bt(&Fs->task_flags,TASKf_BREAK_LOCKED);}
U0 Thrower(I64 n)
{
  if (n) Thrower(n-1);
  DocLock(d);
  throw('Oops');
}
U0 Nice()
{
  Thrower(3);
  "never\n";
}
U0 Own()
{//Takes the lock itself, and what throws is within: it's still its own.
  Bool unlock=DocLock(d);
  try throw('Oops'); catch Fs->catch_except=TRUE;
  "its own lock: locked %d, mine %d\n",Lk,d->owning_task==Fs;
  if (unlock) DocUnlock(d);
  "after it: locked %d\n",Lk;
}
U0 Inner() {try throw('In'); catch {"nested: %d in the catch, ",Lk; Fs->catch_except=TRUE;}}
U0 Nested()
{
  Bool unlock=DocLock(d);
  Inner;
  "%d outside of it, ",Lk;
  if (unlock) DocUnlock(d);
  "then %d\n",Lk;
}
U0 Grown() {CallStkGrow(0x1000,0x20000,&Thrower,2);}
U0 Other(I64) {try Thrower(1); catch Fs->catch_except=TRUE; while (TRUE) Sleep(1);}

"before: %d %d\n",Lk,Brk;
try Nice; catch {"in the catch: locked %d, break locked %d\n",Lk,Brk; Fs->catch_except=TRUE;}
Own;
Nested;
try Grown; catch {"other stack: %d\n",Lk; Fs->catch_except=TRUE;}
CTask *t=Spawn(&Other,NULL,"Other",,Fs);
Sleep(300);
"from another task: %d\n",Lk;
Kill(t);

//What the window manager calls for this text faults, and it holds the lock then.
U8 *Bad(CDoc *,CDocEntry *,CTask *) {I64 *p=8; "%d",*p; return NULL;}
I64 v0=winmgr.updates;
F64 t0;
CDocEntry *e=DocPrint(DocPut,"$$TX+TC,\"x\"$$\n");
CDocEntry *e2=DocPut->head.last;
while (e2!=DocPut && !(e2->de_flags&DOCEF_TAG_CB)) e2=e2->last;
if (e2!=DocPut) {e2->tag_cb=&Bad; t0=tS;}
while (!Bt(&sys_winmgr_task->task_flags,TASKf_IDLE) && FALSE) Yield;
while (Bt(&Fs->display_flags,DISPLAYf_SHOW) && tS<t0+8) Sleep(1);
"the window manager threw\n";
"and this goes on\n";
if (tS-t0>2.5) "but late\n";
