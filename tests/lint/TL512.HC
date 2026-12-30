// tos lint: TL512 sizeof-syntax
U0 Case_TL512()
{
  I64 s=sizeof(1+2); // expect: TL512
  Print("%d\n",s);
}
