// tos lint: TL402 expected-paren
U0 Case_TL402()
{
  I64 a=1;
  if a // expect: TL402
    Print("%d\n",a);
}
