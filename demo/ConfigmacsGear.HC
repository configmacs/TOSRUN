// Configmacs Gear
// A 3D gear with a red C on it, like the Configmacs logo. It bounces around
// the screen (and in and out of it), tilting and swaying, in front of a
// warp drive star field. Click the gear and it explodes; a new one flies in.
// ESC to quit.
//
// The gear and its C are ONE mesh, drawn with Gr3Mesh the way TempleOS draws
// its own 3D: a depth buffer sorts the triangles per pixel, and DCLighting
// shades each triangle by dithering its color with black (dark side) or its
// light color (bright side). There are no outlines.

#define TEETH    8      // teeth on the gear
#define PROF     32     // points on the gear's outline (4 per tooth)
#define C_SEG    20     // segments in the arc of the C
#define MAX_V    160
#define MAX_T    270
#define STARS    260
#define UNIT     100.0  // mesh units in one world unit
#define CAMD     600    // how far the eye is from the middle of the screen
#define GEAR_R   1.30   // the gear's biggest radius (the tooth tips)
#define SHARDS   110    // pieces of an exploded gear
#define BOOM_T   1.4    // seconds the explosion lasts

// ---- the mesh --------------------------------------------------------------

CD3I32   verts[MAX_V];
CMeshTri tris[MAX_T];
I64 nverts=0,ntris=0;

// ---- the state -------------------------------------------------------------

F64 gx=0,gy=0,gz=0;                  // where the gear is
F64 gvx=1.7,gvy=1.3,gvz=1.1;         // how fast it is going
F64 ang_a=0,ang_b=0,ang_c=0;         // sway, turn and tilt
F64 speed=1.0;                       // the warp speed of the stars

F64 star_x[STARS],star_y[STARS],star_z[STARS];

I64 tx=0,ty=0,tz=0;                  // where the gear is, in mesh units
I64 scr_cx=0,scr_cy=0,focal=0;       // the screen's middle and the lens

Bool quit=FALSE;

Bool exploding=FALSE;                // the gear is in pieces
Bool incoming=FALSE;                 // the new gear is still flying in
F64  boom_t0=0;                      // when it blew up
I64  gsx=0,gsy=0,grad=0;             // the gear on the screen: middle, radius
F64  sh_x[SHARDS],sh_y[SHARDS],sh_vx[SHARDS],sh_vy[SHARDS];
I64  sh_c[SHARDS];

// ---- building the gear -----------------------------------------------------

I64 AddVert(F64 x,F64 y,F64 z)
{
  verts[nverts].x=x*UNIT;
  verts[nverts].y=y*UNIT;
  verts[nverts].z=z*UNIT;
  return nverts++;
}

U0 AddTri(I64 a,I64 b,I64 c,I64 color)
{
  tris[ntris].color=color|ROPF_TWO_SIDED;   // lit from both sides
  tris[ntris].nums[0]=a;
  tris[ntris].nums[1]=b;
  tris[ntris].nums[2]=c;
  ntris++;
}

U0 AddQuad(I64 a,I64 b,I64 c,I64 d,I64 color)
{
  AddTri(a,b,c,color);
  AddTri(a,c,d,color);
}

U0 BuildGear()
{
  F64 pitch=2*pi/TEETH;
  static F64 ofs[4]={-0.30,-0.14,0.14,0.30};   // the shape of one tooth
  static F64 rad[4]={1.00,GEAR_R,GEAR_R,1.00};
  F64 half=0.18;                         // half the thickness of the gear
  F64 rise=0.14;                         // how far the C stands out
  F64 a,a0,a1;
  I64 i,j,k,cf,cb;

  nverts=0;
  ntris=0;

  // The outline, in front (0..PROF-1) and in back (PROF..2*PROF-1).
  for (k=0;k<TEETH;k++)
    for (j=0;j<4;j++) {
      a=(k+ofs[j])*pitch;
      AddVert(rad[j]*Cos(a),rad[j]*Sin(a),half);
    }
  for (i=0;i<PROF;i++)
    AddVert(verts[i].x/UNIT,verts[i].y/UNIT,-half);
  cf=AddVert(0,0,half);
  cb=AddVert(0,0,-half);

  for (i=0;i<PROF;i++) {
    j=(i+1)%PROF;
    AddTri(cf,i,j,BLUE);                  // front
    AddTri(cb,PROF+j,PROF+i,BLUE);        // back
    AddQuad(i,j,PROF+j,PROF+i,BLUE);      // edge
  }

  // The C: an arc open to the right, standing on the front of the gear.
  // Four points for each step along the arc.
  k=nverts;
  a0=40.0*pi/180;
  a1=320.0*pi/180;
  for (i=0;i<=C_SEG;i++) {
    a=a0+(a1-a0)*i/C_SEG;
    AddVert(0.80*Cos(a),0.80*Sin(a),half);           // k+4i   outer base
    AddVert(0.80*Cos(a),0.80*Sin(a),half+rise);      // k+4i+1 outer top
    AddVert(0.46*Cos(a),0.46*Sin(a),half);           // k+4i+2 inner base
    AddVert(0.46*Cos(a),0.46*Sin(a),half+rise);      // k+4i+3 inner top
  }
  for (i=0;i<C_SEG;i++) {
    j=k+4*i;
    AddQuad(j+1,j+5,j+7,j+3,RED);         // top
    AddQuad(j,j+4,j+5,j+1,RED);           // outside
    AddQuad(j+6,j+2,j+3,j+7,RED);         // inside
  }
  j=k;
  AddQuad(j,j+1,j+3,j+2,RED);             // the two ends of the C
  j=k+4*C_SEG;
  AddQuad(j+2,j+3,j+1,j,RED);
}

