"""reduce(src): a shorter program on which both compilers still differ"""
import random,re,time
from concurrent.futures import ThreadPoolExecutor
from common import PARTS,both,same
kind=None
internal=False
def differ(r):
  if internal: return r[0] is not None and 'Internal' in r[0]
  if r[0] is None or r[1] is None or 'ERROR' in r[0]+r[1] or 'WARN' in r[0]: return False
  if ('exc=' in r[0],'exc=' in r[1])!=kind: return False
  return not same(r[0],r[1])
def initialised(L):
  """arrays and x are set before they are read"""
  t='\n'.join(L)
  for y in ('y0','y1'):
    if re.search(r'\b%s\b'%y,re.sub(r'(?m)^  \w+ (noreg )?(\*p\d=)?%s(\[4\])?;'%y,'',t)):
      for i in range(4):
        if '  %s[%d]='%(y,i) not in t: return False
  for g in re.findall(r'(?m)^\w+ (T\d+_g\d+);',t):
    if len(re.findall(r'\b%s\b'%g,t))>1 and not re.search(r'(?m)^  %s='%g,t): return False
  for f in t.split('\n}\n'):
    for g in re.findall(r'(?m)^  \w+ (\w+)\[8\];',f):
      if len(re.findall(r'\b%s\b'%g,f))>1 and '%s[i0]='%g not in f: return False
    m=re.search(r'(?m)^  F64 (\w[^=\n]*);$',f)
    for v in m[1].split(',') if m else ():
      m2=re.search(r'\b%s\b'%v.split('[')[0],f[m.end():])
      if m2 and not re.match(r'\n  \w+(\[0\])?=',f[m.end()+m2.start()-3:]): return False
  i=t.find(',x);')
  if i>=0 and '  x=' not in t[:i]: return False
  return True
def tests(cands,fn):
  good=[initialised(c) for c in cands]; all_c=cands; cands=[c for c,g in zip(cands,good) if g]
  if len(cands)<len(all_c):
    it=iter(tests(cands,fn) if cands else [])
    return [next(it) if g else False for g in good]
  k=[cands[i::PARTS] for i in range(PARTS)]
  with ThreadPoolExecutor(PARTS) as ex:
    res=list(ex.map(lambda i:both(['\n'.join(c)+'\n' for c in k[i]],fn,i+1,quit=40,rename=True)[0] if k[i] else [],range(PARTS)))
  return [differ(res[i%PARTS][i//PARTS]) for i in range(len(cands))]
def ind(l): return len(l)-len(l.lstrip())
def removals(L,a,b):
  """sets of lines: a statement, or what is around its insides"""
  out=[]
  for i in range(a,b):
    l=L[i].strip()
    if l.startswith('}'): continue
    if L[i]=='{': continue                         # a function's: only with its head, else its variables would be global
    if i+1<len(L) and L[i+1]=='{':
      j=i+2
      while L[j]!='}': j+=1
      out.append(set(range(i,j+1))); continue
    if l.endswith('{') and not l.startswith(('case','default')):
      j=i+1; mids=[]
      while not (ind(L[j])==ind(L[i]) and L[j].strip().startswith('}') and not L[j].strip().endswith('{')):
        if ind(L[j])==ind(L[i]) and L[j].strip()=='} else {': mids.append(j)
        j+=1
      out.append(set(range(i,j+1)))
      parts=[i]+mids+[j]
      for x,y in zip(parts,parts[1:]):
        if not any(m.strip().startswith(('case','default','break')) and ind(m)<=ind(L[i])+4 for m in L[x+1:y]): out.append(set(range(i,j+1))-set(range(x+1,y)))
      if mids: out.append(set(range(mids[0],j)))
    else: out.append({i})
  return out
def without(L,rm): return [l for i,l in enumerate(L) if i not in rm]
size=lambda c:sum(map(len,c))
def combine(L,hits,make,fn):
  """as many of the hits at once as possible"""
  hits=sorted(hits,key=lambda h:size(make(L,[h])))
  best=[hits[0]]; step=len(hits)
  tries=[hits[:k] for k in sorted({max(1,len(hits)*n//12) for n in range(1,13)})]
  ok=tests([make(L,t) for t in tries],fn)
  for t,o in zip(tries,ok):
    if o and size(make(L,t))<size(make(L,best)): best=t
  return make(L,best)
def reduce(src,fn,limit=25):
  global kind
  t0=time.time(); L=src.rstrip('\n').split('\n')
  r=both([src],fn,1,rename=True)[0][0]
  global internal
  internal='Internal' in r[0]
  kind=('exc=' in r[0],'exc=' in r[1])
  def bounds():
    a=next(i for i,l in enumerate(L) if l=='{')+1; b=len(L)-1
    while re.match(r'  (\w+ (noreg )?\w+\W.*;|[\w.]+(\[\d\])?=[^=].*;|\w+ noreg \*\w+=.*;)$',L[a]) and not re.match(r'  (r=|return)',L[a]): a+=1
    while not L[b].startswith('  return'): b-=1
    return a,b
  mk=lambda L,hs:without(L,set().union(*hs))
  while time.time()-t0<limit:
    a,b=bounds(); rm=removals(L,a,b)
    if len(rm)>400: rm=sorted(rm,key=lambda s:-len(s))[:400]
    ok=tests([without(L,r) for r in rm],fn); hits=[r for r,o in zip(rm,ok) if o]
    if not hits: break
    L=combine(L,hits,mk,fn)
  def exprs(L):
    a=next(i for i,l in enumerate(L) if l=='{')+1; b=next(i for i in range(len(L)-1,0,-1) if L[i].startswith('  return'))
    out=[]
    for i in range(a,b):
      l=L[i]; st=[]
      if re.match(r'\s*(for \(|R\w*\()',l): continue    # else arrays are read past their ends, or without a value
      for j,ch in enumerate(l):
        if ch=='(': st.append(j)
        elif ch==')' and st:
          k=st.pop(); inner=l[k+1:j]
          if len(inner)>1 and inner not in ('U8','I8','U16','I16','U32','I32','U64','I64'):
            out+=[(i,l[:k]+rep+l[j+1:]) for rep in ('0','1',inner)]
      for m in re.finditer(r'([\w)\]]+)([-+*&|^/%]|<<|>>|&&|\|\||[<>=!]=|[<>])([\w(*]+)',l):
        out+=[(i,l[:m.start()]+m.group(1)+l[m.end():]),(i,l[:m.start()]+m.group(3)+l[m.end():])]
    return [x for x in out if len(x[1])<len(L[x[0]])]
  def mk2(L,hs):
    M=L[:]
    for i,l in hs:
      if len(l)<len(M[i]): M[i]=l
    return M
  while time.time()-t0<limit:
    c=exprs(L); random.Random(1).shuffle(c); c=c[:300]
    if not c: break
    ok=tests([mk2(L,[x]) for x in c],fn); hits=[x for x,o in zip(c,ok) if o]
    if not hits: break
    L=combine(L,hits,mk2,fn)
  res,_=both(['\n'.join(L)+'\n'],fn,1,rename=True)
  return '\n'.join('    '+l for l in L[:70])+'\n    TOSRUN:  %s\n    orig: %s   (%.0f s)'%(' '.join((res[0][0] or '-').split()),' '.join((res[0][1] or '-').split()),time.time()-t0)
