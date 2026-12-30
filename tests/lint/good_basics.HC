// tos lint: nothing to find here
// Classes, arrays, pointers, default arguments and expressions: all valid HolyC.
#define GOOD_LIMIT 10
#define GOOD_NAME "good"

class CGoodPoint
{
  I64 x,y;
  U8 *label;
};

class CGoodShape
{
  CGoodPoint corner;
  I64 sides;
  CGoodShape *next;
};

I64 good_table[4]={1,2,3,4};
U8 *good_text="text";
CGoodPoint good_point;

I64 GoodSum(I64 a,I64 b=2)
{
  return a+b;
}

U0 GoodMove(CGoodPoint *p,I64 dx)
{
  p->x+=dx;
  p->y=p->x*2;
}

I64 GoodFirst(I64 *arr)
{
  return arr[0];
}

U0 GoodAll()
{
  CGoodShape shape;
  I64 i,total=0;
  shape.sides=GoodSum(3);
  shape.corner.x=5;
  GoodMove(&shape.corner,1);
  good_point.y=-GoodSum(1,1);
  for (i=0;i<GOOD_LIMIT;i++)
    total+=good_table[i%4];
  total+=GoodFirst(good_table);
  Print("%d %s\n",total,GOOD_NAME);
  Print("%s\n",good_text);
}
