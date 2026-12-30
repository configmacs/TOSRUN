// tos lint: TL405 no-continue
U0 Case_TL405()
{
  I64 i=0;
  while (i<2) {
    i++;
    continue; // expect: TL405
  }
}