// ---- the stars -------------------------------------------------------------

U0 NewStar(I64 i,Bool anywhere)
{
  F64 r;
  do {
    star_x[i]=Rand*2-1;
    star_y[i]=Rand*2-1;
    r=star_x[i]*star_x[i]+star_y[i]*star_y[i];
  } while (r<0.01 || r>1.0);       // not dead centre, and round
  if (anywhere)
    star_z[i]=0.05+Rand*0.95;
  else
    star_z[i]=1.0;
}

U0 InitStars()
{
  I64 i;
  for (i=0;i<STARS;i++)
    NewStar(i,TRUE);
}

U0 MoveStars(F64 dt)
{
  I64 i;
  for (i=0;i<STARS;i++) {
    star_z[i]-=speed*dt*0.5;
    if (star_z[i]<0.04)
      NewStar(i,FALSE);
  }
}

U0 DrawStars(CDC *dc)
{
  I64 i,w=dc->width,h=dc->height,x0,y0,x1,y1;
  F64 z,zp,k=w*0.5;
  for (i=0;i<STARS;i++) {
    z=star_z[i];
    zp=z+speed*0.05;        // where the star was a moment ago
    if (zp>1.3)
      zp=1.3;
    x1=w/2+star_x[i]*k/z*0.5;
    y1=h/2+star_y[i]*k/z*0.5;
    x0=w/2+star_x[i]*k/zp*0.5;
    y0=h/2+star_y[i]*k/zp*0.5;
    if (x1<0 || x1>=w || y1<0 || y1>=h)
      NewStar(i,FALSE);       // it flew off the screen
    else {
      if (z>0.66)
        dc->color=DKGRAY;
      else if (z>0.33)
        dc->color=LTGRAY;
      else if (z>0.14)
        dc->color=WHITE;
      else
        dc->color=CYAN;
      GrLine(dc,x0,y0,x1,y1);
    }
  }
}

// ---- the explosion ---------------------------------------------------------

U0 DrawShards(CDC *dc)
{
  I64 i,s;
  F64 p=(tS-boom_t0)/BOOM_T;
  for (i=0;i<SHARDS;i++) {
    if (p<=0.7 || !(i%2)) {          // half burn out early
      s=1+(1.0-p)*5*(1+i%3)/2;
      dc->color=sh_c[i];
      GrRect(dc,sh_x[i],sh_y[i],s,s);
    }
  }
}

U0 Explode()
{
  I64 i;
  F64 a,v;
  static I64 colors[6]={BLUE,LTBLUE,RED,LTRED,WHITE,YELLOW};
  exploding=TRUE;
  boom_t0=tS;
  for (i=0;i<SHARDS;i++) {
    a=2*pi*Rand;
    v=60+Rand*Rand*520;
    sh_x[i]=gsx+grad*0.5*Rand*Cos(a);
    sh_y[i]=gsy+grad*0.5*Rand*Sin(a);
    sh_vx[i]=v*Cos(a);
    sh_vy[i]=v*Sin(a);
    sh_c[i]=colors[RandU16%6];
  }
}

U0 MoveShards(F64 dt)
{
  I64 i;
  for (i=0;i<SHARDS;i++) {
    sh_x[i]+=sh_vx[i]*dt;
    sh_y[i]+=sh_vy[i]*dt;
    sh_vx[i]*=1.0-1.5*dt;            // they slow down
    sh_vy[i]*=1.0-1.5*dt;
  }
}

// A new gear comes in from a random side of the screen.
U0 NewGear()
{
  F64 a=2*pi*Rand,tx2,ty2,v;
  gx=8*Cos(a);
  gy=6*Sin(a);
  gz=0;
  gvz=1.1;
  tx2=(Rand-0.5)*3-gx;               // aim at somewhere near the middle
  ty2=(Rand-0.5)*2-gy;
  v=2.6/Sqrt(tx2*tx2+ty2*ty2);
  gvx=tx2*v;
  gvy=ty2*v;
  incoming=TRUE;
  exploding=FALSE;
}

// ---- drawing the gear ------------------------------------------------------

