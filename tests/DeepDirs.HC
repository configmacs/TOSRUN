//test: as many folders in folders as a path of the host's has room for, in a task with a small stack, in a Linux folder and on RedSea: listed, sorted, found, copied into a list, deleted
//folder: D
//expect: 1300 levels
//expect: listed: 1300, files 1
//expect: flat: 1300
//expect: Find: 1
//expect: gone: 1
//expect: 1300 levels
//expect: listed: 1300, files 1
//expect: flat: 1300
//expect: Find: 1
//expect: gone: 1
//expect: end
//rc: 0
#define LEVELS 1300
Bool done=FALSE;
I64 files;
I64 Levels(CDirEntry *de)
{
  I64 n=0;
  while (de) {
    if (!(de->attr & RS_ATTR_DIR)) files++;
    if (de->sub) {n++; de=de->sub;} else de=de->next;
  }
  return n;
}
U0 Try(U8 *dir)
{//dir/D/d/d/d...
  I64 i,n=0;
  U8 *s=CAlloc(8000),*top=MStrPrint("%s/D",dir),*all=MStrPrint("%s/D/*",dir),*p;
  CDirEntry *de,*de1;
  Silent;
  StrCpy(s,top);
  p=s+StrLen(s);
  for (i=1;i<LEVELS;i++) {CatPrint(p,"/d"); p+=2;}
  StrCpy(p,"/Low.TXT");
  FileWrite(s,"needle\n",7);
  Silent(OFF);
  for (p=s+StrLen(top);*p;p++) if (*p=='/') n++;
  "%d levels\n",n;
  de=FilesFind(all,FUF_RECURSE);
  files=0;
  i=Levels(de)+1;
  "listed: %d, files %d\n",i,files;
  DirTreeDel(de);
  de=FilesFind(all,FUF_RECURSE|FUF_FLATTEN_TREE);
  n=0;
  for (de1=de;de1;de1=de1->next) n++;
  "flat: %d\n",n;
  DirTreeDel(de);
  Silent;
  n=Find("needle",all,"+r");
  Silent(OFF);
  "Find: %d\n",n;
  Silent;
  DelTree(top);
  Silent(OFF);
  "gone: %d\n",!FileFind(top,,FUF_JUST_DIRS);
}
U0 T(I64)
{
  Try("D:");
  Try("B:");
  done=TRUE;
}
CTask *t=Spawn(&T,NULL,"T",0,Fs);
F64 t0=tS;
while (!done && TaskValidate(t) && tS<t0+30) Sleep(5);
"end\n";
