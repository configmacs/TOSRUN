// tos lint: TL414 switch-range
U0 Case_TL414()
{
  I64 x=1;
  switch (x) {
    case 0...100000: // expect: TL414
      break;
  }
}
