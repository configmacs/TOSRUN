//test: a program that writes odd values to the system's variables: they are right again, and time goes on
//expect: adam_task: right
//expect: mp_cnt: right
//expect: cpu_structs: right
//expect: gr.dc2: right
//expect: gr.text_base: right
//expect: the mouse pointer's function: right
//expect: winmgr.t: right
//expect: the window manager works: right
//expect: jiffies: 100 more
//expect: time has not gone back: right
//rc: 0
//secs: 60
U0 Say(U8 *what,Bool ok)
{
  if (ok) "%s: right\n",what;
  else "%s: wrong\n",what;
}
U0 WaitFrames(I64 n)
{//After a fault the window manager makes a pause of 3 seconds.
  F64 end=tS+15;
  n+=winmgr.updates;
  while (winmgr.updates<n && tS<end) Sleep(5);
}
U0 Odd(U8 *what,I64 *var,I64 val)
{
  I64 old=*var;
  *var=val;
  Sleep(100);
  WaitFrames(3);
  Say(what,*var==old);
}
U0 Main()
{
  I64 j;
  Odd("adam_task",&adam_task,NULL);
  Odd("mp_cnt",&mp_cnt,1000000);
  Odd("cpu_structs",&cpu_structs,1);
  Odd("gr.dc2",&gr.dc2,0x51234568);
  Odd("gr.text_base",&gr.text_base,-1);
  Odd("the mouse pointer's function",&gr.fp_draw_ms,1);
  Odd("winmgr.t",&winmgr.t,NULL);
  j=winmgr.updates;
  WaitFrames(5);
  Say("the window manager works",winmgr.updates>=j+5);
  cnts.jiffies+=1000000;
  j=cnts.jiffies;
  Sleep(100);
  "jiffies: %d more\n",(cnts.jiffies-j)/100*100;
  cnts.jiffies=0;
  Sleep(100);
  Say("time has not gone back",cnts.jiffies>100);
}
Main;
