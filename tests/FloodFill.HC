//test: patch flood-fill: a fill whose result looks like what was there ends, and draws each pixel once
//expect: dither: 10000 done, 5000 white, 5000 black, 0 outside
//expect: around: 9996 done, 4 of the hole left
//expect: collision: 10000 done, 10000 hits
//expect: xor: 10000 done, 10000 as before
//expect: not color: 9999 done, red left 1
//expect: maze: 5100 done
//expect: window: 2500 done, 1250 white
CDC *dc=DCNew(120,110);

I64 Cnt(CDC *dc,I64 c)
{
  I64 i,j,n=0;
  for (j=0;j<dc->height;j++)
    for (i=0;i<dc->width;i++)
      if (GrPeek(dc,i,j)==c) n++;
  return n;
}

U0 Box()
{//100x100 white pixels in a green frame.
  DCFill(dc,GREEN);
  dc->color=WHITE;
  GrRect(dc,10,5,100,100);
}

I64 n;
Box; dc->color=ROPF_DITHER+BLACK<<16+WHITE;
n=GrFloodFill(dc,50,50);
"dither: %d done, %d white, %d black, %d outside\n",n,Cnt(dc,WHITE),Cnt(dc,BLACK),dc->width*dc->height-10000-Cnt(dc,GREEN);
Box; dc->color=RED; GrRect(dc,50,50,2,2); dc->color=ROPF_DITHER+WHITE<<16+RED; GrPlot(dc,50,50);
dc->color=ROPF_DITHER+WHITE<<16+YELLOW;
n=GrFloodFill(dc,20,20);
"around: %d done, %d of the hole left\n",n,Cnt(dc,RED);
Box; dc->color=ROP_COLLISION+RED; dc->bkcolor=GREEN; dc->collision_cnt=0;
n=GrFloodFill(dc,109,104);
"collision: %d done, %d hits\n",n,dc->collision_cnt;
Box; dc->color=ROP_XOR+BLACK;
n=GrFloodFill(dc,10,5);
"xor: %d done, %d as before\n",n,Cnt(dc,WHITE);
DCFill(dc,RED); dc->color=WHITE; GrRect(dc,10,5,100,100); dc->color=RED; GrPlot(dc,60,60);
dc->color=ROPF_DITHER+YELLOW<<16+RED;
n=GrFloodFill(dc,50,50,TRUE);
"not color: %d done, red left %d\n",n,GrPeek(dc,60,60)==RED;
//A comb: many short runs, each found from the next.
I64 i;
Box; dc->color=GREEN;
for (i=0;i<49;i++) GrRect(dc,11+i*2,5,1,99);
dc->color=ROPF_DITHER+LTRED<<16+WHITE;
"maze: %d done\n",GrFloodFill(dc,10,5)-49;
DCDel(dc);
//In a window, scrolled.
Fs->scroll_x=-30; Fs->scroll_y=-20;
gr.dc->color=GREEN; GrRect(gr.dc,190,190,70,70);
gr.dc->color=WHITE; GrRect(gr.dc,200,200,50,50);
gr.dc->color=ROPF_DITHER+BLACK<<16+WHITE;
n=GrFloodFill(gr.dc,220,220);
I64 w=0,j;
for (j=200;j<250;j++) for (i=200;i<250;i++) if (GrPeek(gr.dc,i,j)==WHITE) w++;
"window: %d done, %d white\n",n,w;
gr.dc->color=BLACK; DCFill; Fs->scroll_x=Fs->scroll_y=0;
