//test: jumps to jumps, conditions that are known, and code that nothing gets to
//rc: 0
//expect: right: 24 of 24
//expect: short: 9 of 9
//TempleOS's compiler lets a jump to a jump go to where that one goes, and
//leaves out the body of if (FALSE), and what comes after a return.
I64 all=0,right=0,shorter=0,sizes=0;
U0 T(I64 val,I64 want,U8 *what)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %d, not %d\n",what,val,want;
}
I64 Size(U8 *name)
{
  CHashFun *f=HashFind(name,Fs->hash_table,HTT_FUN);
  return MSize(f->exe_addr);
}
U0 Short(U8 *name,I64 max)
{
  sizes++;
  if (Size(name)<=max)
    shorter++;
  else
    "%s has %d bytes, more than %d\n",name,Size(name),max;
}
I64 g=0;
I64 A0(I64 x) {return x+1;}
I64 A1(I64 x)
{
  if (FALSE) {
    x=x*x*x+g*77; "never %d\n",x; g++;
  }
  return x+1;
}
I64 A2(I64 x)
{
  return x+1;
  x=x*x*x+g*77; "never %d\n",x; g++;
  return x;
}
I64 A3(I64 x)
{
  if (!0.0)
    return x+1;
  else {
    while (TRUE) g++;
  }
}
I64 A4(I64 x)
{
  while (0) {g++; x+=g;}
  do ; while (FALSE);
  if (TRUE) ; else g=x*x;
  goto fin;
  g=x*77;
fin:
  return x+1;
}
I64 A5(I64 x)
{//The label is reached, but not what is before it.
  goto in;
  if (x) {
    g=x*77;
in:
    x++;
  }
  return x;
}
I64 B0(I64 n)
{
  I64 s=0;
  while (n) {
    n--;
    if (n&1) goto next;
    s+=n;
next:
  }
  return s;
}
I64 B1(I64 n)
{//Each break goes to the jump back to the start.
  I64 s=0;
  while (TRUE) {
    switch (n&3) {
      case 0: s+=n; break;
      case 1: s^=n; break;
      case 2: s-=1; break;
      default: s+=3;
    }
    if (!n--) break;
  }
  return s;
}
I64 B2(I64 n)
{
  I64 s=0;
  while (n>0) {
    if (n&1) {
      if (n&2) s+=n; else s+=7;
    } else {
      if (n&4) s-=n; else s+=1;
    }
    n--;
  }
  return s;
}
U0 C1(I64 *p)
{
  if (*p) {
    if (*p>5) {
      *p=1;
      return;
    } else
      goto out;
  }
  *p=99;
out:
}
I64 S1(I64 x)
{//start: and end: are called, as subroutines.
  I64 r=0;
  switch (x) {
    case 0: r=1; break;
    start:
      r+=10;
      case 1: r+=1; break;
      case 2: r+=2;
      case 3: r+=3; break;
    end:
      r+=100;
      break;
    case 9:
      if (FALSE) {
ten:
	r=1000;
      }
      r++;
      break;
    case 10: goto ten;
  }
  return r;
}
I64 E1(I64 noreg x)
{
  I64 noreg r=0;
  try {
    if (x) throw('Flow');
    r+=1;
    if (FALSE) {
      try r=1000; catch r=2000;
    }
  } catch {
    r+=Fs->except_ch=='Flow';
    Fs->catch_except=TRUE;
    r+=10;
  }
  return r;
}
I64 I1(I64 x)
{//Nothing ever ends this one, but for the return.
top:
  goto top2;
top2:
  if (x++>7) return x;
  goto top;
}
I64 L1(I64 x)
{//asm after a return stays: its label is a global one, and there are jumps to it.
  return x;
asm {
_FLOW_ASM::
	MOV	RAX,U64 8[RSP]
	ADD	RAX,3
	RET1	8
}
}
_extern _FLOW_ASM I64 FlowAsm(I64 x);
I64 L2(I64 x)
{//asm jumps to a label that nothing else goes to.
  I64 noreg r=x;
asm {
	CMP	U64 &r[RBP],5
	JE	five
}
  return r+1;
five:
  return 500;
}
T(A0(4),5,"A0"); T(A1(4),5,"A1"); T(A2(4),5,"A2"); T(A3(4),5,"A3"); T(A4(4),5,"A4"); T(A5(4),5,"A5");
T(B0(9),20,"B0"); T(B1(9),29,"B1"); T(B2(9),23,"B2");
I64 x=0;
C1(&x); T(x,99,"C1 0"); x=3; C1(&x); T(x,3,"C1 3"); x=8; C1(&x); T(x,1,"C1 8");
T(S1(0),1,"S1 0"); T(S1(1),111,"S1 1"); T(S1(2),115,"S1 2"); T(S1(9),1,"S1 9"); T(S1(10),1001,"S1 10");
T(E1(0),1,"E1 0"); T(E1(1),11,"E1 1"); T(I1(1),9,"I1");
T(L1(4),4,"L1"); T(FlowAsm(4),7,"FlowAsm"); T(L2(4),5,"L2"); T(L2(5),500,"L2 5");
"right: %d of %d\n",right,all;
//So long are they in TempleOS.  (What is never reached counts when registers
//are chosen, so x gets one in these, and none in x+1 alone.)
Short("A1",32); Short("A2",32); Short("A3",32); Short("A4",32); Short("A5",32);
//And these are no longer than the same without it:
I64 D0(I64 *p) {I64 i=0; while (*p) {i++; p++;} return i;}
I64 D1(I64 *p) {I64 i=0; while (*p) {i++; p++; if (TRUE) goto again; i=5; again:} return i;}
Short("D1",Size("D0"));
I64 F0(I64 x) {if (x) x=1; else x=2; return x;}
I64 F1(I64 x) {if (x) {if (1.0) x=1; else x=3;} else {x=2; if (0.0) x=4;} return x;}
Short("F1",Size("F0"));
I64 H0(I64 x) {switch (x) {case 0: return 1; case 1: return 2;} return 3;}
I64 H1(I64 x) {switch (x) {case 0: return 1; g++; case 1: return 2; g++; break;} return 3;}
Short("H1",Size("H0"));
I64 K0(I64 x) {while (x) x--; return x;}
I64 K1(I64 x) {while (x) {x--; goto a; a: goto b; g=1; b: goto c; g=2; c:} return x;}
Short("K1",Size("K0"));
"short: %d of %d\n",shorter,sizes;
