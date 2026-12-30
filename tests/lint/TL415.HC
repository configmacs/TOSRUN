// tos lint: TL415 ternary-operator
U0 Case_TL415()
{
  I64 x=1;
  I64 y=x ? 1 : 2; // expect: TL415
  Print("%d\n",y);
}
