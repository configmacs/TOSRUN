//test: return in a catch block ends the function and takes the handler of its own try away, not another one
//rc: 0
//expect: 0 gives 3
//expect: in G
//expect: out G
//expect: 1 gives 10
//expect: in G
//expect: out H
//expect: 2 gives 21
//expect: in G
//expect: out G
//expect: 3 gives 30
//expect: in G
//expect: out H
//expect: 4 gives 40
//expect: in G
//expect: out G
//expect: 5 gives in Out
//expect: out H
//expect: 6 gives
//expect: in G
//expect: out G
//expect: 0 left
//A throw in a catch block goes on to the next try out (case 5).
I64 F(I64 how)
{
  I64 i,j;
  for (i=0;i<3;i++) {
    try {
      if (how==3) return 30+i;
      throw('F');
    } catch {
      Fs->catch_except=TRUE;
      if (how==1) return 10+i;
      if (how==2)
	try {
	  for (j=0;j<2;j++)
	    if (j) return 20+j;
	} catch
	  Fs->catch_except=TRUE;
      if (how==4) {
	try {
	  throw('In');
	} catch {
	  Fs->catch_except=TRUE;
	  return 40;
	}
      }
      if (how==5) throw('Out');
    }
  }
  return i;
}
U0 NoVars() {try {throw('N');} catch {Fs->catch_except=TRUE; return;} "never\n";}
U0 G(I64 how)
{
  try {
    try {
      "%d gives ",how;
      if (how<6) "%d",F(how); else NoVars;
      "\n";
      throw('G');
    } catch {
      "in %c\n",Fs->except_ch;
      if (how&1) Fs->catch_except=TRUE;
    }
    throw('H');
  } catch {
    "out %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
}
I64 i,had;
had=QueCnt(&Fs->next_except);
for (i=0;i<7;i++) G(i);
"%d left\n",QueCnt(&Fs->next_except)-had;
