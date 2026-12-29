#include "::/Dif/Orc"
ODefs("Str2I64 Str2F64 Str2Date StrScan DefineLoad DefineLstLoad UndefinedDefine Define DefineSub DefineCnt DefineMatch DefinePrint SysDefinesLoad Color2Str str2color_lst Str2ColorU16 Str2ColorU32");
OPut("extern I64 O_DefineMatch(U8 *needle,U8 *haystack_lst_dname,I64 flags=0);"); OFile("::/Kernel/StrScan"); OFile("::/Kernel/KDefine");
I64 (*o_i64)(U8 *st,I64 radix,U8 **e)=OFun("O_Str2I64");
I64 (*o_f64)(U8 *st,U8 **e)=OFun("O_Str2F64");
I64 (*o_date)(U8 *st)=OFun("O_Str2Date");
U8 *(*o_scan)(U8 *src,U8 *fmt,...)=OFun("O_StrScan");
U8 *(*o_c2s)(U8 *buf,I64 c)=OFun("O_Color2Str");
I64 (*o_c16)(U8 *st)=OFun("O_Str2ColorU16");
I64 (*o_c32)(U8 *st)=OFun("O_Str2ColorU32");
U8 *(*o_dsub)(I64 i,U8 *n)=OFun("O_DefineSub");
I64 (*o_dcnt)(U8 *n)=OFun("O_DefineCnt");
I64 (*o_dmat)(U8 *s,U8 *n,I64 fl)=OFun("O_DefineMatch");
U8 *(*o_def)(U8 *n)=OFun("O_Define");
U0 RNum(U8 *d) {
  U8 b[100];
  switch (RN(9)) {
    case 0: RStr(d,"0123456789",20); break;
    case 1: RStr(d,"0123456789abcdefABCDEF",18); break;
    case 2: RStr(d,"-+ 0123xXbBdD",12); break;
    case 3: StrPrint(d,"%d",RAny); break;
    case 4: StrPrint(d,"0x%X",RAny); break;
    case 5: StrPrint(d,"%d.%de%d",RN(2000)-1000,RN(100000),RN(700)-350); break;
    case 6: RStr(d,"0123456789.eE-+",16); break;
    case 7: RStr(d,"zZ09aAgG -+inf\xEC.,",9); break;
    case 8: RStr(b,"inf\xEC-0 ",4); StrPrint(d,"-%s",b); break;
  }
  if (!RN(5)) CatPrint(d," %d",RN(100));
}
U0 Two(U8 *what,U8 *a,I64 x,I64 y,I64 fl=0) {if (x!=y && Bad(what)) {Esc(a); " %d: %X instead of %X\n",fl,x,y;}}
U0 TNum() {
  U8 a[200],*e1,*e2; I64 k,r,x,y;
  Part("numbers");
  for (k=0;k<200000;k++) {
    RNum(a); r=RN(3); if (!r) r=10; else if (r==1) r=16; else r=RN(40);
    all_num++; e1=e2=NULL;
    x=Str2I64(a,r,&e1); y=(*o_i64)(a,r,&e2);
    Two("Str2I64",a,x,y,r); Two("Str2I64 end",a,e1-a,e2-a,r);
    x=Str2F64(a,&e1)(I64); y=(*o_f64)(a,&e2);
    Two("Str2F64",a,x,y); Two("Str2F64 end",a,e1-a,e2-a);
  }
  Two("NULL","",Str2I64(NULL,10,&e1),(*o_i64)(NULL,10,&e2)); Two("NULL end","",e1,e2);
}
U0 TDate() {
  U8 a[200],b[100]; I64 k,x,y;
  Part("dates");
  for (k=0;k<60000;k++) {
    switch (RN(6)) {
      case 0: StrPrint(b,"%d/%d/%d",RN(13)+1,RN(32),RN(3000)); break;
      case 1: StrPrint(b,"%d/%d/%02d",RN(12)+1,RN(31)+1,RN(100)); break;
      case 2: StrPrint(b,"%d/%d",RN(12)+1,RN(31)+1); break;
      case 3: StrPrint(b,"*%d",RN(2000)-1000); break;
      case 4: StrPrint(b,"*+%d",RN(200)); break;
      case 5: RStr(b,"*/+-0123 ()smey",10); break;
    }
    StrCpy(a,b);
    switch (RN(8)) {
      case 0: StrPrint(a,"SM(%s)",b); break;
      case 1: StrPrint(a,"em(%s)+%d",b,RN(40)); break;
      case 2: StrPrint(a,"SY(%s)-%d",b,RN(400)); break;
      case 3: StrPrint(a,"E Y (%s)",b); break;
    }
    all_num++; x=Str2Date(a); y=(*o_date)(a);
    if (AbsI64(x-y)>CDATE_FREQ && Bad("Str2Date")) {Esc(a); " %X instead of %X\n",x,y;}
  }
}
U0 TColor() {
  U8 a[300],b[300]; I64 k,x,y,c;
  Part("colors");
  for (k=0;k<60000;k++) {
    all_num++;
    c=RAny; if (RN(2)) c&=0x0F0F; if (RN(2)) c=c&0xF|(RN(16)<<16)|RN(8)<<28|RN(4)<<8|RN(4)<<24; if (!RN(5)) c.u8[0]=TRANSPARENT; if (!RN(5)) c.u8[2]=TRANSPARENT;
    Color2Str(a,c); (*o_c2s)(b,c);
    if (StrCmp(a,b) && Bad("Color2Str")) "%X: %s instead of %s\n",c,a,b;
    if (RN(2)) {
      StrCpy(b,a);
      x=Str2ColorU16(a); y=(*o_c16)(a);
      Two("Str2ColorU16",a,x,y);
      x=Str2ColorU32(b); y=(*o_c32)(a);
      Two("Str2ColorU32",a,x,y); Two("the text left",a,StrCmp(a,b),0);
    } else {
      switch (RN(4)) {
	case 0: RStr(a,"RED Two|half/,+0123456789",20); break;
	case 1: StrPrint(a,"%z|%z/%d",RN(16),"BLACK\0red\0two\0HALF\0TWO|Blue\0transparent\0GREEN\0x\0Yellow\0 white\0 \0+\0,\0LtGray)\0Brown \0\t\0",RN(16),"BLACK\0red\0two\0HALF\0TWO|Blue\0transparent\0GREEN\0x\0Yellow\0 white\0 \0+\0,\0LtGray)\0Brown \0\t\0",RN(300)); break;
	case 2: StrPrint(a,"%d,%d",RN(260),RN(260)); break;
	case 3: StrPrint(a,"%z",RN(16),"BLACK\0red\0two\0HALF\0TWO|Blue\0transparent\0GREEN\0x\0Yellow\0 white\0 \0+\0,\0LtGray)\0Brown \0\t\0"); break;
      }
      StrCpy(b,a);
      x=Str2ColorU16(a); y=(*o_c16)(a);
      Two("Str2ColorU16",a,x,y);
      x=Str2ColorU32(b); y=(*o_c32)(a);
      Two("Str2ColorU32",a,x,y); Two("the text left",a,StrCmp(a,b),0);
    }
  }
}
U0 TDef() {
  I64 i,k,x,y; U8 *n,a[100];
  Part("defines");
  DefineLstLoad("ST_DIF","one\0two\0@zwei\0@deux\0three\0\x20\0@drei\0Four\0");
  DefineLoad("ST_DIF1","one"); DefinePrint("ST_DIF2","%d,%d",5,6);
  for (k=0;k<20000;k++) {
    n=LstSub(RN(9),"ST_DIF\0ST_DIF1\0ST_DIF2\0ST_COLORS\0ST_MONTHS\0ST_FILE_ATTRS\0ST_FILE_UTIL_FLAGS\0ST_HTT_TYPES\0ST_INT_NAMES\0");
    i=RN(70)-5; all_num++;
    Two("DefineSub",n,DefineSub(i,n),(*o_dsub)(i,n),i);
    Two("DefineCnt",n,DefineCnt(n),(*o_dcnt)(n));
    Two("Define",n,Define(n),(*o_def)(n));
    if (RN(2)) RStr(a,"abcdefghijklmnopqrstuvwxyzA",3); else StrCpy(a,LstSub(RN(12),"one\0TWO\0zwei\0deu\0dre\0fOUR\0drei\0thre\0red\0Jan\0may\0r\0"));
    i=RN(4);
    Two("DefineMatch",a,DefineMatch(a,n,i),(*o_dmat)(a,n,i),i);
  }
  for (k=0;k<4;k++) {
    x=y=0;
    try {switch [k] {case 0: Define("nix"); break; case 1: DefineSub(0,"nix"); break; case 2: DefineCnt("nix"); break; case 3: DefineMatch("a","nix"); break;}} catch {x=Fs->except_ch; Fs->catch_except=TRUE;}
    try {switch [k] {case 0: (*o_def)("nix"); break; case 1: (*o_dsub)(0,"nix"); break; case 2: (*o_dcnt)("nix"); break; case 3: (*o_dmat)("a","nix",0); break;}} catch {y=Fs->except_ch; Fs->catch_except=TRUE;}
    Two("exception","nix",x,y,k);
  }
  Two("NULL","",Define(NULL),(*o_def)(NULL)); Two("NULL","",DefineSub(1,NULL),(*o_dsub)(1,NULL)); Two("NULL","",DefineCnt(NULL),(*o_dcnt)(NULL));
}
U8 *zl="one\0two\0@zwei\0three\0";
U0 TScan() {
  U8 fmt[400],src[600],b[300],s1[600],s2[600],*r1,*r2; I64 k,i,n,m,j,x,y,av[12],bv[12],s[12],t[12],kind[12];
  U8 *p1=s1,*p2=s2;
  Part("StrScan");
  for (k=0;k<100000;k++) {
    *fmt=*src=0; n=RN(4)+1; m=0;
    MemSet(s,0,sizeof(s)); MemSet(t,0,sizeof(t)); MemSet(kind,0,sizeof(kind)); MemSet(s1,'?',50); MemSet(s2,'?',50);
    s1[20]=s2[20]=0;
    for (i=0;i<n;i++) {
      if (RN(2)) {RStr(b,"ab, ;%",3); for (j=0;b[j];j++) {if (b[j]=='%') CatPrint(fmt,"%%%%"); else CatPrint(fmt,"%c",b[j]); CatPrint(src,"%c",b[j]);}}
      j=RN(13);
      CatPrint(fmt,"%%"); if (!RN(6)) CatPrint(fmt,"-");
      x=0;
      if (!RN(3)) {
	x=RN(6)+1;
	if (RN(3)) CatPrint(fmt,"%d",x); else {CatPrint(fmt,"*"); av[m]=bv[m]=x; m++;}
	if (!RN(3)) {if (RN(2)) CatPrint(fmt,".%d",RN(5)+1); else {CatPrint(fmt,".*"); av[m]=bv[m]=3; m++;}}
      }
      CatPrint(fmt,"%c",("dXbefgnscCzZD")[j]);
      switch (j) {
	case 0: StrPrint(b,"%d",RN(200000)-100000); break;
	case 1: StrPrint(b,"%X",RN(200000)); break;
	case 2: StrPrint(b,"%b",RN(200)); break;
	case 3: StrPrint(b,"%e",RN(200)/7.0); break;
	case 4: case 5: case 6: StrPrint(b,"%d.%d",RN(200),RN(100)); break;
	case 7: case 8: case 9: RStr(b,"abXY1",8); break;
	case 10: StrPrint(b,"%z",RN(3),zl); break;
	case 11: StrPrint(b,"%Z",RN(3),"ST_COLORS"); break;
	case 12: StrPrint(b,"%d/%d/%d",RN(12)+1,RN(28)+1,RN(100)+1950); break;
      }
      if (x) while (StrLen(b)<x) CatPrint(b," ");
      CatPrint(src,"%s",b);
      switch (j) {
	case 7: av[m]=&p1; bv[m]=&p2; m++; break;
	case 10: av[m]=&s[i]; bv[m]=&t[i]; m++; av[m]=bv[m]=zl; m++; break;
	case 11: av[m]=&s[i]; bv[m]=&t[i]; m++; av[m]=bv[m]="ST_COLORS"; m++; break;
	default: av[m]=&s[i]; bv[m]=&t[i]; m++;
      }
    }
    CatPrint(src,"%80s",""); all_num++;
    if (m>12) Panic;
    r1=r2=src; x=y=0; j=m; if (!RN(20)) j=RN(m+1);
    if (j==m) {
      r1=StrScan(src,fmt,av[0],av[1],av[2],av[3],av[4],av[5],av[6],av[7],av[8],av[9],av[10],av[11]);
      r2=(*o_scan)(src,fmt,bv[0],bv[1],bv[2],bv[3],bv[4],bv[5],bv[6],bv[7],bv[8],bv[9],bv[10],bv[11]);
    } else if (!j) {
      try StrScan(src,fmt); catch {x=Fs->except_ch; Fs->catch_except=TRUE;}
      try (*o_scan)(src,fmt); catch {y=Fs->except_ch; Fs->catch_except=TRUE;}
    } else if (j==1) {
      try StrScan(src,fmt,av[0]); catch {x=Fs->except_ch; Fs->catch_except=TRUE;}
      try (*o_scan)(src,fmt,bv[0]); catch {y=Fs->except_ch; Fs->catch_except=TRUE;}
    } else {
      try StrScan(src,fmt,av[0],av[1]); catch {x=Fs->except_ch; Fs->catch_except=TRUE;}
      try (*o_scan)(src,fmt,bv[0],bv[1]); catch {y=Fs->except_ch; Fs->catch_except=TRUE;}
    }
    if (r2-src<=StrLen(src) && (r1!=r2 || x!=y || StrCmp(s1,s2) || MemCmp(s,t,sizeof(s))) && Bad("StrScan")) {
      Esc(fmt); " "; Esc(src); " %d,%d %X,%X \"%s\",\"%s\"\n",r1-src,r2-src,x,y,s1,s2; for (i=0;i<n;i++) "  %X %X\n",s[i],t[i];
    }
  }
}
RSeed(5); TNum; TDate; TColor; TDef; TScan; Sum;
