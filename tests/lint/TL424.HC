// tos lint: TL424 maybe-outside-define
#include "~/NoSuchHomeFileForTL424" // expect: TL205
U0 Case_TL424()
{
  Print("%d\n",TL424Name); // expect: TL424
}
