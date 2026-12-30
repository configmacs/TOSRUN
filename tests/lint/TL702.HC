// tos lint: TL702 format-extra-argument
// run: --enable TL702
U0 Case_TL702()
{
  Print("%d\n",1,2); // expect: TL702
}
