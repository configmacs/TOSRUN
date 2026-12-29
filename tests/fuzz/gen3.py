"""gen2.py's programs with what it leaves out: exceptions, lock, typecasts of
arrays, -0.0, side effects in arguments and indexes."""
import os
from gen2 import Gen as Gen2, SIZE, INTS

# lock, reading and writing another type, -0.0, index, argument, target; TOSRUN_KINDS=03 are two of them
KINDS=[int(c) for c in os.environ.get('TOSRUN_KINDS','0123456')]

class Gen(Gen2):
  def make(s):
    s.first=True
    return super().make()
  def fun(s,i,last=False):
    if s.first: s.first=False; s.throwers()
    super().fun(i,last)
  def throwers(s):
    """functions that throw and catch.  Their variables are in memory: TempleOS
    doesn't put registers back for a catch."""
    r=s.r; k=s.k; L=s.out; c=[r.randrange(1,8) for i in range(6)]
    L.append("""U0 %s_T1(I64 noreg n)
{
  if (n&%d) throw('ab%d');
  if (n&%d) throw(%d,TRUE);
}
I64 %s_T2(I64 noreg n)
{
  I64 noreg s=%d,noreg i;
  F64 noreg f=0.5;
  for (i=0;i<3;i++) {
    try {
      s=s*3+i;
      %s_T1(n+i);
      f+=1.5;
      s+=%d;
    } catch {
      s=s*7+TExcept&0xFFFF;
      f-=0.25;
      TCaught;
    }
  }
  return s*16+f*4;
}
I32 %s_T3(I64 noreg n,U8 noreg m)
{
  I64 noreg s=0;
  try {
    try {
      s+=%s_T2(m);
      %s_T1(n);
      s++;
    } catch {
      s+=%d;
      if (n&%d) TCaught;
    }
    s*=5;
  } catch {
    s^=TExcept;
    TCaught;
  }
  return s;
}"""%(k,c[0],c[1],c[1]|8,c[2]*77,k,c[3],k,c[4],k,k,k,c[5],r.choice([1,2,4])))
    s.funs+=[(k+'_T2','I64',['I64'],[None]),(k+'_T3','I32',['I64','U8'],[None,None])]
  def snip(s,ind):
    r=s.r; L=s.out
    if r.random()<.45: return super().snip(ind)
    k=r.choice(KINDS)
    n,t,_=r.choice([a for a in s.arrs if a[2]==1])
    if k==0:
      v,t=r.choice([x for x in s.loc+s.gi if x[0] not in s.regs] or s.gi)
      L.append('%slock %s%s;'%(ind,v,r.choice(['++','--','+=%d'%r.randrange(99),'-=%d'%r.randrange(99),'|=%d'%r.randrange(99),'&=%d'%r.randrange(99)])))     # (lock v+=w faults there: LOCK MOV)
    elif k==1:
      c=r.choice(INTS); m=8*SIZE[t]//SIZE[c]
      L.append('%sr=r*3+(&%s[0])(%s *)[%s];'%(ind,n,c,r.randrange(m) if r.random()<.5 else '%s&%d'%(s.ix(),m-1)))
    elif k==2:
      c=r.choice(INTS); m=8*SIZE[t]//SIZE[c]
      L.append('%s(&%s[0])(%s *)[%s]%s%s;'%(ind,n,c,r.randrange(m) if r.random()<.5 else '%s&%d'%(s.ix(),m-1),r.choice(['=','+=','^=']),r.randrange(200)))
    elif k==3 and s.locf:
      f=r.choice(s.locf); z=r.choice(['-0.0','0.0','(-0.0)'])
      L.append('%s%s=%s;'%(ind,f,r.choice(['0.0','-0.0','-%s'%f])))
      L.append('%sif (%s%s%s) r+=%d; else r^=%d;'%(ind,f,r.choice(['==','!=','<','>','<=','>=']),z,r.randrange(99),r.randrange(99)))
      L.append('%sr=r*2+(%s%s%s); if (%s) r+=3; if (!%s) r+=5;'%(ind,f,r.choice(['==','<','>=']),z,f,f))
    elif k==4:
      L.append('%sx=%d; r=r*3+%s[%s&7]; r+=x;'%(ind,r.randrange(9),n,r.choice(['x++','++x','x--','(x+=3)','(x*=5)'])))
    elif k==5:
      f=r.choice(s.funs[:2]) if r.random()<.5 else r.choice(s.funs)
      ps=['I64']*3 if f[2]=='...' else f[2]
      if ps:
        a=[s.fconst() if p=='F64' else s.const() for p in ps]; j=r.randrange(len(ps))
        a[j]=r.choice(['x++','--x','x+=2','%s[x++&7]'%n,'x=%d'%r.randrange(50)])
        c='%s(%s)'%(f[0],','.join(a)); q=r.randrange(9)     # (r*3+ToI64(call) there: r*3 is in R9, which the call changes)
        if f[1]!='F64': L.append('%sx=%d; r=r*3+%s; r=r*3+x;'%(ind,q,c))
        elif s.locf: L.append('%sx=%d; %s=%s; r=r*3+x;'%(ind,q,s.locf[-1],c))
    else:
      L.append('%sx=%d; %s[x++&7]%s%s; r=r*3+x;'%(ind,r.randrange(9),n,r.choice(['=','+=','-=','^=']),r.randrange(300)))
