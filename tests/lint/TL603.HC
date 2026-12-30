// tos lint: TL603 call-without-parens
U0 TL603F(I64 a)
{
  Print("%d\n",a);
}
U0 Case_TL603()
{
  TL603F; // expect: TL603
}
