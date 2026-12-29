//test: names that TempleOS doesn't allow can't be made, whatever makes them; what is listed can be read
//folder: D
//expect: FileWrite: 0 0 0 0 1
//expect: DirMk: 0 0 1
//expect: FOpen: 0 0 1
//expect: long names: 0 0 0
//expect: 3 there, each can be read
//expect: FileWrite: 0 0 0 0 1
//expect: DirMk: 0 0 1
//expect: FOpen: 0 0 1
//expect: long names: 0 0 0
//expect: 3 there, each can be read
//expect: over
U0 Try(U8 *dir)
{
  CDirEntry *tmpde,*tmpde1;
  CFile *f1,*f2,*f3;
  U8 lng[200],*b;
  I64 n=0,a[5];
  MemSet(lng,'G',sizeof(lng));
  StrCpy(lng+100,".TXT");
  Cd(dir);
  DirMk("FileNames");
  Cd("FileNames");
  a[0]=FileWrite("a<b>.TXT","x",1);
  a[1]=FileWrite("a|b.TXT","x",1);
  a[2]=FileWrite("a+b","x",1);
  a[3]=FileWrite("Tmp\x7F.DD","x",1);
  a[4]=FileWrite("A(b), 'c' #1 & 2 [x] {y} ~z!","x",1);
  "FileWrite: %d %d %d %d %d\n",a[0]!=0,a[1]!=0,a[2]!=0,a[3]!=0,a[4]!=0;
  a[0]=DirMk("a=b"); a[1]=DirMk("a\\b"); a[2]=DirMk("Folder");
  "DirMk: %d %d %d\n",a[0]!=0,a[1]!=0,a[2]!=0;
  f1=FOpen("x>y.TXT","w"); f2=FOpen("\"q\".TXT","w"); f3=FOpen("Good.TXT","w",1);
  "FOpen: %d %d %d\n",f1!=0,f2!=0,f3!=0;
  FClose(f1); FClose(f2); FClose(f3);
  a[0]=FileWrite(lng,"x",1); a[1]=DirMk(lng); f1=FOpen(lng,"w");
  "long names: %d %d %d\n",a[0]!=0,a[1]!=0,f1!=0;
  tmpde=tmpde1=FilesFind("*");
  while (tmpde) {
    if (*tmpde->name!='.') {
      if (!(tmpde->attr&RS_ATTR_DIR)) {
	if (!(b=FileRead(tmpde->full_name)))
	  "can't read %s\n",tmpde->full_name;
	Free(b);
      }
      n++;
    }
    tmpde=tmpde->next;
  }
  DirTreeDel(tmpde1);
  "%d there, each can be read\n",n;
  Cd("..");
  DelTree("FileNames");
}
Try("D:/");
Try("B:/");
"over\n";
