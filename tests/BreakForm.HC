//test: <CTRL-ALT-c> comes at once to a task that waits in GetMsg() with TASKf_BREAK_TO_SHIFT_ESC, as a form does
//expect: SHIFT_ESC, in time
//rc: 0
I64 got=0;
F64 t0,took=100;
U0 Waiter(I64)
{
  I64 a1,a2;
  Fs->win_inhibit=WIG_USER_TASK_DFT;
  LBts(&Fs->task_flags,TASKf_BREAK_TO_SHIFT_ESC);
  got=1;
  GetMsg(&a1,&a2,1<<MSG_KEY_DOWN);
  took=tS-t0;
  got=a1;
  Sleep(100000);
}
CTask *t=Spawn(&Waiter);
while (!got) Yield;
Sleep(200);
sys_focus_task=t;
t0=tS;
LBts(sys_ctrl_alt_flags,CTRL_ALT_C);
while (got==1 && tS<t0+3) Sleep(10);
if (got==CH_SHIFT_ESC && took<0.5) "SHIFT_ESC, in time\n";
else "got %d after %5.3f s\n",got,took;
Kill(t);
