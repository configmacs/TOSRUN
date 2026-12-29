//test: a break ends a task whose time goes to reading, writing, copying, packing or looking for files, in a Linux folder and on RedSea, soon
//args: --b-size 256M
//folder: D
//rc: 0
//expect: blocks 1 0
//expect: big block 1 0
//expect: files 1 0
//expect: write 1 0
//expect: copy 1 0
//expect: search 1 0
//expect: pack 1 0
//expect: unpack 1 0
//expect: killed 1
//expect: RedSea blocks 1 0
//expect: RedSea files 1 0
//expect: RedSea write 1 0
//expect: RedSea copy 1 0
//expect: RedSea format 1 0
//expect: RedSea killed 1 0
//expect: B: is fine: 1
#define MB (1<<20)
U8 *zeros=CAlloc(32*MB),*dir="D:/";
CArcCompress *packed=CompressBuf(zeros,32*MB);
FClose(FOpen("D:/BIG.DATA","w",1<<30));	//512 GB, but it has no blocks on the host.
FClose(FOpen("B:/BIG.DATA","w",MB>>BLK_SIZE_BITS));
U0 Blocks(U8 *name)
{//In a Linux folder, nearly all of its time is in the host's kernel.
  U8 *buf=MAlloc(MB);
  CFile *f=FOpen(name,"r");
  while (TRUE) {
    f->fblk_num=0;
    FBlkRead(f,buf,FFB_NEXT_BLK,MB/BLK_SIZE);
  }
}
U0 BigBlock(I64)
{
  U8 *buf=MAlloc(512*MB);
  FBlkRead(FOpen("D:/BIG.DATA","r"),buf,,512*MB/BLK_SIZE);
  FBlkRead(FOpen("D:/BIG.DATA","r"),buf,,512*MB/BLK_SIZE);
}
U0 Files(I64)
{
  Cd(dir);
  while (TRUE) Free(FileRead("Y.TXT"));
}
U0 Writes(I64)
{
  Cd(dir);
  while (TRUE) FileWrite("X.TXT",zeros,32*MB);
}
U0 Copies(I64)
{
  Cd(dir);
  Silent;	//Copy() prints a line for each.
  while (TRUE) Copy("Y.TXT","Z.TXT");
}
U0 Search(I64)
{
  while (TRUE) DirTreeDel(FilesFind("::/*",FUF_RECURSE));
}
U0 Pack(I64)
{
  while (TRUE) Free(CompressBuf(zeros,32*MB));
}
U0 Unpack(I64)
{
  while (TRUE) Free(ExpandBuf(packed));
}
U0 Formats(I64)
{
  while (TRUE) Fmt('B',FALSE,FALSE);
}
U0 Ends(U8 *name,U0 (*fn)(I64),Bool kill=FALSE,I64 data=NULL)
{
  CTask *t=Spawn(fn,data,name,mp_cnt-1);
  F64 t0;
  Sleep(60);
  t0=tS;
  if (kill)
    Kill(t,FALSE);
  else
    t->rip=&Break;
  while (TaskValidate(t) && tS<t0+5) Sleep(1);
  "%s %d %d\n",name,!TaskValidate(t),ToI64(tS-t0);
}
FileWrite("D:/Y.TXT",zeros,32*MB);
FileWrite("B:/Y.TXT",zeros,32*MB);
Ends("blocks",&Blocks,,"D:/BIG.DATA");
Ends("big block",&BigBlock);
Ends("files",&Files);
Ends("write",&Writes);
Ends("copy",&Copies);
Ends("search",&Search);
Ends("pack",&Pack);
Ends("unpack",&Unpack);
Ends("killed",&Blocks,TRUE,"D:/BIG.DATA");
dir="B:/";
Ends("RedSea blocks",&Blocks,,"B:/BIG.DATA");
Ends("RedSea files",&Files);
Ends("RedSea write",&Writes);
Ends("RedSea copy",&Copies);
Ends("RedSea format",&Formats);
FileWrite("B:/Y.TXT",zeros,32*MB);
Ends("RedSea killed",&Copies,TRUE);
FileWrite("B:/A.TXT",zeros,5);	//Nobody has it locked.
Silent;
I64 errs=DskChk('B');
Silent(OFF);
"B: is fine: %d\n",!errs && FileFind("B:/Y.TXT") && FileFind("B:/A.TXT");
