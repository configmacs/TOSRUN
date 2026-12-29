//test: MPInt runs an interrupt function on other CPUs, idle or busy in a loop that never yields
//args: --cpus 4
//expect: idle CPUs: ok
//expect: busy CPU: ok
//expect: own CPU: ok
I64 hits=0,where=0;
Bool spin_go=TRUE,spinning=FALSE;

U8 *OkBad(Bool b)
{
  if (b) return "ok";
  return "BAD";
}

interrupt U0 IntHit()
{
  lock {hits++;}
  LBts(&where,Gs->num);
}

U0 Spinner(I64)
{
  spinning=TRUE;
  while (spin_go) {}
}

IntEntrySet(I_USER,&IntHit,IDTET_TRAP);
I64 i;
for (i=1;i<4;i++)
  MPInt(I_USER,i);
Sleep(200);
"idle CPUs: %s (hits %d, CPUs %X)\n",OkBad(hits==3 && where==0b1110),hits,where;

hits=where=0;
Spawn(&Spinner,NULL,"Spinner",2);
while (!spinning) Yield;
MPInt(I_USER,2);
Sleep(200);
"busy CPU: %s (hits %d, CPUs %X)\n",OkBad(hits==1 && where==0b100),hits,where;
spin_go=FALSE;

hits=where=0;
MPInt(I_USER,Gs->num);
"own CPU: %s (hits %d)\n",OkBad(hits==1 && where==1<<Gs->num),hits;
IntEntrySet(I_USER,NULL,IDTET_TRAP);
