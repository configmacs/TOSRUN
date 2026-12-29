//test: when an exception ends something with files, the task is back in its own folder
//folder: D
//rc: 0
//expect: here B:/Here
//expect: read OutMem B:/Here
//expect: Copy.Z OutMem B:/Here
//expect: other drive Drv B:/Here
//expect: Find OutMem B:/Here
//expect: own Own B:/Here
//expect: nested In B:/Far
//expect: nested Out B:/Here
//expect: exe Mine C:/Doc
//expect: read 5 B:/Here
//expect: heap 1
Cd("B:/");
DirMk("Here"); DirMk("Far"); DirMk("Far/Away");
FileWrite("Far/Away/T.TXT","12345",5);
Cd("Here");
FClose(FOpen("D:/BIG.TXT","w",1<<40));	//Far too big for the memory; it has no blocks.
U0 Where(U8 *st) {U8 *dir=DirCur; "%s %s\n",st,dir; Free(dir);}
U0 Read() {FileRead("D:/BIG.TXT");}
U0 CopyZ() {Copy("D:/BIG.TXT","B:/Far/BIG.TXT.Z");}
U0 Other() {Dir("Q:/Nix/*");}
U0 Finds() {Find("frog","D:/BIG*");}
U0 Own() {DirContextNew("B:/Far/Away/*",TRUE); throw('Own');}
U0 Own2() {DirContextNew("::/Doc/*",TRUE); Cd("::/Demo"); throw('In');}
U0 Nested()
{
  CDirContext *dirc=DirContextNew("B:/Far/*",TRUE);
  try Own2;
  catch {
    "nested %c",Fs->except_ch;
    Where("");
    Fs->catch_except=TRUE;
  }
  throw('Out');
  DirContextDel(dirc);
}
U0 Mine() {Cd("::/Doc"); throw('Mine');}	//This one wants to be there.
U0 Try(U8 *name,U0 (*fn)())
{
  try (*fn)();
  catch {
    "%s %c",name,Fs->except_ch;
    Where("");
    Fs->catch_except=TRUE;
  }
}
Where("here");
Try("read",&Read);
Try("Copy.Z",&CopyZ);
Try("other drive",&Other);
Try("Find",&Finds);
Try("own",&Own);
Try("nested",&Nested);
Try("exe",&Mine);
Cd("B:/Here");
I64 size;
Free(FileRead("../Far/Away/T.TXT",&size));
"read %d",size; Where("");
"heap %d\n",HostHeapOk(Fs->data_heap);
