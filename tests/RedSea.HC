//test: drives that are ISO.C files: RedSeaISO() writes what TempleOS writes, and MountFile() reads it
//rc: 0
//expect: RedSeaISO:209
//expect: T.ISO.C: 153600 bytes, 219 blocks, hash A31AD470
//expect: Mounted:M writable:0 unused:512
//expect: Chk:0
//expect: 32 entries, 27 files, hash 804A929A, wrong:0
//expect: Add:1
//expect: Del:11
//expect: Del:8
//expect: unused:878080 Chk:0
//expect: 38 entries, 35 files
//expect: unused:905216 Chk:0
//expect: Full:32 went, 0 are wrong, Chk:0 unused:6656
//expect: no room for DirMk: Drv
//expect: Chk:0 unused:104960
//expect: 8 tasks: 0 files are wrong, Chk:0
//expect: Not RedSea
//expect: no image:0
//expect: not there:0
//expect: read only: BlkDev
//expect: done
//The numbers up to "8 tasks" are what TempleOS prints.
#define DRV_OFFSET	(19<<2+(DVD_BLK_SIZE*2+DVD_BOOT_LOADER_SIZE)/BLK_SIZE)

I64 Byte(I64 i,I64 seed)
{
  return (seed*7+i*13+i>>8)&255;
}

U0 Put(U8 *name,I64 size,I64 seed)
{//A file of size bytes that depend on seed.
  I64 i;
  U8 *b=CAlloc(size+BLK_SIZE);
  for (i=0;i<size;i++)
    b[i]=Byte(i,seed);
  FileWrite(name,b,size);
  Free(b);
}

Bool Right(U8 *name,I64 size,I64 seed)
{
  I64 i,n=-1;
  U8 *b=FileRead(name,&n);
  if (b && n==size) {
    i=0;
    while (i<size && b[i]==Byte(i,seed)) i++;
    n=i;
  } else
    n=-1;
  Free(b);
  return n==size;
}

I64 Hash(U8 *b,I64 n,I64 h=5381)
{
  I64 i;
  for (i=0;i<n;i++)
    h=(h*33+b[i])&0xFFFFFFFF;
  return h;
}

