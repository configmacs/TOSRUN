//test: a file whose path is longer than the name of a document can be: it is read and searched, but not opened by the editor or written
//expect: 337 characters
//expect: read: one needle here
//expect: Not written, its name is too long: B:/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/bbb
//expect: written: 0
//expect: the file: one needle here
//expect: The name is too long for the editor: B:/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/bbb
//expect: Ed: 0
//expect: link: 1
//expect: Find:
//expect: one needle here
//expect: found 1
//expect: form: 1
//expect: 253: 253 written 1, 254: 254 written 1, 255: 255 written 0, 256: 255 written 0, 1000: 255 written 0
//expect: heaps fine: 1
//expect: end
//rc: 0
I64 l[5]={253,254,255,256,1000};
U0 Lengths()
{//Where the limit is.
  I64 i,n;
  U8 *st;
  CDoc *doc;
  for (i=0;i<5;i++) {
    st=CAlloc(l[i]+1);
    StrCpy(st,"B:/");
    for (n=3;n<l[i];n++) if (n%31==2) st[n]='/'; else st[n]='q';
    if (i) ", ";
    doc=DocNew(st);
    n=StrLen(doc->filename.name);
    if (StrNCmp(st,doc->filename.name,n)) "wrong ";
    //its folder isn't there, and is made; no text: the messages are not of interest here
    Silent;
    n=n<<1+DocWrite(doc);
    Silent(OFF);
    "%d: %d written %d",l[i],n>>1,n&1;
    DocDel(doc);
    Free(st);
  }
  "\n";
}
U0 Main()
{
  I64 i,n;
  U8 name[1000],part[40],*st;
  CDoc *doc;
  CDocEntry *e;
  StrCpy(name,"B:");
  for (i=0;i<10;i++) {
    MemSet(part,'a'+i,30);
    part[30]=0;
    CatPrint(name,"/%s",part);
    DirMk(name);
  }
  CatPrint(name,"/LongNameOfAFile_12345.TXT");
  "%d characters\n",StrLen(name)-1;
  FileWrite(name,"one needle here\n",16);
  doc=DocRead(name);
  for (e=doc->head.next;e!=doc;e=e->next) if (e->type_u8==DOCT_TEXT) "read: %s\n",e->tag;
  "written: %d\n",DocWrite(doc);
  DocDel(doc);
  st=FileRead(name);
  "the file: %s",st;
  Free(st);
  "Ed: %d\n",Ed(name);
  "link: %d\n",Ed(name,EDF_BAIL);
  "Find:\n";
  n=Find("needle","B:/*.TXT","+r");
  "found %d\n",n;
  Msg(MSG_KEY_DOWN_UP,CH_ESC,SC_ESC);
  st=FileNameForm(name);
  if (st) "form: %d\n",StrLen(st)==255;
  Lengths;
  "heaps fine: %d\n",HostHeapOk(Fs->data_heap) && HostHeapOk(Fs->code_heap) && HostHeapOk(adam_task->data_heap);
}
Main;
"end\n";
