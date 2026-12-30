// tos lint: TL112 empty-number
U0 Case_TL112()
{
  I64 n=0x; // expect: TL112
  Print("%d\n",n);
}
