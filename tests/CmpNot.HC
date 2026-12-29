//test: a comparison of F64s, or a ^^ of them, is an integer: ~, !, - and & of it go by its value
//rc: 0
//expect: 0 bad of 26
I64 bad=0,all=0;
U0 Is(I64 val,I64 want)
{
  all++;
  if (val!=want) {
    bad++;
    "test %d: %X is not %X\n",all,val,want;
  }
}
F64 gf=2.5,gg=0.5;
U0 T(I64 noreg i,F64 noreg z)
{
  F64 noreg f=2.5,noreg g=0.5,h;
  Is(~(f<g),~0);
  Is(~(f>g),~1);
  Is(~(gf<gg),~0);
  Is(~(2.5<0.5),~0);
  Is(~(2.5>0.5),~1);
  Is(~(2.5==0.5),~0);
  Is(~(0.5<3),~1);
  Is(~(i>0.5),~1);
  Is(~(0.5<i),~1);
  Is(~(f>1)+5,3);
  Is(~(2.5>1)+5,3);
  Is(~(f>1)&7,6);
  Is(~(2.5>1)&7,6);
  Is(~!(f>1),~0);
  Is(!~(f>1),0);
  Is(~~(f>1),1);
  Is(~(z<0.0),~0);
  Is(~(z==0),~1);
  Is(~(f^^g),~0);
  Is(~(f^^z),~1);
  Is(-(f>g),-1);
  Is((f>g)<<3,8);
  h=~(f<g);
  Is(h,-1);
  Is(h==-1.0,1);
  if (~(f<g)==-1) Is(1,1); else Is(0,1);
  Is(f>g>-1,1);
}
T(4,-0.0);
"%d bad of %d\n",bad,all;
