/* adam_patch.c --- TOS bodies for a few Adam functions.
 *
 * Adam is compiled from the native TempleOS files.  A few of its functions
 * program hardware that TOS emulates at a different level: for instance
 * GrUpdateVGAGraphics() copies the screen into the VGA planes through
 * ports, where TOS gives the composited 8-bit frame to the host's
 * window.  And MapFileLoad() must not give the C kernel the code offsets
 * of TempleOS's kernel.  For each function listed here the compiler skips
 * the TempleOS body and compiles the TOS body in its place, so every
 * caller, compiled before or after, reaches the TOS version; or, for a
 * "prepend" patch, keeps the TempleOS body and compiles the TOS
 * statements at its start.  A patch's declarations are compiled once, at
 * the top level, just before the function they serve.  And where a line
 * in the middle of a long function has to change, it is changed in the
 * text (edits[]).
 *
 * Most of them make the screen larger than 640x480: kernel/canvas.c.
 */
#include "hc.h"

typedef struct AdamPatch {
  const char *file;   /* where the function is defined: a path suffix, without .Z */
  const char *fun;
  const char *decl;   /* top-level declarations the body needs, or NULL */
  const char *body;   /* the new body, braces included; with prepend, statements */
  Bool prepend;       /* body goes before TempleOS's, which stays */
  Bool decl_done;
} AdamPatch;

#define SCRN "if (dc->flags&DCF_SCRN_BITMAP) "
/* Coordinates of 2^62 or so overflow in TempleOS's arithmetic, get past
 * its clipping and write anywhere.  So this is as far as they go: twice
 * that, squared, is below 2^63; and it is beyond I32_MAX/2, where
 * SpriteExtents() draws to see how large a sprite is. */
#define FAR "0x50000000"
#define NEAR(x) #x "=ClampI64(" #x ",-" FAR "," FAR "); "
#define NEAR2(x, w) "if (" #x "<-" FAR ") {" #w "+=" #x "+" FAR "; " #x "=-" FAR ";} " \
  #x "=MinI64(" #x "," FAR "); " #w "=MinI64(" #w ",2*" FAR "); "

