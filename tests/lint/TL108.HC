// tos lint: TL108 leading-zero-number
U0 Case_TL108()
{
  I64 n=010; // expect: TL108
  Print("%d\n",n);
}
