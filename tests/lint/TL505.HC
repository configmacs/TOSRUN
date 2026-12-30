// tos lint: TL505 not-array-or-pointer
U0 Case_TL505()
{
  I64 a=1;
  a[0]=2; // expect: TL505
  Print("%d\n",a);
}
