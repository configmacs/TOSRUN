// tos lint: TL507 u0-expression
U0 TL507V()
{
}
U0 Case_TL507()
{
  if (TL507V) // expect: TL507
    "yes\n";
}
