// tos lint: TL109 integer-suffix
U0 Case_TL109()
{
  I64 n=10L; // expect: TL109
  Print("%d\n",n);
}
