//test: after a number, a string, sizeof() or &Fun only a typecast can follow, as in TempleOS; &i++ is &i
//rc: 0
//expect: refused: 12 of 12
//expect: right: 20 of 20
//TempleOS's compiler says "Missing ';'" at the ++ of 3++, or at the [ of
//"abc"[1], since these are no variables.  Behind a typecast, or
//parentheses, all operators are allowed again.
I64 bad=0,refused=0,all=0,right=0;
U0 Bad(U8 *st)
{//What TempleOS's compiler refuses.
  bad++;
  if (ExePutS(st))
    "Not refused: %s\n",st;
  else
    refused++;
}
I64 G() {return 5;}
Bad("3++; 1;");
Bad("I64 T1() {return 3++;} 1;");
Bad("I64 T2() {return \"abc\"[1];} 1;");
Bad("I64 T3() {return \"abc\"++;} 1;");
Bad("I64 T4() {return 'a'--;} 1;");
Bad("F64 T5() {return 1.5++;} 1;");
Bad("I64 T6() {return sizeof(I64)++;} 1;");
Bad("I64 T7() {return offset(CTask.task_num)[0];} 1;");
Bad("I64 T8() {return CTask.task_num++;} 1;");
Bad("I64 T9() {return defined(G)++;} 1;");
Bad("I64 T10() {return &G++;} 1;");
Bad("I64 T11() {I64 i=5; return i++ ++;} 1;");
U0 P(U8 *st,I64 val,I64 want)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %d, not %d\n",st,val,want;
}
class C {I64 x;} gc;
U0 Good()
{
  I64 i=5,a[3];
  P("++3",++3,3);
  P("-++3",-++3,-3);
  P("3(U8)++",3(U8)++,3);
  P("\"abc\"(U8 *)[1]","abc"(U8 *)[1],'b');
  P("(\"abc\")[1]",("abc")[1],'b');
  P("*\"abc\"(U8 *)++",*"abc"(U8 *)++,'a');
  P("sizeof(I64)(U8)+1",sizeof(I64)(U8)+1,9);
  P("&G(I64)==&G",&G(I64)==&G,TRUE);
  P("G++",G++,5);
  P("G()++",G()++,5);
  P("(i+1)++",(i+1)++,6); P("i",i,5);
  P("*&i++",*&i++,5); P("i after &i++",i,5);
  P("*&++i",*&++i,5); P("i after &++i",i,5);
  P("(i)++",(i)++,5); P("i after (i)++",i,6);
  a[1]=2; P("(a)[1]",(a)[1],2);
  gc.x=4; P("(&gc)->x",(&gc)->x,4);
}
Good;
"refused: %d of %d\n",refused,bad;
"right: %d of %d\n",right,all;
