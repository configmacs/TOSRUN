//test: Ctrl-Alt-D stops a task that never yields in the debugger
//type: {WAIT:1500}{CTRL+ALT+d}{WAIT:1000}G2;{ENTER}{WAIT:1000}{CTRL+ALT+c}
//expect: spinning
//expect: Fault:0x03 Breakpoint
//expect-re: RIP:[0-9A-F]+:&Spin\+0x
//expect: Exit Dbg
//expect-re: Except:Break:&Break\+0x[0-9A-F]+:&Spin\+0x
//expect: alive, spun: 1
I64 spins=0;
U0 Spin()
{
  while (TRUE)
    spins++;
}
"spinning\n";
try Spin;
catch PutExcept;
"alive, spun: %d\n",spins>1000;
