// tos lint: TL511 offset-syntax
U0 Case_TL511()
{
  I64 o=offset(I64); // expect: TL511
  Print("%d\n",o);
}
