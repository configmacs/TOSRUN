#!/bin/sh
# Build TOS.  Needs gcc, SDL2, libpng and zlib development files; PulseAudio or
# ALSA is loaded at run time for sound.
# Compiles changed sources in parallel, one job per CPU.
set -e
cd "$(dirname "$0")"
mkdir -p build
# The kernel's integers wrap, as HolyC's do.  Reports count the callers' frames:
# each has one, and no call becomes a jump.
CFLAGS="-std=gnu11 -O2 -g -fno-omit-frame-pointer -fno-optimize-sibling-calls -fstack-clash-protection -no-pie -fno-pie -fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks -mno-red-zone \
 -Wall -Wextra -Wno-unused-parameter -Wno-address-of-packed-member -Wno-multichar -Wno-sign-compare \
 -Wno-missing-field-initializers -Wno-unused-function -Isource $(sdl2-config --cflags)"
export CFLAGS
SRCS="source/main.c $(ls source/kernel/*.c source/hc/*.c source/host/*.c) source/kernel/arch.S"
HDRS="build.sh source/tos.h source/hc/hc.h source/hc/check.h source/hc/obj.h source/kernel/kernel.h source/kernel/gregs.h source/hc/prs_int.h source/hc/gen.h source/hc/emit.h source/gen/tos.h source/gen/fonts.h source/host/host.h source/host/draw.h source/host/link.h"   # build.sh: its flags
# The same kernel again, for the programs tos build makes: see source/rt.
RTFLAGS="-std=gnu11 -D_GNU_SOURCE -DTOS_RT -O2 -fno-omit-frame-pointer -fno-optimize-sibling-calls -ffunction-sections -fdata-sections -no-pie -fno-pie -fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks \
 -fno-stack-protector -fno-asynchronous-unwind-tables -fcf-protection=none -U_FORTIFY_SOURCE -ftls-model=local-exec -fno-math-errno -Wall -Wextra \
 -Wno-unused-parameter -Wno-address-of-packed-member -Wno-multichar -Wno-sign-compare -Wno-missing-field-initializers -Wno-unused-function -Wno-format-truncation -Isource"
mkdir -p build/rt
RTSRCS="$(ls source/kernel/*.c source/hc/*.c source/rt/*.c) source/kernel/arch.S source/host/output.c source/host/vga.c source/host/sound.c"
for s in kernel/crash kernel/hostsym kernel/mend kernel/prog hc/obj hc/asm hc/adam_patch hc/module hc/check kernel/uasm; do RTSRCS="$(echo $RTSRCS | sed "s|source/$s\.c||")"; done
export RTFLAGS
for h in $HDRS source/rt/rt.h source/rt/libc.h; do
  for o in build/rt/*.o; do if [ "$h" -nt "$o" ]; then rm -f "$o"; fi; done
done
echo $RTSRCS | tr ' ' '\n' | xargs -P "$(nproc)" -I{} sh -c '
  o="build/rt/$(echo "$1" | sed "s|^source/||; s|/|_|g; s|\.[cS]$|.o|")"
  if [ -f "$o" ] && [ ! "$1" -nt "$o" ]; then exit; fi
  case $1 in source/rt/libc.c|source/rt/thread.c) more="-fno-builtin -fno-tree-loop-distribute-patterns";; *) more="";; esac
  gcc $RTFLAGS $more -c "$1" -o "$o" || { rm -f "$o"; exit 255; }' _ {}
rm -f build/rt.a
ar rcSD build/rt.a $(for s in $RTSRCS; do echo "build/rt/$(echo "$s" | sed 's|^source/||; s|/|_|g; s|\.[cS]$|.o|')"; done)
SRCS="$SRCS source/host/rtblob.S"
rm -f build/host_rtblob.o

OBJS=""
TODO=""
for s in $SRCS; do
  o="build/$(echo "$s" | sed 's|^source/||; s|/|_|g; s|\.[cS]$|.o|')"
  OBJS="$OBJS $o"
  stale=0
  if [ ! -f "$o" ] || [ "$s" -nt "$o" ]; then stale=1; fi
  for h in $HDRS; do
    if [ -f "$h" ] && [ "$h" -nt "$o" ]; then stale=1; fi
  done
  if [ $stale = 1 ]; then TODO="$TODO $s:$o"; fi
done
if [ -n "$TODO" ]; then
  echo $TODO | tr ' ' '\n' | xargs -P "$(nproc)" -I{} sh -c '
    s=${1%%:*}; o=${1#*:}
    echo "cc $s"
    gcc $CFLAGS -c "$s" -o "$o" || { rm -f "$o"; exit 255; }' _ {}
fi
# TOS itself goes close to 2 GiB: all below is for code heaps (kernel/mem.c).
LIBS="$(sdl2-config --libs) -lpng -lz -ldl -lm -lpthread"
gcc -no-pie -Wl,-Ttext-segment=0x7C000000 -o tos $OBJS $LIBS 2>/dev/null || gcc -no-pie -o tos $OBJS $LIBS
echo "built ./tos"
