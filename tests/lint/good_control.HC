// tos lint: nothing to find here
// Control flow: if, else if, while, do, for, switch with ranges, try, goto and break.
I64 GoodClassify(I64 v)
{
  if (v<0)
    return -1;
  else if (v==0)
    return 0;
  else
    return 1;
}

I64 GoodLoops(I64 n)
{
  I64 i=0,acc=0;
  while (i<n) {
    i++;
    if (i%2)
      goto loop_next;
    acc+=i;
    if (acc>100)
      break;
loop_next:
  }
  do {
    acc--;
  } while (acc>50);
  for (i=0;i<3;i++)
    acc+=i;
  return acc;
}

U0 GoodSwitch(I64 v)
{
  switch (v) {
    case 0:
      Print("zero\n");
      break;
    case 3...7:
      Print("middle\n");
      break;
    case 8:
    case 9:
      Print("high\n");
      break;
    default:
      Print("other\n");
  }
}

U0 GoodTry()
{
  try
    Print("trying\n");
  catch
    Print("caught\n");
}

U0 GoodGoto(I64 v)
{
  if (v)
    goto done;
  Print("not done\n");
done:
  Print("done\n");
}
