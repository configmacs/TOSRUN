// tos lint: TL421 cast-syntax
U0 Case_TL421()
{
  I64 a=1;
  I64 b=a(5); // expect: TL421
  Print("%d\n",b);
}
