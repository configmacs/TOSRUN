//test: SpriteExtents and Sprite2DC: TempleOS draws the sprite far outside of the screen to measure it
//expect: x -7..20 y -3..9
//expect: 28x13
//expect: corners 4 4, middle 1
//expect: circle x -11..10 y -10..10
//rc: 0
U0 Main()
{
  U8 spr[128],*p=spr;
  I64 x1,x2,y1,y2;
  CDC *dc=DCNew(100,100);
  *p++=SPT_COLOR; *p++=RED;
  *p++=SPT_LINE;
  p(I32 *)[0]=-7; p(I32 *)[1]=-3; p(I32 *)[2]=20; p(I32 *)[3]=9; p+=16;
  *p=SPT_END;
  SpriteExtents(spr,&x1,&x2,&y1,&y2);
  "x %d..%d y %d..%d\n",x1,x2,y1,y2;
  DCDel(dc);
  dc=Sprite2DC(spr);
  "%dx%d\n",dc->width,dc->height;
  "corners %d %d, middle %d\n",GrPeek(dc,0,0),GrPeek(dc,27,12),
	GrPeek(dc,13,6)==RED || GrPeek(dc,14,6)==RED;
  DCDel(dc);
  p=spr;
  *p++=SPT_COLOR; *p++=RED;
  *p++=SPT_CIRCLE;
  p(I32 *)[0]=0; p(I32 *)[1]=0; p(I32 *)[2]=10; p+=12;
  *p=SPT_END;
  SpriteExtents(spr,&x1,&x2,&y1,&y2);
  "circle x %d..%d y %d..%d\n",x1,x2,y1,y2;
}
Main;
