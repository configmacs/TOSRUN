//test: calls through arrays of pointers to functions: a global, a member, and U0 (**f)()
//expect: F 5
//expect: F 6
//expect: F 7
//expect: F 8
//expect: F 9
//expect: G 3
U0 F(I64 i) { "F %d\n",i; }
U0 G(I64 i) { "G %d\n",i; }

U0 (*all)(I64 i)[4];
class Calls
{
  U0 (**p)(I64 i);
  U0 (*a)(I64 i)[3];
} c;

all[2]=&F;
all[3]=&G;
c.p=all;
c.a[1]=&F;
(*all[2])(5);
(*c.a[1])(6);
(*c.p[2])(7);
c.p+=2;
(**c.p)(8);
c.p=all;

U0 Go(Calls *c,I64 i,I64 arg) { (*c->p[i])(arg); }
Go(&c,2,9);
Go(&c,3,3);
