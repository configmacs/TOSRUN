//test: jobs on 4 CPUs
//args: --cpus 4
//expect-re: job  0 ran on CPU  0, sum 350000000
//expect-re: job  3 ran on CPU  3, sum 350000000
//expect: 4 CPUs:
// One job per CPU, like Demo/MultiCore: each sums a range and reports
// the CPU it ran on.
I64 Work(I64 n)
{
  I64 i,s=0;
  for (i=0;i<n;i++)
    s+=i&7;
  return Gs->num<<32|s&0xFFFFFFFF;
}

CJob *jobs[128];
I64 i,r,cnt=mp_cnt,n=400000000/mp_cnt;
F64 t0=tS;
for (i=0;i<cnt;i++)
  jobs[i]=JobQue(&Work,n,i,0);
for (i=0;i<cnt;i++) {
  r=JobResGet(jobs[i]);
  "job %2d ran on CPU %2d, sum %d\n",i,r>>32,r&0xFFFFFFFF;
}
"%d CPUs: %8.3fs\n",cnt,tS-t0;
