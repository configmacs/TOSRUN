// tos lint: TL602 missing-argument
U0 TL602F(I64 a)
{
  Print("%d\n",a);
}
U0 Case_TL602()
{
  TL602F(); // expect: TL602
}
