// tos lint: TL508 assign-u0
U0 TL508V()
{
}
U0 Case_TL508()
{
  I64 x;
  x=TL508V(); // expect: TL508
  Print("%d\n",x);
}
