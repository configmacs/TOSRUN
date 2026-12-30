// tos lint: TL416 do-while-syntax
U0 Case_TL416()
{
  I64 x=1;
  do { // expect: TL416
    x++;
  } ;
}