static AdamPatch patches[] = {
    /* Locks that end with their task: kernel/left.c. */
    {"/Adam/DolDoc/DocNew.HC", "DocLock",
     "extern Bool HostDocLock(CDoc *doc);\n",
     "{return HostDocLock(doc);}\n"},
    {"/Adam/DolDoc/DocNew.HC", "DocUnlock",
     "extern Bool HostDocUnlock(CDoc *doc);\n",
     "{return HostDocUnlock(doc);}\n"},
    /* TOS's heap has other lists: kernel/mem.c. */
    {"/Adam/AMem.HC", "HeapRep",
     "extern I64 HostHeapFree(CHeapCtrl *hc,I64 size);\n",
     "{//TOS: Report status of task's heap.\n"
     "  I64 i,cnt;\n"
     "  if (!task || task==Fs) {\n"
     "    \"Task can't HeapRep on self.\\n\";\n"
     "    return FALSE;\n"
     "  }\n"
     "  if (!TaskValidate(task)) return FALSE;\n"
     "  for (i=0;i<MEM_HEAP_HASH_SIZE;i+=8) {\n"
     "    cnt=HostHeapFree(task->code_heap,i);\n"
     "    if (task->data_heap!=task->code_heap)\n"
     "      cnt+=HostHeapFree(task->data_heap,i);\n"
     "    if (cnt)\n"
     "      \"%03X:%08X\\n\",i,cnt;\n"
     "  }\n"
     "  '\\n';\n"
     "  if (cnt=HostHeapFree(task->code_heap,-1))\n"
     "    \"%X, \",cnt;\n"
     "  if (task->data_heap!=task->code_heap &&\n"
     "        (cnt=HostHeapFree(task->data_heap,-1)))\n"
     "    \"%X, \",cnt;\n"
     "  '\\n';\n"
     "  return TRUE;\n"
     "}\n"},
    {"/Adam/AMem.HC", "IsInHeapCtrl",
     "extern Bool HostHeapHas(CHeapCtrl *hc,U8 *a);\n",
     "{//TOS: Check addr if in HeapCtrl.\n"
     "  return HostHeapHas(hc,a);\n"
     "}\n"},
    {"/Adam/AMem.HC", "HeapCtrlWalk",
     "extern Bool HostHeapOk(CHeapCtrl *hc);\n",
     "{//TOS: Check integrity of HeapCtrl.\n"
     "  return HostHeapOk(hc);\n"
     "}\n"},
    {"/Adam/ABlkDev/ADskA.HC", "DelTreeDirs", "extern Bool HostIsLink(U8 *name);\n", "\n", TRUE},
    {"/Adam/ABlkDev/ADskA.HC", "DelTree", NULL,
     "if (HostIsLink(files_find_mask)) return Del(files_find_mask,FALSE,TRUE);\n", TRUE},
    /* The canvas: each function that clips to the screen first gives what
     * it draws to C, which draws the part outside. */
    {"/Adam/Gr/GrTextBase.HC", "TextRect",
     "extern U0 HostTextRect(I64 l,I64 r,I64 t,I64 b,I64 d);\n",
     "HostTextRect(l,r,t,b,d);\n", TRUE},
    {"/Adam/Gr/GrDC.HC", "DCFill",
     "extern U0 HostDCFill(CDC *dc,I64 val);\n",
     "if (!dc) dc=gr.dc; HostDCFill(dc,val);\n", TRUE},
    {"/Adam/Gr/GrDC.HC", "DCDepthBufRst",
     "extern U0 HostDepthRst(I32 *depth_buf);\n",
     "HostDepthRst(dc->depth_buf);\n", TRUE},
    {"/Adam/Gr/GrInitB.HC", "WinZBufUpdate",
     "extern U0 HostZBufStart();\n"
     "extern U0 HostZBufFill(CTask *task);\n"
     "extern U0 HostZBufEnd(U8 *uncovered);\n",
     "{//TOS: TempleOS's, and the same for the cells outside the 80x60.\n"
     "  I64 i,z=1;\n"
     "  U16 *ptr;\n"
     "  CTask *task,*task1;\n"
     "  if (gr.win_z_buf) {\n"
     "    LBtr(&sys_semas[SEMA_UPDATE_WIN_Z_BUF],0);\n"
     "    HostZBufStart;\n"
     "    task1=task=sys_winmgr_task;\n"
     "    do {\n"
     "      if (!TaskValidate(task)) break;\n"
     "      if (Bt(&task->display_flags,DISPLAYf_SHOW)) {\n"
     "\ttask->win_z_num=z++;\n"
     "\tWinZBufFill(task);\n"
     "\tHostZBufFill(task);\n"
     "      }\n"
     "      task=task->next_task;\n"
     "    } while (task!=task1 && z<0x10000);\n"
     "    MemSet(gr.win_uncovered_bitmap,0,(gr.highest_uncovered+7)>>3+1);\n"
     "    gr.highest_uncovered=z-1;\n"
     "    for (ptr=gr.win_z_buf,i=TEXT_ROWS*TEXT_COLS;i;i--)\n"
     "      Bts(gr.win_uncovered_bitmap,*ptr++);\n"
     "    HostZBufEnd(gr.win_uncovered_bitmap);\n"
     "  }\n"
     "}\n"},
    {"/Adam/Gr/GrScrn.HC", "GrUpdateTaskWin",
     "extern U0 HostWinBack(CTask *task);\n",
     "HostWinBack(task);\n", TRUE},
    {"/Adam/Gr/GrScrn.HC", "GrUpdateTextBG",
     "extern U0 HostFrameStart(U32 *text_base,U16 *win_z_buf,U8 *keep,U8 *frame);\n"
     "#help_index \"Graphics/Scrn\"\n"
     "public extern U0 ViewSet(I64 x,I64 y,I64 w,I64 h);//TOS: the part of the canvas that shows.\n"
     "public extern U0 ViewGet(I64 *x,I64 *y,I64 *w,I64 *h);//TOS: the part of the canvas that shows.\n"
     "#help_index \"\"\n",
     "HostFrameStart(gr.text_base,gr.win_z_buf,gr.dc->body,gr.dc2->body);\n", TRUE},
    {"/Adam/Gr/GrScrn.HC", "DCBlotColor8",
     "extern U0 HostKeepBlot();\n",
     "if (img==gr.dc && dc==gr.dc2) HostKeepBlot;\n", TRUE},
    {"/Adam/Gr/GrBitMap.HC", "GrBlot",
     "extern U0 HostGrBlot(CDC *dc,I64 x,I64 y,CDC *img);\n",
     NEAR(x) NEAR(y) SCRN "HostGrBlot(dc,x,y,img);\n", TRUE},
    {"/Adam/Gr/GrPrimatives.HC", "GrBlot3", NULL, NEAR(x1) NEAR(y1) "\n", TRUE},
    {"/Adam/Gr/GrBitMap.HC", "GrPlot0", NULL,      /* not for SpriteExtents(), which only wants to know where */
     "if (!(dc->flags&DCF_DONT_DRAW) && !(0<=x<dc->width_internal && 0<=y<dc->height)) return TRUE;\n", TRUE},
    {"/Adam/Gr/GrBitMap.HC", "GrPutChar",
     "extern U0 HostGrPutChar(CDC *dc,I64 x,I64 y,U8 ch);\n",
     NEAR(x) NEAR(y) SCRN "HostGrPutChar(dc,x,y,ch);\n", TRUE},
    {"/Adam/Gr/GrBitMap.HC", "GrRect",
     "extern U0 HostGrRect(CDC *dc,I64 x,I64 y,I64 w,I64 h);\n",
     NEAR2(x, w) NEAR2(y, h) SCRN "HostGrRect(dc,x,y,w,h);\n", TRUE},
    {"/Adam/Gr/GrBitMap.HC", "GrHLine",
     "extern U0 HostGrHLine(CDC *dc,I64 x1,I64 x2,I64 y,I64 z1,I64 z2);\n",
     NEAR(x1) NEAR(x2) NEAR(y)
     "if (dc->depth_buf && dc->flags&DCF_SCRN_BITMAP) HostGrHLine(dc,x1,x2,y,z1,z2);\n", TRUE},
    {"/Adam/Gr/GrBitMap.HC", "GrVLine",
     "extern U0 HostGrVLine(CDC *dc,I64 x,I64 y1,I64 y2,I64 z1,I64 z2);\n",
     NEAR(x) NEAR(y1) NEAR(y2)
     "if (dc->depth_buf && dc->flags&DCF_SCRN_BITMAP) HostGrVLine(dc,x,y1,y2,z1,z2);\n", TRUE},
    {"/Adam/Gr/GrPrimatives.HC", "DCClipLine",
     "extern Bool HostGrLine(CDC *dc,I64 x1,I64 y1,I64 x2,I64 y2);\n",
     NEAR(*x1) NEAR(*y1) NEAR(*x2) NEAR(*y2) SCRN "if (HostGrLine(dc,*x1,*y1,*x2,*y2)) return FALSE;\n", TRUE},
    {"/Adam/Gr/GrPrimatives.HC", "GrPlot",
     "extern U0 HostGrPlot(CDC *dc,I64 x,I64 y,Bool depth);\n"
     "extern I64 HostGrPeek(CDC *dc,I64 x,I64 y);\n"
     "#define HOST_X\t(x+dc->win_task->pix_left+dc->win_task->scroll_x)\n"
     "#define HOST_Y\t(y+dc->win_task->pix_top+dc->win_task->scroll_y)\n"
     "#define HOST_OUTSIDE\t(dc->flags&DCF_SCRN_BITMAP && "
     "!(0<=HOST_X<GR_WIDTH && 0<=HOST_Y<GR_HEIGHT))\n"
     "#define HOST_NOT_OWN\t(dc->flags&DCF_SCRN_BITMAP && "
     "!(dc->win_task->pix_left<=HOST_X<=dc->win_task->pix_right && "
     "dc->win_task->pix_top<=HOST_Y<=dc->win_task->pix_bottom && "
     "0<=HOST_X<GR_WIDTH && 0<=HOST_Y<GR_HEIGHT))\n",
     "if (!dc->brush && HOST_NOT_OWN) {HostGrPlot(dc,x,y,FALSE); return TRUE;}\n", TRUE},
    {"/Adam/Gr/GrPrimatives.HC", "GrPlot1", NULL,
     "if (!dc->brush && HOST_NOT_OWN) {HostGrPlot(dc,x,y,TRUE); return TRUE;}\n", TRUE},
    {"/Adam/Gr/GrPrimatives.HC", "GrPeek", NULL,
     "if (HOST_OUTSIDE) return HostGrPeek(dc,x,y);\n", TRUE},
    {"/Adam/Gr/GrPrimatives.HC", "GrFloodFill",
     "extern Bool HostGrFloodFill(CDC *dc,I64 x,I64 y,Bool not_color,I64 *_cnt);\n",
     SCRN "if (HostGrFloodFill(dc,x,y,not_color,&z)) return z;\n", TRUE},
    {"/Adam/Gr/GrPrimatives.HC", "GrFillTri0",
     "extern U0 HostTriClip(CDC *dc,CD3I32 *p1,CD3I32 *p2,CD3I32 *p3,I64 *_min,I64 *_max,I64 axis);\n",
     "", TRUE},
    {"/Adam/Win.HC", "WinHorz",
     "extern I64 HostWinLimit(I64 which);\n",
     "{//TOS: TempleOS's, but a window can go as far as the screen shows.\n"
     "  I64 d=right-left,lo=HostWinLimit(0),hi=HostWinLimit(1);\n"
     "  if (!task) task=Fs;\n"
     "  if (!TaskValidate(task)) return FALSE;\n"
     "  if (d<0) d=0;\n"
     "  if (left>hi) {left=hi; right=left+d;}\n"
     "  if (right<lo) {right=lo; left=right-d;}\n"
     "  if (left>right) {if (left>0) right=left; else left=right;}\n"
     "  PUSHFD\n"
     "  CLI\n"
     "  if (task->win_left!=left || task->win_right!=right) {\n"
     "    task->win_left=left;\n"
     "    task->win_right=right;\n"
     "    TaskDerivedValsUpdate(task);\n"
     "    POPFD\n"
     "    return TRUE;\n"
     "  } else {\n"
     "    POPFD\n"
     "    return FALSE;\n"
     "  }\n"
     "}\n"},
    {"/Adam/Win.HC", "WinVert",
     NULL,
     "{//TOS: TempleOS's, but a window can go as far as the screen shows.\n"
     "  I64 d=bottom-top,lo=HostWinLimit(2),hi=HostWinLimit(3);\n"
     "  if (!task) task=Fs;\n"
     "  if (!TaskValidate(task)) return FALSE;\n"
     "  if (d<0) d=0;\n"
     "  if (top>hi) {top=hi; bottom=top+d;}\n"
     "  if (bottom<=lo) {bottom=lo+1; top=bottom-d;}\n"
     "  if (top>bottom) {if (top>=0) bottom=top; else top=bottom;}\n"
     "  PUSHFD\n"
     "  CLI\n"
     "  if (task->win_top!=top || task->win_bottom!=bottom) {\n"
     "    task->win_top=top;\n"
     "    task->win_bottom=bottom;\n"
     "    TaskDerivedValsUpdate(task);\n"
     "    POPFD\n"
     "    return TRUE;\n"
     "  } else {\n"
     "    POPFD\n"
     "    return FALSE;\n"
     "  }\n"
     "}\n"},
    {"/Adam/DolDoc/DocRecalc.HC", "DocRecalc", "extern U32 *HostTextCell(I64 x,I64 y);\n", "", TRUE},
    {"/Adam/Gr/GrScrn.HC", "GrUpdateVGAGraphics",
     "extern U0 HostScrnUpdate(U8 *src,Bool flush);\n"
     "extern U0 HostScrnUpdatePlanar(U8 *planes,Bool flush);\n",
     "{//TOS: the frame goes to the host's window (source/host/vga.c),\n"
     "//not to the VGA planes.\n"
     "  Bool flush=LBtr(&sys_semas[SEMA_FLUSH_VGA_IMAGE],0);\n"
     "  if (gr.scrn_zoom==1)\n"
     "    HostScrnUpdate(gr.dc2->body,flush);\n"
     "  else {\n"
     "    GrZoomInScrn;\n"
     "    HostScrnUpdatePlanar(gr.zoomed_dc->body,flush);\n"
     "  }\n"
     "}\n"},
    {"/Adam/AHash.HC", "MapFileLoad", NULL,
     "{//TOS: TempleOS's, but debug info only for a module that is loaded.\n"
     "//The kernel and the compiler are the host program here: their map files\n"
     "//give source links (for Man and Ed), and their offsets no code.\n"
     "  U8 *st,*ptr,*name=ExtDft(filename,\"MAP.Z\"),\n"
     "\t*absname=FileNameAbs(name);\n"
     "  CDoc *doc=DocRead(name);\n"
     "  CDocEntry *doc_e;\n"
     "  CHashSrcSym *tmph;\n"
     "  I64 i,j,base=0;\n"
     "  CDbgInfo *dbg_info;\n"
     "\n"
     "  FileExtRem(absname);\n"
     "  if (absname[1]==':' && StrLen(absname)>2 &&\n"
     "\t(tmph=HashSingleTableFind(absname+2,Fs->hash_table,HTT_MODULE)))\n"
     "    base=tmph(CHashGeneric *)->user_data0+sizeof(CBinFile);\n"
     "\n"
     "  if (!doc) return;\n"
     "  doc_e=doc->head.next;\n"
     "  while (doc_e!=doc) {\n"
     "    if (doc_e->type_u8==DOCT_LINK) {\n"
     "      if (*doc_e->tag)\n"
     "\tst=MStrUtil(doc_e->tag,SUF_REM_TRAILING);\n"
     "      else\n"
     "\tst=MStrUtil(doc_e->aux_str,SUF_REM_TRAILING);\n"
     "      if (tmph=HashSingleTableFind(st,Fs->hash_table,HTG_SRC_SYM)) {\n"
     "\tif (*doc_e->tag) {\n"
     "\t  Free(tmph->src_link);\n"
     "\t  tmph->src_link=doc_e->aux_str;\n"
     "\t  ptr=tmph->src_link;\n"
     "\t  if (ptr[0] && ptr[1] && ptr[2]==':') {\n"
     "\t    if (ptr[3]==':')\n"
     "\t      ptr[3]=blkdev.boot_drv_let;\n"
     "\t    else if (ptr[3]=='~')\n"
     "\t      ptr[3]=*blkdev.home_dir;\n"
     "\t  }\n"
     "\t  doc_e->aux_str=NULL;\n"
     "\t}\n"
     "\tif (base && tmph->type&(HTT_FUN|HTT_EXPORT_SYS_SYM) &&\n"
     "\t      !(dbg_info=tmph->dbg_info) && doc_e->bin_data &&\n"
     "\t      (dbg_info=doc_e->bin_data->data)) {\n"
     "\t  if (doc_e->bin_data->size>MSize(dbg_info))\n"
     "\t    \"Corrupt Map Entry\\n\";\n"
     "\t  else {\n"
     "\t    doc_e->bin_data->data=NULL;\n"
     "\t    tmph->dbg_info=dbg_info;\n"
     "\t    for (i=dbg_info->min_line;i<=dbg_info->max_line+1;i++) {\n"
     "\t      j=i-dbg_info->min_line;\n"
     "\t      if (dbg_info->body[j])\n"
     "\t\tdbg_info->body[j]=dbg_info->body[j]+base;\n"
     "\t    }\n"
     "\t  }\n"
     "\t}\n"
     "      }\n"
     "      Free(st);\n"
     "    }\n"
     "    doc_e=doc_e->next;\n"
     "  }\n"
     "  DocDel(doc);\n"
     "  Free(name);\n"
     "  Free(absname);\n"
     "}\n"},
    {"/Adam/DolDoc/DocPutS.HC", "DocPutS",
     "extern U0 TosDocPutS(CDoc *doc,U8 *st);\n",
     "TosDocPutS(doc,st);//TOS: the program's text, on stdout too (source/kernel/kbd.c).\n",
     TRUE},
    {"/Adam/DolDoc/DocFile.HC", "DocInsDoc",
     "extern U0 TosDocInsDoc(CDoc *doc,CDoc *doc2);\n",
     "TosDocInsDoc(doc,doc2);//TOS: the program's text, on stdout too (source/kernel/kbd.c).\n",
     TRUE},
    {"/Adam/ABlkDev/DskChk.HC", "DskChk",
     "extern I64 HostDrvChk(U8 drv_let);\n",
     "{//TOS: a host folder has no allocation map to check: there\n"
     "//every file is read, and each compressed one expanded.\n"
     "  I64 errs;\n"
     "  CDrv *dv=Let2Drv(drv_let);\n"
     "  if (dv->bd->type!=BDT_ATA)\n"
     "    errs=RedSeaChkDsk(drv_let,&fix,&confirm);\n"
     "  else {\n"
     "    \"Scanning...\\n\";\n"
     "    errs=HostDrvChk(Drv2Let(dv));\n"
     "  }\n"
     "  if (errs)\n"
     "    \"Copy files to another partition or CD/DVD, \"\n"
     "\t  \"reformat, and copy back.  \"\n"
     "\t  \"Or, copy from a back-up.\\n\";\n"
     "  return errs;\n"
     "}\n"},
    {"/Adam/ABlkDev/DskChk.HC", "DrvView", NULL,
     "{//TOS: the host's file system allocates the blocks of a host\n"
     "//folder, and there is no allocation map to graph.\n"
     "  CDrv *dv=Let2Drv(drv_let);\n"
     "  if (dv->bd->type!=BDT_ATA)\n"
     "    RedSeaDrvView(drv_let);\n"
     "  else\n"
     "    \"%C: is a host folder: there is no allocation map to view.\\n\",\n"
     "\t  Drv2Let(dv);\n"
     "}\n"},
    {"/Adam/ABlkDev/DskChk.HC", "DrvUnused",
     "extern I64 HostDrvUnused(U8 drv_let);\n",
     "{//TOS: a host folder has no allocation bitmap to count: the free\n"
     "//space of the file system it is on.\n"
     "  CDrv *dv=Let2Drv(drv_let);\n"
     "  if (dv->bd->type!=BDT_ATA)\n"
     "    return RedSeaUnusedDrvSpace(drv_let);\n"
     "  return HostDrvUnused(drv_let);\n"
     "}\n"},
    {"/Adam/Opt/Boot/BootRAM.HC", "BootRAM", NULL,
     "{//TOS: the kernel is the host program; there is no Kernel.BIN to load.\n"
     "  PrintErr(\"BootRAM: TOS cannot soft-boot a kernel. Restart tos instead.\\n\");\n"
     "}\n"},
};

