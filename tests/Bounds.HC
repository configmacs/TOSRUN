//test: what is wider, longer or bigger than there is room for: print fields, damaged compressed blocks, files that can't be; and Kill(,,TRUE), which breaks the task it is given
//folder: D
//expect: width 5001 -1
//expect: at both ends of it 4989 0
//expect: letters [ ] [ ]
//expect: name 151 144 +0x0000
//expect: damaged abc 0 0
//expect: impossible Compress
//expect: nothing 0 0
//expect: FOpen Drv 0
//expect: FOpen Drv 0
//expect: broken 1 alive 0
//expect: itself Break
//rc: 0
I64 name_of_143_characters_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789(I64 i) {return i+1;}

I64 broken=0;
U0 Victim(I64)
{
  Fs->win_inhibit=WIG_USER_TASK_DFT;
  try
    while (TRUE) Sleep(1);
  catch {
    if (Fs->except_ch=='Break') broken=1;
    Fs->catch_except=TRUE;
  }
}

U0 TooBig(U8 *name)
{
  CFile *f=NULL;
  try
    f=FOpen(name,"w",1<<62);
  catch {
    "FOpen %c",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  " %d\n",f || FileFind(name);
}

U0 Main()
{
  U8 *a,*b;
  CArcCompress *arc;
  CTask *t;
  I64 i;

  a=MStrPrint("%5000tp|",&Main); b=MStrPrint("%-5000tp|",&Main);
  "width %d %d\n",StrLen(a),StrCmp("&Main",b);
  "at both ends of it %d %d\n",StrFirstOcc(a,"&")-a+1,StrFirstOcc(b,"&")-b;
  Free(a); Free(b);
  a=MStrPrint("%h300n",1.0); b=MStrPrint("%h-300n",1.0);
  "letters [%c] [%c]\n",a[StrLen(a)-1],b[StrLen(b)-1];
  Free(a); Free(b);
  a=MStrPrint("%p",&name_of_143_characters_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789);
  "name %d %d %s\n",StrLen(a),StrLen("name_of_143_characters_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789")+1,StrFirstOcc(a,"+");
  Free(a);

  arc=CAlloc(sizeof(CArcCompress)+4);
  arc->compression_type=CT_NONE;
  arc->compressed_size=sizeof(CArcCompress)+3;
  arc->expanded_size=80000;
  StrCpy(arc(U8 *)+sizeof(CArcCompress),"abc");
  a=ExpandBuf(arc);
  "damaged %s %d %d\n",a,a[4],a[79999];
  Free(a);
  arc->expanded_size=100000000;
  try
    ExpandBuf(arc);
  catch {
    "impossible %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
  Free(arc);
  arc=CompressBuf(NULL,0);
  a=ExpandBuf(arc);
  "nothing %d %d\n",arc->expanded_size,*a;
  Free(a); Free(arc);

  TooBig("B:/TooBig.DD");
  TooBig("D:/TooBig.DD");

  t=Spawn(&Victim,NULL,"Victim");
  Sleep(20);
  Kill(t,,TRUE);
  for (i=0;i<200 && TaskValidate(t);i++) Sleep(10);
  "broken %d alive %d\n",broken,TaskValidate(t);
  try
    Kill(Fs,,TRUE);
  catch {
    "itself %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
}
Main;
