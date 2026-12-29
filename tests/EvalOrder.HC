//test: the order of evaluation, as TempleOS's own compiler has it
//rc: 0
//expect: as in TempleOS: 344 of 344
//When a variable is read that the other side of an operator changes, or
//the place that an assignment stores to: TempleOS's compiler reads what
//is directly in reach only when it is used, and all else in its turn.
//The values are from TempleOS's compiler.
Option(OPTf_WARN_UNUSED_VAR,OFF);
I64 all=0,right=0;
U0 P(U8 *st,I64 val,I64 want)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %d, but %d in TempleOS\n",st,val,want;
}
U0 PF(U8 *st,F64 val,F64 want)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %9.4f, but %9.4f in TempleOS\n",st,val,want;
}
U0 Same(U8 *st,U8 *val,U8 *want)
{
  all++;
  if (!StrCmp(val,want))
    right++;
  else
    "%s:\n%s, but in TempleOS\n%s\n",st,val,want;
}
U0 Late()
{//A variable that the other side changes.
  I64 i,j,r,*p,a[8];
  U8 *s,b[8];
  i=1; r=i+(i=5); P("i+(i=5)",r,10);
  i=1; r=(i=5)+i; P("(i=5)+i",r,10);
  i=1; r=i+i++; P("i+i++",r,3);
  i=1; r=i+ ++i; P("i+ ++i",r,4);
  i=1; r=i++ +i; P("i++ +i",r,3);
  i=1; r=i++ +i++; P("i++ +i++",r,3);
  i=1; r=i--*i; P("i--*i",r,0);
  i=1; r=i*10+(i+=2); P("i*10+(i+=2)",r,13);
  i=1; r=(i+=2)+i*10; P("(i+=2)+i*10",r,33);
  i=1; r=i-(i=7); P("i-(i=7)",r,0);
  i=9; r=i/(i=2); P("i/(i=2)",r,1);
  i=1; r=i<(i=0); P("i<(i=0)",r,0);
  i=1; r=0; if (i<(i=0)) r=1; P("if (i<(i=0))",r,0);
  i=1; r=i==i++; P("i==i++",r,0);
  i=1; j=i+(i=4)+i; P("i+(i=4)+i",j,12);
  i=1; j=(i+0)+(i=4); P("(i+0)+(i=4)",j,8);
  i=1; j=-i+(i=4); P("-i+(i=4)",j,3);
  i=1; j=i<<(i=2); P("i<<(i=2)",j,8);
  i=3; j=i&(i=6); P("i&(i=6)",j,6);
  i=1; r=i<(i=5)<7; P("i<(i=5)<7",r,0);
  i=6; r=5<i<(i=7); P("5<i<(i=7)",r,1);
  i=1; r=i^^(i=0); P("i^^(i=0)",r,0);
  a[0]=10; a[1]=11; a[2]=12; a[3]=13; a[4]=14;
  p=a; r=*p+*++p; P("*p+*++p",r,22);
  p=a; r=*p++ +*p; P("*p++ +*p",r,21);
  p=a; r=*p+(p+=2)(I64)-(p(I64)); P("*p+(p+=2)-p",r,12);
  p=a; r=p[1]+*(p+=2); P("p[1]+*(p+=2)",r,25);
  p=a; *p=*++p; P("*p=*++p a[0]",a[0],10); P("*p=*++p a[1]",a[1],11);
  a[0]=10; a[1]=11;
  p=a; *p++=*p; P("*p++=*p a[0]",a[0],10); P("*p++=*p p-a",p-a,1);
  a[0]=10; a[1]=11;
  p=a; *p++=p[1]; P("*p++=p[1] a[0]",a[0],11);
  a[0]=10; a[1]=11;
  i=0; a[i++]=i; P("a[i++]=i a[0]",a[0],1); P("a[i++]=i i",i,1);
  i=0; a[i]=i++; P("a[i]=i++ a[0]",a[0],0); P("a[i]=i++ a[1]",a[1],11);
  a[0]=10; a[1]=11;
  i=0; a[i]=(i=1)+5; P("a[i]=(i=1)+5 a[0]",a[0],10); P("a[i]=(i=1)+5 a[1]",a[1],6);
  a[0]=10; a[1]=11;
  i=0; a[i]+=(i=1); P("a[i]+=(i=1) a[0]",a[0],10); P("a[i]+=(i=1) a[1]",a[1],12);
  a[0]=10; a[1]=11;
  i=0; a[i++]+=i; P("a[i++]+=i a[0]",a[0],11); P("a[i++]+=i a[1]",a[1],11);
  i=3; i=i++; P("i=i++",i,4);
  i=3; i=i++ +1; P("i=i++ +1",i,4);
  i=3; i+=i++; P("i+=i++",i,7);
  i=3; i+=(i=10); P("i+=(i=10)",i,20);
  i=3; i-=i--; P("i-=i--",i,-1);
  i=3; r=(i=i+1)*2+i; P("(i=i+1)*2+i",r,12);
  i=3; j=r=i++; P("j=r=i++",j*100+r*10+i,334);
  i=3; j=(r=i++)+i; P("j=(r=i++)+i",j*100+r*10+i,734);
  s=b; b[0]=1; b[1]=2; b[2]=3; r=*s++<<8|*s++; P("*s++<<8|*s++",r,258);
  s=b; r=*s|s[1]<<8|*++s<<16; P("*s|s[1]<<8|*++s<<16",r,131585);
  s=b; *s++=*s; P("*s++=*s",b[0],1);
}
Late;
I64 Dec(I64 a,I64 b,I64 c) {return a*100+b*10+c;}
U0 Args()
{//Arguments go from the last to the first; those of an _intern function
 //of two arguments likewise, but both are only read then.
  I64 i,r;
  i=1; r=Dec(i,i,i++); P("Dec(i,i,i++)",r,221);
  i=1; r=Dec(i++,i,i); P("Dec(i++,i,i)",r,111);
  i=1; r=Dec(i,i=2,i); P("Dec(i,i=2,i)",r,221);
  i=1; r=i+Dec(i,i,i=2); P("i+Dec(i,i,i=2)",r,224);
  i=2; r=Dec(1,2,i=3)+i; P("Dec(1,2,i=3)+i",r,126);
  i=1; r=MinI64(i,i=5); P("MinI64(i,i=5)",r,5);
  i=9; r=MinI64(i=5,i); P("MinI64(i=5,i)",r,5);
  i=1; r=MaxI64(i+1,i=5); P("MaxI64(i+1,i=5)",r,6);
  i=3; r=AbsI64(i)-(i=1); P("AbsI64(i)-(i=1)",r,2);
}
Args;
U0 LateMem()
{//A variable that the other side changes.
  I64 noreg i,noreg j,noreg r,noreg *p,a[8];
  U8 noreg *s,b[8];
  i=1; r=i+(i=5); P("i+(i=5)",r,10);
  i=1; r=(i=5)+i; P("(i=5)+i",r,10);
  i=1; r=i+i++; P("i+i++",r,3);
  i=1; r=i+ ++i; P("i+ ++i",r,4);
  i=1; r=i++ +i; P("i++ +i",r,3);
  i=1; r=i++ +i++; P("i++ +i++",r,3);
  i=1; r=i--*i; P("i--*i",r,0);
  i=1; r=i*10+(i+=2); P("i*10+(i+=2)",r,13);
  i=1; r=(i+=2)+i*10; P("(i+=2)+i*10",r,33);
  i=1; r=i-(i=7); P("i-(i=7)",r,0);
  i=9; r=i/(i=2); P("i/(i=2)",r,1);
  i=1; r=i<(i=0); P("i<(i=0)",r,0);
  i=1; r=0; if (i<(i=0)) r=1; P("if (i<(i=0))",r,0);
  i=1; r=i==i++; P("i==i++",r,0);
  i=1; j=i+(i=4)+i; P("i+(i=4)+i",j,12);
  i=1; j=(i+0)+(i=4); P("(i+0)+(i=4)",j,8);
  i=1; j=-i+(i=4); P("-i+(i=4)",j,3);
  i=1; j=i<<(i=2); P("i<<(i=2)",j,8);
  i=3; j=i&(i=6); P("i&(i=6)",j,6);
  i=1; r=i<(i=5)<7; P("i<(i=5)<7",r,0);
  i=6; r=5<i<(i=7); P("5<i<(i=7)",r,1);
  i=1; r=i^^(i=0); P("i^^(i=0)",r,0);
  a[0]=10; a[1]=11; a[2]=12; a[3]=13; a[4]=14;
  p=a; r=*p+*++p; P("*p+*++p",r,21);
  p=a; r=*p++ +*p; P("*p++ +*p",r,21);
  p=a; r=*p+(p+=2)(I64)-(p(I64)); P("*p+(p+=2)-p",r,10);
  p=a; r=p[1]+*(p+=2); P("p[1]+*(p+=2)",r,23);
  p=a; *p=*++p; P("*p=*++p a[0]",a[0],10); P("*p=*++p a[1]",a[1],11);
  a[0]=10; a[1]=11;
  p=a; *p++=*p; P("*p++=*p a[0]",a[0],10); P("*p++=*p p-a",p-a,1);
  a[0]=10; a[1]=11;
  p=a; *p++=p[1]; P("*p++=p[1] a[0]",a[0],11);
  a[0]=10; a[1]=11;
  i=0; a[i++]=i; P("a[i++]=i a[0]",a[0],1); P("a[i++]=i i",i,1);
  i=0; a[i]=i++; P("a[i]=i++ a[0]",a[0],0); P("a[i]=i++ a[1]",a[1],11);
  a[0]=10; a[1]=11;
  i=0; a[i]=(i=1)+5; P("a[i]=(i=1)+5 a[0]",a[0],6); P("a[i]=(i=1)+5 a[1]",a[1],11);
  a[0]=10; a[1]=11;
  i=0; a[i]+=(i=1); P("a[i]+=(i=1) a[0]",a[0],11); P("a[i]+=(i=1) a[1]",a[1],11);
  a[0]=10; a[1]=11;
  i=0; a[i++]+=i; P("a[i++]+=i a[0]",a[0],11); P("a[i++]+=i a[1]",a[1],11);
  i=3; i=i++; P("i=i++",i,4);
  i=3; i=i++ +1; P("i=i++ +1",i,4);
  i=3; i+=i++; P("i+=i++",i,7);
  i=3; i+=(i=10); P("i+=(i=10)",i,20);
  i=3; i-=i--; P("i-=i--",i,-1);
  i=3; r=(i=i+1)*2+i; P("(i=i+1)*2+i",r,12);
  i=3; j=r=i++; P("j=r=i++",j*100+r*10+i,334);
  i=3; j=(r=i++)+i; P("j=(r=i++)+i",j*100+r*10+i,734);
  s=b; b[0]=1; b[1]=2; b[2]=3; r=*s++<<8|*s++; P("*s++<<8|*s++",r,258);
  s=b; r=*s|s[1]<<8|*++s<<16; P("*s|s[1]<<8|*++s<<16",r,131585);
  s=b; *s++=*s; P("*s++=*s",b[0],1);
}
LateMem;
I64 DecMem(I64 noreg a,I64 noreg b,I64 noreg c) {return a*100+b*10+c;}
U0 ArgsMem()
{//Arguments go from the last to the first; those of an _intern function
 //of two arguments likewise, but both are only read then.
  I64 noreg i,noreg r;
  i=1; r=DecMem(i,i,i++); P("Dec(i,i,i++)",r,221);
  i=1; r=DecMem(i++,i,i); P("Dec(i++,i,i)",r,111);
  i=1; r=DecMem(i,i=2,i); P("Dec(i,i=2,i)",r,221);
  i=1; r=i+DecMem(i,i,i=2); P("i+Dec(i,i,i=2)",r,224);
  i=2; r=DecMem(1,2,i=3)+i; P("Dec(1,2,i=3)+i",r,126);
  i=1; r=MinI64(i,i=5); P("MinI64(i,i=5)",r,5);
  i=9; r=MinI64(i=5,i); P("MinI64(i=5,i)",r,5);
  i=1; r=MaxI64(i+1,i=5); P("MaxI64(i+1,i=5)",r,6);
  i=3; r=AbsI64(i)-(i=1); P("AbsI64(i)-(i=1)",r,2);
}
ArgsMem;
class C {I64 a,b; U8 c; I32 d;};
I64 ga[8],*gp,gi; C gc[4],*gq;
U0 Init()
{
  I64 i;
  for (i=0;i<8;i++) ga[i]=i+1;
  for (i=0;i<4;i++) {gc[i].a=i*16+1; gc[i].b=i*16+2; gc[i].c=i*16+3; gc[i].d=i*16+4;}
  gp=ga; gq=gc; gi=1;
}
U8 *State()
{//What has changed.
  I64 i;
  U8 *st=CAlloc(1000);
  for (i=0;i<8;i++)
    if (ga[i]!=i+1) st=CatPrint(st,"ga[%d]=%X ",i,ga[i]);
  for (i=0;i<4;i++) {
    if (gc[i].a!=i*16+1) st=CatPrint(st,"gc[%d].a=%X ",i,gc[i].a);
    if (gc[i].b!=i*16+2) st=CatPrint(st,"gc[%d].b=%X ",i,gc[i].b);
    if (gc[i].c!=i*16+3) st=CatPrint(st,"gc[%d].c=%X ",i,gc[i].c);
    if (gc[i].d!=i*16+4) st=CatPrint(st,"gc[%d].d=%X ",i,gc[i].d);
  }
  if (*st) st[StrLen(st)-1]=0;
  return st;
}
U0 Sh(U8 *st,U8 *want) {U8 *val=State; Same(st,val,want); Free(val); Init;}
U0 Ptr()
{//The place that is stored to, when the value moves the pointer.
  I64 i,*p,*q,r; C *c,*d;
  Init;
  p=ga; p[1]=(p+=2)==ga+2; Sh("p[1]=(p+=2)==..","ga[3]=1");
  p=ga; *p=(p+=2)==ga+2; Sh("*p=(p+=2)==..","ga[2]=1");
  p=ga; *(p+1)=(p+=2)==ga+2; Sh("*(p+1)=(p+=2)==..","ga[3]=1");
  p=ga+1; *(p-1)=(p+=2)==ga+3; Sh("*(p-1)=(p+=2)==..","");
  p=ga+1; p[-1]=(p+=2)==ga+3; Sh("p[-1]=(p+=2)==..","ga[2]=1");
  p=ga; *p+=(p+=2)==ga+2; Sh("*p+=(p+=2)==..","ga[2]=4");
  p=ga; p[1]+=(p+=2)==ga+2; Sh("p[1]+=(p+=2)==..","ga[3]=5");
  p=ga; r=p[1]+*(p+=2); P("p[1]+*(p+=2)",r,7);
  p=ga; r=*(p+1)+*(p+=2); P("*(p+1)+*(p+=2)",r,7);
  p=ga+1; r=*(p-1)+*(p+=2); P("*(p-1)+*(p+=2)",r,5);
  p=ga+1; r=p[-1]+*(p+=2); P("p[-1]+*(p+=2)",r,7);
  c=gc; c->a=(c=gc+1)->a+5; Sh("c->a=(c=gc+1)->a+5","gc[1].a=16");
  c=gc; c->b=(c=gc+1)->a+5; Sh("c->b=(c=gc+1)->a+5","gc[1].b=16");
  c=gc; c->c=(c=gc+1)->a+5; Sh("c->c=(c=gc+1)->a+5","gc[1].c=16");
  c=gc; c->d+=(c=gc+1)->a+5; Sh("c->d+=(c=gc+1)->a+5","gc[1].d=2A");
  c=gc; r=c->a+(c=gc+1)->a; P("c->a+(c=gc+1)->a",r,34);
  c=gc; r=c->d+(c=gc+1)->a; P("c->d+(c=gc+1)->a",r,37);
  c=gc; r=c->c-(c=gc+1)->a; P("c->c-(c=gc+1)->a",r,2);
  c=gc; i=1; r=c[i].b+(c=gc+2)->a; P("c[i].b+(c=gc+2)->a",r,51);
  c=gc; i=1; c[i].b=(i=2)+9; Sh("c[i].b=(i=2)+9","gc[1].b=B");
  p=ga; i=1; p[i]=(i=2)+9; Sh("p[i]=(i=2)+9","ga[2]=B");
  p=ga; i=1; p[i+1]=(i=2)+9; Sh("p[i+1]=(i=2)+9","ga[2]=B");
  p=ga; i=1; r=p[i+1]+(i=2); P("p[i+1]+(i=2)",r,5);
  p=ga; i=1; r=p[i]+(i=2); P("p[i]+(i=2)",r,5);
  //An old value is stored before its variable goes on.
  p=ga+2; *p=*p++; Sh("*p=*p++","ga[3]=3");
  p=ga+2; p[1]=*p++; Sh("p[1]=*p++","ga[3]=3");
  p=ga+2; p[-1]=*p++; Sh("p[-1]=*p++","ga[1]=3");
  p=ga+2; *(p+1)=*p++; Sh("*(p+1)=*p++","ga[3]=3");
  p=ga+2; *(p-1)=*p++; Sh("*(p-1)=*p++","ga[1]=3");
  p=ga+2; q=ga+4; *p=*q++; P("*p=*q++ q",q-ga,5); Sh("*p=*q++","ga[2]=5");
  p=ga+2; q=ga+4; p[1]=*q++; P("p[1]=*q++ q",q-ga,5); Sh("p[1]=*q++","ga[3]=5");
  p=ga+2; i=1; p[i]=i++; Sh("p[i]=i++","ga[3]=1");
  p=ga+2; i=1; p[i]=*p++; Sh("p[i]=*p++","ga[3]=3");
  p=ga+2; i=1; p[i+1]=i++; Sh("p[i+1]=i++","ga[4]=1");
  i=1; ga[i]=i++; Sh("ga[i]=i++","ga[1]=1");
  i=1; ga[i+1]=i++; Sh("ga[i+1]=i++","ga[2]=1");
  p=ga+2; i=1; *p=i++; P("*p=i++ i",i,2); Sh("*p=i++","ga[2]=1");
  p=ga+2; p=*p++; P("p=*p++",p(I64),11);
  p=ga+2; p=p++; P("p=p++",p-ga,3);
  p=ga+2; p=*p; P("p=*p",p(I64),3);
  i=3; i=ga[i++]; P("i=ga[i++]",i,4);
  c=gc; d=gc+2; c->b=(d++)->a; Sh("c->b=(d++)->a","gc[0].b=21");
  c=gc; d=gc+2; c->a=(d++)->b; Sh("c->a=(d++)->b","gc[0].a=22");
  c=gc; c->b=(c++)->a; Sh("c->b=(c++)->a","gc[0].b=1");
  p=ga+2; *p+=*p++; Sh("*p+=*p++","ga[3]=7");
  p=ga+2; p[1]+=*p++; Sh("p[1]+=*p++","ga[4]=8");
  p=ga+2; *p=*p++ +0; Sh("*p=*p++ +0","ga[3]=3");
  p=ga+2; p[1]=*p++ +0; Sh("p[1]=*p++ +0","ga[3]=3");
}
Ptr;
U0 PtrMem()
{//The place that is stored to, when the value moves the pointer.
  I64 noreg i,noreg *p,noreg *q,noreg r; C noreg *c,noreg *d;
  Init;
  p=ga; p[1]=(p+=2)==ga+2; Sh("p[1]=(p+=2)==..","ga[1]=1");
  p=ga; *p=(p+=2)==ga+2; Sh("*p=(p+=2)==..","ga[2]=1");
  p=ga; *(p+1)=(p+=2)==ga+2; Sh("*(p+1)=(p+=2)==..","ga[1]=1");
  p=ga+1; *(p-1)=(p+=2)==ga+3; Sh("*(p-1)=(p+=2)==..","");
  p=ga+1; p[-1]=(p+=2)==ga+3; Sh("p[-1]=(p+=2)==..","");
  p=ga; *p+=(p+=2)==ga+2; Sh("*p+=(p+=2)==..","ga[2]=4");
  p=ga; p[1]+=(p+=2)==ga+2; Sh("p[1]+=(p+=2)==..","ga[1]=3");
  p=ga; r=p[1]+*(p+=2); P("p[1]+*(p+=2)",r,5);
  p=ga; r=*(p+1)+*(p+=2); P("*(p+1)+*(p+=2)",r,5);
  p=ga+1; r=*(p-1)+*(p+=2); P("*(p-1)+*(p+=2)",r,5);
  p=ga+1; r=p[-1]+*(p+=2); P("p[-1]+*(p+=2)",r,5);
  c=gc; c->a=(c=gc+1)->a+5; Sh("c->a=(c=gc+1)->a+5","gc[1].a=16");
  c=gc; c->b=(c=gc+1)->a+5; Sh("c->b=(c=gc+1)->a+5","gc[0].b=16");
  c=gc; c->c=(c=gc+1)->a+5; Sh("c->c=(c=gc+1)->a+5","gc[0].c=16");
  c=gc; c->d+=(c=gc+1)->a+5; Sh("c->d+=(c=gc+1)->a+5","gc[0].d=1A");
  c=gc; r=c->a+(c=gc+1)->a; P("c->a+(c=gc+1)->a",r,18);
  c=gc; r=c->d+(c=gc+1)->a; P("c->d+(c=gc+1)->a",r,21);
  c=gc; r=c->c-(c=gc+1)->a; P("c->c-(c=gc+1)->a",r,-14);
  c=gc; i=1; r=c[i].b+(c=gc+2)->a; P("c[i].b+(c=gc+2)->a",r,51);
  c=gc; i=1; c[i].b=(i=2)+9; Sh("c[i].b=(i=2)+9","gc[1].b=B");
  p=ga; i=1; p[i]=(i=2)+9; Sh("p[i]=(i=2)+9","ga[1]=B");
  p=ga; i=1; p[i+1]=(i=2)+9; Sh("p[i+1]=(i=2)+9","ga[2]=B");
  p=ga; i=1; r=p[i+1]+(i=2); P("p[i+1]+(i=2)",r,5);
  p=ga; i=1; r=p[i]+(i=2); P("p[i]+(i=2)",r,4);
  //An old value is stored before its variable goes on.
  p=ga+2; *p=*p++; Sh("*p=*p++","ga[3]=3");
  p=ga+2; p[1]=*p++; Sh("p[1]=*p++","ga[3]=3");
  p=ga+2; p[-1]=*p++; Sh("p[-1]=*p++","ga[1]=3");
  p=ga+2; *(p+1)=*p++; Sh("*(p+1)=*p++","ga[3]=3");
  p=ga+2; *(p-1)=*p++; Sh("*(p-1)=*p++","ga[1]=3");
  p=ga+2; q=ga+4; *p=*q++; P("*p=*q++ q",q-ga,5); Sh("*p=*q++","ga[2]=5");
  p=ga+2; q=ga+4; p[1]=*q++; P("p[1]=*q++ q",q-ga,5); Sh("p[1]=*q++","ga[3]=5");
  p=ga+2; i=1; p[i]=i++; Sh("p[i]=i++","ga[3]=1");
  p=ga+2; i=1; p[i]=*p++; Sh("p[i]=*p++","ga[3]=3");
  p=ga+2; i=1; p[i+1]=i++; Sh("p[i+1]=i++","ga[4]=1");
  i=1; ga[i]=i++; Sh("ga[i]=i++","ga[1]=1");
  i=1; ga[i+1]=i++; Sh("ga[i+1]=i++","ga[2]=1");
  p=ga+2; i=1; *p=i++; P("*p=i++ i",i,2); Sh("*p=i++","ga[2]=1");
  p=ga+2; p=*p++; P("p=*p++",p(I64),11);
  p=ga+2; p=p++; P("p=p++",p-ga,3);
  p=ga+2; p=*p; P("p=*p",p(I64),3);
  i=3; i=ga[i++]; P("i=ga[i++]",i,4);
  c=gc; d=gc+2; c->b=(d++)->a; Sh("c->b=(d++)->a","gc[0].b=21");
  c=gc; d=gc+2; c->a=(d++)->b; Sh("c->a=(d++)->b","gc[0].a=22");
  c=gc; c->b=(c++)->a; Sh("c->b=(c++)->a","gc[0].b=1");
  p=ga+2; *p+=*p++; Sh("*p+=*p++","ga[3]=7");
  p=ga+2; p[1]+=*p++; Sh("p[1]+=*p++","ga[3]=7");
  p=ga+2; *p=*p++ +0; Sh("*p=*p++ +0","ga[3]=3");
  p=ga+2; p[1]=*p++ +0; Sh("p[1]=*p++ +0","ga[3]=3");
}
PtrMem;
I64 SetP(I64 *p) {gp=p; return 100;}
I64 SetQ(C *q) {gq=q; return 200;}
I64 SetI(I64 i) {gi=i; return 300;}
U0 Glb()
{//Globals that a call changes.
  I64 r;
  Init;
  *gp=SetP(ga+2); Sh("*gp=SetP()","ga[2]=64");
  gp[1]=SetP(ga+2); Sh("gp[1]=SetP()","ga[1]=64");
  *gp+=SetP(ga+2); Sh("*gp+=SetP()","ga[2]=67");
  gp[1]+=SetP(ga+2); Sh("gp[1]+=SetP()","ga[1]=66");
  gq->a=SetQ(gc+1); Sh("gq->a=SetQ()","gc[1].a=C8");
  gq->b=SetQ(gc+1); Sh("gq->b=SetQ()","gc[0].b=C8");
  gq->d+=SetQ(gc+1); Sh("gq->d+=SetQ()","gc[0].d=CC");
  ga[gi]=SetI(3); Sh("ga[gi]=SetI(3)","ga[1]=12C");
  ga[gi]+=SetI(3); Sh("ga[gi]+=SetI(3)","ga[1]=12E");
  gc[gi].a=SetI(3); Sh("gc[gi].a=SetI(3)","gc[1].a=12C");
  r=*gp+SetP(ga+2); Init; P("*gp+SetP()",r,101);
  r=gp[1]+SetP(ga+2); Init; P("gp[1]+SetP()",r,102);
  r=gq->a+SetQ(gc+1); Init; P("gq->a+SetQ()",r,201);
  r=gq->b+SetQ(gc+1); Init; P("gq->b+SetQ()",r,202);
  r=ga[gi]+SetI(3); Init; P("ga[gi]+SetI()",r,302);
  r=gc[gi].b+SetI(3); Init; P("gc[gi].b+SetI()",r,318);
  gp=ga+2; *gp=*gp++; Sh("*gp=*gp++","ga[3]=3");
  gp=ga+2; gp[1]=*gp++; Sh("gp[1]=*gp++","ga[3]=3");
  gp=ga+2; *gp=gi++; Sh("*gp=gi++","ga[2]=1");
  gp=&gi; *gp=gi++; P("*gp=gi++ gp=&gi",gi,1); Init;
  gi=gi++; P("gi=gi++",gi,2); Init;
  ga[gi]=gi++; Sh("ga[gi]=gi++","ga[1]=1");
}
Glb;
class CS {I64 a,b; I32 c; U8 d;} gs; I64 g=1,g4[4]; U8 gu=1; F64 gf=1.5; CS *gs1=&gs;
I64 SetG(I64 v)
{
  g=v; gs.a=v; gs.b=v+1; g4[1]=v; gu=v; gf=v;
  return v;
}
U0 Rst()
{
  g=1; gs.a=1; gs.b=2; g4[0]=1; g4[1]=1; gu=1; gf=1.5;
}
U0 Calls()
{//A global on the left, a call on the right that changes it.
  I64 r,i=1; CS *q=&gs; F64 f;
  Rst; r=g+SetG(100); P("g+SetG(100)",r,200);
  Rst; r=SetG(100)+g; P("SetG(100)+g",r,200);
  Rst; r=gs.a+SetG(100); P("gs.a+SetG(100)",r,200);
  Rst; r=q->a+SetG(100); P("q->a+SetG(100)",r,200);
  Rst; r=q->b-SetG(100); P("q->b-SetG(100)",r,1);
  Rst; r=gs1->a+SetG(100); P("gs1->a+SetG(100)",r,101);
  Rst; r=g4[1]+SetG(100); P("g4[1]+SetG(100)",r,200);
  Rst; r=g4[i]+SetG(100); P("g4[i]+SetG(100)",r,200);
  Rst; r=g4[i&1]+SetG(100); P("g4[i&1]+SetG(100)",r,101);
  Rst; r=gu+SetG(100); P("gu+SetG(100)",r,200);
  Rst; r=g*2+SetG(100); P("g*2+SetG(100)",r,102);
  Rst; r=(g+1)+SetG(100); P("(g+1)+SetG(100)",r,102);
  Rst; r=g+0+SetG(100); P("g+0+SetG(100)",r,200);
  Rst; r=g<SetG(100); P("g<SetG(100)",r,0);
  Rst; r=0; if (g<SetG(100)) r=1; P("if (g<SetG(100))",r,0);
  Rst; r=0; if (g==SetG(100)) r=1; P("if (g==SetG(100))",r,1);
  Rst; f=gf+SetG(100); PF("gf+SetG(100)",f,200.0);
  Rst; f=g*1.0+SetG(100); PF("g*1.0+SetG(100)",f,200.0);
  Rst; f=gf*SetG(100); PF("gf*SetG(100)",f,10000.0);
  Rst; f=g*(SetG(100)+0.5); PF("g*(SetG(100)+0.5)",f,10050.0);
  Rst; r=gf(I64)+SetG(100); P("gf(I64)+SetG(100)",r,0x4059000000000064);
  Rst; g+=SetG(100); P("g+=SetG(100)",g,200);
  Rst; g-=SetG(100); P("g-=SetG(100)",g,0);
  Rst; g=g+SetG(100); P("g=g+SetG(100)",g,200);
  Rst; g4[g]=SetG(0)+7; P("g4[g]=SetG(0)+7 g4[0]",g4[0],1); P("g4[g]=SetG(0)+7 g4[1]",g4[1],7);
  Rst; gs1->b=SetG(100); P("gs1->b=SetG(100)",gs.b,100);
  Rst; r=(g<<8)+(SetG(2)<<4)+g; P("(g<<8)+(SetG(2)<<4)+g",r,290);
  Rst; r=g; r=r+SetG(5)+r; P("r+SetG(5)+r",r,7);
  Rst; r=MinI64(g,SetG(100)); P("MinI64(g,SetG(100))",r,100);
  Rst; r=MinI64(SetG(100),g); P("MinI64(SetG(100),g)",r,100);
  Rst; r=MaxI64(g*2,SetG(1)); P("MaxI64(g*2,SetG(1))",r,2);
  Rst; r=g<SetG(100)<200; P("g<SetG(100)<200",r,0);
  Rst; r=0<g<SetG(100); P("0<g<SetG(100)",r,1);
  Rst; r=100<=g<=SetG(100); P("100<=g<=SetG(100)",r,0);
  Rst; r=g&&SetG(0); P("g&&SetG(0)",r,0);
  Rst; r=g^^SetG(0); P("g^^SetG(0)",r,0);
}
Calls;
U0 Fl()
{//F64s.
  F64 f,h; I64 i,r;
  f=1.0; h=f+(f=2.0); PF("f+(f=2.0)",h,4.0);
  f=1.0; h=f*2+(f=2.0); PF("f*2+(f=2.0)",h,4.0);
  f=1.0; h=(f=2.0)+f; PF("(f=2.0)+f",h,4.0);
  f=1.0; h=f-(f=3.0); PF("f-(f=3.0)",h,0.0);
  i=1; h=i+(i=5)*1.5; PF("i+(i=5)*1.5",h,12.5);
  i=1; h=i*1.5+(i=5); PF("i*1.5+(i=5)",h,6.5);
  f=1.0; h=f+f++;
  f=1.0; h=f++ +f;
  f=1.0; r=f<(f=0.5); P("f<(f=0.5)",r,0);
  f=1.0; r=0; if (f>(f=0.5)) r=1; P("if (f>(f=0.5))",r,0);
  i=7; f=i; f=f/i--; PF("f/i--",f,1.0); P("i",i,6);
  f=2.0; f+=f*f; PF("f+=f*f",f,6.0);
  f=2.0; f-=f++;
}
Fl;
U0 Sums()
{//A variable in a register, read with a constant or a factor to it.
  I64 reg w,reg x,reg r,i,a[40],reg *p;
  for (i=0;i<40;i++) a[i]=i*i;
  w=-106; r=127+w+w--; P("127+w+w--",r,-85);
  w=10; r=w-5+w++; P("w-5+w++",r,15);
  w=10; r=w*8+w++; P("w*8+w++",r,90);
  w=10; r=w*8+5+w++; P("w*8+5+w++",r,95);
  w=10; r=w+8*w++; P("w+8*w++",r,91);
  w=10; r=w+(8+w++); P("w+(8+w++)",r,29);
  w=10; r=(w=3)+(w+5); P("(w=3)+(w+5)",r,11);
  w=10; r=w+5+(w=3); P("w+5+(w=3)",r,18);
  w=10; r=w+5+(w=3)*4; P("w+5+(w=3)*4",r,27);
  w=10; r=w*4+(w=3)*4; P("w*4+(w=3)*4",r,52);
  w=10; x=5; r=x+w*4+(w=3); P("x+w*4+(w=3)",r,48);
  w=10; x=5; r=x+w+(w=3); P("x+w+(w=3)",r,18);
  w=10; x=5; r=x+5+w+(w=3); P("x+5+w+(w=3)",r,23);
  w=10; w=w+5+w++; P("w=w+5+w++",w,25);
  w=10; w+=w+5+w++; P("w+=w+5+w++",w,36);
  w=10; r=(w<<2)+w++; P("(w<<2)+w++",r,50);
  w=5; r=w+1+w--+w+2+w++; P("w+1+w--+w+2+w++",r,21);
  w=5; r=(w+3-(w=7))*100+w; P("(w+3-(w=7))*100+w",r,107);
  w=5; r=(w-3-(w=7))*100+w; P("(w-3-(w=7))*100+w",r,-493);
  w=5; r=((w=7)-w-3)*100+w; P("((w=7)-w-3)*100+w",r,-293);
  p=a; w=2; r=p[w+1+(w=3)]; P("p[w+1+(w=3)]",r,36);
  p=a+8; w=3; r=*(p+5+((p=a+16)-a)); P("*(p+5+((p=a+16)-a))",r,841);
  p=a+8; r=p[(p=a+16)-a]; P("p[(p=a+16)-a]",r,1024);
  p=a+8; r=p[(p=a+16)-a-3]; P("p[(p=a+16)-a-3]",r,841);
  p=a+8; r=*(p+((p=a+16)-a)); P("*(p+((p=a+16)-a))",r,1024);
  w=5; r=a[w++]+a[w+1]; P("a[w++]+a[w+1]",r,74);
  w=5; r=a[w+1]+a[w++]; P("a[w+1]+a[w++]",r,61);
  w=5; r=a[w]+a[w++]; P("a[w]+a[w++]",r,61);
  w=5; r=a[w+w++]; P("a[w+w++]",r,121);
  w=5; r=a[w+1+w++]; P("a[w+1+w++]",r,121);
  w=5; a[w+1+w++]=-7; P("a[w+1+w++]=-7",a[11]*100+a[12],-556);
  w=5; a[w+1]=w++; P("a[w+1]=w++",a[5]*10000+a[6]*100+a[7],250549);
}
Sums;
U0 NoOps()
{//Nothing is left of ToF64() of an F64, and of ToI64() of an integer.
  F64 f,g;
  I64 i,j,r,a[4];
  U8 reg u;
  f=3.0; g=ToF64(f)-++f; PF("ToF64(f)-++f",g,0.0);
  f=3.0; g=ToF64(f)*(f=5.0); PF("ToF64(f)*(f=5.0)",g,25.0);
  f=3.0; g=f-ToF64(f=7.0); PF("f-ToF64(f=7.0)",g,0.0);
  f=3.0; g=ToF64(f+1.0)/(f=2.0); PF("ToF64(f+1.0)/(f=2.0)",g,2.0);
  f=3.0; r=ToF64(f)<(f=4.0); P("ToF64(f)<(f=4.0)",r,0);
  f=3.0; r=0; if (ToF64(f)-(f=4.0)) r=1; P("if (ToF64(f)-(f=4.0))",r,0);
  f=3.0; r=ToI64(f)*(f=5.0); P("ToI64(f)*(f=5.0)",r,15);
  i=2; r=ToI64(i)-++i; P("ToI64(i)-++i",r,0);
  i=2; r=ToI64(i)+i++; P("ToI64(i)+i++",r,5);
  i=2; r=ToI64(i+1)+i++; P("ToI64(i+1)+i++",r,5);
  i=2; r=ToI64(i++)-ToI64(i++); P("ToI64(i++)-ToI64(i++)",r,-1);
  i=2; g=ToF64(i)*(i=5); PF("ToF64(i)*(i=5)",g,10.0);
  i=2; j=5; r=ToI64(j)<<(j=1); P("ToI64(j)<<(j=1)",r,2);
  i=2; r=0; if (ToI64(i)==(i=7)) r=1; P("if (ToI64(i)==(i=7))",r,1);
  u=2; r=ToI64(u)*(u=5); P("ToI64(u)*(u=5)",r,25);
  a[1]=7; r=ToI64(a[1])*(a[1]=3); P("ToI64(a[1])*(a[1]=3)",r,9);
  a[0]=0; a[1]=10; a[2]=20; a[3]=30; i=1; r=a[ToI64(i)]+(i=3); P("a[ToI64(i)]+(i=3)",r,33);
  i=-1; r=i/ToI64(8); P("i/ToI64(8)",r,-1);
}
NoOps;
"as in TempleOS: %d of %d\n",right,all;
