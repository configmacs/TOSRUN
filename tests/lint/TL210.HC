// tos lint: TL210 exe-generated-code
#exe {
  StreamPrint("I64 tl210=%d;",Now);     // this can be checked
  if (Now&1)
    StreamPrint("I64 tl210_odd=1;");    // expect: TL210
};
