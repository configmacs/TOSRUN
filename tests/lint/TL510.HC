// tos lint: TL510 ignored-increment
I64 TL510F(I64 a)
{
  return (a+1)++;       // expect: TL510
}
