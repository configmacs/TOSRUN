// tos lint: TL506 arrow-on-value
class CTL506
{
  I64 a;
};
U0 Case_TL506()
{
  CTL506 c;
  I64 x=c->a; // expect: TL506
  Print("%d\n",x);
}
