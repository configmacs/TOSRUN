// tos lint: TL107 float-exponent-plus
U0 Case_TL107()
{
  F64 f=1e+5; // expect: TL107
  Print("%f\n",f);
}
