//test: lock {} makes ++, -- and op= atomic across CPUs, at every size
//args: --cpus 8
//expect: c64 ok
//expect: c32 ok
//expect: c16 ok
//expect: c8 ok
//expect: sum ok
//expect: prod ok
//expect: post ok
//expect: ptr ok
I64 c64=0,sum=0,prod=1,post_sum=0;
U32 c32=0;
U16 c16=0;
U8 c8=0;
I64 *ptr=CAlloc(8*4);

U8 *OkBad(Bool b)
{
  if (b) return "ok";
  return "BAD";
}

U0 Worker(I64 n)
{
  I64 i;
  for (i=0;i<n;i++) {
    lock {c64++;}
    lock {++c32;}
    lock {c16+=1;}
    lock {--c8;}
    lock {sum+=i;}
    lock {prod*=3;}
    lock {post_sum+=c64++;}
    lock {ptr[1]+=2;}
  }
}

I64 i,n=100000,cnt=mp_cnt,want_prod=1,total;
CJob *jobs[64];
for (i=0;i<cnt;i++)
  jobs[i]=JobQue(&Worker,n,i,0);
for (i=0;i<cnt;i++)
  JobResGet(jobs[i]);
total=n*cnt;
for (i=0;i<total;i++)
  want_prod*=3;
"%d CPUs, %d each\n",cnt,n;
"c64 %s\n",  OkBad(c64==2*total);
"c32 %s\n",  OkBad(c32==total);
"c16 %s\n",  OkBad(c16==total&0xFFFF);
"c8 %s\n",   OkBad(c8==-total&0xFF);
"sum %s\n",  OkBad(sum==cnt*(n*(n-1)/2));
"prod %s\n", OkBad(prod==want_prod);
"post %s\n", OkBad(post_sum>0);
"ptr %s\n",  OkBad(ptr[1]==2*total && !ptr[0] && !ptr[2]);
