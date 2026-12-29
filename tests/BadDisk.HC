//test: a RAM disk with a broken boot block, bitmap or directory gives errors: no fault, no loop without end, and nothing outside of it changes
//secs: 60
//expect: a good one: 0 exceptions
//expect-re: ^\d+ disks, some broken: 1, faults 0, others 0
//expect: around it: 0 changed
//expect: Fmt makes it good again: 0
//rc: 0
#define BLKS	0x400
#define GUARD	0x10000
#define DISKS	600

U8 *mem=MAlloc(BLKS*BLK_SIZE+2*GUARD),*dsk=mem+GUARD,*good=MAlloc(BLKS*BLK_SIZE),*data=CAlloc(0x10000);
I64 dirs[64],dir_cnt=0,faults=0,drvs=0,others=0,seed;

I64 Around()
{//The bytes before and after the disk that aren't as they were.
  I64 i,res=0;
  for (i=0;i<GUARD;i++) {
    if (mem[i]!=0x5A) res++;
    if (dsk[BLKS*BLK_SIZE+i]!=0x5A) res++;
  }
  return res;
}

U0 Tree()
{
  U8 buf[STR_LEN];
  I64 i,j;
  for (i=0;i<4;i++) {
    StrPrint(buf,"A:/Dir%d",i);
    DirMk(buf);
    for (j=0;j<9;j++) {
      StrPrint(buf,"A:/Dir%d/File%d.TXT",i,j);
      FileWrite(buf,data,j*300);
    }
    StrPrint(buf,"A:/Dir%d/Sub",i);
    DirMk(buf);
    StrPrint(buf,"A:/Dir%d/Sub/Low.TXT.Z",i);
    FileWrite(buf,data,700);
  }
}

U0 DirsFind(CDirEntry *de)
{
  while (de) {
    if (de->attr&RS_ATTR_DIR) {
      if (*de->name!='.') dirs[dir_cnt++]=de->clus;
      DirsFind(de->sub);
    }
    de=de->next;
  }
}

U8 *Entry()
{//Some entry of some directory: attr, name, clus, size, date
  return dsk+dirs[RandU16%dir_cnt]*BLK_SIZE+RandU16%8*64;
}

I64 Odd()
{//A number for a place or a size.
  switch (RandU16%10) {
    case 0: return 0;
    case 1: return -1;
    case 2: return I64_MIN;
    case 3: return I64_MAX;
    case 4: return RandI64;
    case 5: return RandU16%BLKS;
    case 6: return dirs[RandU16%dir_cnt];
    case 7: return BLKS+RandU16%16;
    case 8: return 0x50+RandU16%16;
    default: return RandU32;
  }
}

U0 Damage()
{
  I64 *q,i,n;
  U8 *p;
  switch (RandU16%9) {
    case 0: q=dsk+88*BLK_SIZE; q[RandU16%8]=Odd; break;		//the boot block
    case 1: q=dsk+88*BLK_SIZE; q[RandU16%8]^=1<<(RandU16%64); break;
    case 2: p=dsk+89*BLK_SIZE; for (i=0;i<40;i++) p[RandU16%128]=RandU16; break;	//the bitmap
    case 3: p=dsk+89*BLK_SIZE; MemSet(p,RandU16%2*255,BLK_SIZE); break;
    case 4: p=Entry; p[40](I64)=Odd; break;		//where it is
    case 5: p=Entry; p[48](I64)=Odd; break;		//how large it is
    case 6: p=Entry; MemSet(p+2,'x',38); break;		//a name without an end
    case 7: p=Entry; p(U16 *)[0]=RandU16; break;		//what it is
    case 8:
      p=dsk+dirs[RandU16%dir_cnt]*BLK_SIZE;
      n=RandU16%BLK_SIZE;
      for (i=0;i<n;i++) p[RandU16%BLK_SIZE]=RandU16;
      break;
  }
}

