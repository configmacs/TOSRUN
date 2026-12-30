// tos lint: TL113 lost-code
U0 Case_TL113()
{
  I64 a=1;
  $ a=2;                // expect: TL113
  "%d\n",a;
}
