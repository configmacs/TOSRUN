// tos lint: TL407 duplicate-label
U0 Case_TL407()
{
tl407_a: ;
tl407_a: ; // expect: TL407
  goto tl407_a;
}
