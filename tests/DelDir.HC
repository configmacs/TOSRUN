//test: Del() of a folder that isn't empty: a Linux folder stays, and Del() says so and goes on; on RedSea it goes, as in TempleOS
//folder: D
//expect: Can't delete: "Full".
//expect: 1 file, Full: 1, Empty: 0, f.TXT: 0
//expect: 1 file, Full: 0, Empty: 0, f.TXT: 0
//rc: 0
U0 Try(U8 *dir)
{
  I64 n;
  Cd(dir);
  DirMk("DelDirT");
  DirMk("DelDirT/Full");
  DirMk("DelDirT/Empty");
  FileWrite("DelDirT/Full/a.TXT","a",1);
  FileWrite("DelDirT/f.TXT","f",1);
  Cd("DelDirT");
  n=Del("*",FALSE,TRUE,FALSE);
  "%d file, Full: %d, Empty: %d, f.TXT: %d\n",n,IsDir("Full"),IsDir("Empty"),FileFind("f.TXT");
  Cd("..");
  DelTree("DelDirT");
}
Try("D:/");
Try("B:/");
