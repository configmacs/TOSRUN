//test: a task in EdLite(), or with the modes for the debugger on, can be ended; the modes end with it, and the focus goes back
//args: --cpus 2
//expect: EdLite: single 1 dbg 1 focus 1
//expect: killed: single 0 dbg 0 focus back 1
//expect: step 1, ended 1
//expect: stubborn: single 1 dbg 1
//expect: killed: single 0 dbg 0 focus back 1
//expect: step 1, ended 1
//expect: both on: 1 1
//expect: ended, both off: 1
//expect: end
//rc: 0
//secs: 30
I64 step=0;
Bool go=FALSE;
CTask *focus;
U0 T(I64)
{
  while (!go) Yield;
  EdLite("::/Home/None.TXT");
  step=1;
  Sleep(1);
  step=2;
}
U0 Stubborn(I64)
{//it takes no notice of a <SHIFT-ESC>
  I64 sc;
  while (!go) Yield;
  SingleUser(ON);
  DbgMode(ON);
  while (TRUE) {
    GetKey(&sc);
    step++;
  }
}
U0 Leaves(I64)
{
  while (!go) Yield;
  SingleUser(ON);
  DbgMode(ON);
  Busy(100000);
}
U0 Single(Bool v)
{
  F64 t0=tS;
  while (IsSingleUser!=v && tS<t0+5);
  Busy(20000);
}
//It begins when it is told: CPU 0 is this task's then, and stays so
CTask *Start(U0 (*f)(I64))
{
  CTask *t=Spawn(f,NULL,"T",1);
  go=TRUE;
  Single(ON);
  go=FALSE;
  return t;
}
U0 End(CTask *t)
{
  Kill(t,FALSE);
  Single(OFF);
  "killed: single %d dbg %d focus back %d\n",IsSingleUser,IsDbgMode,sys_focus_task==focus;
  Sleep(100);
  "step %d, ended %d\n",step,!TaskValidate(t);
  step=0;
}
U0 Main()
{
  CTask *t;
  focus=sys_focus_task;
  t=Start(&T);
  Busy(300000); //until it waits for a key: only then does Kill() ask first
  "EdLite: single %d dbg %d focus %d\n",IsSingleUser,IsDbgMode,sys_focus_task==t;
  End(t);
  t=Start(&Stubborn);
  Busy(300000);
  "stubborn: single %d dbg %d\n",IsSingleUser,IsDbgMode;
  End(t);
  Start(&Leaves);
  "both on: %d %d\n",IsSingleUser,IsDbgMode;
  Single(OFF);
  Busy(20000);
  "ended, both off: %d\n",!IsSingleUser&&!IsDbgMode;
}
Main;
"end\n";
