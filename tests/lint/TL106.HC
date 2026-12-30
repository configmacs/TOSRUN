// tos lint: TL106 unknown-escape
U0 Case_TL106()
{
  Print("a\q\n"); // expect: TL106
}
