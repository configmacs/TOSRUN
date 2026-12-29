//test: compile warnings and errors as TempleOS prints them; Fix knows the error's line
//expect: WARNING: Unused var
//expect: 'unused' in 'W1'
//expect: WARNING: Function should return val in fun 'W2'.
//expect: WARNING: Unused label lbl
//expect: WARNING: Unused label at in fun 'W3'.
//expect: WARNING: Unused extern 'W4'
//expect: WARNING: Fun header args mismatch 'W4'
//expect: WARNING: use "U8 *" instead of "U0 *" at ";"
//expect: WARNING: U0 Expression in fun 'W5'.
//expect: WARNING: Assign U0 in fun 'W5'.
//expect: WARNING: Unnecessary parenthesis "INT:3"
//expect: ERROR: Missing expression at ";"
//expect-re: ^fix=FL:.*,3$
//expect: done
U0 W1()
{
  I64 unused;
}
I64 W2()
{
}
U0 W3()
{
lbl:
}
extern U0 W4(I64 a);
U0 W4(I64 b)
{
  no_warn b;
}
U0 *w;
U0 V()
{
}
I64 W5()
{
  I64 x=0;
  if (V)
    x=V;
  return x;
}
Option(OPTf_WARN_PAREN,ON);
I64 w6=(1+2)+3;
Option(OPTf_WARN_PAREN,OFF);
try ExePutS("I64 i=3;\ni=i+;\n");
catch
  Fs->catch_except=TRUE;
"fix=%s\n",dbg.fix_file_line;
"done\n";
