// tos lint: TL601 too-many-arguments
U0 TL601F(I64 a)
{
  Print("%d\n",a);
}
U0 Case_TL601()
{
  TL601F(1,2); // expect: TL601
}
