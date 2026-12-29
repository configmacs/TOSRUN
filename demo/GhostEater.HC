// Ghost Eater
// Eat every wafer, dodge the ghosts, and drink holy water to turn the
// tables. Arrow keys or W A S D to move. ESC to quit.

#define TILE   24      // the size of one square of the maze, in pixels
#define COLS   19      // squares across
#define ROWS   13      // squares down
#define LEFT   92      // pixel position of the maze's left edge
#define TOP    70      // pixel position of the maze's top edge

#define GHOSTS 4       // how many ghosts

U8 *maze_start[ROWS]={
"###################",
"#........#........#",
"#o##.###.#.###.##o#",
"#.................#",
"#.##.#.#####.#.##.#",
"#....#...#...#....#",
"####.###.#.###.####",
"#....#.......#....#",
"#.##.#.#####.#.##.#",
"#.................#",
"#o##.###.#.###.##o#",
"#........#........#",
"###################"};

U8 maze[ROWS][COLS+1];     // the maze as it is right now

class Mover
{
  I64 x,y;     // which square it is on
  I64 dx,dy;   // which way it is heading
};

Mover eater;
I64 want_dx=0,want_dy=0;   // the direction the player asked for
Bool quit=FALSE;

I64 score=0;
I64 wafers_left=0;

Mover ghost[GHOSTS];
I64 ghost_colors[GHOSTS]={RED,LTPURPLE,LTGREEN,BROWN};
I64 ghost_x0[GHOSTS]={1,17,1,17};   // the ghosts start in the four corners
I64 ghost_y0[GHOSTS]={1,1,11,11};
I64 lives=3;
I64 dir_x[4]={1,-1,0,0};   // the four directions: right, left, down, up
I64 dir_y[4]={0,0,1,-1};

I64 level=1;
F64 power_end=0;           // when the holy water wears off
U8 *banner=NULL;           // a message to show in the middle of the screen

F64 sound_end=0;           // when to switch the speaker off

I64 best=0;
U8 *score_file="~/GhostEater.TXT";

U0 NewMaze()
{
  I64 r,c;
  wafers_left=0;
  for (r=0;r<ROWS;r++) {
    StrCpy(maze[r],maze_start[r]);
    for (c=0;c<COLS;c++)
      if (maze[r][c]=='.' || maze[r][c]=='o')
        wafers_left++;
  }
}

Bool IsWall(I64 x,I64 y)
{
  return maze[y][x]=='#';
}

Bool Scared()
{ // TRUE while the holy water is working
  return power_end>tS;
}

U0 PlaceEater()
{
  eater.x=9;
  eater.y=9;
  eater.dx=0;
  eater.dy=0;
  want_dx=0;
  want_dy=0;
}

U0 PlaceGhost(I64 i)
{
  ghost[i].x=ghost_x0[i];
  ghost[i].y=ghost_y0[i];
  ghost[i].dx=0;
  ghost[i].dy=0;
}

U0 Blip(I64 ona,F64 seconds=0.1)
{
  Snd(ona);
  sound_end=tS+seconds;
}

U0 CheckSound()
{
  if (sound_end && tS>sound_end) {
    Snd;
    sound_end=0;
  }
}

U0 AddScore(I64 points)
{
  score+=points;
  if (score>best)
    best=score;
}

U0 DrawMaze(CDC *dc)
{
  I64 r,c,px,py;
  for (r=0;r<ROWS;r++)
    for (c=0;c<COLS;c++) {
      px=LEFT+c*TILE;
      py=TOP+r*TILE;
      switch (maze[r][c]) {
        case '#':
          dc->color=BLUE;
          GrRect(dc,px+1,py+1,TILE-2,TILE-2);
          break;
        case '.':
          dc->color=WHITE;
          GrRect(dc,px+11,py+11,3,3);
          break;
        case 'o':
          dc->color=LTCYAN;
          GrFillCircle(dc,px+12,py+12,0,10);
          break;
      }
    }
}