U0 Blocks(U8 *name)
{//A hash of all blocks; dates, and the number that each file system gets, don't count.
  I64 size,i,j,n,sum=0,cnt=0;
  U8 *b=FileRead(name,&size),*p;
  for (i=0;i<size/BLK_SIZE;i++) {
    p=b+i*BLK_SIZE;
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
  "%s: %d bytes, %d blocks, hash %08X\n",name,size,cnt,sum;
  Free(b);
}

I64 tree_cnt,tree_files,tree_hash,tree_bad;
U0 Tree(CDirEntry *de)
{//The files' names say what is in them: "N17_3000.TXT" has 3000 bytes for seed 17.
  CDirEntry *de1;
  U8 *p;
  I64 seed;
  while (de) {
    de1=de->next;
    tree_cnt++;
    tree_hash=Hash(de->name,StrLen(de->name),tree_hash);
    tree_hash=Hash(&de->clus,16,tree_hash);
    if (de->sub) Tree(de->sub);
    if (!(de->attr&RS_ATTR_DIR)) {
      tree_files++;
      seed=Str2I64(de->name+1,10,&p);
      if (!Right(de->full_name,Str2I64(p+1),seed)) {
	tree_bad++;
	"%s is wrong\n",de->full_name;
      }
    }
    DirEntryDel(de);
    de=de1;
  }
}

U0 NewDrv(U8 *name,I64 blks)
{//Drive Q:, in a file
  CDrv *dv=DrvMakeFreeSlot(DrvNextFreeLet('Q'));
  CBlkDev *bd=BlkDevNextFreeSlot(dv->drv_let,BDT_ISO_FILE_WRITE);
  bd->drv_offset=DRV_OFFSET;
  bd->max_blk=blks-1;
  bd->file_dsk_name=AStrNew(name);
  "Add:%d\n",BlkDevAdd(bd,,TRUE,TRUE);
}

U0 Close(U8 let)
{
  Cd("~");
  Unmount(let);
}

U0 Copied()
{
  I64 i,let;
  U8 buf[STR_LEN];
  DirMk("~/IsoT");
  DirMk("~/IsoT/Boot");
  DirMk("~/IsoT/Many");
  DirMk("~/IsoT/Empty");
  DirMk("~/IsoT/Many/Deep");
  DirMk("~/IsoT/Many/Deep/Er");
  Put("~/IsoT/N1_1.TXT",1,1);
  Put("~/IsoT/N2_512.TXT",512,2);
  Put("~/IsoT/N3_513.TXT",513,3);
  Put("~/IsoT/N4_70000.DAT",70000,4);
  Put("~/IsoT/Boot/N5_5000.BIN.C",5000,5);
  Put("~/IsoT/N7_0.TXT",0,7);
  for (i=0;i<20;i++) {
    StrPrint(buf,"~/IsoT/Many/N%d_%d.TXT",i+10,i*100+1);
    Put(buf,i*100+1,i+10);
  }
  Put("~/IsoT/Many/Deep/Er/N6_600.TXT",600,6);
  "RedSeaISO:%d\n",RedSeaISO("~/T.ISO.C","~/IsoT","~/IsoT/Boot/N5_5000.BIN.C");
  Blocks("~/T.ISO.C");
  let=MountFile("~/T.ISO.C");
  "Mounted:%c writable:%d unused:%d\n",let,DrvIsWritable(let)!=NULL,DrvUnused(let);
  "Chk:%d\n",DskChk(let);
  StrPrint(buf,"%c:/*",let);
  tree_cnt=tree_files=tree_bad=0; tree_hash=5381;
  Tree(FilesFind(buf,FUF_RECURSE));
  "%d entries, %d files, hash %08X, wrong:%d\n",tree_cnt,tree_files,tree_hash,tree_bad;
  Close(let);
}

U0 Changed()
{//Directories that grow, files that go, and new ones in their places
  I64 i;
  U8 buf[STR_LEN];
  NewDrv("~/U.ISO.C",2000);
  for (i=0;i<30;i++) {
    StrPrint(buf,"Q:/N%d_%d.TXT",i,i*200+1);
    Put(buf,i*200+1,i);
  }
  DirMk("Q:/Sub");
  DirMk("Q:/Sub/In");
  for (i=0;i<18;i++) {
    StrPrint(buf,"Q:/Sub/In/S%d_%d.TXT",i,i*300+5);
    Put(buf,i*300+5,i);
  }
  "Del:%d\n",Del("Q:/N1*");
  Put("Q:/N40_3000.TXT",3000,40);
  Put("Q:/N41_4000.TXT",30,40);
  Put("Q:/N41_4000.TXT",4000,41);
  Put("Q:/N42_10.TXT",4000,41);
  Put("Q:/N42_10.TXT",10,42);
  Put("Q:/Sub/In/S43_0.TXT",0,43);
  "Del:%d\n",Del("Q:/Sub/In/S1?_*.TXT");
  Put("Q:/Sub/In/T44_5000.TXT",5000,44);
  Cd("Q:/Sub");
  DirMk("Other");
  Copy("In/S9_2705.TXT","Other/");
  Move("In/S8_2405.TXT","Other/S8_2405.TXT");
  Cd("~");
  "unused:%d Chk:%d\n",DrvUnused('Q'),DskChk('Q');
  tree_cnt=tree_files=tree_bad=0;
  Tree(FilesFind("Q:/*",FUF_RECURSE));
  "%d entries, %d files\n",tree_cnt,tree_files;
  if (tree_bad) "wrong: %d\n",tree_bad;
  DelTree("Q:/Sub");
  "unused:%d Chk:%d\n",DrvUnused('Q'),DskChk('Q');
  Close('Q');
}

U0 Full()
{//No room: the drive stays in order.
  I64 i,n=0,bad=0;
  U8 buf[STR_LEN];
  NewDrv("~/Full.ISO.C",300);
  for (i=0;i<100;i++) {
    StrPrint(buf,"Q:/F%d.TXT",i);
    try {
      Put(buf,3000,i);
      n++;
    } catch
      Fs->catch_except=TRUE;
  }
  Cd("~");
  for (i=0;i<n;i++) {
    StrPrint(buf,"Q:/F%d.TXT",i);
    if (!Right(buf,3000,i)) bad++;
  }
  "Full:%d went, %d are wrong, Chk:%d unused:%d\n",n,bad,DskChk('Q'),DrvUnused('Q');
  try DirMk("Q:/Large",10000);
  catch {
    "no room for DirMk: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  Cd("~");
  Del("Q:/*");
  "Chk:%d unused:%d\n",DskChk('Q'),DrvUnused('Q');
  Close('Q');
}

I64 tasks_done=0;
U0 Job(I64 n)
{
  I64 i,j;
  U8 buf[STR_LEN];
  StrPrint(buf,"Q:/T%d",n);
  DirMk(buf);
  for (j=0;j<3;j++) {
    for (i=0;i<40;i++) {
      StrPrint(buf,"Q:/T%d/F%d.TXT",n,i);
      Put(buf,i*77+j*300+1,n+i);
    }
    StrPrint(buf,"Q:/T%d/F1*.TXT",n);
    Del(buf);
  }
  lock tasks_done++;
}

U0 Tasks()
{
  I64 i,n,bad=0;
  U8 buf[STR_LEN];
  NewDrv("~/Tasks.ISO.C",20000);
  for (n=0;n<8;n++)
    Spawn(&Job,n,"Job",n%mp_cnt);
  while (tasks_done<8) Sleep(1);
  for (n=0;n<8;n++)
    for (i=20;i<40;i++) {
      StrPrint(buf,"Q:/T%d/F%d.TXT",n,i);
      if (!Right(buf,i*77+601,n+i)) bad++;
    }
  "8 tasks: %d files are wrong, Chk:%d\n",bad,DskChk('Q');
  Close('Q');
}

U0 NoImages()
{
  I64 let;
  Put("~/NoIso.ISO.C",100000,3);
  let=MountFile("~/NoIso.ISO.C");
  "no image:%d\n",let;
  let=MountFile("~/NotThere.ISO.C");
  "not there:%d\n",let;
  let=MountFile("~/T.ISO.C");
  try {
    Put("M:/New.TXT",10,1);
    "written?\n";
  } catch {
    "read only: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  Close(let);
}

Copied;
Changed;
Full;
Tasks;
NoImages;
"done\n";
