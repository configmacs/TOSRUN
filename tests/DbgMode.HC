//test: DbgMode() alone stops nobody: only the debugger keeps the keyboard and the CPU to itself
//rc: 0
//secs: 10
//expect: debug mode, before: 0
//expect: a task goes on: 5
//expect: debug mode, before: 1
//expect: suspended Adam, and it sleeps
//expect: Adam goes on
I64 cnt=0;
U0 Counts(I64)
{
  while (cnt<5) {
    Sleep(5);
    cnt++;
  }
}
"debug mode, before: %d\n",DbgMode(TRUE);
Spawn(&Counts);
Sleep(100);
"a task goes on: %d\n",cnt;
"debug mode, before: %d\n",DbgMode(FALSE);
Suspend(adam_task);
Sleep(100);
"suspended Adam, and it sleeps\n";
Suspend(adam_task,FALSE);
Bool went_on=FALSE;
Adam("*(0x%X)(Bool *)=TRUE;",&went_on);
if (went_on) "Adam goes on\n";
