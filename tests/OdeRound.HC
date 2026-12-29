//test: a list of ODEs that goes round and round, and an ODE that gets nowhere: the window manager goes on
//expect: tosrun: Round: its CTask was written over: some of what it leads to is lost
//expect: frames go on: yes
//expect: tosrun: Slow: its ODEs don't come to an end: they stand still
//expect: Exception in WinMgr: Update Task ODEs
//expect: frames go on: yes
//expect: the other one's ODE goes on: yes
//rc: 0
//secs: 60
U0 Deriv(CMathODE *,F64,F64 *st,F64 *D)
{
  D[0]=st[1];
  D[1]=-st[0];
}
CMathODE *odes[3];
U0 Prog(I64 i)
{
  CMathODE *ode=ODENew(2,1e-4);
  ode->derive=&Deriv;
  ode->state[0]=1;
  QueIns(ode,Fs->last_ode);
  odes[i]=ode;
  while (TRUE) Sleep(10);
}
U0 Say(U8 *what,Bool ok)
{
  if (ok) "%s: yes\n",what;
  else "%s: no\n",what;
}
U0 Frames()
{
  F64 end=tS+20;
  I64 u;
  do {
    u=winmgr.updates;
    Sleep(300);
  } while (winmgr.updates<u+5 && tS<end);
  Say("frames go on",winmgr.updates>=u+5);
}
U0 Main()
{
  CTask *t[3];
  F64 x;
  I64 i;
  t[0]=Spawn(&Prog,0,"Round",,Fs);
  t[1]=Spawn(&Prog,1,"Slow",,Fs);
  t[2]=Spawn(&Prog,2,"Good",,Fs);
  Sleep(300);
  odes[0]->next=odes[0];
  Frames;
  //Steps as small as can be, and all the time in the world.
  odes[1]->min_tolerance=odes[1]->max_tolerance=odes[1]->tolerance_internal=1e-300;
  odes[1]->h=odes[1]->h_max=odes[1]->h_min=1e-300;
  t[1]->last_ode_time=1e300;
  Frames;
  x=odes[2]->state[0];
  Sleep(300);
  Say("the other one's ODE goes on",odes[2]->state[0]!=x);
  for (i=0;i<3;i++) Kill(t[i]);
}
Main;
