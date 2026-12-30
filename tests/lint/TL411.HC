// tos lint: TL411 goto-out-of-try
U0 Case_TL411()
{
  try {
    goto tl411_out; // expect: TL411
  } catch {
  }
tl411_out: ;
}
