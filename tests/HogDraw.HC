//test: <CTRL-ALT-c> ends a program that hangs in its draw_it, and with it the window manager; TempleOS hangs
//type: {WAIT:2500}{CTRL+ALT+c}
//expect: Exception in WinMgr
//expect: a break, 1
//expect: frames again: 1
U0 DrawIt(CTask *,CDC *)
{
  while (TRUE);
}
U0 Main()
{
  Fs->draw_it=&DrawIt;
  try while (TRUE) Sleep(10);
  catch {
    "a break, %d\n",Fs->except_ch=='Break';
    Fs->catch_except=TRUE;
  }
}
I64 n;
Main;
n=winmgr.updates;
Sleep(3600);//The message is up for 3 seconds.
"frames again: %d\n",winmgr.updates>n+3;
