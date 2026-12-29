//test: an ODE that waits for a slave task that has ended: the window manager goes on without it
//expect: it moves: yes
//expect: frames again: yes
//rc: 0
//secs: 40
U0 MPDeriv(CMathODE *,F64,I64 cpu,F64 *st,F64 *D)
{//Each CPU does its half.
  if (!cpu) D[0]=st[1];
  if (cpu==1) D[1]=-st[0];
}
U0 Say(U8 *what,Bool ok)
{
  if (ok) "%s: yes\n",what;
  else "%s: no\n",what;
}
U0 Prog(I64)
{
  CMathODE *ode=ODENew(2,1e-4);
  ode->mp_derive=&MPDeriv;
  ode->state[0]=1;
  QueIns(ode,Fs->last_ode);
  while (!ode->slave_tasks) Sleep(1);
  Sleep(200);
  Say("it moves",ode->state[0]!=1);
  Kill(ode->slave_tasks[1]);	//the window manager waits for its part of the next step
  while (TRUE) Sleep(10);
}
CTask *t=Spawn(&Prog,NULL,"Prog",,Fs);
F64 end=tS+30;
I64 u;
Sleep(1500);
do {
  u=winmgr.updates;
  Sleep(500);
} while (winmgr.updates<u+5 && tS<end);
Say("frames again",winmgr.updates>=u+5);
Kill(t);
