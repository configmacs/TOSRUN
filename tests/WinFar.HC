//test: a window with garbage for its corners: the window manager doesn't draw it for years
//expect: frames go on: 1
//expect: the others are as they were: 1
//rc: 0
U0 Far(I64)
{
  Fs->win_left=I64_MIN/16;Fs->win_right=I64_MAX/16;
  Fs->win_top=-1<<50;Fs->win_bottom=1<<50;
  while (TRUE) Sleep(10);
}
U0 Main()
{
  CTask *t;
  I64 i,n,l=Fs->win_left,r=Fs->win_right;
  t=Spawn(&Far,,"Far",,Fs);
  Sleep(100);
  n=winmgr.updates;
  for (i=0;i<500 && winmgr.updates<n+10;i++) Sleep(10);
  "frames go on: %d\n",winmgr.updates>=n+10;
  "the others are as they were: %d\n",Fs->win_left==l && Fs->win_right==r;
  Kill(t);
}
Main;
