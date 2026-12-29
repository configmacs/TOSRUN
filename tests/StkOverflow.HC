//test: running out of stack faults in the task (TempleOS runs on over its heap); TOSRUN goes on
//type: {WAIT:2500}G;{ENTER}
//expect: Fault:0x0E
//expect: Exit Dbg
//expect: Except:Fault
//expect: alive
I64 Rec(I64 n)
{
  U8 buf[2000];
  buf[0]=n;
  return Rec(n+1)+buf[0];
}
try Rec(0);
catch PutExcept;
"alive\n";
