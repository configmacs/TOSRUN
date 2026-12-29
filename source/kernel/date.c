/* date.c --- TempleOS dates (Kernel/KDate.HC).  A CDate is an I64 whose
 * high half is the day number since AD 0 and whose low half is the
 * fraction of the day (2^32 per day). */
#include "../tosrun.h"
#include "kernel.h"
#include <time.h>
#include <sys/time.h>

U16 mon_start_days1[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
U16 mon_start_days2[12] = {0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335};

#define CDT_DATE(c) ((I32)((U64)(c) >> 32))
#define CDT_TIME(c) ((U32)(c))
#define CDT_MAKE(d, t) ((I64)(((U64)(U32)(I32)(d) << 32) | (U32)(t)))

I64 YearStartDate(I64 year) {
  I64 y1 = year - 1, yd4000 = y1 / 4000, yd400 = y1 / 400, yd100 = y1 / 100, yd4 = y1 >> 2;      /* HolyC divides by 4 with a shift */
  return year * 365 + yd4 - yd100 + yd400 - yd4000;
}

/* What Struct2Date() reads for mon_start_days1[mon-1] and [mon-1] of
 * mon_start_days2 on TempleOS, for every U8 mon: the U16s of its kernel
 * (0000Kernel.BIN.C) from just before mon_start_days1 on.  Month 0 reads
 * index -1, the 0 before mon_start_days1, or 334, the last entry of
 * mon_start_days1, which mon_start_days2 follows; months past 12 read on
 * into mon_start_days2 and YearStartDate()'s code.  LastDayOfMon() of a
 * December makes month 0 of the next year: when that year is a leap year,
 * it gives November 29th of it (without the patch "december"). */
static const U16 kdate_mem[268] = {
    0x0000, 0x0000, 0x001F, 0x003B, 0x005A, 0x0078, 0x0097, 0x00B5, 0x00D4, 0x00F3, 0x0111, 0x0130,
    0x014E, 0x0000, 0x001F, 0x003C, 0x005B, 0x0079, 0x0098, 0x00B6, 0x00D5, 0x00F4, 0x0112, 0x0131,
    0x014F, 0x4855, 0xEC8B, 0x8348, 0x28EC, 0x5756, 0x5249, 0x5349, 0x5649, 0x5749, 0x8B4C, 0x1075,
    0x8D49, 0xFF76, 0xA0B9, 0x000F, 0x4800, 0xC68B, 0x9948, 0xF748, 0x4CF9, 0xF88B, 0x90B9, 0x0001,
    0x4800, 0xC68B, 0x9948, 0xF748, 0x4CF9, 0xD88B, 0xC933, 0x64B1, 0x8B48, 0x48C6, 0x4899, 0xF9F7,
    0x8B48, 0x4CF8, 0xD68B, 0xC149, 0x02FA, 0x8B4D, 0x4DC6, 0xC069, 0x016D, 0x0000, 0x034D, 0x49C2,
    0xC08B, 0x2B48, 0x4CC7, 0xC08B, 0x034D, 0x49C3, 0xC08B, 0x2B49, 0x49C7, 0x495F, 0x495E, 0x495B,
    0x5F5A, 0xC95E, 0x08C2, 0x0000, 0x0000, 0x4855, 0xEC8B, 0x8348, 0x18EC, 0x5756, 0x5249, 0x8B48,
    0x1075, 0x6348, 0x085E, 0x5348, 0x65E8, 0xFFFF, 0x48FF, 0xF88B, 0x6348, 0x0846, 0xFF48, 0x50C0,
    0x55E8, 0xFFFF, 0x4CFF, 0xD08B, 0x2B48, 0x4CC7, 0xC08B, 0x8149, 0x6DF8, 0x0001, 0x7500, 0x4824,
    0xB4B8, 0x00A0, 0x0000, 0x0000, 0x4C00, 0xC88B, 0x0F48, 0x46B6, 0x4807, 0xC8FF, 0xD148, 0x49E0,
    0xC103, 0x0F48, 0x00B7, 0x0148, 0xEBC7, 0x4822, 0xCCB8, 0x00A0, 0x0000, 0x0000, 0x4C00, 0xC88B,
    0x0F48, 0x46B6, 0x4807, 0xC8FF, 0xD148, 0x49E0, 0xC103, 0x0F48, 0x00B7, 0x0148, 0x48C7, 0xB60F,
    0x064E, 0x8B48, 0x48C7, 0xC103, 0x4589, 0xFFFC, 0xFC4D, 0x0F48, 0x46B6, 0x4804, 0xC06B, 0x483C,
    0xB60F, 0x034E, 0x0348, 0x48C1, 0xC06B, 0x483C, 0xB60F, 0x024E, 0x0348, 0x48C1, 0xC06B, 0x4864,
    0xB60F, 0x014E, 0x0348, 0x48C1, 0xC06B, 0x4864, 0xB60F, 0x480E, 0xC103, 0x8B4C, 0x49C0, 0xE0C1,
    0xB915, 0x6FF3, 0x0006, 0x8B49, 0x48C0, 0x4899, 0xF9F7, 0x4589, 0x48F8, 0x458B, 0x49F8, 0x5F5A,
    0xC95E, 0x08C2, 0x0D00, 0x0001, 0x0000, 0x4855, 0xEC8B, 0x4856, 0x758B, 0x4810, 0xFE83, 0x7C00,
    0x3311, 0xB1C9, 0x4807, 0xC68B, 0x9948, 0xF748, 0x48F9, 0xC28B, 0x23EB, 0xC033, 0x06B0, 0x2B48,
    0x4CC6, 0xC08B, 0xC933, 0x07B1, 0x8B49, 0x48C0, 0x4899, 0xF9F7, 0x8B48, 0x33C2, 0xB1C9, 0x4806,
    0xC82B, 0x8B48, 0x5EC1, 0xC25D, 0x0008, 0x4855, 0xEC8B, 0x8348, 0x18EC, 0x5756, 0x5249, 0x8B48,
    0x1075, 0x6348, 0x1C7D, 0xE857, 0xFF9E, 0xFFFF, 0x4688, 0x4C05, 0x478D, 0x4D01, 0xC069, 0x86A0,
    0x0001, 0xC1B9, 0x2D50, 0x4902,
};

I64 Struct2Date(CDateStruct *ds) {
  I64 i1 = YearStartDate(ds->year), i2 = YearStartDate(ds->year + 1);
  I64 idx = ds->mon - 1;                /* -1..254 */
  if (i2 - i1 == 365)
    i1 += kdate_mem[1 + idx];           /* mon_start_days1[mon-1] */
  else
    i1 += kdate_mem[1 + 12 + idx];      /* mon_start_days2[mon-1] */
  I64 date = i1 + ds->day_of_mon - 1;
  U64 t = (U64)(ds->sec10000 + 100 * (ds->sec100 + 100 * (ds->sec + 60 * (ds->min + 60 * (U64)ds->hour))));
  U64 time = (t << 21) / (15 * 15 * 3 * 625);
  return CDT_MAKE(date, time);
}

I64 DayOfWeek(I64 i) {
  i += CDATE_BASE_DAY_OF_WEEK;
  if (i >= 0) return i % 7;
  return 6 - (6 - i) % 7;
}

void Date2Struct(CDateStruct *ds, I64 cdt) {
  I64 i, k, date = CDT_DATE(cdt);
  ds->day_of_week = DayOfWeek(date);
  ds->year = (I32)((date + 1) * 100000 / CDATE_YEAR_DAYS_INT);
  i = YearStartDate(ds->year);
  while (i > date) {
    ds->year--;
    i = YearStartDate(ds->year);
  }
  date -= i;
  k = 0;
  if (YearStartDate(ds->year + 1) - i == 365) {
    while (k < 11 && date >= mon_start_days1[k + 1]) k++;
    date -= mon_start_days1[k];
  } else {
    while (k < 11 && date >= mon_start_days2[k + 1]) k++;
    date -= mon_start_days2[k];
  }
  ds->mon = k + 1;
  ds->day_of_mon = date + 1;
  U64 kk = ((625ULL * 15 * 15 * 3 * CDT_TIME(cdt)) >> 21) + 1;
  ds->sec10000 = kk % 100; kk /= 100;
  ds->sec100 = kk % 100; kk /= 100;
  ds->sec = kk % 60; kk /= 60;
  ds->min = kk % 60; kk /= 60;
  ds->hour = kk;
}

I64 FirstDayOfMon(I64 i) {
  CDateStruct ds;
  Date2Struct(&ds, CDT_MAKE(i, 0));
  ds.day_of_mon = 1;
  return CDT_DATE(Struct2Date(&ds));
}

I64 LastDayOfMon(I64 i) {
  CDateStruct ds;
  Date2Struct(&ds, CDT_MAKE(i, 0));
  ds.mon++;
  if (ds.mon == 13) {
    ds.mon = tosrun_fix[FIX_DECEMBER];  /* January is 1 */
    ds.year++;
  }
  ds.day_of_mon = 1;
  return CDT_DATE(Struct2Date(&ds)) - 1;
}

I64 FirstDayOfYear(I64 i) {
  CDateStruct ds;
  Date2Struct(&ds, CDT_MAKE(i, 0));
  ds.day_of_mon = 1;
  ds.mon = 1;
  return CDT_DATE(Struct2Date(&ds));
}

I64 LastDayOfYear(I64 i) {
  CDateStruct ds;
  Date2Struct(&ds, CDT_MAKE(i, 0));
  ds.day_of_mon = 1;
  ds.mon = 1;
  ds.year++;
  return CDT_DATE(Struct2Date(&ds)) - 1;
}

I64 Bcd2Bin(U64 b) {
  I64 res = 0;
  for (int i = 0; i < 16; i++) {
    res = res * 10 + (b >> 60);
    b <<= 4;
  }
  return res;
}

void NowDateTimeStruct(CDateStruct *ds) {
  struct timeval tv;
  struct tm tm;
  gettimeofday(&tv, NULL);
  time_t t = tv.tv_sec;
  localtime_r(&t, &tm);
  memset(ds, 0, sizeof(*ds));
  ds->sec10000 = (tv.tv_usec / 100) % 100;
  ds->sec100 = tv.tv_usec / 10000;
  ds->sec = tm.tm_sec > 59 ? 59 : tm.tm_sec;
  ds->min = tm.tm_min;
  ds->hour = tm.tm_hour;
  ds->day_of_week = tm.tm_wday;
  ds->day_of_mon = tm.tm_mday;
  ds->mon = tm.tm_mon + 1;
  ds->year = tm.tm_year + 1900;
}

I64 Now(void) {
  CDateStruct ds;
  NowDateTimeStruct(&ds);
  return Struct2Date(&ds);
}

/* CDate for a Unix time (used for host file dates) */
I64 unix2cdate(I64 secs, I64 nsec) {
  struct tm tm;
  time_t t = secs;
  localtime_r(&t, &tm);
  CDateStruct ds;
  memset(&ds, 0, sizeof ds);
  ds.sec10000 = (nsec / 100000) % 100;
  ds.sec100 = nsec / 10000000;
  ds.sec = tm.tm_sec > 59 ? 59 : tm.tm_sec;
  ds.min = tm.tm_min;
  ds.hour = tm.tm_hour;
  ds.day_of_mon = tm.tm_mday;
  ds.mon = tm.tm_mon + 1;
  ds.year = tm.tm_year + 1900;
  return Struct2Date(&ds);
}

I64 cdate2unix(I64 cdt) {
  CDateStruct ds;
  Date2Struct(&ds, cdt);
  struct tm tm = {0};
  tm.tm_sec = ds.sec;
  tm.tm_min = ds.min;
  tm.tm_hour = ds.hour;
  tm.tm_mday = ds.day_of_mon;
  tm.tm_mon = ds.mon - 1;
  tm.tm_year = ds.year - 1900;
  tm.tm_isdst = -1;
  return mktime(&tm);
}
