//test: <CTRL-ALT-c> ends a task without the focus that never gives the CPU away; TempleOS hangs
//type: {WAIT:2500}{CTRL+ALT+c}
//expect: Except:Break
//expect: the others go on
U0 Hog(I64)
{
  while (TRUE);
}
I64 i;
CTask *t=Spawn(&Hog,NULL,"Hog");
DeathWait(&t);
for (i=0;i<20;i++) Sleep(10);
"the others go on\n";