U0 DrawEater(CDC *dc)
{
  I64 px=LEFT+eater.x*TILE,py=TOP+eater.y*TILE;
  I64 fx=eater.dx,fy=eater.dy;
  dc->color=YELLOW;
  GrFillCircle(dc,px+12,py+12,0,22);
  if (!fx && !fy)
    fx=1;                           // stand still, facing right
  if (ToI64(tS*8)&1) {              // every other eighth of a second: mouth open
    dc->color=BLACK;
    if (fx)
      GrRect(dc,px+12-(fx<0)*10,py+10,10,4);
    else
      GrRect(dc,px+10,py+12-(fy<0)*10,4,10);
  }
}

U0 DrawGhost(CDC *dc,Mover *g,I64 color)
{
  I64 px=LEFT+g->x*TILE,py=TOP+g->y*TILE;
  dc->color=color;
  GrFillCircle(dc,px+12,py+10,0,18);   // the head
  GrRect(dc,px+3,py+10,19,10);         // the body
  dc->color=WHITE;
  GrRect(dc,px+6,py+7,4,5);            // the eyes
  GrRect(dc,px+14,py+7,4,5);
  dc->color=BLACK;
  GrRect(dc,px+7+g->dx,py+9+g->dy,2,2);   // the pupils look where it is going
  GrRect(dc,px+15+g->dx,py+9+g->dy,2,2);
}

U0 DrawGhosts(CDC *dc)
{
  I64 i,color;
  for (i=0;i<GHOSTS;i++) {
    color=ghost_colors[i];
    if (Scared()) {
      if (power_end-tS<2.0 && (ToI64(tS*6)&1))
        color=WHITE;                // blink: the holy water is running out
      else
        color=LTBLUE;
    }
    DrawGhost(dc,&ghost[i],color);
  }
}

U0 DrawStatus(CDC *dc)
{
  dc->color=WHITE;
  GrPrint(dc,LEFT,20,"Score: %d",score);
  GrPrint(dc,LEFT+200,20,"Lives: %d",lives);
  GrPrint(dc,LEFT+340,20,"Level: %d",level);
  GrPrint(dc,LEFT,40,"Best: %d",best);
  if (banner) {
    dc->color=YELLOW;
    GrPrint(dc,LEFT+228-StrLen(banner)*4,TOP+TILE*13+16,"%s",banner);
  }
}

U0 DrawIt(CTask *,CDC *dc)
{
  DCFill(dc,BLACK);
  DrawMaze(dc);
  DrawEater(dc);
  DrawGhosts(dc);
  DrawStatus(dc);
}

U0 ReadKeys()
{
  I64 ch,sc;
  while (ScanKey(&ch,&sc)) {
    switch (ch) {
      case CH_ESC:
      case CH_SHIFT_ESC:
        quit=TRUE;
        break;
      case 'a': want_dx=-1; want_dy=0;  break;
      case 'd': want_dx=1;  want_dy=0;  break;
      case 'w': want_dx=0;  want_dy=-1; break;
      case 's': want_dx=0;  want_dy=1;  break;
      case 0:
        switch (sc.u8[0]) {
          case SC_CURSOR_LEFT:  want_dx=-1; want_dy=0;  break;
          case SC_CURSOR_RIGHT: want_dx=1;  want_dy=0;  break;
          case SC_CURSOR_UP:    want_dx=0;  want_dy=-1; break;
          case SC_CURSOR_DOWN:  want_dx=0;  want_dy=1;  break;
        }
        break;
    }
  }
}

U0 MoveEater()
{
  // First, try to turn the way the player asked.
  if (want_dx || want_dy)
    if (!IsWall(eater.x+want_dx,eater.y+want_dy)) {
      eater.dx=want_dx;
      eater.dy=want_dy;
    }
  // Then take a step, unless a wall is in the way.
  if (!IsWall(eater.x+eater.dx,eater.y+eater.dy)) {
    eater.x+=eater.dx;
    eater.y+=eater.dy;
  }
}

U0 EatTile()
{
  I64 c=maze[eater.y][eater.x];
  if (c=='.') {
    maze[eater.y][eater.x]=' ';
    AddScore(10);
    wafers_left--;
    Blip(40);
  } else if (c=='o') {
    maze[eater.y][eater.x]=' ';
    AddScore(50);
    wafers_left--;
    power_end=tS+8.0;       // eight seconds of holy water
    Blip(70,0.25);
  }
}

