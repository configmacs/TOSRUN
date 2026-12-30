// tos lint: TL305 bad-array-size
U0 Case_TL305()
{
  I64 arr[-1]; // expect: TL305
  Print("%d\n",arr[0]);
}
