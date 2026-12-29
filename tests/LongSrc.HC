//test: 100000 comparisons in a row, minus signs, assignments: the compiler takes no longer than for as much of anything else, and not all the memory
//mem: 900
//rc: 0
//expect: a chain of 100000: 1 0
//expect: in a condition: 5
//expect: minus signs: -2.5 -7
//expect: assignments: 2.5 2.5 9 9
//expect: typecasts: 3 3
//expect: the slowest is quick: 1
I64 x=1,y=2,r,q; F64 f=2.5,g; I64 n=100000; F64 slowest=0;
U0 Try(U8 *head,U8 *unit,I64 cnt,U8 *tail)
{
  I64 l=StrLen(unit),i;
  U8 *b=MAlloc(StrLen(head)+l*cnt+StrLen(tail)+1),*p;
  F64 t0;
  StrCpy(b,head);
  p=b+StrLen(b);
  for (i=0;i<cnt;i++) {MemCpy(p,unit,l); p+=l;}
  StrCpy(p,tail);
  t0=tS;
  ExePutS(b);
  t0=tS-t0;
  if (t0>slowest) slowest=t0;
  Free(b);
}
Try("r=","x<=",n,"x;"); Try("q=","x<=",n,"0;");
"a chain of %d: %d %d\n",n,r,q;
Try("if (","x<=",n,"y) r=5; else r=6;");
"in a condition: %d\n",r;
Try("g=","- ",n+1,"f;"); r=7; Try("q=","- ",n+1,"r;");
"minus signs: %3.1f %d\n",g,q;
g=0; f=0; Try("","f=g=",n/5,"2.5;"); Try("","r=q=",n/5,"9;");
"assignments: %3.1f %3.1f %d %d\n",f,g,r,q;
r=3; Try("q=r","(U8)",n,";"); Try("x=r","(F64)(I64)",n,";");
"typecasts: %d %d\n",q,x;
"the slowest is quick: %d\n",slowest<4;
if (slowest>=4) "%5.2f s\n",slowest;
