// tos lint: TL310 member-function
class CTL310
{
  I64 a;
  I64 Sum(I64 b);       // expect: TL310
  I64 (*sum)(I64 b);    // a pointer to one is fine
};
