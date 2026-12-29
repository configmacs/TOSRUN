//test: try, catch, throw, PutExcept, nested
//expect: caught Hello
//expect: inner Inner
//expect: outer Outer
//expect-re: Except:Foo:&ByHand\+0x[0-9A-F]+:&Outer\+0x[0-9A-F]+:&Report\+
//expect-re: Except:OutMem:_MALLOC\+0x[0-9A-F]+:&NoMem\+0x[0-9A-F]+:&Report\+
//expect-re: Except:Fault:&Wild\+0x[0-9A-F]+:&Report\+
//expect-re: Except:Uncgt:
//rc: 1
try
  throw('Hello');
catch {
  "caught %c\n",Fs->except_ch;
  Fs->catch_except=TRUE;
}
U0 Inner()
{
  try throw('Inner');
  catch {
    "inner %c\n",Fs->except_ch;
    throw('Outer');
  }
}
try Inner;
catch {
  "outer %c\n",Fs->except_ch;
  Fs->catch_except=TRUE;
}
//The report starts with the function that threw.
U0 ByHand() {throw('Foo');}
U0 Outer() {ByHand;}
U0 NoMem() {Free(MAlloc(0x7FFFFFFFFFFF));}
U0 Wild() {*0(I64 *)=1;}
U0 Report(U0 (*fun)())
{
  try (*fun)();
  catch PutExcept;
}
Report(&Outer);
Report(&NoMem);
Report(&Wild);
throw('Uncgt');
"not reached\n";