// Our own transform: turn the point, move it, then put it in perspective.
// The depth that comes out is what the depth buffer sorts by.
U0 GearTransform(CDC *dc,I64 *x,I64 *y,I64 *z)
{
  I64 d;
  Mat4x4MulXYZ(dc->r,x,y,z);
  *x+=tx;
  *y+=ty;
  *z+=tz;
  d=CAMD-*z;
  if (d<50)
    d=50;
  *x=scr_cx+*x*focal/d;
  *y=scr_cy-*y*focal/d;
  *z=d*focal/CAMD;
}

U0 DrawIt(CTask *,CDC *dc)
{
  DCFill(dc,BLACK);
  DrawStars(dc);
  dc->color=DKGRAY;
  GrPrint(dc,8,dc->height-16,"ESC to quit. Click the logo.");

  scr_cx=dc->width/2;
  scr_cy=dc->height/2;
  focal=dc->width*0.65;
  tx=gx*UNIT;
  ty=gy*UNIT;
  tz=gz*UNIT;
  gsx=scr_cx+tx*focal/(CAMD-tz);
  gsy=scr_cy-ty*focal/(CAMD-tz);
  grad=GEAR_R*UNIT*focal/(CAMD-tz);

  if (exploding) {
    DrawShards(dc);
    return;
  }

  DCDepthBufAlloc(dc);
  dc->flags|=DCF_TRANSFORMATION;
  dc->transform=&GearTransform;
  Mat4x4IdentEqu(dc->r);
  Mat4x4RotZ(dc->r,ang_a);
  Mat4x4RotY(dc->r,ang_b);
  Mat4x4RotX(dc->r,ang_c);
  dc->ls.x=-0.40*65536;     // the light is up, left and in front
  dc->ls.y=-0.50*65536;
  dc->ls.z=0.77*65536;
  Gr3Mesh(dc,nverts,verts,ntris,tris);
  dc->flags&=~DCF_TRANSFORMATION;
}

// ---- moving everything -----------------------------------------------------

U0 Bounce(F64 *p,F64 *v,F64 limit)
{
  if (*p>limit) {
    *p=limit;
    *v=-Abs(*v);
  } else if (*p<-limit) {
    *p=-limit;
    *v=Abs(*v);
  }
}

U0 MoveGear(F64 t,F64 dt)
{
  F64 d,lens=Fs->pix_width*0.65,lx,ly;
  gz+=gvz*dt;
  Bounce(&gz,&gvz,1.6);           // in and out of the screen
  d=CAMD/UNIT-gz;
  gx+=gvx*dt;
  gy+=gvy*dt;
  lx=(Fs->pix_width/2)*d/lens-GEAR_R*1.05;
  ly=(Fs->pix_height/2)*d/lens-GEAR_R*1.05;
  if (incoming) {                 // no bouncing until it is all the way in
    if (Abs(gx)<lx && Abs(gy)<ly)
      incoming=FALSE;
  } else {
    Bounce(&gx,&gvx,lx);
    Bounce(&gy,&gvy,ly);
  }
  ang_a=0.45*Sin(t*0.7);          // sways
  ang_b=1.0*Sin(t*0.9);           // turns to show its edge
  ang_c=0.45*Sin(t*0.6+1.0);      // tilts
  speed=1.1+0.7*Sin(t*0.5);       // the warp drive surges
}

Bool was_down=FALSE;

// Did the mouse just click the gear?
Bool Clicked()
{
  I64 x=ms.pos.x-Fs->pix_left-Fs->scroll_x,
      y=ms.pos.y-Fs->pix_top-Fs->scroll_y;
  Bool down=ms.lb,hit=FALSE;
  if (down && !was_down && !exploding && !incoming &&
      (x-gsx)*(x-gsx)+(y-gsy)*(y-gsy)<=grad*grad)
    hit=TRUE;
  was_down=down;
  return hit;
}

U0 ReadKeys()
{
  I64 ch,sc;
  while (ScanKey(&ch,&sc))
    if (ch==CH_ESC || ch==CH_SHIFT_ESC)
      quit=TRUE;
}

U0 ConfigmacsGear()
{
  F64 t0,t,last,dt,p;

  BuildGear;
  InitStars;
  SettingsPush;
  AutoComplete;
  WinMax;
  WinBorder;
  DocClear;
  DocCursor;
  Fs->draw_it=&DrawIt;
  t0=tS;
  last=0;
  while (!quit) {
    t=tS-t0;
    dt=t-last;
    last=t;
    if (dt>0.1) dt=0.1;
    MoveStars(dt);
    if (exploding) {
      MoveShards(dt);
      // The bang: noise that falls in pitch as it dies away.
      p=(tS-boom_t0)/BOOM_T;
      if (p<0.8)
        Snd(4+RandU16%(1+ToI64(40*(1-p))));
      else
        Snd;
      if (p>=1.0)
        NewGear;
    } else {
      MoveGear(t,dt);
      if (Clicked) {
        Explode;
        Snd(40);
      }
    }
    ReadKeys;
    Sleep(10);
  }
  Fs->draw_it=NULL;
  Snd;
  SettingsPop;
}

ConfigmacsGear;
