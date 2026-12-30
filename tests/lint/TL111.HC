// tos lint: TL111 bad-character
U0 Case_TL111()
{
  I64 x=1; // expect: TL111
  Print("%d\n",x);
}
