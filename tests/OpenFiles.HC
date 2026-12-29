//test: a CFile that is closed, written over, or left open does no harm to other files, or to TOSRUN's own; on RedSea it is what it is in TempleOS, the number of a block
//folder: D
//expect: a closed one: 0
//expect: any number: 0 written, 0 read
//expect: stdout is still open
//expect: B.TXT: bbb
//expect: left open: 0 can't be opened
//expect: a closed one: 1
//expect: any number: 64 written, 64 read
//expect: stdout is still open
//expect: B.TXT: aaa
//expect: left open: 0 can't be opened
//expect: over
#define TIMES 1500

I64 failed=0;

U0 Leave(U8 *name)
{
  if (!FOpen(name,"w",1)) failed++;
}

CFile *Copy1(CFile *f)
{//Without what FClose() would free
  CFile *res=MAllocIdent(f);
  res->flags=FF_WRITE;
  res->de.full_name=res->clus_buf=NULL;
  return res;
}

U0 Try(U8 *dir)
{
  CFile *a,*b,*c;
  CTask *t;
  I64 i,written=0,read=0;
  U8 *buf=MAlloc(BLK_SIZE);
  Cd(dir);
  a=FOpen("A.TXT","w",1);
  c=Copy1(a);
  FClose(a);
  b=FOpen("B.TXT","w",1);
  MemSet(buf,'b',BLK_SIZE);
  FBlkWrite(b,buf,0,1);
  MemSet(buf,'a',BLK_SIZE);
  "a closed one: %d\n",FBlkWrite(c,buf,0,1);
  FClose(c);
  for (i=0;i<64;i++) {
    c=Copy1(b);
    c->clus=i;
    if (FBlkWrite(c,buf,0,1)) written++;
    *buf='x';
    FBlkRead(c,buf,0,1);
    if (*buf) read++;
    FClose(c);
  }
  "any number: %d written, %d read\n",written,read;
  "stdout is still open\n";
  FClose(b);
  buf=FileRead("B.TXT");
  buf[3]=0;
  "B.TXT: %s\n",buf;
  U8 *dir_file=FileNameAbs("Left.TXT");
  for (i=0;i<TIMES;i++) {
    t=Spawn(&Leave,dir_file);
    while (TaskValidate(t)) Yield;
  }
  "left open: %d can't be opened\n",failed;
  Del("*.TXT");
}
Try("D:/");
Try("B:/");
"over\n";
