//test: a break point and an INT3 of the program's own, with nobody at the debugger: each is said once, and passed
//expect: Fault:0x03 Breakpoint
//expect-re: RIP:[0-9A-F]+:&F\+0x0000
//expect: Nobody is at the debugger: the program goes on.
//expect: in F
//expect: Fault:0x03 Breakpoint
//expect-re: RIP:[0-9A-F]+:&F2\+0x
//expect: Nobody is at the debugger: the program goes on.
//expect: behind it
//expect: in F
//expect: after both
//secs: 20
U0 F()
{
  "in F\n";
}
U0 F2()
{
  asm {
	INT3
  }
  "behind it\n";
}
B(&F);
F;
F2;
F;
"after both\n";
