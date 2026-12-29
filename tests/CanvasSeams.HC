//test: random shapes across the edges of the screen, where TempleOS's code draws one part and TOSRUN's the other, match copies far outside
//args: --view=-200,-200,8192,8192
//expect: what stays
//expect: done 3600
//expect: the frame
//expect: done 1800
//expect: 0 bad
//secs: 60
/*
Each shape is drawn twice: across an edge, where Adam's functions draw what
is inside the 640x480 pixels, and D pixels further, all by canvas.c.
*/
#define D 4096
#define KINDS 18
I64 seed;
I64 R(I64 n) {seed=(seed*1103515245+12345)&0x7FFFFFFF; return (seed>>8)%n;}
U8 *names="GrPlot\0GrLine\0GrLine step\0GrLine3 thick\0GrRect\0GrHLine\0GrVLine\0GrPutChar\0GrBlot\0GrCircle\0GrFillCircle\0GrEllipse\0tri\0quad\0GrBorder\0GrFloodFill\0GrFillSemiCircle\0GrPrint\0";
CDC *img;
U0 Shape(CDC *dc,I64 k,I64 x,I64 y,I64 *a)
{
  CD3I32 p[4];
  switch (k) {
    case 0: GrPlot(dc,x,y); break;
    case 1: GrLine(dc,x,y,x+a[0]-50,y+a[1]-50); break;
    case 2: GrLine(dc,x,y,x+a[0]-50,y+a[1]-50,1+a[2]%4,a[3]%4); break;
    case 3: dc->thick=2+a[2]%9; GrLine3(dc,x,y,0,x+a[0]-50,y+a[1]-50,0); break;
    case 4: GrRect(dc,x,y,a[0]%60,a[1]%60); break;
    case 5: GrHLine(dc,x-a[0]%50,x+a[1]%50,y); break;
    case 6: GrVLine(dc,x,y-a[0]%50,y+a[1]%50); break;
    case 7: GrPutChar(dc,x,y,' '+a[0]%94); break;
    case 8: GrBlot(dc,x,y,img); break;
    case 9: GrCircle(dc,x,y,a[0]%50); break;
    case 10: GrFillCircle(dc,x,y,0,1+a[0]%60); break;//Larger ones round to 0, to the right if x<0.
    case 11: GrEllipse(dc,x,y,1+a[0]%50,1+a[1]%30,a[2]/20.0); break;
    case 12: p[0].x=x+a[0]-50; p[0].y=y+a[1]-50; p[0].z=0;
      p[1].x=x+a[2]-50; p[1].y=y+a[3]-50; p[1].z=0;
      p[2].x=x+a[4]-50; p[2].y=y+a[5]-50; p[2].z=0;
      GrFillPoly3(dc,3,p); break;
    case 13: p[0].x=x-a[0]%50; p[0].y=y; p[0].z=0; p[1].x=x; p[1].y=y-a[1]%50; p[1].z=0;
      p[2].x=x+a[2]%50; p[2].y=y; p[2].z=0; p[3].x=x; p[3].y=y+a[3]%50; p[3].z=0;
      GrFillPoly3(dc,4,p); break;
    case 14: GrBorder(dc,x,y,x+a[0]%60,y+a[1]%60); break;
    case 15: GrBorder(dc,x-1-a[0]%30,y-1-a[1]%30,x+1+a[2]%30,y+1+a[3]%30); GrFloodFill(dc,x,y); break;
    case 16: GrFillSemiCircle(dc,x,y,0,2+a[0]%60,a[1]&3); break;
    case 17: GrPrint(dc,x-30,y,"Ab%dx",a[0]); break;
  }
}
I64 n[KINDS],bad[KINDS],shown[KINDS],total=0;
U0 One(CDC *dc,I64 k,I64 x,I64 y,U32 col)
{
  I64 a[6],i,j,b=0,p,q;
  for (i=0;i<6;i++) a[i]=R(100);
  dc->thick=1;
  dc->color=col; Shape(dc,k,x,y,a);
  dc->color=col; Shape(dc,k,x+D,y+D,a);
  for (j=-72;j<72;j++)
    for (i=-72;i<72;i++) {
      p=GrPeek(dc,x+i,y+j);
      if (p>=0 && p!=(q=GrPeek(dc,x+D+i,y+D+j))) {
	if (!b && shown[k]<2) {
	  shown[k]++;
	  "%s at %d,%d (%d %d %d %d) color %X: at %d,%d %d not %d\n",LstSub(k,names),x,y,a[0],a[1],a[2],a[3],col,i,j,p,q;
	}
	b++;
      }
    }
  n[k]++;
  if (b) bad[k]++;
}
U0 Run(CDC *dc,I64 cnt)
{
  I64 i,k,x,y; U32 col;
  for (i=0;i<cnt;i++) {
    k=i%KINDS;
    if (R(2)) {x=R(740)-50; y=R(100)-50; if (R(2)) y+=472;}
    else {y=R(570)-50; x=R(100)-50; if (R(2)) x+=640;}
    dc->color=LTGRAY; GrRect(dc,x-100,y-100,200,200); GrRect(dc,x+D-100,y+D-100,200,200);
    dc->color=RED; GrRect(dc,x-20,y-20,30,30); GrRect(dc,x+D-20,y+D-20,30,30);
    col=R(16);
    switch (R(5)) {
      case 0: col=ROPF_DITHER+R(16)<<16+R(16); break;
      case 1: col=ROP_XOR+R(16); break;
      case 2: if (k!=15) col=ROP_COLLISION+R(16); break;
    }
    One(dc,k,x,y,col);
  }
  for (k=0;k<KINDS;k++)
    if (bad[k]) {
      "%-18s %d of %d differ\n",LstSub(k,names),bad[k],n[k];
      total+=bad[k];
    }
  "done %d\n",cnt;
}
Bool go;
U0 DrawIt(CTask *,CDC *dc) { if (go) {Run(dc,1800); go=FALSE;} }
U0 Main()
{
  I64 i;
  CDC *dc=DCAlias;
  AutoComplete; WinBorder(OFF); WinMax; DocClear;
  img=DCNew(33,27); DCFill(img,TRANSPARENT);
  for (i=0;i<400;i++) {img->color=R(16); GrPlot(img,R(33),R(27));}
  seed=2026; Refresh(3,TRUE);
  "-- what stays\n"; Run(dc,3600); DCFill;
  MemSet(n,0,sizeof(n)); MemSet(bad,0,sizeof(bad)); MemSet(shown,0,sizeof(shown));
  "-- the frame\n"; go=TRUE; Fs->draw_it=&DrawIt; while (go) Refresh; Fs->draw_it=NULL;
  "%d bad\n",total;
  DCDel(img); DCDel(dc);
}
Main;
