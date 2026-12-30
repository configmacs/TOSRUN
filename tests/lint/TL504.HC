// tos lint: TL504 member-of-value
U0 Case_TL504()
{
  I64 v=(1+2).x; // expect: TL504
  Print("%d\n",v);
}
