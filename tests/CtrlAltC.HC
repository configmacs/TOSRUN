//test: Ctrl-Alt-C breaks a task that never yields
//type: {WAIT:1500}{CTRL+ALT+c}
//expect: spinning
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
