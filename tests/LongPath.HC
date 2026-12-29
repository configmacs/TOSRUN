//test: folders far down, a path that the host can't have, and names in any case on the way; on RedSea a path can be as long as you like, and a name is only that one, as in TempleOS
//folder: D
//expect: 4000 characters down: TRUE
//expect: a path cut off is no other folder: TRUE
//expect: written: 0, found: 0
//expect: still there: 5
//expect: found Frog.TXT as D:/Pond/Sub/Frog.TXT
//expect: the file FROG.TXT: TRUE, those that match FROG.TXT: FALSE
//expect: up and down: D:/Pond/Sub
//expect: gone: TRUE
//expect: RedSea, 8996 characters down: TRUE
//expect: written: 1, found: 1, read: x
//expect: folders above it: 2248
//expect: that folder: 0, the file FROG.TXT: 0
//expect: still there: 5, gone: TRUE
U8 *no_yes="FALSE\0TRUE";

U0 Folder()
{
  I64 i,n=0;
  U8 *s;
  CDirEntry *de;
  DirMk("D:/Deep");
  Cd("D:/Deep");
  while (n<1000) {
    if (!DirMk("ThirtySixCharactersOfAFolderName0123")) break;
    if (!Cd("ThirtySixCharactersOfAFolderName0123")) break;
    n++;
  }
  "4000 characters down: %z\n",3500<StrLen(Fs->cur_dir)<4096,no_yes;
  FileWrite("D:/Deep/Keep.TXT","Keep!",5);
  //The host's limit is in the middle of this one's long name; and "//" and "/." end in the same folder
  s=MAlloc(20000);
  StrCpy(s,"D:/Deep");
  for (i=StrLen(s);i<6000;i+=2) s[i](U16)='/.';
  StrCpy(s+i,"/Keep.TXT");
  "a path cut off is no other folder: %z\n",!Cd(s) || !StrCmp(Fs->cur_dir,"/Deep"),no_yes;
  Cd("D:/Deep");
  StrCpy(s,"D:/Deep");
  for (i=StrLen(s);i<9000;i+=4) s[i](U32)='/abc';
  s[i]=0;
  "written: %d, found: %d\n",FileWrite(s,"x",1),FileFind(s);
  Del(s);
  DelTree(s);
  FileRead("D:/Deep/Keep.TXT",&n);
  "still there: %d\n",n;
  DirMk("D:/Pond");
  DirMk("D:/Pond/Sub");
  FileWrite("D:/Pond/Sub/Frog.TXT","quak",4);
  Cd("D:/POND/sub");
  if (de=FilesFind("Frog.TXT")) "found Frog.TXT as %s\n",de->full_name;
  //A mask is for names that are spelled like it, as in TempleOS
  "the file FROG.TXT: %z, those that match FROG.TXT: %z\n",FileFind("FROG.TXT"),no_yes,FilesFind("FROG.TXT")!=0,no_yes;
  Cd("../../pond/./SUB");
  s=DirCur;
  "up and down: %s\n",s;
  Cd("D:/");
  DelTree("D:/Deep");
  "gone: %z\n",!FileFind("D:/Deep",,FUF_JUST_DIRS),no_yes;
}

U0 RedSea()
{
  I64 i,n=0;
  U8 *s=MAlloc(20000),*b;
  Silent;
  DirMk("B:/Deep");
  FileWrite("B:/Deep/Keep.TXT","Keep!",5);
  StrCpy(s,"B:/Deep");
  for (i=StrLen(s);i<9000;i+=4) s[i](U32)='/abc';
  s[i]=0;
  i=FileWrite(s,"x",1)!=0;
  b=FileRead(s);
  StrLastRem(s,"/");
  Cd(s);
  Silent(OFF);
  "RedSea, %d characters down: %z\n",StrLen(s)-3,StrLen(Fs->cur_dir)==StrLen(s)-2,no_yes;
  "written: %d, found: %d, read: %s\n",i,FileFind("abc"),b;
  Free(b);
  while (StrCmp(Fs->cur_dir,"/Deep") && n<5000) {
    Cd("..");
    n++;
  }
  "folders above it: %d\n",n;
  DirMk("Sub");
  FileWrite("Sub/Frog.TXT","quak",4);
  Silent;
  i=Cd("SUB");
  Cd("B:/Deep/Sub");
  Silent(OFF);
  "that folder: %d, the file FROG.TXT: %d\n",i,FileFind("FROG.TXT");
  FileRead("B:/Deep/Keep.TXT",&n);
  Cd("B:/");
  Silent;
  DelTree("B:/Deep");
  Silent(OFF);
  "still there: %d, gone: %z\n",n,!FileFind("B:/Deep",,FUF_JUST_DIRS),no_yes;
}
Folder;
RedSea;
