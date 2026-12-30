// tos lint: TL422 comma-expression
U0 Case_TL422()
{
  I64 a=(1,2); // expect: TL422
  Print("%d\n",a);
}
