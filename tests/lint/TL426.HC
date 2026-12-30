// tos lint: TL426 reversed-range
U0 Case_TL426(I64 x)
{
  switch (x) {
    case 5...2: // expect: TL426
      "2 to 5\n";
  }
}