U0 MoveGhost(Mover *g)
{
  I64 options[4];
  I64 i,n=0,pick,d,d_best;

  // Which directions are open? A ghost never turns straight around,
  // unless it has nowhere else to go.
  for (i=0;i<4;i++)
    if (!IsWall(g->x+dir_x[i],g->y+dir_y[i]) &&
        !(dir_x[i]==-g->dx && dir_y[i]==-g->dy))
      options[n++]=i;
  if (!n) {
    g->dx=-g->dx;
    g->dy=-g->dy;
  } else {
    pick=options[RandU16%n];                  // usually: pick any open way
    if (RandU16%3==0) {                       // sometimes: chase the Eater
      d_best=I64_MAX;
      for (i=0;i<n;i++) {
        d=AbsI64(g->x+dir_x[options[i]]-eater.x)+
          AbsI64(g->y+dir_y[options[i]]-eater.y);
        if (d<d_best) {
          d_best=d;
          pick=options[i];
        }
      }
    }
    g->dx=dir_x[pick];
    g->dy=dir_y[pick];
  }
  g->x+=g->dx;
  g->y+=g->dy;
}

U0 MoveGhosts(I64 tick)
{
  I64 i;
  for (i=0;i<GHOSTS;i++)
    if ((!Scared() || tick%2) && RandU16%4)   // frightened ghosts are slower
      MoveGhost(&ghost[i]);
}

U0 CheckGhosts()
{
  I64 i;
  for (i=0;i<GHOSTS;i++)
    if (ghost[i].x==eater.x && ghost[i].y==eater.y) {
      if (Scared()) {
        AddScore(200);
        PlaceGhost(i);
        Blip(80,0.3);
      } else {
        lives--;
        Blip(10,0.5);
        Sleep(700);
        PlaceEater;
        for (i=0;i<GHOSTS;i++)
          PlaceGhost(i);
        power_end=0;
        return;
      }
    }
}

U0 Update(I64 tick)
{
  MoveEater;
  EatTile;
  CheckGhosts;
  MoveGhosts(tick);
  CheckGhosts;
}

U0 JingleStart()
{
  Play("4eC E G 5C E G hC");
}

U0 JingleDie()
{
  Play("4qG eF E D hC");
}

U0 JingleLevel()
{
  Play("4eC E G 5C 4G 5C E hG");
}

U0 LoadBest()
{
  U8 *text;
  best=0;
  if (FileFind(score_file)) {
    text=FileRead(score_file);
    best=Str2I64(text);
    Free(text);
  }
}

U0 SaveBest()
{
  U8 text[32];
  StrPrint(text,"%d",best);
  FileWrite(score_file,text,StrLen(text));
}

U0 PlayRound()
{
  I64 i,tick=0;
  F64 next_tick=tS;
  NewMaze;
  PlaceEater;
  for (i=0;i<GHOSTS;i++)
    PlaceGhost(i);
  power_end=0;
  banner="READY!";
  JingleStart;
  banner=NULL;
  while (lives>0 && wafers_left>0 && !quit) {
    ReadKeys;
    if (tS>=next_tick) {
      next_tick=tS+Max(0.07,0.17-0.015*level);   // faster each level
      tick++;
      Update(tick);
    }
    CheckSound;
    Sleep(10);
  }
  Snd;
}

U0 GhostEater()
{
  LoadBest;
  SettingsPush;
  AutoComplete;
  WinMax;
  WinBorder;
  DocClear;
  DocCursor;
  Fs->draw_it=&DrawIt;
  while (lives>0 && !quit) {
    PlayRound;
    if (lives>0 && !quit) {
      level++;
      AddScore(500);
      JingleLevel;
    }
  }
  banner="GAME OVER";
  JingleDie;
  Sleep(1500);
  SaveBest;
  Fs->draw_it=NULL;
  SettingsPop;
  "Game over!  Score: %d  Best: %d\n",score,best;
}

GhostEater;
