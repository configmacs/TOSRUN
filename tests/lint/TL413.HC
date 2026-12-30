// tos lint: TL413 duplicate-case
U0 Case_TL413()
{
  I64 x=1;
  switch (x) {
    case 1:
      break;
    case 1: // expect: TL413
      break;
  }
}