/* Text to change in a file, each piece on one line and found once. */
static const struct { const char *file, *old, *new; } edits[] = {
    {"/Adam/Gr/GrTextBase.HC", "public _extern _TEXT_CHAR Bool", "public _extern _HOST_TEXT_CHAR Bool"},
    {"/Adam/Gr/GrTextBase.HC", "public _extern _TEXT_LEN_STR Bool", "public _extern _HOST_TEXT_LEN_STR Bool"},
    {"/Adam/Gr/GrTextBase.HC", "public _extern _TEXT_LEN_ATTR_STR Bool",
     "public _extern _HOST_TEXT_LEN_ATTR_STR Bool"},
    {"/Adam/Gr/GrTextBase.HC", "public _extern _TEXT_LEN_ATTR Bool", "public _extern _HOST_TEXT_LEN_ATTR Bool"},
    {"/Adam/Gr/GrPrimatives.HC", "    if ((dy2=p4->y-p1->y)<0) {",
     "    HostTriClip(dc,p1,p2,p4,&min,&max,0); if ((dy2=p4->y-p1->y)<0) {"},
    {"/Adam/Gr/GrPrimatives.HC", "    if ((dx2=p4->x-p1->x)<0) {",
     "    HostTriClip(dc,p1,p2,p4,&min,&max,1); if ((dx2=p4->x-p1->x)<0) {"},
    /* DelTree() takes a link out, not what it leads to: that can be anywhere. */
    {"/Adam/ABlkDev/ADskA.HC", "      if (tmpde1->sub)\n\tres+=DelTreeDirs(tmpde1->sub);\n      res+=Del(",
     "      if (HostIsLink(tmpde1->full_name)) DirTreeDel(tmpde1->sub);\n"
     "      else if (tmpde1->sub)\n\tres+=DelTreeDirs(tmpde1->sub);\n"
     "      if (!HostIsLink(tmpde1->full_name)) res+=Del("},
    {"/Adam/ABlkDev/ADskA.HC", "      if (tmpde1->sub)\n\tres+=DelTreeFiles(tmpde1->sub);",
     "      if (HostIsLink(tmpde1->full_name)) DirTreeDel(tmpde1->sub);\n"
     "      else if (tmpde1->sub)\n\tres+=DelTreeFiles(tmpde1->sub);"},
    /* the cursor of a document */
    {"/Adam/DolDoc/DocRecalc.HC", "    if (0<=x<=right && 0<=y<=bottom &&", "    if (x<=right && y<=bottom &&"},
    {"/Adam/DolDoc/DocRecalc.HC", "\t  x<TEXT_COLS && y<TEXT_ROWS &&", "\t  (u32_ptr=HostTextCell(x,y)) &&"},
    {"/Adam/DolDoc/DocRecalc.HC", "      u32_ptr=gr.text_base+y*TEXT_COLS+x;", ""},
};

