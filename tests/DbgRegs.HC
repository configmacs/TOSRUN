//test: Dbg() shows the registers of the function that called it, and G goes on with what was typed
//type: {WAIT:1000}Da(_RSP,3);{ENTER}{WAIT:400}Dr;{ENTER}{WAIT:400}_R12=1000;{ENTER}{WAIT:400}_RSI=2000;{ENTER}{WAIT:400}_R11=3000;{ENTER}{WAIT:400}G;{ENTER}{WAIT:1000}_RIP=&Break;{ENTER}{WAIT:400}G;{ENTER}
//expect: here000000000000000B
//expect-re: [0-9A-F]+:[0-9A-F]+,&Inner\+0x
//expect-re: [0-9A-F]+:0000000B,B
//expect: RSI:0000000000000021
//expect: RDI:000000000000002C
//expect: R10:0000000000000037
//expect: R11:0000000000000042
//expect: R12:000000000000000B
//expect: R15:0000000000000058
//expect: Exit Dbg
//expect: x=1000 s=2000 d=44 t=55 e=3000 w=88
//expect: k=100 l=200
//expect: after Outer
//expect: Exit Dbg
//expect: caught Break
//expect: end
I64 Inner(I64 a)
{
  I64 reg R12 x=a,reg RSI s=a*3,reg RDI d=a*4,reg R10 t=a*5,reg R11 e=a*6,reg R15 w=a*8;
  Dbg("here",a);
  "x=%d s=%d d=%d t=%d e=%d w=%d\n",x,s,d,t,e,w;
  return x+s+d+t+e+w;
}
U0 Outer()
{
  I64 reg R12 k=100,reg RSI l=200;
  Inner(11);
  "k=%d l=%d\n",k,l;
}
Outer;
"after Outer\n";
try Outer;
catch {
  "caught %c\n",Fs->except_ch;
  Fs->catch_except=TRUE;
}
"end\n";
