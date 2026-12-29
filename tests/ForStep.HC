//test: the third part of a for() can be any statement, and any number of them
//rc: 0
//expect: 0 1 2 3 4 |
//expect: a1b2c3 done
//expect: right: 16 of 16
I64 all=0,right=0;
U0 T(I64 val,I64 want,U8 *st)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %d, not %d\n",st,val,want;
}
I64 i,j;
for (i=0;i<5;"%d ",i++);
"|\n";
for (i=0;i<3;"%d",i,i++) '' 'a'+i;
" done\n";
I64 If(I64 n)
{
  I64 i,s=0;
  for (i=0;i<n;if (i&1) i+=3; else i++;) s=s*10+i;
  return s;
}
I64 Block(I64 n)
{
  I64 i,s=0,k=0;
  for (i=0;i<n;{i++; k+=i; s+=k;}) s+=100;
  return s*1000+k;
}
I64 Loop(I64 n)
{//A loop in it, with a label and a break.
  I64 i,j,s=0;
  for (i=0;i<n;{for (j=0;j<9;j++) {if (j==i) break; s++;} i++;}) s+=100;
  return s;
}
I64 While(I64 n)
{
  I64 i,s=0;
  for (i=n;i>0;{while (i&3) i--; s+=1000; i--;}) s+=i;
  return s;
}
I64 Switch(I64 n)
{
  I64 i,s=0;
  for (i=0;i<n;switch (i) {case 0: i=2; break; case 5: i=9; break; default: i++;}) s=s*10+i;
  return s;
}
I64 Call(I64 *p) {*p+=2; return *p;}
I64 Calls(I64 n)
{
  I64 i,s=0;
  for (i=1;i<n;Call(&i),s+=10) s++;
  return s;
}
I64 Try(I64 n)
{
  I64 i,s=0;
  for (i=0;i<n;{try {if (i&1) throw('Odd'); s+=10;} catch {Fs->catch_except=TRUE; s+=100;} i++;}) s++;
  return s;
}
I64 Decl(I64 n)
{
  I64 i,s=0;
  for (i=0;i<n;I64 k=i*2;s+=k,i++) s++;
  return s;
}
I64 Return(I64 n)
{
  I64 i;
  for (i=0;TRUE;if (++i>n) return i;) ;
}
I64 Lots()
{//There was a limit of 64.
  I64 i,s=0;
  for (i=0;i<2;s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,
	s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,
	s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,
	s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,s++,
	s++,s++,s++,s++,s++,s++,i++) ;
  return s;
}
I64 Old(I64 n)
{//As always.
  I64 i,j,s=0;
  for (i=0,j=n;i<j;i++,j--) s+=i*j;
  for (i=0;i<n;) i+=s;
  for (;i>9;i/=2) ;
  for (i=0;i<9;,i++) ;
  return s*10+i;
}
T(If(20),145903477,"If"); T(Block(3),310006,"Block"); T(Loop(4),406,"Loop"); T(While(11),3021,"While");
T(Switch(12),2346011,"Switch"); T(Calls(9),44,"Calls"); T(Try(5),235,"Try"); T(Decl(4),16,"Decl"); T(Return(7),8,"Return");
T(Lots(),140,"Lots"); T(Old(10),709,"Old");
j=0; for (i=0;i<4;{i++; j+=i;}); T(j,10,"block at top level");
j=0; for (i=0;i<4;if (i++&1) j+=i; else j+=100;) ; T(j,206,"if at top level");
//What TempleOS's compiler refuses.
Option(OPTf_WARN_UNUSED_VAR,OFF);
T(ExePutS("I64 i; for (i=0;i<3;i++ i++); 5;"),0,"i++ i++");
T(ExePutS("I64 i; for (i=0;i<3;i++;) 1; 5;"),0,"i++;");
T(ExePutS("I64 i; for (i=0;i<3;i++,) 1; 5;"),0,"i++,");
"right: %d of %d\n",right,all;
