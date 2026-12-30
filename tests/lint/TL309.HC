// tos lint: TL309 empty-function
I64 TL309F(I64 a);      // expect: TL309
I64 TL309G(I64 a)
{
  return TL309F(a)+1;
}
I64 TL309F(I64 a)
{
  return a*2;
}
