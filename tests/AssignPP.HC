//test: *p++=v and *p--=v evaluate v before p moves (TempleOS's IC_ASSIGN_PP), as GrRect relies on; thick lines draw solid
//expect: pp 11 20 30 1
//expect: cast 16 8
//expect: mm 7 1
//expect: rect 8080808080
//expect: thick 8888888888
I64 a[3],*p=a; U8 *q; CDC *dc; I64 x;
a[0]=10;a[1]=20;a[2]=30;
*p++=*p+1; "pp %d %d %d %d\n",a[0],a[1],a[2],p-a;
q=a; *q(I64 *)++=*q(I64 *)+5; "cast %d %d\n",a[0],q-(&a)(U8 *);
p=a+2; *p--=7; "mm %d %d\n",a[2],p-a;
dc=DCNew(16,8); DCFill(dc,0); dc->color=8;
for (x=0;x<10;x+=2) GrRect(dc,x,0,1,4);
"rect "; for (x=0;x<10;x++) '' '0'+dc->body[x]; '\n';
DCFill(dc,0); dc->thick=4; GrLine3(dc,2,4,0,12,4,0);
"thick "; for (x=2;x<12;x++) '' '0'+dc->body[4*dc->width_internal+x]; '\n';
DCDel(dc);
