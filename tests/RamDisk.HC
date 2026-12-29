//test: a RAM disk has the same blocks as in TempleOS after the same steps
//rc: 0
//expect: 2A8 blocks, map at 59, the files' at 59
//expect: new: root 5A, 3 blocks, hash 5D8754B1, unused 346624
//expect: root: root 64, 23 blocks, hash 843788EC, unused 336384
//expect: directories: root 64, 174 blocks, hash 2F7DE806, unused 258560
//expect: A:/N4.TXT, 0 bytes: FFFFFFFFFFFFFFFF
//expect: free places: root 64, 174 blocks, hash 37E4B1A7, unused 299520
//expect: ERROR: Invalid FileName: "B23456789012345678901234567890123456.C".
//expect: A:/B23456789012345678901234567890123456.C, 100 bytes: 0
//expect: written again: root A6, 173 blocks, hash EBFCB473, unused 288768
//expect: past the end: 0, size 2560, max_blk 4, at 64
//expect: read yy, write to one for reading: 0
//expect: without a size: 0 0
//expect: CFile: root A6, 174 blocks, hash D7776B06, unused 284672
//expect: AC AF C8
//expect: C8 79
//expect: C9 CD C8 C8
//expect: 0 0 CA CA
//expect: blocks: root A6, 172 blocks, hash 70442B59, unused 284672
//expect: copied: root A6, 184 blocks, hash 2D8CD1D4, unused 279040
//expect: 0810 A6 1536 A:/.
//expect: 0810 A6 0 A:/..
//expect: 0800 78 100 A:/A2345678901234567890123456789012345.C
//expect: 0800 64 2560 A:/Cf.TXT
//expect: 0800 A9 700 A:/Cf2.TXT
//expect: 0800 0 0 A:/Cf3.TXT
//expect: 0800 A0 3000 A:/F1.TXT
//expect: 0800 FFFFFFFFFFFFFFFF 0 A:/F6.TXT
//expect: 0810 79 512 A:/Room/Sub2
//expect: 0800 CD 2405 A:/Room/Moved.TXT
//expect: 0800 FA 305 A:/Room/R10.TXT
//expect: U8 bf[1024];BlkRead(dv,bf,87,1); Drv
//expect: BlkRead(dv,bf,0x2FF,2); Drv
//expect: BlkWrite(dv,bf,0x300,1); Drv
//expect: BlkWrite(dv,bf,-1,1); Drv
//expect: ClusAlloc(dv,0,0x300); Drv
//expect: alloc none 0 7
//expect: A:/Big.TXT, 300000 bytes: Drv
//expect: bounds: root A6, 184 blocks, hash 2D8CD1D4, unused 279040
//expect: formatted: root 5A, 184 blocks, hash 54203428, unused 346624
//expect: unused 27136
//expect: A:/Old.TXT, 9000 bytes: Drv
//expect: there: 0, unused 6656
//expect: full: root 5A, 53 blocks, hash 81D6AE75, unused 2560
//expect: A:/All.TXT, 27136 bytes: Drv
//expect: A:/All.TXT, 27136 bytes: 5B
//expect: all of it: root 5A, 56 blocks, hash AA790BEC, unused 0
//expect: done
//The numbers are what TempleOS prints: tests/qemu.py tests/RamDisk.HC
U8 *dsk;
CBlkDev *bd;
CDrv *dv;

U0 Disk(I64 blks)
{//Drive A:, at an address: it is as large as we say there, in TempleOS, too.
  if (Let2Drv('A',FALSE)) Unmount('A');
  dsk=CAlloc(blks*BLK_SIZE);
  bd=BlkDevNextFreeSlot('A',BDT_RAM);
  bd->RAM_dsk=dsk;
  bd->max_blk=blks-1;
  bd->drv_offset=19<<2+(DVD_BLK_SIZE*2+DVD_BOOT_LOADER_SIZE)/BLK_SIZE;
  BlkDevAdd(bd,I64_MIN,FALSE,TRUE);
  dv=Let2Drv('A');
}

I64 Hash(U8 *b,I64 n,I64 h=5381)
{
  I64 i;
  for (i=0;i<n;i++)
    h=(h*33+b[i])&0xFFFFFFFF;
  return h;
}

