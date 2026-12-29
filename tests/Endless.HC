//test: a #define that leads to itself, one that is only deep, and a string of a hundred thousand characters
//mem: 700
//expect: Endless #define at "AA"
//expect: Endless #define at "BB"
//expect: Endless #define at "SS"
//expect: Endless #define at
//expect: deep 20000
//expect: 100000 x
//expect: over
//rc: 0
U0 Main()
{
  U8 *st=MAlloc(100100),*s;
  I64 i;
  ExePutS("#define AA AA\nAA;\n");
  ExePutS("#define BB CC BB\n#define CC\nBB;\n");
  ExePutS("#define SS (SS+1)\nSS;\n");
  ExePutS("#define PP (QQ+1)\n#define QQ (RR*2)\n#define RR (PP-1)\n1+PP;\n");
  ExePutS("#define D0 1\n");
  for (i=1;i<20000;i++) ExePrint("#define D%d D%d+1\n",i,i-1);
  ExePutS("\"deep %d\\n\",D19999;");
  StrCpy(st,"\"%d \",StrLen(\"");
  s=st+StrLen(st);
  for (i=0;i<100000;i++) *s++='x';
  StrCpy(s,"\");\n");
  ExePutS(st);
  "%c\n",s[-1];
  "over\n";
}
Main;
