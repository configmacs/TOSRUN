// tos lint: TL503 invalid-member
class CTL503
{
  I64 a;
};
U0 Case_TL503()
{
  CTL503 c;
  CTL503 *p=&c;
  c.b=1; // expect: TL503
  p.a=1; // expect: TL503
  p->a=c.a;
}
