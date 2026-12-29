//test: string routines as StrA.HC/StrB.HC/StrScan.HC behave
//expect: cmp -1 1 0 -1
//expect: rem 1 b,c
//expect: lrem 1 a,b
//expect: wild 1 0 1
//expect: lst 0 1 -2
//expect: sub Two
//expect: s2t 7 2
//expect-re: scale \[    a\tb\]
//expect: imatch 1
//expect: i64 31 -5 255
//expect: f64 0 1 4059000000000000
U8 buf[64],*st;
I64 i;
"cmp %d %d %d %d\n",StrCmp("abc","abd"),StrCmp("b","a"),StrNCmp("ab","ac",1),StrICmp("ABC","abd");
StrCpy(buf,"a,b,c");
"rem %d %s\n",StrFirstRem(buf,",")==NULL,buf;
StrCpy(buf,"a,b,c");
"lrem %d %s\n",StrLastRem(buf,",")==NULL,buf;
"wild %d %d %d\n",WildMatch("A.HC","*.HC"),WildMatch("a.hc","*.HC"),WildMatch("","*.HC");
"lst %d %d %d\n",LstMatch("Ax","One\0@Ax\0Two\0"),LstMatch("Two","One\0@Ax\0Two\0"),LstMatch("T","Three\0Two\0");
"sub %s\n",LstSub(1,"One\0@Ax\0Two\0");
StrCpy(buf,"        x");
i=Spaces2Tabs(buf,buf);
"s2t %d %d\n",i,StrLen(buf);
st=MStrUtil("  a\tb",SUF_SCALE_INDENT,2.0);
"scale [%s]\n",st;
Free(st);
"imatch %d\n",StrIMatch("","xyz")!=NULL;
"i64 %d %d %d\n",Str2I64("0x1F"),Str2I64("-0b101"),Str2I64("ff",16);
"f64 %X %X %X\n",Str2F64("+1")(I64),Str2F64("1")==1.0,Str2F64("1e2")(I64);
