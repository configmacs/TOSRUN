// tos lint: TL412 switch-syntax
U0 Case_TL412()
{
  I64 x=1;
  switch (x) {
    case 1 Print("%d\n",x); // expect: TL412
  }
}
