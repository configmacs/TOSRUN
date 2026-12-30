// tos lint: TL323 return-in-catch
U0 Case_TL323()
{
  try {
  } catch {
    return; // expect: TL323
  }
}
