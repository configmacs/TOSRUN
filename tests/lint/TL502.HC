// tos lint: TL502 invalid-lvalue
U0 Case_TL502()
{
  I64 a=1;
  a+1=2; // expect: TL502
  Print("%d\n",a);
}
