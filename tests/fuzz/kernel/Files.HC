#include "::/Dif/Orc"
ODefs("_ARC_ENTRY_GET ArcEntryGet ArcDetermineCompressionType ArcCompressBuf ArcFinishCompression ArcExpandBuf ArcCtrlNew ArcCtrlDel ExpandBuf CompressBuf QSortI64 QSort2a QSort2b QSort");
ODefs("FileExtDot FileExtRem IsDotZ IsDotC FilesFindMatch DirNameAbs FileNameAbs ExtChg ExtDft Cd2DirEntry FileAttr FileNameChk ToggleZorNotZ FileNameTmpTxt DirCur DirFile");
OFile("::/Kernel/Compress"); OFile("::/Kernel/QSort"); OFile("::/Kernel/BlkDev/DskStrA");
U0 TwoS(U8 *what,U8 *a,U8 *x,U8 *y,I64 fl=0) {
  all_num++;
  if ((!x || !y) && x==y) return;
  if ((!x || !y || StrCmp(x,y)) && Bad(what)) {Esc(a); " %d: ",fl; Esc(x); " instead of "; Esc(y); "\n";}
}
U0 Two(U8 *what,U8 *a,I64 x,I64 y,I64 fl=0) {all_num++; if (x!=y && Bad(what)) {Esc(a); " %d: %X instead of %X\n",fl,x,y;}}
U0 TArc() {
  I64 k,i,n,j; U8 *b,*r,*s; CArcCompress *a1,*a2;
  CArcCompress *(*comp)(U8 *s,I64 n,CTask *t)=OFun("O_CompressBuf"); U8 *(*exp)(CArcCompress *a,CTask *t)=OFun("O_ExpandBuf");
  Part("compression");
  for (k=0;k<400;k++) {
    n=RN(300); if (!RN(4)) n=RN(60000); if (!RN(20)) n=RN(1000000); if (k<3) n=k;
    b=MAlloc(n+16); j=RN(7);
    switch (j) {
      case 0: for (i=0;i<n;i++) b[i]=R; break;
      case 1: for (i=0;i<n;i++) b[i]='a'+RN(3); break;
      case 2: MemSet(b,RN(256),n); break;
      case 3: for (i=0;i<n;i++) b[i]=("the quick brown fox; if (x) {y=5;}\n")[(i*7+i/50)%35]; break;
      case 4: for (i=0;i<n;i++) b[i]=i>>3; break;
      case 5: for (i=0;i<n;i++) if (i<20 || !RN(20)) b[i]=RN(128); else b[i]=b[i-17]; break;
      case 6: for (i=0;i<n;i++) b[i]=RN(128); break;
    }
    MemSet(b+n,'a',16);
    a1=CompressBuf(b,n); a2=(*comp)(b,n,NULL);
    Two("CompressBuf size",NULL,a1->compressed_size,a2->compressed_size,n); Two("type",NULL,a1->compression_type,a2->compression_type,n); Two("expanded",NULL,a1->expanded_size,a2->expanded_size,n);
    if (a1->compressed_size==a2->compressed_size) Two("CompressBuf",NULL,MemCmp(&a1->body,&a2->body,a1->compressed_size-sizeof(CArcCompress)),0,n);
    r=ExpandBuf(a2); s=(*exp)(a1,NULL); Two("ExpandBuf",NULL,MemCmp(r,b,n),0,n); Two("ExpandBuf",NULL,MemCmp(s,b,n),0,n); Two("ExpandBuf end",NULL,r[n],0,n);
    Free(r); Free(s); Free(a1); Free(a2); Free(b);
  }
}
I64 cmp_mask=0xFF,cmp_cnt=0;
I64 CmpI(I64 a,I64 b) {cmp_cnt++; return a&cmp_mask-b&cmp_mask;}
I64 CmpR(I64 *a,I64 *b) {cmp_cnt++; return *a&cmp_mask-*b&cmp_mask;}
I64 CmpB(U8 *a,U8 *b) {cmp_cnt++; return *a&cmp_mask-*b&cmp_mask;}
U0 TSort() {
  I64 k,i,n,w,c1,c2,*a=MAlloc(80000*8),*b=MAlloc(80000*8); U8 *p,*q;
  U0 (*s64)(I64 *b,I64 n,U8 *f)=OFun("O_QSortI64"),(*qs)(U8 *b,I64 n,I64 w,U8 *f)=OFun("O_QSort");
  Part("sorting");
  for (k=0;k<1200;k++) {
    n=RN(100); if (!RN(20)) n=RN(3000); if (!RN(200)) n=RN(80000); cmp_mask=(1<<(RN(12)+1))-1;
    switch (RN(4)) {
      case 0: for (i=0;i<n;i++) a[i]=i; break;
      case 1: for (i=0;i<n;i++) a[i]=n-i; break;
      default: for (i=0;i<n;i++) a[i]=R64;
    }
    MemCpy(b,a,n*8);
    cmp_cnt=0;
    switch (RN(3)) {
      case 0: QSortI64(a,n,&CmpI); c1=cmp_cnt; cmp_cnt=0; (*s64)(b,n,&CmpI); Two("QSortI64",NULL,MemCmp(a,b,n*8),0,n); break;
      case 1: QSort(a,n,8,&CmpR); c1=cmp_cnt; cmp_cnt=0; (*qs)(b,n,8,&CmpR); Two("QSort 8",NULL,MemCmp(a,b,n*8),0,n); break;
      case 2: w=RN(40)+1; if (n*w>640000) n=640000/w; QSort(a,n,w,&CmpB); c1=cmp_cnt; cmp_cnt=0; (*qs)(b,n,w,&CmpB); Two("QSort w",NULL,MemCmp(a,b,n*w),0,n<<32+w); break;
    }
    Two("number of comparisons",NULL,c1,cmp_cnt,n);
  }
}
U0 RName(U8 *d) {
  I64 n=RN(4)+1; *d=0;
  switch (RN(7)) {
    case 0: StrCpy(d,"::/"); break;
    case 1: StrCpy(d,"/"); break;
    case 2: StrCpy(d,"~/"); break;
    case 3: StrCpy(d,"A:"); break;
    case 4: StrCpy(d,"  "); break;
  }
  while (n--) {
    CatPrint(d,"%z",RN(34),"a\0Bc\0.\0..\0~\0/\0//\0.Z\0.HC\0.HC.Z\0.C\0x.y\0 \0Demo\0Games\0Home\0*\0?\0*.HC*\0;\0!\0..\0/..\0/.\0./\0\t\0.DD.Z\0Kernel.PRJ\0ab.cd.ef\0.a.b\0a b\0*;\0;*.TXT.Z\0Doc/\0");
    if (!RN(3)) CatPrint(d,"/");
  }
}
U0 TNames() {
  U8 a[300],b[300],c[300],d[300],*x,*y; I64 k,i,j; CTask *t=NULL;
  U8 *(*dot)(U8 *s)=OFun("O_FileExtDot"),*(*rem)(U8 *s,U8 *d)=OFun("O_FileExtRem"),*(*dabs)(U8 *s)=OFun("O_DirNameAbs"),*(*fabs)(U8 *s,I64 f)=OFun("O_FileNameAbs"),*(*chg)(U8 *s,U8 *e)=OFun("O_ExtChg"),*(*dft)(U8 *s,U8 *e)=OFun("O_ExtDft"),*(*tog)(U8 *s)=OFun("O_ToggleZorNotZ"),*(*dfile)(U8 *d,U8 *n,U8 *e)=OFun("O_DirFile"),*(*dcur)(CTask *t,CTask *m)=OFun("O_DirCur");
  I64 (*isz)(U8 *s)=OFun("O_IsDotZ"),(*isc)(U8 *s)=OFun("O_IsDotC"),(*match)(U8 *n,U8 *m,I64 f)=OFun("O_FilesFindMatch"),(*attr)(U8 *n,I64 a)=OFun("O_FileAttr"),(*chk)(U8 *n)=OFun("O_FileNameChk");
  Part("names");
  for (k=0;k<40000;k++) {
    if (!(k%1000)) {Cd(LstSub(RN(6),"::/\0::/Home\0::/Demo/Games\0::/Kernel/BlkDev\0::/Apps/Psalmody\0::/Doc\0")); x=DirCur; y=(*dcur)(NULL,NULL); TwoS("DirCur","",x,y); Free(x); Free(y);}
    RName(a); RName(b);
    x=FileExtDot(a); y=(*dot)(a); Two("FileExtDot",a,x,y);
    StrCpy(c,a); StrCpy(d,a); FileExtRem(c); (*rem)(d,NULL); TwoS("FileExtRem",a,c,d);
    StrCpy(c,a); StrCpy(d,a); FileExtRem(c,c+150); (*rem)(d,d+150); TwoS("FileExtRem",a,c,d); TwoS("FileExtRem dst",a,c+150,d+150);
    Two("IsDotZ",a,IsDotZ(a),(*isz)(a)); Two("IsDotC",a,IsDotC(a),(*isc)(a)); i=RN(256); Two("FileAttr",a,FileAttr(a,i),(*attr)(a,i)); Two("FileNameChk",a,FileNameChk(a),(*chk)(a));
    StrCpy(c,a); for (i=RN(45);i>0;i--) CatPrint(c,"b"); Two("FileNameChk",c,FileNameChk(c),(*chk)(c));
    i=RN(1<<9)<<FUf_JUST_DIRS; if (RN(2)) i=0; i=0; if (RN(2)) i=1<<LstSub(0,"")(I64)&0; if (!RN(3)) i=1<<(FUf_JUST_TXT+RN(6));
    Two("FilesFindMatch",a,FilesFindMatch(a,b,i),(*match)(a,b,i),i);
    StrPrint(c,"%s%z",a,RN(9),".HC\0.HC.Z\0.HH\0.PRJ.Z\0.GR\0.TXT\0.DD.Z\0.IN\0.BMP\0"); StrPrint(d,"*%z*",RN(6),".HC\0\0.DD\0a\0.\0Z\0");
    TwoS("mask",c,"",""); Two("FilesFindMatch",c,FilesFindMatch(c,d,i),(*match)(c,d,i),i);
    x=DirNameAbs(a); y=(*dabs)(a); TwoS("DirNameAbs",a,x,y); Free(x); Free(y);
    x=FileNameAbs(a); y=(*fabs)(a,0); TwoS("FileNameAbs",a,x,y); Free(x); Free(y);
    x=ExtChg(a,b); y=(*chg)(a,b); TwoS("ExtChg",a,x,y); Free(x); Free(y);
    x=ExtDft(a,b); y=(*dft)(a,b); TwoS("ExtDft",a,x,y); Free(x); Free(y);
    x=ToggleZorNotZ(a); y=(*tog)(a); TwoS("ToggleZorNotZ",a,x,y); Free(x); Free(y);
    if (!(k&31)) {
      x=LstSub(RN(9),"/Kernel/KHashA.HC.Z\0/Kernel\0/Kernel/BlkDev\0/Apps/Psalmody\0::/Doc/nix.DD\0nix/nix\0~\0.\0::/\0");
      i=RN(3); j=RN(4); y=LstSub(i,"Load\0Kernel\0KMain\0"); if (RN(2)) y=NULL; StrCpy(b,x);
      x=DirFile(b,y,LstSub(j,"PRJ.Z\0HC.Z\0.HC.Z\0\0")); y=(*dfile)(b,y,LstSub(j,"PRJ.Z\0HC.Z\0.HC.Z\0\0")); TwoS("DirFile",b,x,y,i*8+j); Free(x); Free(y);
    }
  }
}
ODefs("NORMAL_KEY_SCAN_DECODE_TABLE SHIFT_KEY_SCAN_DECODE_TABLE CTRL_KEY_SCAN_DECODE_TABLE Char2ScanCode ScanCode2Char scan_code_map num_lock_map Char2KeyName ScanCode2KeyName");
OFile("::/Dif/KeyPart.HC");
U0 TKeys() {
  I64 i,j,sc,(*c2s)(I64 c,I64 f)=OFun("O_Char2ScanCode"),(*s2c)(I64 s)=OFun("O_ScanCode2Char"); U8 *x,*y,*(*c2n)(I64 c,I64 f)=OFun("O_Char2KeyName"),*(*s2n)(I64 s)=OFun("O_ScanCode2KeyName");
  Part("keys");
  for (i=-3;i<300;i++) for (j=0;j<0x10000;j+=0x100+(j&0x700)/8) Two("Char2ScanCode",NULL,Char2ScanCode(i,j),(*c2s)(i,j),j<<32+i);
  for (i=0;i<0x20000;i++) {sc=i; if (i&1) sc|=RAny&~0xFFFFFFFF; Two("ScanCode2Char",NULL,ScanCode2Char(sc),(*s2c)(sc),sc); if (!(i&7) || i<0x3000) {x=ScanCode2KeyName(sc); y=(*s2n)(sc); TwoS("ScanCode2KeyName",NULL,x,y,sc); Free(x); Free(y);}}
  for (i=0;i<512;i++) {x=Char2KeyName(i); y=(*c2n)(i,TRUE); TwoS("Char2KeyName",NULL,x,y,i); Free(x); Free(y);}
}
RSeed(7); TArc; TSort; TNames; TKeys; Sum;
