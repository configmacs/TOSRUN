//test: B() sets a break point; S steps, a register set in the debugger sticks, G2 goes on
//type: {WAIT:1000}Fs->rcx=77;{ENTER}{WAIT:500}S;{ENTER}{WAIT:500}S;{ENTER}{WAIT:500}G2;{ENTER}
//expect: Fault:0x03 Breakpoint
//expect-re: RIP:[0-9A-F]+:&Sum\+0x0010
//expect: Fault:0x01 SingleStep
//expect: Fault:0x01 SingleStep
//expect: Exit Dbg
//expect: Sum=55
//expect: after
I64 Sum(I64 n)
{
  I64 i,s=0;
  for (i=1;i<=n;i++)
    s+=i;
  return s;
}
"before\n";
B(&Sum+0x10);
"Sum=%d\n",Sum(10);
"after\n";