U0 Op(I64 i)
{
  U8 buf[STR_LEN];
  CFile *f;
  CDirEntry *de;
  U8 *st;
  if (i&1) StrPrint(buf,"A:/Dir%d/File%d.TXT",RandU16%4,RandU16%10);
  else StrPrint(buf,"A:/Dir%d/Sub/New%d.TXT",RandU16%4,RandU16%3);
  switch (i) {
    case 0: Dir("A:/*"); break;
    case 1: de=FilesFind("A:/*",FUF_RECURSE); DirTreeDel(de); break;
    case 2: Free(FileRead(buf)); break;
    case 3: FileWrite(buf,data,RandU16); break;
    case 4: FileWrite(buf,data,RandU16%2000); break;
    case 5: Del("A:/Dir1/*",RandU16&1,TRUE); break;
    case 6: Cd("A:/Dir2/Sub"); DirMk("More"); Cd("::/"); break;
    case 7: Copy("A:/Dir0/*","A:/Dir3"); break;
    case 8: CopyTree("A:/Dir0","A:/Copy"); break;
    case 9: DelTree("A:/Dir2"); break;
    case 10:
      if (f=FOpen(buf,"w",1+RandU16%8)) {
	FBlkWrite(f,data,RandU16%8);
	FClose(f);
      }
      break;
    case 11: if (!(seed&7)) DskChk('A'); break;	//It has a lot to tell.
    case 12: DrvUnused('A'); DskChg('A'); break;
    case 13: Move(buf,"A:/Moved.TXT"); break;
    case 14: FileFind(buf); FileAttr(buf); IsDir("A:/Dir0/Sub"); break;
    case 15: Dir("A:/Dir1/Sub/*",TRUE); break;
    case 16: ClusAlloc(Let2Drv('A'),0,1+RandU16%20); break;
    case 17: RedSeaFreeClus(Let2Drv('A'),Odd,Odd); break;
    case 18: st=MAlloc(8*BLK_SIZE); BlkRead(Let2Drv('A'),st,Odd,RandU16%8); Free(st); break;
    case 19: st=CAlloc(8*BLK_SIZE); BlkWrite(Let2Drv('A'),st,Odd,RandU16%8); Free(st); break;
    case 20: Cd("A:/Dir3/Sub/../.."); Free(DirCur); break;
  }
}

U0 Ops()
{
  I64 i,n;
  for (n=0;n<12;n++) {
    i=RandU16%21;
    try Op(i);
    catch {
      if (Fs->except_ch=='Drv') drvs++;
      else if (Fs->except_ch!='OutMem' && Fs->except_ch!='Compress' && Fs->except_ch!='File') {
	others++;
	Silent(OFF);
	"disk %d, operation %d: %c\n",seed,i,Fs->except_ch;
	Silent;
      }
      if (Fs->except_ch=='Fault') faults++;
      Fs->catch_except=TRUE;
    }
  }
  Cd("C:/");
}

U0 Main()
{
  I64 i,n;
  CBlkDev *bd;
  MemSet(mem,0x5A,BLKS*BLK_SIZE+2*GUARD);
  MemSet(dsk,0,BLKS*BLK_SIZE);
  Silent;
  bd=BlkDevNextFreeSlot('A',BDT_RAM);
  bd->RAM_dsk=dsk;
  bd->max_blk=BLKS-1;
  bd->drv_offset=19<<2+(DVD_BLK_SIZE*2+DVD_BOOT_LOADER_SIZE)/BLK_SIZE;
  BlkDevAdd(bd,,FALSE,FALSE);
  Tree;
  dirs[dir_cnt++]=Let2Drv('A')->root_clus;
  DirsFind(FilesFind("A:/*",FUF_RECURSE));
  MemCpy(good,dsk,BLKS*BLK_SIZE);
  for (i=0;i<21;i++) if (i<17) Op(i);
  Silent(OFF);
  "a good one: %d exceptions\n",drvs;
  Silent;
  for (seed=1;seed<=DISKS;seed++) {
    MemCpy(dsk,good,BLKS*BLK_SIZE);
    try DskChg('A');
    catch Fs->catch_except=TRUE;
    Seed(seed);
    n=1+RandU16%3;
    for (i=0;i<n;i++) Damage;
    if (RandU16&1) {
      try DskChg('A');
      catch Fs->catch_except=TRUE;
    }
    Ops;
  }
  Seed;
  Silent(OFF);
  "%d disks, some broken: %d, faults %d, others %d\n",seed-1,drvs>100,faults,others;
  "around it: %d changed\n",Around;
  Silent;
  MemSet(dsk,0xFF,BLKS*BLK_SIZE);
  try Fmt('A',,FALSE);
  catch Fs->catch_except=TRUE;
  Tree;
  i=DskChk('A');
  Silent(OFF);
  "Fmt makes it good again: %d\n",i;
  Unmount('A');
}
Main;
