//Draws each sprite in sprites.bin with Sprite3(), and writes to pixels.bin
//how large it is and its 8x8 cells of pixels, row by row.  For extract.py.
#define MARGIN	128	//Around it: I64s round up left of 0, and above it.

class CSpriteHead
{
  I64 size,mesh;
  F64 t;	//The moment of a mesh.
};

class CPicture
{
  I64 min_x,max_x,min_y,max_y;
};

U0 Draw(CDC *dc,I64 x,I64 y,CSpriteHead *h)
{
  if (h->mesh) {	//As in a document, where it spins.
    Mat4x4RotZ(dc->r,h->t*3);
    Mat4x4RotY(dc->r,h->t*2);
    Mat4x4RotX(dc->r,h->t);
    dc->flags|=DCF_TRANSFORMATION;
    dc->x=x;
    dc->y=y;
    dc->z=GR_Z_ALL;
    Sprite3(dc,0,0,0,h(U8 *)+sizeof(CSpriteHead));
  } else
    Sprite3(dc,x,y,0,h(U8 *)+sizeof(CSpriteHead));
}

U0 DrawAll()
{
  I64 x0,y0,w,h,y,size;
  U8 *src=FileRead("sprites.bin",&size),*end=src+size,
	*res=MAlloc(100*1024*1024),*dst=res;
  CSpriteHead *s;
  CPicture *p;
  CDC *dc;
  while (src<end) {
    s=src;
    src+=sizeof(CSpriteHead)+s->size;
    p=dst;
    dst+=sizeof(CPicture);
    dc=DCNew(I32_MAX,I32_MAX,Fs,TRUE);	//SpriteExtents(), but for a mesh, too.
    DCExtentsInit(dc);
    Draw(dc,I32_MAX/2,I32_MAX/2,s);
    if (dc->min_x<=dc->max_x) {
      p->min_x=dc->min_x-I32_MAX/2;
      p->max_x=dc->max_x-I32_MAX/2;
      p->min_y=dc->min_y-I32_MAX/2;
      p->max_y=dc->max_y-I32_MAX/2;
      DCDel(dc);
      x0=MinI64(p->min_x,0)&~7-MARGIN;
      y0=MinI64(p->min_y,0)&~7-MARGIN;
      w=MaxI64(p->max_x,7)|7+1+MARGIN-x0;
      h=MaxI64(p->max_y,7)|7+1+MARGIN-y0;
      dc=DCNew(w,h);
      DCFill(dc);
      if (s->mesh)
	DCDepthBufAlloc(dc);
      Draw(dc,-x0,-y0,s);
      for (y=MARGIN;y<h-MARGIN;y++) {
	MemCpy(dst,dc->body+y*w+MARGIN,w-2*MARGIN);
	dst+=w-2*MARGIN;
      }
    } else {
      p->min_x=p->min_y=0;
      p->max_x=p->max_y=-1;
    }
    DCDel(dc);
  }
  FileWrite("pixels.bin",res,dst-res);
  Free(res);
}

DrawAll;
