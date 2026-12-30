// tos lint: TL307 duplicate-name
class CTL307
{
  I64 a;
  I64 a; // expect: TL307
};
U0 Case_TL307()
{
}
