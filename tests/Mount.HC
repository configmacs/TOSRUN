//test: RAM disks: Mount and Unmount, given addresses, DrvMap, a disk from a file, and an ISO.C file on one
//folder: D
//rc: 0
//expect: anywhere: 1, 0 changed around it
//expect: low memory: 1, 0 changed around it
//expect: a block of the heap: 1, 0 changed around it
//expect: a small one: 1, 0 changed around it
//expect: a variable: 1, 0 changed around it
//expect: There is no memory for a disk of 0x300 blocks at 0x1.
//expect: There is no memory for a disk of 0x300 blocks at 0x8000.
//expect: There is no memory for a disk of 0x300 blocks at 0x90000.
//expect: There is no memory for a disk of 0x300 blocks at 0x123456789000.
//expect: There is no memory for a disk of 0x300 blocks at 0xFFFFFFFFFFFFF000.
//expect: There is no memory for a disk of 0x300 blocks at 0x7FFFFFFFFFFFFFFF.
//expect: code:
//expect: There is no memory for a disk of
//expect: a task:
//expect: There is no memory for a disk of
//expect: too large:
//expect: There is no memory for a disk of
//expect: not all of it:
//expect: There is no memory for a disk of
//expect: in front of it:
//expect: There is no memory for a disk of
//expect: A: is kept
//expect: no room:
//expect: exception Drv
//expect: none:
//expect: exception Drv
//expect: too much:
//expect: exception OutMem
//expect: and more:
//expect: exception OutMem
//expect: A: there: 0
//expect-re: What is at 0x\w+ is not a disk of 0x200 blocks: A: needs Fmt\(\)\.
//expect: larger than it is: Drv
//expect: formatted: 0, 421
//expect: smaller than it is: old, 420
//expect: saved: 80000 bytes, saved, the same: 1, Chk:0
//expect: ISO.C on B: M
//expect: the same: 1, Chk:0
//expect: can't write: Drv
//expect: - Dir("B:/*")
//expect: FFF 58
//expect: - Unmount('A');
//expect: exception Drv
//expect: 0 0
//expect: FFF 7FF
//expect: hello
//expect: 1 E
//expect: B
//expect: 0 0
//expect: - FileWrite("B:/Y.TXT","y",1);
//expect: exception Drv
//expect: - Dir("E:/*");
//expect: exception Drv
//expect: - Unmount('B');
//expect: exception Drv
//expect: - Unmount('Q');
//expect: exception Drv
//expect: done
//A RAM disk can be where there is memory for it.  Anywhere else is an error, and what is A: stays that.
U0 Try(U8 *st)
{
  "- %s\n",st;
  try ExePutS(st);
  catch {
    "exception %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
}

I64 At(U8 *at,I64 blks)
{
  I64 res=0;
  CBlkDev *bd=BlkDevNextFreeSlot('A',BDT_RAM);
  bd->RAM_dsk=at;
  bd->max_blk=blks-1;
  bd->drv_offset=19<<2+(DVD_BLK_SIZE*2+DVD_BOOT_LOADER_SIZE)/BLK_SIZE;
  try res=BlkDevAdd(bd,I64_MIN,FALSE,TRUE);
  catch {
    "exception %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  return res;
}

U0 Good(U8 *st,U8 *at,I64 blks,Bool guards=FALSE)
{//The disk is there, all of it can be used, and with guards: nothing around it changes.
  I64 i,n,bad=0,ok=0;
  U8 *b;
  CBlkDev *bd;
  if (guards)
    for (i=1;i<=16;i++) at[-i]=at[blks*BLK_SIZE+i-1]=i;
  if (At(at,blks)) {
    bd=Let2BlkDev('A');
    n=DrvUnused('A');
    b=MAlloc(n);
    MemSet(b,'x',n);
    FileWrite("A:/All.TXT",b,n);
    Free(b);
    ok=!DrvUnused('A') && !DskChk('A') && bd->max_blk==blks-1 && (!at || bd->RAM_dsk==at) &&
	  bd->RAM_dsk[blks*BLK_SIZE-1]=='x';
    Unmount('A');
  }
  if (guards)
    for (i=1;i<=16;i++)
      if (at[-i]!=i || at[blks*BLK_SIZE+i-1]!=i) bad++;
  "%s: %d, %d changed around it\n",st,ok,bad;
}

U8 disk_glbl[0x60000+32];

U0 Addrs()
{
  U8 *m;
  I64 n;
  Good("anywhere",NULL,0x300);
  Good("low memory",0x31800,0x300);
  m=MAlloc(0x60000+32);
  Good("a block of the heap",m+16,0x300,TRUE);
  Free(m);
  m=MAlloc(0x60*BLK_SIZE);
  Good("a small one",m,0x60);
  Free(m);
  Good("a variable",disk_glbl+16,0x300,TRUE);

  At(NULL,0x300);
  FileWrite("A:/Kept.TXT","kept",4);
  m=MAlloc(0x60000);
  n=MSize(m)/BLK_SIZE;
  At(1,0x300);
  At(0x8000,0x300);
  At(0x90000,0x300);
  At(0x123456789000,0x300);
  At(-0x1000,0x300);
  At(I64_MAX,0x300);
  "code:\n";		At(&At,0x300);
  "a task:\n";		At(Fs,0x300);
  "too large:\n";	At(m,n+1);
  "not all of it:\n";	At(m+0x1000,n);
  "in front of it:\n";	At(m-0x1000,n);
  "A: is %s\n",FileRead("A:/Kept.TXT");
  "no room:\n";		At(NULL,88);
  "none:\n";		At(NULL,0);
  "too much:\n";	At(NULL,0x100000000000);
  "and more:\n";	At(NULL,I64_MAX);
  "A: there: %d\n",Let2Drv('A',FALSE)!=NULL;

  //A disk is where there was a larger one: that has to be formatted.
  At(m,0x300);
  FileWrite("A:/Old.TXT","old",3);
  Unmount('A');
  At(m,0x200);
  try FileRead("A:/Old.TXT");
  catch {
    "larger than it is: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  Fmt('A',,FALSE,FSt_REDSEA);
  Cd("C:/");
  "formatted: %d, %d\n",FileFind("A:/Old.TXT"),DrvUnused('A')/BLK_SIZE;
  //A smaller one is as it was.
  FileWrite("A:/Old.TXT","old",3);
  Unmount('A');
  At(m,0x300);
  "smaller than it is: %s, %d\n",FileRead("A:/Old.TXT"),DrvUnused('A')/BLK_SIZE;
  Unmount('A');
  Free(m);
}

I64 Sum(U8 *mask)
{//All that is in the files
  I64 res=0,size,i;
  U8 *b;
  CDirEntry *de=FilesFind(mask,FUF_RECURSE|FUF_FLATTEN_TREE|FUF_JUST_FILES),*d;
  for (d=de;d;d=d->next) {
    b=FileRead(d->full_name,&size);
    for (i=0;i<size;i++) res=res*31+b[i];
    res+=size;
    Free(b);
  }
  DirTreeDel(de);
  return res;
}

U0 Saved()
{//A whole disk in a file, and mounted again at the address where that was read to
  CBlkDev *bd;
  I64 size,sum;
  U8 *b;
  At(NULL,0x400);
  Silent;
  DirMk("A:/Dir");
  Copy("::/Doc/C*","A:/Dir/");
  Silent(OFF);
  FileWrite("A:/Saved.TXT","saved",5);
  sum=Sum("A:/*");
  bd=Let2BlkDev('A');
  FileWrite("D:/X.BIN",bd->RAM_dsk,(bd->max_blk+1)<<BLK_SIZE_BITS);
  Unmount('A');
  b=FileRead("D:/X.BIN",&size);
  In(b=MStrPrint("a0x%X\n0x%X\n\n",b,size/BLK_SIZE));
  Mount;
  "saved: %X bytes, %s, the same: %d, Chk:%d\n",size,FileRead("A:/Saved.TXT"),sum==Sum("A:/*") && sum,DskChk('A');
  Unmount('A');
}

U0 Iso()
{//An ISO.C file on a RAM disk, and the drive that is in it
  Silent;
  DirMk("B:/Distro");
  CopyTree("C:/Kernel","B:/Distro/Kernel");
  RedSeaISO("B:/T.ISO.C","B:/Distro");
  Silent(OFF);
  "ISO.C on B: %C\n",MountFile("B:/T");
  "the same: %d, Chk:%d\n",Sum("B:/Distro/*")==Sum("M:/*"),DskChk('M');
  try FileWrite("M:/X.TXT","x",1);
  catch {
    "can't write: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  Unmount('M');
}

Addrs;
Saved;
Iso;

//The rest is what TempleOS does, but there a disk that it gets the memory for is as large as the block of its heap.
Try("In(\"b\\n0x1000\\n\\n\");Mount;");
Try("Dir(\"B:/*\");\"%X %X\\n\",Let2BlkDev('B')->max_blk,Let2Drv('B')->drv_offset;");
Try("Unmount('A');");
Try("\"%d %d\\n\",Let2Drv('A',FALSE)!=0,Let2BlkDev('A',FALSE)!=0;");
Try("In(\"a\\n0x1000\\nb\\n0x800\\n\\n\");Mount;");
Try("\"%X %X\\n\",Let2BlkDev('A')->max_blk,Let2BlkDev('B')->max_blk;");
Try("Unmount('A');");
Try("DrvMap('E',Let2Drv('B'));FileWrite(\"E:/X.TXT\",\"hello\",5);\"%s\\n\",FileRead(\"B:/X.TXT\");");
Try("\"%d %C\\n\",Let2Drv('E')==Let2Drv('B'),Drv2Let(Let2Drv('B'));");
Try("DrvMap('7',Let2Drv('B'));");
Try("DrvMap('B',Let2Drv('B'));\"%C\\n\",Drv2Let(Let2Drv('E'));");
Try("Unmount('B');");
Try("\"%d %d\\n\",Let2Drv('B',FALSE)!=0,Let2Drv('E',FALSE)!=0;");
Try("FileWrite(\"B:/Y.TXT\",\"y\",1);");
Try("Dir(\"E:/*\");");
Try("Unmount('B');");
Try("Unmount('Q');");
"done\n";
