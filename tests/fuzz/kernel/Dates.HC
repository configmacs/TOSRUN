#include "::/Dif/Common"
extern I64 O_YearStartDate(I64 year);
extern CDate O_Struct2Date(CDateStruct *_ds);
extern I64 O_DayOfWeek(I64 i);
extern U0 O_Date2Struct(CDateStruct *_ds,CDate cdt);
extern I64 O_FirstDayOfMon(I64 i);
extern I64 O_LastDayOfMon(I64 i);
extern I64 O_FirstDayOfYear(I64 i);
extern I64 O_LastDayOfYear(I64 i);
extern I64 O_Bcd2Bin(U64 b);
extern I64 Bcd2Bin(U64 b);
U0 TstDate() {
  I64 i,k,a,b;
  CDateStruct d1,d2;
  CDate c1,c2;
  Part("Date");
  for (k=0;k<200000;k++) {
    i=RAny; if (RN(3)) i=i(I32);
    all_num++;
    a=YearStartDate(i); b=O_YearStartDate(i);
    if (a!=b && Bad("YearStartDate")) "%d: %d instead of %d\n",i,a,b;
    a=DayOfWeek(i); b=O_DayOfWeek(i);
    if (a!=b && Bad("DayOfWeek")) "%d: %d instead of %d\n",i,a,b;
    a=Bcd2Bin(i); b=O_Bcd2Bin(i);
    if (a!=b && Bad("Bcd2Bin")) "%X: %d instead of %d\n",i,a,b;
    if (RN(4)) i%=800000;
    i=i(I32);
    if (i>-2000000000 && i<2000000000) {
      a=FirstDayOfMon(i); b=O_FirstDayOfMon(i);
      if (a!=b && Bad("FirstDayOfMon")) "%d: %d instead of %d\n",i,a,b;
      a=LastDayOfMon(i); b=O_LastDayOfMon(i);
      c1=0; c1.date=i; Date2Struct(&d1,c1); if (a!=b && d1.mon!=12 && Bad("LastDayOfMon")) "%d: %d instead of %d\n",i,a,b;
      a=FirstDayOfYear(i); b=O_FirstDayOfYear(i);
      if (a!=b && Bad("FirstDayOfYear")) "%d: %d instead of %d\n",i,a,b;
      a=LastDayOfYear(i); b=O_LastDayOfYear(i);
      if (a!=b && Bad("LastDayOfYear")) "%d: %d instead of %d\n",i,a,b;
      c1.date=i; c1.time=R64;
      MemSet(&d1,0,sizeof(CDateStruct)); MemSet(&d2,0,sizeof(CDateStruct));
      Date2Struct(&d1,c1); O_Date2Struct(&d2,c1);
      if (MemCmp(&d1,&d2,sizeof(CDateStruct)) && Bad("Date2Struct")) "%X\n",c1;
      if (RN(2)) {d1.sec10000=RN(256); d1.sec100=RN(256); d1.sec=RN(70); d1.min=RN(70); d1.hour=RN(30); d1.day_of_mon=RN(40); d1.mon=RN(12)+1;}
      c1=Struct2Date(&d1); c2=O_Struct2Date(&d1);
      if (c1!=c2 && Bad("Struct2Date")) "%X instead of %X\n",c1,c2;
    }
  }
}
#define mon_start_days1 O_mon_start_days1
#define mon_start_days2 O_mon_start_days2
#define YearStartDate O_YearStartDate
#define Struct2Date O_Struct2Date
#define DayOfWeek O_DayOfWeek
#define Date2Struct O_Date2Struct
#define FirstDayOfMon O_FirstDayOfMon
#define LastDayOfMon O_LastDayOfMon
#define FirstDayOfYear O_FirstDayOfYear
#define LastDayOfYear O_LastDayOfYear
#define Bcd2Bin O_Bcd2Bin
#define NowDateTimeStruct O_NowDateTimeStruct
#define Now O_Now
#include "::/Kernel/KDate"
TstDate;
Sum;