static Bool in_file(const char *file, const char *suffix) {
  const char *s = strstr(file, suffix);
  return s && (!s[strlen(suffix)] || !strcmp(s + strlen(suffix), ".Z"));
}

/* A source file as it was read (freed if it changes): with the edits. */
U8 *adam_patch_file(const U8 *name, U8 *src, I64 *size) {
  for (size_t i = 0; i < ARRAY_LEN(edits); i++) {
    if (!in_file((const char *)name, edits[i].file)) continue;
    I64 o = strlen(edits[i].old), n = strlen(edits[i].new);
    U8 *at = memmem(src, *size, edits[i].old, o);
    if (!at) {                          /* the user's own version of the file */
      host_log("tos: %s: no line \"%.*s\": TOS's change there is left out", name, (int)strcspn(edits[i].old, "\n"),
               edits[i].old);
      continue;
    }
    U8 *res = MAlloc(*size + n - o + 1, NULL);
    I64 before = at - src;
    memcpy(res, src, before);
    memcpy(res + before, edits[i].new, n);
    memcpy(res + before + n, at + o, *size - before - o);
    *size += n - o;
    res[*size] = 0;
    Free(src);
    src = res;
  }
  return src;
}

static AdamPatch *patch_find(CCmpCtrl *cc, const U8 *name) {
  if (!name || !cc->lex_include_stk || !cc->lex_include_stk->full_name) return NULL;
  const char *file = (const char *)cc->lex_include_stk->full_name;
  for (size_t i = 0; i < ARRAY_LEN(patches); i++) {
    AdamPatch *a = &patches[i];
    if (strcmp((const char *)name, a->fun)) continue;
    if (in_file(file, a->file)) return a;
  }
  return NULL;
}

