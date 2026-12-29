//test: a page fault enters the debugger; G throws 'Fault'
//type: {WAIT:1000}G;{ENTER}
//expect: Fault:0x0E
//expect-re: RIP:[0-9A-F]+:&Crash2\+0x
//expect: Exit Dbg
//expect-re: Except:Fault:&Crash2\+0x[0-9A-F]+:&Crash1\+0x
//expect: alive
U0 Crash2()
{
  I64 *p=0x10;
  *p=5;
  "NR1-in-Crash2\n";
}
U0 Crash1()
{
  Crash2;
  "NR2-in-Crash1\n";
}
try Crash1;
catch PutExcept;
"alive\n";
