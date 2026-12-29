//test: drawing outside 640x480: the same as inside, no seams at the edges, it stays and DCFill clears it; ViewSet
//args: --view=-160,-120,960,720
//expect: stays: 0 pixels differ
//expect: frame: 0 pixels differ
//expect: depth: 0 pixels differ
//expect: far: 12 14 9 1, filled 171
//expect: cleared: 255 255 255
//expect: extents -150,-100 -101,-61, nearest 36
//expect: covered: -1 7
//expect: view -160,-120 960x720
//expect: view 5000,-3000 100x80
//expect: view -32768,24576 8192x8192
#define W 320
#define H 240
I64 res[2];

U0 Shapes(CDC *dc,CDC *img)
{//The same drawing eight times, across the edges and the corners of the screen.
  I64 x,y;
  CD3I32 p[3];
  for (y=-1;y<=1;y++)
    for (x=-1;x<=1;x++)
      if (x || y) {
	I64 cx=(x+1)*W,cy=(y+1)*H-10;
	dc->thick=1;
	dc->color=YELLOW; GrCircle(dc,cx,cy,90);
	dc->color=LTRED;  GrFloodFill(dc,cx,cy);
	dc->color=GREEN;  GrEllipse(dc,cx,cy,120,60,0.5);
	dc->color=ROPF_DITHER+BLACK<<16+WHITE; GrRect(dc,cx-30,cy-30,60,60);
	dc->color=PURPLE; GrFillCircle(dc,cx,cy,0,30);
	dc->color=LTBLUE;
	p[0].x=cx-100; p[0].y=cy+20;  p[0].z=0;
	p[1].x=cx+100; p[1].y=cy+60;  p[1].z=0;
	p[2].x=cx-20;  p[2].y=cy+100; p[2].z=0;
	GrFillPoly3(dc,3,p);
	dc->color=BLACK; dc->thick=7;
	GrLine3(dc,cx-110,cy-110,0,cx+110,cy+110,0);
	dc->thick=1;
	dc->color=RED;   GrRegPoly(dc,cx,cy,110,110,6);
	dc->color=BLACK; GrPrint(dc,cx-60,cy-4,"0123456789ABCDEF");
	GrVLine(dc,cx+3,cy-100,cy+100);
	GrHLine(dc,cx-100,cx+100,cy+3);
	dc->color=ROP_XOR+WHITE; GrRect(dc,cx-60,cy+30,120,12);
	dc->color=ROP_EQU; GrBlot(dc,cx-10,cy-60,img);
      }
}

U0 Depth(CDC *dc)
{//Two triangles that go through each other.
  I64 x,y,i;
  CD3I32 p[3];
  DCDepthBufAlloc(dc);
  for (y=-1;y<=1;y++)
    for (x=-1;x<=1;x++)
      if (x || y) {
	I64 cx=(x+1)*W,cy=(y+1)*H-10;
	for (i=0;i<2;i++) {
	  p[0].x=cx-80; p[0].y=cy-60+i*20; p[0].z=100+i*300;
	  p[1].x=cx+90; p[1].y=cy-20;      p[1].z=400-i*300;
	  p[2].x=cx;    p[2].y=cy+70;      p[2].z=250;
	  dc->color=LTCYAN+i; GrFillPoly3(dc,3,p);
	}
      }
}

I64 Differ(CDC *dc)
{//Pixels that are not as in the copy at the bottom right corner.
  I64 x,y,i,j,a,b,n=0;
  for (y=-1;y<=1;y++)
    for (x=-1;x<=1;x++)
      if (x || y)
	for (j=-110;j<110;j++)
	  for (i=-150;i<150;i++) {
	    a=GrPeek(dc,(x+1)*W+i,(y+1)*H-10+j);
	    b=GrPeek(dc,2*W+i,2*H-10+j);
	    if (a>=0 && b>=0 && a!=b) n++;
	  }
  return n;
}

CDC *img;
U0 DrawIt(CTask *,CDC *dc)
{
  if (res[0]<0) {
    GrRect(dc,-500,-500,3000,3000);
    Shapes(dc,img);
    res[0]=Differ(dc);
  } else if (res[1]<0) {
    GrRect(dc,-500,-500,3000,3000);
    Depth(dc);
    res[1]=Differ(dc);
  }
}

U0 View()
{
  I64 x,y,w,h;
  ViewGet(&x,&y,&w,&h);
  "view %d,%d %dx%d\n",x,y,w,h;
}

U0 Main()
{
  CDC *dc=DCAlias;
  AutoComplete;
  WinBorder(OFF);
  WinMax;
  img=DCNew(20,20);
  img->color=YELLOW; GrFillCircle(img,10,10,0,18);
  Refresh(2,TRUE);

  Shapes(dc,img);
  "stays: %d pixels differ\n",Differ(dc);
  DCFill;

  res[0]=res[1]=-1;
  Fs->draw_it=&DrawIt;
  while (res[1]<0) Refresh;
  Fs->draw_it=NULL;
  "frame: %d pixels differ\n",res[0];
  "depth: %d pixels differ\n",res[1];

//Out of view, and with a fill far away from everything else.
  dc->color=LTRED;  GrFillCircle(dc,5000,4000,0,300);
  dc->color=YELLOW; GrRect(dc,-30000,-30000,20000,20000);
  dc->color=LTBLUE; GrRect(dc,30000,-30000,1,1);
  dc->color=BLUE;   GrBorder(dc,-20010,-20020,-19990,-20010);
  "far: %d %d %d ",GrPeek(dc,5000,4000),GrPeek(dc,-29999,-29999),GrPeek(dc,30000,-30000);
  "%d, filled %d\n",GrPeek(dc,-20010,-20020),GrFloodFill(dc,-20000,-20015);
  DCFill;
  "cleared: %d %d %d\n",GrPeek(dc,5000,4000),GrPeek(dc,-29999,-29999),GrPeek(dc,-20000,-20015);

//What DCF_RECORD_EXTENTS and DCF_LOCATE_NEAREST find out there.
  DCExtentsInit(dc);
  GrRect(dc,-150,-108,50,40);
  "extents %d,%d %d,%d, ",dc->min_x,dc->min_y,dc->max_x,dc->max_y;
  dc->flags=dc->flags&~DCF_RECORD_EXTENTS|DCF_LOCATE_NEAREST|DCF_DONT_DRAW;
  dc->cur_x=-95; dc->cur_y=-80; dc->nearest_dist=I64_MAX;
  GrRect(dc,-150,-108,50,40);
  "nearest %d\n",dc->nearest_dist;
  dc->flags&=~(DCF_LOCATE_NEAREST|DCF_DONT_DRAW);

//A window that does not go from edge to edge draws where it is.
  WinHorz(10,30);
  dc->color=LTGRAY;
  GrRect(dc,-200,0,2000,100);
  "covered: %d %d\n",GrPeek(dc,-100,50),GrPeek(dc,100,50);
  DCFill;
  WinMax;

  View;
  ViewSet(5000,-3000,100,80); View;
  ViewSet(-99999,99999,99999,99999); View;
  DCDel(img);
  DCDel(dc);
}
Main;
