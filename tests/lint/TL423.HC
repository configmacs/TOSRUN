// tos lint: TL423 text-define
U0 Case_TL423()
{
  U8 *s="abc" TL423Name "def"; // expect: TL423
  Print("%s\n",s);
}
