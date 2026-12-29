//test: S steps over a call to a kernel (C) function; S after Dbg() stops back in HolyC
//type: {WAIT:1000}S;{ENTER}{WAIT:500}S;{ENTER}{WAIT:500}G2;{ENTER}{WAIT:1000}S;{ENTER}{WAIT:500}S;{ENTER}{WAIT:500}G;{ENTER}
//expect-re: CALL\s+I32 &StrLen\+0x0000
//expect: Fault:0x03 Breakpoint
//expect-re: RIP:[0-9A-F]+:&Calls\+0x0008
//expect-re: RIP:[0-9A-F]+:&Calls\+0x000D
//expect-re: RIP:[0-9A-F]+:&Calls\+0x0012
//expect: x=5
//expect: after Calls
//expect: Fault:0x32 Dbg
//expect-re: RIP:[0-9A-F]+:&DbgThenStep\+0x
//expect: y=21
//expect: after DbgThenStep
U0 Calls()
{
  I64 x=StrLen("hello");
  "x=%d\n",x;
}
U(&Calls,8);
B(&Calls+8);           //PUSH "hello"
Calls;
"after Calls\n";
U0 DbgThenStep()
{
  I64 y=3;
  Dbg;
  y=y*7;
  "y=%d\n",y;
}
DbgThenStep;
"after DbgThenStep\n";
