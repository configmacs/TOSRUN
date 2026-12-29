//test: a variable in a register of its own keeps it in a function with try, and throw() gives it back what it had there
//rc: 0
//expect: 107
//expect: 507
//expect: 107
//expect: 5
//expect: 300300
//expect: 300300088
//expect: 76543218765432
//expect: 13 in a loop
//In TempleOS a try saves the registers, and throw() puts them back before it
//runs the catch block; what that changes in them stays.  So a variable with a
//register that was asked for by name (reg R12 i), or that got one because of
//an array after it, forgets at a throw what the try block did to it.  All
//others are in memory in such a function.  The values are from real TempleOS.
Option(OPTf_WARN_UNUSED_VAR,OFF);
U0 Caught() {Fs->catch_except=TRUE;}
I64 F0() {I64 reg R12 i=1,r=0; try {i=5; throw('x',TRUE);} catch {r=i; i=7; Caught;} return r*100+i;}
"%d\n",F0;
I64 F1() {I64 i=1,r=0; try {i=5; throw('x',TRUE);} catch {r=i; i=7; Caught;} return r*100+i;}
"%d\n",F1;
I64 F2() {I64 reg i=1; I64 a[2],r=0; try {i=5; throw('x',TRUE);} catch {r=i; i=7; Caught;} return r*100+i;}
"%d\n",F2;
I64 F3() {I64 reg i=1; I64 a[2],r=0; try {i=5;} catch {r=i; i=7; Caught;} return r*100+i;}
"%d\n",F3;
I64 F4() {U8 reg R12 i=1; I64 r=0; i=300; try {i++; throw('x',TRUE);} catch {r=i; Caught;} return r*1000+i;}
"%d\n",F4;
I64 F5()
{
  U8 reg R12 i=1; I64 r=0;
  i=300;
  try {
    try {i++; throw('x',TRUE);} catch {r=i; i=77;}
  } catch {
    r=r*1000+i; i=88; Caught;
  }
  return r*1000+i;
}
"%d\n",F5;
I64 F6()
{//All of them.
  I64 reg R15 i=1,reg RDI j=2,reg RSI k=3,reg R10 l=4,reg R11 m=5,reg R13 n=6,reg R14 o=7,r=0;
  try {
    i=j=k=l=m=n=o=9;
    throw('x',TRUE);
  } catch {
    r=i+10*(j+10*(k+10*(l+10*(m+10*(n+10*o)))));
    i++; j++; k++; l++; m++; n++; o++;
    Caught;
  }
  return r*10000000+i+10*(j+10*(k+10*(l+10*(m+10*(n+10*o)))));
}
"%d\n",F6;
I64 F7()
{
  I64 reg R12 i,reg R13 n=0;
  for (i=0;i<10;i++) {
    try {
      n++;
      if (i&1) throw('odd',TRUE);
    } catch {
      n+=2;
      Caught;
    }
    if (i==7) break;
  }
  return n+1;
}
"%d in a loop\n",F7;
