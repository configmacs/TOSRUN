// tos lint: TL318 unneeded-no-warn
U0 Case_TL318()
{
  I64 a=1;
  no_warn a; // expect: TL318
  Print("%d\n",a);
}
