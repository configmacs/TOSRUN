//test: tasks on several CPUs work on one RAM disk; some are killed or broken in between, and what is on it stays right
//args: --cpus 4
//secs: 60
//expect: files and folders of 8 tasks: 0 wrong
//expect-re: ^ended in between: [1-9]\d+
//expect: DskChk: 0
//expect: all of it free again: 1
//expect: a kill waits until a change is done: 0
//rc: 0
#define TASKS 8
I64 wrong=0,ends=0;
Bool stop=FALSE;

U0 Fill(U8 *buf,I64 size,I64 num)
{
  I64 i;
  for (i=0;i+8<=size;i+=8) buf[i](I64)=num<<32+i;
}

Bool Same(U8 *buf,I64 size,I64 num)
{
  I64 i;
  for (i=0;i+8<=size;i+=8) if (buf[i](I64)!=num<<32+i) return FALSE;
  return TRUE;
}

U0 Work(I64 me)
{//Files in a folder of its own, and in one that all write to: that grows and moves.
  U8 name[STR_LEN],*buf=MAlloc(0x8000),*b;
  I64 i,n=0,size;
  Fs->win_inhibit=WIG_USER_TASK_DFT;
  Silent;
  while (!stop) {
    size=RandU16%0x4000;
    Fill(buf,size,me<<16+n);
    StrPrint(name,"A:/Own%d/F%d.TXT",me,n%20);
    FileWrite(name,buf,size);
    b=FileRead(name,&i);
    if (!b || i!=size || !Same(b,size,me<<16+n)) lock wrong++;
    Free(b);
    StrPrint(name,"A:/All/T%d_%d.TXT",me,n%40);
    if (n&3) FileWrite(name,buf,size&0x7FF);
    else Del(name);
    if (!(n%50)) {
      StrPrint(name,"A:/Own%d/Sub/Sub2/Low.TXT",me);
      FileWrite(name,buf,100);
      StrPrint(name,"A:/Own%d/Sub",me);
      DelTree(name);
    }
    n++;
  }
}

U0 Ended(I64 me)
{//The same, until somebody ends it.
  Work(TASKS+me%4);
}

U0 Main()
{
  I64 i,r,free;
  F64 t0;
  CTask *t[TASKS],*k;
  CDirEntry *de,*de1;
  U8 *b;
  In("a\n0x8000\n\n");
  Mount;
  free=DrvUnused('A');
  DirMk("A:/All");
  for (i=0;i<TASKS+4;i++) DirMk(b=MStrPrint("A:/Own%d",i));
  for (i=0;i<TASKS;i++) t[i]=Spawn(&Work,i,"Work",i%mp_cnt);
  t0=tS;
  for (i=0;tS<t0+3;i++) {
    k=Spawn(&Ended,i,"Ended",i%mp_cnt);
    Sleep(5+RandU16%20);
    if (i&1) Kill(k);
    else {
      k->rip=&Break;
      while (TaskValidate(k)) Yield;
    }
    ends++;
  }
  stop=TRUE;
  for (i=0;i<TASKS;i++) while (TaskValidate(t[i])) Yield;
  //What is there now is what one of them wrote.
  de=FilesFind("A:/*",FUF_RECURSE|FUF_FLATTEN_TREE|FUF_JUST_FILES);
  for (de1=de;de1;de1=de1->next) {
    b=FileRead(de1->full_name,&i);
    if (i>=8 && !Same(b,i,b(I64 *)[0]>>32)) wrong++;
    Free(b);
  }
  DirTreeDel(de);
  "files and folders of %d tasks: %d wrong\n",TASKS,wrong;
  "ended in between: %d\n",ends;
  r=DskChk('A');
  "DskChk: %d\n",r;
  Silent;
  DelTree("A:/All");
  for (i=0;i<TASKS+4;i++) DelTree(MStrPrint("A:/Own%d",i));
  Silent(OFF);
  "all of it free again: %d\n",free-DrvUnused('A')<=0x1000;
}
Main;

//A change that takes many ticks: on the way to the file is a folder with 100,000
//others, and that is gone through 50 times, for it also has itself in it.
#define MANY 100000
U0 Slow(I64)
{
  U8 *buf=CAlloc(0x4000),name[STR_LEN];
  I64 i;
  Silent;
  StrCpy(name,"A:/Big");
  for (i=0;i<49;i++) CatPrint(name,"/Me");
  CatPrint(name,"/Sub/T.TXT");
  while (TRUE) FileWrite(name,buf,1+RandU16%0x4000);
}
U0 KillWaits()
{
  I64 i,clus;
  U8 *d;
  CDirEntry de;
  CTask *t;
  Unmount('A');
  In("a\n0x20000\n\n");
  Mount;
  Silent;
  DirMk("A:/Big",MANY+4);
  clus=Let2Drv('A')->root_clus+1;	//It comes right after the root.
  d=Let2BlkDev('A')->RAM_dsk+clus*BLK_SIZE+2*64;
  MemSet(&de,0,sizeof(CDirEntry));
  de.clus=INVALID_CLUS;
  de.datetime=Now;
  de.attr=RS_ATTR_CONTIGUOUS;
  for (i=0;i<MANY;i++) {
    StrPrint(de.name,"%05d",i);
    MemCpy(d,&de.start,64);
    d+=64;
  }
  StrCpy(de.name,"Me");
  de.attr=RS_ATTR_CONTIGUOUS|RS_ATTR_DIR;
  de.clus=clus;
  MemCpy(d,&de.start,64);
  DirMk("A:/Big/Sub");
  for (i=0;i<20;i++) {
    t=Spawn(&Slow,NULL,"Slow",i%mp_cnt);
    Sleep(20+RandU16%100);
    Kill(t);
    while (TaskValidate(t)) Yield;
  }
  *d(U16 *)|=RS_ATTR_DELETED;
  i=DskChk('A');
  Silent(OFF);
  "a kill waits until a change is done: %d\n",i;
}
KillWaits;
