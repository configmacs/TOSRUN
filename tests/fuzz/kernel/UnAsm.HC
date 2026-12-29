U0 (*tui)(U8 *buf,U8 **_rip,I64 seg_size,I64 *_jmp_dst,Bool just_ins)=&Ui;
#include "::/Dif/Orc"
if (!uasm.table_64_entries) UAsmHashLoad;
"%d forms, %d in 64-bit code\n",uasm.table_16_32_entries,uasm.table_64_entries;
U0 TUi(I64 n) {
  I64 i,k,j1,j2,seg; U8 a[4096],*b,*r1,*r2,x[2048],y[2048];
  b=a+1024;
  for (k=0;k<n;k++) {
    for (i=0;i<32;i++) b[i]=R;
    if (RN(2)) {i=0; if (!RN(4)) b[i++]=0x66; if (!RN(8)) b[i++]=0x67; if (!RN(8)) b[i++]=LstMatch("a","a\0")+0x2E; if (RN(2)) b[i++]=0x40+RN(16); if (!RN(3)) b[i++]=0x0F;}
    switch (RN(6)) {case 0: seg=32; break; case 1: seg=16; break; default: seg=64;}
    if (seg==16 && !RN(2)) seg=64;
    r1=r2=b; j1=j2=0; MemSet(x,0,64); MemSet(y,0,64); i=RN(3)==0;
    (*tui)(x,&r1,seg,&j1,i); Ui(y,&r2,seg,&j2,i);
    all_num++;
    if ((StrCmp(x,y) || r1!=r2 || j1!=j2) && Bad("Ui")) {
      "seg %d ",seg; for (i=0;i<16;i++) "%02X ",b[i]; "\n  %d %X %Q\n  %d %X %Q\n",r1-b,j1,x,r2-b,j2,y;
    }
  }
}
lim_left=25; RSeed(5); TUi(3000); Sum;
