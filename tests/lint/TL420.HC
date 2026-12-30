// tos lint: TL420 c-style-cast
U0 Case_TL420()
{
  I64 a=(I64)1; // expect: TL420
  Print("%d\n",a);
}
