// tos lint: TL401 missing-semicolon
U0 Case_TL401()
{
  I64 x=1 // expect: TL401
  Print("%d\n",x);
}
