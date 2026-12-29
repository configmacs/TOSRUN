//test: an exception in IsDir() leaves the output on, and one that nobody catches is told though it was off
//expect: IsDir throws 'Drv'
//expect: FileFind 0
//expect: before
//expect-re: Except:Oops:&F\+0x
//rc: 1
try IsDir("Z:/x");
catch {
  "IsDir throws '%c'\n",Fs->except_ch;
  Fs->catch_except=TRUE;
}
"FileFind %d\n",FileFind("Z:/x");
U0 F()
{
  Silent;
  "not to be seen\n";
  throw('Oops');
}
"before\n";
F;