U0 Show(U8 *st)
{//A hash of all blocks; dates, and the number that each file system gets, don't count.
  I64 i,j,n,sum=0,cnt=0;
  U8 *p=MAlloc(BLK_SIZE);
  for (i=0;i<=bd->max_blk;i++) {
    MemCpy(p,dsk+i*BLK_SIZE,BLK_SIZE);
    if (p[3]==MBR_PT_REDSEA && p[510]==0x55 && p[511]==0xAA)
      p(CRedSeaBoot *)->unique_id=0;
    for (j=0;j<8;j++)
      if ((p+j*64)(U16 *)[0]&RS_ATTR_CONTIGUOUS) //perhaps an entry of a directory
	p(I64 *)[j*8+7]=0;
    n=0;
    for (j=0;j<64;j++)
      if (p(I64 *)[j]) n++;
    if (n) {
      sum=(sum*33+Hash(p,BLK_SIZE)+i)&0xFFFFFFFF;
      cnt++;
    }
  }
  Free(p);
  "%s: root %X, %d blocks, hash %08X, unused %d\n",st,dv->root_clus,cnt,sum,DrvUnused('A');
}

U0 Put(U8 *name,I64 size,I64 seed,Bool say=FALSE)
{
  I64 i,c=0;
  U8 *b=CAlloc(size+BLK_SIZE);
  for (i=0;i<size;i++) b[i]=(seed*7+i*13+i>>8)&255;
  try {
    c=FileWrite(name,b,size);
    if (say) "%s, %d bytes: %X\n",name,size,c;
  } catch {
    "%s, %d bytes: %c\n",name,size,Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  Free(b);
}

U0 Files()
{
  I64 i;
  U8 nm[STR_LEN];
  Disk(0x300);
  "%X blocks, %s at %X, the files' at %X\n",dv->size,"map",dv->fat1,dv->data_area;
  Show("new");
  for (i=0;i<9;i++) {//The root directory gets full, and moves.
    StrPrint(nm,"A:/F%d.TXT",i);
    Put(nm,i*200+1,i);
  }
  Show("root");
  DirMk("A:/Sub");
  DirMk("A:/Room",20);
  DirMk("A:/Sub/In");
  for (i=0;i<20;i++) {
    StrPrint(nm,"A:/Sub/In/S%d.TXT",i);
    Put(nm,i*300+5,i);
  }
  for (i=0;i<20;i++) {
    StrPrint(nm,"A:/Room/R%d.TXT",i);
    Put(nm,i*30+5,i);
  }
  Show("directories");
  Del("A:/F2.TXT"); Del("A:/F4.TXT"); Del("A:/F3.TXT");
  Del("A:/Sub/In/S1*.TXT");
  Put("A:/N1.TXT",1500,40);
  Put("A:/N2.TXT",512,41);
  Put("A:/N3.TXT",513,42);
  Put("A:/N4.TXT",0,42,TRUE);
  Put("A:/N5.TXT",5000,43);
  Show("free places");
  Put("A:/F1.TXT",3000,50);
  Put("A:/F5.TXT",3,51);
  Put("A:/F6.TXT",0,52);
  Put("A:/N4.TXT",700,53);
  Put("A:/Sub/In/S3.TXT",9000,54);
  Put("A:/A2345678901234567890123456789012345.C",100,55);
  Put("A:/B23456789012345678901234567890123456.C",100,56,TRUE);
  Show("written again");
}

U0 CFiles()
{
  CFile *f=FOpen("A:/Cf.TXT","w",5);
  U8 *b=CAlloc(5*BLK_SIZE);
  MemSet(b,'x',5*BLK_SIZE);
  FBlkWrite(f,b,0,5);
  FClose(f);
  f=FOpen("A:/Cf.TXT","w+");
  MemSet(b,'y',5*BLK_SIZE);
  FBlkWrite(f,b,1,2);
  "past the end: %d, size %d, max_blk %d, at %X\n",FBlkWrite(f,b,4,2),FSize(f),f->max_blk,f->de.clus;
  FClose(f);
  f=FOpen("A:/Cf2.TXT","w",3);
  f->de.size=700;
  MemSet(b,'z',5*BLK_SIZE);
  FBlkWrite(f,b);
  FBlkWrite(f,b);
  FClose(f);
  f=FOpen("A:/Cf.TXT","r");
  FBlkRead(f,b,1,1);
  "read %c%c, write to one for reading: %d\n",b[0],b[511],FBlkWrite(f,b,0,1);
  FClose(f);
  f=FOpen("A:/Cf3.TXT","w");
  "without a size: %X %d\n",f->de.clus,f->de.size;
  FClose(f);
  Free(b);
  Show("CFile");
}

U0 Blocks()
{
  U8 *b=CAlloc(5*BLK_SIZE);
  I64 c1=ClusAlloc(dv,0,3),c2=ClusAlloc(dv,0,2),c3=ClusAlloc(dv,0,4);
  MemSet(b,'z',5*BLK_SIZE);
  "%X %X %X\n",c1,c2,c3;
  RedSeaFreeClus(dv,c1,3);
  RedSeaFreeClus(dv,c3,4);
  RedSeaFreeClus(dv,c2,2);
  c1=ClusAlloc(dv,0,9); c2=ClusAlloc(dv,0,1);
  "%X %X\n",c1,c2;
  "%X %X %X %X\n",ClusNumNext(dv,c1),ClusNumNext(dv,c1,5),Clus2Blk(dv,c1),ClusNumNext(dv,c1,0);
  "%X ",ClusBlkWrite(dv,b,c1,2);
  "%X ",ClusWrite(dv,b,c1+2,2);
  "%X ",ClusBlkRead(dv,b,c1,2);
  "%X\n",ClusRead(dv,b,c1,2);
  BlkWriteZero(dv,c1+1,2);
  RedSeaFreeClus(dv,c1,9);
  RedSeaFreeClus(dv,c2,1);
  Free(b);
  Show("blocks");
}

U0 List(U8 *mask)
{
  CDirEntry *de=FilesFind(mask),*de1;
  for (de1=de;de1;de1=de1->next)
    "%04X %X %d %s\n",de1->attr,de1->clus,de1->size,de1->full_name;
  DirTreeDel(de);
}

U0 Copies()
{
  Silent;
  Copy("A:/Sub/In/S7.TXT","A:/Sub/");
  Move("A:/Sub/In/S8.TXT","A:/Room/Moved.TXT");
  CopyTree("A:/Sub","A:/Room/Sub2");
  DelTree("A:/Sub/In");
  Silent(OFF);
  Show("copied");
  List("A:/*");
  List("A:/Room/*");
}

U0 Try(U8 *st)
{
  try ExePutS(st);
  catch {
    "%s %c\n",st,Fs->except_ch;
    Fs->catch_except=TRUE;
  }
}

U0 Bounds()
{//Nothing of this gets anywhere.
  Try("U8 bf[1024];BlkRead(dv,bf,87,1);");
  Try("BlkRead(dv,bf,88,0);");
  Try("BlkRead(dv,bf,0x2FF,2);");
  Try("BlkWrite(dv,bf,0x300,1);");
  Try("BlkWrite(dv,bf,-1,1);");
  Try("ClusAlloc(dv,0,0x300);");
  Try("\"alloc none %X %X\\n\",ClusAlloc(dv,0,0),ClusAlloc(dv,7,-1);");
  Put("A:/Big.TXT",300000,60);
  Show("bounds");
  Fmt('A',,FALSE,FSt_REDSEA);
  Show("formatted");
}

U0 Full()
{
  I64 n;
  Disk(0x90);
  "unused %d\n",DrvUnused('A');
  Put("A:/Old.TXT",5000,1);
  Put("A:/Fill.TXT",20000,2);
  Put("A:/Old.TXT",9000,3);	//No room: the old one has gone.
  "there: %d, unused %d\n",FileFind("A:/Old.TXT"),DrvUnused('A');
  Put("A:/Old.TXT",4000,4);
  Show("full");
  //Three next to each other go, and what is free there isn't one place until the list is made anew.
  Fmt('A',,FALSE,FSt_REDSEA);
  Put("A:/F1.TXT",2048,1);
  Put("A:/F2.TXT",2048,2);
  Put("A:/F3.TXT",2048,3);
  Del("A:/F2.TXT"); Del("A:/F3.TXT"); Del("A:/F1.TXT");
  n=DrvUnused('A');
  Put("A:/All.TXT",n,4,TRUE);
  DskChg('A');
  Put("A:/All.TXT",n,4,TRUE);
  Show("all of it");
}

Files;
CFiles;
Blocks;
Copies;
Bounds;
Full;
Unmount('A');
"done\n";
