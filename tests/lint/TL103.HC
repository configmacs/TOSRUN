// tos lint: TL103 unterminated-char
U0 Case_TL103()
{
  I64 c='a;  // expect: TL103
  Print("%d\n",c);
}
