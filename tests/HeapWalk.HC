//folder: D
//expect: here 1 1 0 0
//expect: walk 1 1 1
//expect: after the damage 0, mine 1
//expect: Task can't HeapRep on self.
//expect: 030:00000060
//expect: disk 3 3
//expect: RAM disk 0 0
//A task's heap, as TempleOS's functions see it, and the disk's counters.
U0 Other(U8 **res)
{
  U8 *a=MAlloc(24),*b=MAlloc(24),*c=MAlloc(24);
  *res=c;
  Free(a);
  Free(b);
  while (TRUE) Sleep(10);
}

U0 Damage(I64)
{
  I64 *a=MAlloc(24),*b=MAlloc(24);
  Free(b);
  Free(a);
  a[-1]=0x123456789A;//the next free one
  while (TRUE) Sleep(10);
}

U0 Count(U8 *st,U8 *name)
{//A RAM disk isn't counted in TempleOS, either.
  U8 *p=CAlloc(1500);
  I64 r,w,size;
  w=blkdev.write_cnt;
  FileWrite(name,p,1500);
  w=blkdev.write_cnt-w;
  r=blkdev.read_cnt;
  Free(FileRead(name,&size));
  "%s %d %d\n",st,w,blkdev.read_cnt-r;
  Del(name);
  Free(p);
}

U0 Main()
{
  U8 *in_its,*p=MAlloc(100000);
  CTask *t=Spawn(&Other,&in_its),*d;
  Sleep(100);
  "here %d %d %d %d\n",IsInHeap(p),IsInHeap(in_its,t),IsInHeap(in_its),IsInHeap(p,t);
  "walk %d %d %d\n",HeapWalk,HeapWalk(t),HeapWalk(adam_task);
  d=Spawn(&Damage,NULL);
  Sleep(100);
  "after the damage %d, mine %d\n",HeapWalk(d),HeapWalk;
  HeapRep(Fs);
  HeapRep(t);
  Kill(t);
  Kill(d);
  Count("disk","D:/Three.TXT");
  Count("RAM disk","B:/Three.TXT");
  Free(p);
}

Main;
