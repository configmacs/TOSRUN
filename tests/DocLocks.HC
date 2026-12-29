//test: a task that ends while it holds a document's lock gives it back; in TempleOS everybody else waits for ever
//expect: ended by itself: 1
//expect: killed: 1
//expect: threw: 1
//expect: still my own: 1
U0 Take(CDoc *doc)
{
  DocLock(doc);
}
U0 TakeAndWait(CDoc *doc)
{
  DocLock(doc);
  while (TRUE) Sleep(10);
}
U0 TakeAndThrow(CDoc *doc)
{
  DocLock(doc);
  throw('Oops');
}
U0 Main()
{
  CDoc *doc=DocPut,*doc2=DocNew;
  CTask *t=Spawn(&Take,doc,"Take",,Fs);
  DeathWait(&t);
  "ended by itself: %d\n",!Bt(&doc->locked_flags,DOClf_LOCKED);
  t=Spawn(&TakeAndWait,doc,"TakeAndWait",,Fs);
  Sleep(100);
  Kill(t);
  DeathWait(&t);
  "killed: %d\n",!Bt(&doc->locked_flags,DOClf_LOCKED);
  t=Spawn(&TakeAndThrow,doc,"TakeAndThrow",,Fs);
  DeathWait(&t);
  "threw: %d\n",!Bt(&doc->locked_flags,DOClf_LOCKED);
  DocLock(doc2);
  t=Spawn(&Take,doc,"Take",,Fs);
  DeathWait(&t);
  "still my own: %d\n",Bt(&doc2->locked_flags,DOClf_LOCKED) && doc2->owning_task==Fs && DocUnlock(doc2);
  DocDel(doc2);
}
Main;
