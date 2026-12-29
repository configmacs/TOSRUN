//test: the raw screen: backspaces at its start, its fields written over, a font that is none
//expect: backspaces: column 3
//expect: tab: 8, new line: 80
//expect: 80x60 again, column 1
//expect: the font: ok
//expect: still here
//rc: 0
U0 Backspaces()
{
  I64 i,at,tab,line;
  Raw(ON);
  text.raw_col=0;
  for (i=0;i<3000;i++) '' CH_BACKSPACE;
  "abc";
  at=text.raw_col;
  "\t";
  tab=text.raw_col;
  "\n";
  line=text.raw_col;
  Raw(OFF);
  "\nbackspaces: column %d\n",at;
  "tab: %d, new line: %d\n",tab,line;
}
U0 Fields()
{
  I64 at;
  Raw(ON);
  text.raw_col=-1000000;
  text.cols=0;
  text.rows=-7;
  text.vga_alias=0x1000;
  text.raw_scrn_image=NULL;
  text.font=0x10;
  "x";
  at=text.raw_col;
  Raw(OFF);
  "\n%dx%d again, column %d\n",text.cols,text.rows,at;
}
Backspaces;
Fields;
U0 Say(U8 *what,Bool ok)
{
  if (ok) "%s: ok\n",what;
  else "%s: wrong\n",what;
}
Say("the font",text.font==sys_font_std);
"still here\n";
