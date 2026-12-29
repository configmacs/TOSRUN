//test: FileMgr lists the drives (it reads dv->bd->type of every drive slot, used or not)
//type: {WAIT:2500}{ESC}
//expect: empty slot bd type 0
//expect: FileMgr done
"empty slot bd type %d\n",blkdev.drvs[25].bd->type;
FileMgr;
"FileMgr done\n";
