//test: Option(OPTf_GLBLS_ON_DATA_HEAP): globals on the data heap, far from the code, and larger than 2 GB
//expect: where 1 1 0 0
//expect: init 7 3 seven  2.50 1,2,3 -5
//expect: ops 13 6 121 5 -6 40 3 1
//expect: class 5 abc 6 9 15
//expect: loop 4950 4950 338350
//expect: cond 1 1 1 1
//expect: fun 42 43
//expect: static 1 3 0
//expect: asm 77 78
//expect: extern 5 6
//expect: exe 9 1
//expect: big 1 2 3 2415919104
//expect: caught
//expect: alive
//rc: 0
//needs: 3000
Bool Far(U8 *p) {return p>>32!=0;}
I64 near=1;
#exe {Option(OPTf_GLBLS_ON_DATA_HEAP,ON);}
class C {I64 a; U8 s[8]; I32 b[2];};
extern I64 later;
I64 Later() {return later;}
I64 a=7,arr[100],sum;
U8 small=3,*text="seven";
I16 sh=-5;
F64 f=2.5;
I32 un[]={1,2,3};
C c={5,"abc",{6,9}},*cp;
I64 later=5;
I64 (*fp)(I64 x);
I64 Stat() {static I64 n; n++; return Far(&n)<<8+n;}
#exe {Option(OPTf_GLBLS_ON_DATA_HEAP,OFF);}
"where %d %d %d %d\n",Far(&a),Far(&c),Far(&near),Far(&Later);
"init %d %d %s %5.2f %d,%d,%d %d\n",a,small,text,f,un[0],un[1],un[2],sh;
U0 Ops() {
  a+=5; a++; small*=2; sh--; f*=16;
  "ops %d %d %d %d %d %d %d %d\n",a,small,(a-2)*11,a&5,sh,ToI64(f),a>>2,un[a-13];
  cp=&c;
  "class %d %s %d %d %d\n",c.a,c.s,cp->b[0],c.b[1],cp->b[0]+c.b[1];
}
Ops;
U0 Loop() {
  I64 i,s=0,q=0;
  for (i=0;i<100;i++) arr[i]=i;
  for (i=0;i<100;i++) {s+=arr[i]; sum+=arr[i];}
  for (i=0;i<100;i++) arr[i]=(i+1)*(i+1);
  for (i=0;i<100;i++) q+=arr[i];
  "loop %d %d %d\n",s,sum,q;
}
Loop;
U0 Cond() {
  I64 r1=0,r2=0,r3=0,r4=0;
  if (a==13) r1=1;
  if (small>5 && sh<0) r2=1;
  if (f>39.0) r3=1;
  if (!(a&2)) r4=1;
  "cond %d %d %d %d\n",r1,r2,r3,r4;
}
Cond;
I64 Inc(I64 x) {return x+1;}
fp=&Inc;
"fun %d %d\n",(*fp)(41),(*fp)((*fp)(41));
Stat;
"static %d %d %d\n",1,Stat&0xFF,Stat>>8;
asm {
_FAR_GET::
  MOV RAX,&a
  MOV RAX,U64 [RAX]
  RET
_FAR_ADD::
  MOV RBX,&a
  INC U64 [RBX]
  MOV RAX,U64 [RBX]
  RET
}
_extern _FAR_GET I64 FarGet();
_extern _FAR_ADD I64 FarAdd();
a=77;
I64 got=FarGet;
"asm %d %d\n",got,FarAdd;
got=Later; later++;
"extern %d %d\n",got,Later;
#exe {a=9;}
"exe %d %d\n",a,later==6;
#exe {Option(OPTf_GLBLS_ON_DATA_HEAP,ON);}
U8 big[0x90000000];
#exe {Option(OPTf_GLBLS_ON_DATA_HEAP,OFF);}
U0 Big() {
  I64 last=sizeof(big)-1;
  big[0]=1; big[0x80000001]=2; big[last]=3;
  "big %d %d %d %d\n",big[0],big[0x80000001],big[0x8FFFFFFF],last+1;
}
Big;
try ExePutS("U8 huge[0xC0000000];");
catch {
  "caught\n";
  Fs->catch_except=TRUE;
}
"alive\n";
