//test: a fault in a command typed in the debugger opens a debugger of its own; G backs out one at a time
//type: {WAIT:1500}I64 *q=8;*q=1;{ENTER}{WAIT:1500}D(0x84,4);{ENTER}{WAIT:800}G;{ENTER}{WAIT:1000}G;{ENTER}
//expect: Fault Addr:00000010
//expect: Fault Addr:00000008
//expect: 00000000 ?? ?? ?? ??
//expect-re: Except:Fault:.*&UserTaskCont
//expect-re: Except:Fault:&Crash2\+0x
//expect: alive
U0 Crash2()
{
  I64 *p=0x10;
  *p=5;
}
try Crash2;
catch PutExcept;
"alive\n";
