//test: source that is very long or very deep: the compiler goes on on new stacks
//rc: 0
//expect: terms 200000
//expect: F64 terms 100000
//expect: parentheses 200000: 7
//expect: to the right 50000: 50001
//expect: calls 50000: 50000
//expect: && 100000: 1
//expect: blocks 50000: 5
//expect: if 50000: 6
//expect: else if 30000: 29999
//expect: in a function 100000
//expect: ERROR: Missing ')' at 
//expect: and on it goes: 3
//expect: such errors keep less than 1 MB: 1
//expect: and throws from 50 stacks: 1
U8 *Rep(U8 *buf,U8 *st,I64 n)
{//n times st, behind what is in buf.
  I64 l=StrLen(st);
  while (n--) {
    MemCpy(buf,st,l);
    buf+=l;
  }
  *buf=0;
  return buf;
}
I64 x=1,r; F64 f;
I64 F(I64 i) {return i+1;}
I64 Stks(I64 n)
{//Each call has a new stack; at the bottom there is a throw.
  if (!n) throw('Bottom');
  return CallStkGrow(0x40000000,0x10000,&Stks,n-1);
}
U0 Main()
{
  U8 *buf=MAlloc(4*1024*1024),*st;
  I64 i;
  StrCpy(buf,"r=x"); st=Rep(buf+3,"+x",199999); StrCpy(st,";");
  ExePutS(buf); "terms %d\n",r;
  StrCpy(buf,"f=1.0*x"); st=Rep(buf+7,"+x",99999); StrCpy(st,";");
  ExePutS(buf); "F64 terms %0.0f\n",f;
  StrCpy(buf,"r="); st=Rep(buf+2,"(",200000); StrCpy(st,"7"); st=Rep(st+1,")",200000); StrCpy(st,";");
  ExePutS(buf); "parentheses 200000: %d\n",r;
  StrCpy(buf,"r="); st=Rep(buf+2,"x+(",50000); StrCpy(st,"x"); st=Rep(st+1,")",50000); StrCpy(st,";");
  ExePutS(buf); "to the right 50000: %d\n",r;
  StrCpy(buf,"r="); st=Rep(buf+2,"F(",50000); StrCpy(st,"0"); st=Rep(st+1,")",50000); StrCpy(st,";");
  ExePutS(buf); "calls 50000: %d\n",r;
  StrCpy(buf,"r=0;if (x"); st=Rep(buf+9,"&&x",99999); StrCpy(st,") r=1;");
  ExePutS(buf); "&& 100000: %d\n",r;
  st=Rep(buf,"{",50000); StrCpy(st,"r=5;"); st=Rep(st+4,"}",50000);
  ExePutS(buf); "blocks 50000: %d\n",r;
  st=Rep(buf,"if (x) ",50000); StrCpy(st,"r=6;");
  ExePutS(buf); "if 50000: %d\n",r;
  x=30000;
  for (i=1,st=buf;i<=30000;i++) {
    if (i>1) {StrCpy(st,"else "); st+=5;}
    StrPrint(st,"if (x==%d) r=%d;\n",i,i-1);
    st+=StrLen(st);
  }
  ExePutS(buf); "else if 30000: %d\n",r;
  x=1;
  StrCpy(buf,"I64 G()\n{\n  I64 i=1;\n  return i"); st=Rep(buf+StrLen(buf),"+i",99999); StrCpy(st,";\n}\n r=G;");
  ExePutS(buf); "in a function %d\n",r;
  //An error at the bottom.  ExePutS() tells it.
  StrCpy(buf,"r="); st=Rep(buf+2,"(",100000); StrCpy(st,"7;");
  ExePutS(buf);
  r=3; ExePutS("\"and on it goes: %d\\n\",r;");
  //The stacks that it went on on come back.
  Yield;
  r=Fs->data_heap->used_u8s;
  Silent;
  for (i=0;i<3;i++)
    ExePutS(buf);
  Silent(OFF);
  Yield;
  "such errors keep less than 1 MB: %d\n",Fs->data_heap->used_u8s-r<0x100000;
  for (i=0;i<3;i++) {
    try Stks(50);
    catch
      if (Fs->except_ch=='Bottom') Fs->catch_except=TRUE;
  }
  Yield;
  "and throws from 50 stacks: %d\n",Fs->data_heap->used_u8s-r<0x100000;
  Free(buf);
}
Main;