/* Before the function's header is parsed: compile the declarations its
 * new body needs. */
void adam_patch_decl(CCmpCtrl *cc, const U8 *name) {
  AdamPatch *a = patch_find(cc, name);
  if (!a || !a->decl || a->decl_done) return;
  a->decl_done = TRUE;
  U8 *buf = StrNew((const U8 *)a->decl, NULL);
  ExePutS2(buf, cc->lex_include_stk->full_name, 0);
  Free(buf);
}

/* All of them, for tos lint: it checks TempleOS's own bodies, and programs
 * know TOS's functions, too. */
U8 *adam_patch_decls(void) {
  U8 *res = StrNew((U8 *)"", NULL);
  for (size_t i = 0; i < ARRAY_LEN(patches); i++)
    if (patches[i].decl) {
      U8 *const was = res;
      res = MStrPrint((U8 *)"%s%s", (I64)was, (I64)patches[i].decl);
      Free(was);
    }
  return res;
}

/* At the function's '{': if it is patched, skip the TempleOS body (the
 * token is left on its closing '}') and lex the TOS body instead; after
 * that body the lexer returns to the file, after the skipped one. */
void adam_patch_body(CCmpCtrl *cc, const U8 *name) {
  AdamPatch *a = patch_find(cc, name);
  if (!a) return;
  if (cc->token != '{') LexExcept(cc, (U8 *)"Expecting '{' at ");
  if (a->prepend) {   /* "{" and the TOS statements, then TempleOS's body after its '{' */
    U8 *buf = MStrPrint((U8 *)"{%s", (I64)a->body);
    LexIncludeStr(cc, cc->lex_include_stk->full_name, buf, FALSE);
    Lex(cc);
    return;
  }
  /* TempleOS's body is read past, not compiled; the args it uses still
   * count as used, as they do in TempleOS (no Unused var warning). */
  I64 depth = 0;
  while (TRUE) {
    if (cc->token == '{')
      depth++;
    else if (cc->token == '}' && !--depth)
      break;
    else if (cc->token == TK_EOF)
      LexExcept(cc, (U8 *)"Missing '}' at ");
    Lex(cc);
  }
  LexIncludeStr(cc, cc->lex_include_stk->full_name, StrNew((const U8 *)a->body, NULL), FALSE);
  Lex(cc);
}
