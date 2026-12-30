// tos lint: TL404 for-without-condition
U0 Case_TL404()
{
  I64 i;
  for (i=0;;i++) // expect: TL404
    break;
}
