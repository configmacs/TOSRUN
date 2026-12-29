#include "::/Dif/Common"
#include "::/Dif/TextPart"
//The text functions of the screen: TOSRUN's in C, TempleOS's in asm
#define CELLS (TEXT_ROWS*TEXT_COLS)
U0 T(I64 n) {
  CTask *t=CAlloc(sizeof(CTask)); U32 *real=gr.text_base,*a=MAlloc(CELLS*4),*b=MAlloc(CELLS*4),at[400]; U8 s[400];
  I64 k,i,f,x,y,len,d,r1,r2;
  Fs->win_inhibit=WIG_USER_TASK_DFT;
  for (k=0;k<n;k++) {
    if (!(k&15)) {
      t->win_left=RN(110)-15; t->win_right=t->win_left+RN(100)-3; t->win_top=RN(80)-10; t->win_bottom=t->win_top+RN(70)-3;
      t->scroll_x=RN(400)-200; t->scroll_y=RN(400)-200; if (RN(2)) t->scroll_x=t->scroll_y=0;
      if (RN(2)) {t->win_left=RN(80); t->win_right=t->win_left+RN(80-t->win_left); t->win_top=RN(60); t->win_bottom=t->win_top+RN(60-t->win_top);}
      BEqu(&t->display_flags,DISPLAYf_NO_BORDER,RN(2));
    }
    for (i=0;i<CELLS;i++) a[i]=0; for (i=0;i<40;i++) a[RN(CELLS)]=R; MemCpy(b,a,CELLS*4);
    for (i=0;i<400;i++) {at[i]=R; s[i]=R;}
    f=RN(4); x=RN(160)-60; y=RN(120)-40; len=RN(200)-10; d=R64; if (!RN(20)) {x=RAny; y=RAny;}
    CLI; MemCpy(real,a,CELLS*4);
    switch (f) {
      case 0: i=RN(3); r1=TextChar(t,i,x,y,d); break;
      case 1: r1=TextLenStr(t,x,y,len,d,s); break;
      case 2: r1=TextLenAttrStr(t,x,y,len,at); break;
      case 3: r1=TextLenAttr(t,x,y,len,d); break;
    }
    MemCpy(a,real,CELLS*4); MemCpy(real,b,CELLS*4);
    switch (f) {
      case 0: r2=O_TextChar(t,i,x,y,d); break;
      case 1: r2=O_TextLenStr(t,x,y,len,d,s); break;
      case 2: r2=O_TextLenAttrStr(t,x,y,len,at); break;
      case 3: r2=O_TextLenAttr(t,x,y,len,d); break;
    }
    MemCpy(b,real,CELLS*4); STI;
    all_num++;
    if (r1!=r2) {if (Bad("result")) "%d: %d instead of %d; win %d-%d,%d-%d at %d,%d len %d\n",f,r1,r2,t->win_left,t->win_right,t->win_top,t->win_bottom,x,y,len;}
    else for (i=0;i<CELLS;i++) if (a[i]!=b[i]) {if (Bad("cells")) "%d: cell %d,%d: %X instead of %X; win %d-%d,%d-%d at %d,%d len %d\n",f,i%TEXT_COLS,i/TEXT_COLS,a[i],b[i],t->win_left,t->win_right,t->win_top,t->win_bottom,x,y,len; break;}
  }
}
lim_left=10; RSeed(5); T(60000); Sum;
