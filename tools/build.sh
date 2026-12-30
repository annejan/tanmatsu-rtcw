#!/bin/bash
# tools/build.sh: iortcw's single-player engine and its three game modules, 32 bits, without window or sound device, over the software GL of
# tanmatsu-eliteforce. Takes work/code (tools/patches.sh says how to make it). OUT and DEFS from outside.
cd "$(dirname "$0")/.." || exit 1
export S=${S:-work/code} O=${OUT:-build32}; GL=${GL:-components/softgl}; mkdir -p $O/{engine,game,cgame,ui}
IDF=${IDF_PATH:-$(cat .IDF_PATH)}  # host/heap.c: the badge's allocator
export F="-m32 -msse2 -mfpmath=sse ${OPT:--O2} -g1 -fno-omit-frame-pointer -fno-strict-aliasing -fsigned-char -w -std=gnu11 -fcommon -D_GNU_SOURCE -DNDEBUG -DARCH_STRING=\"x86\" -Wno-incompatible-pointer-types -Wno-int-conversion -Wno-implicit-int ${DEFS:-}"
export E="$F -ffast-math -fsingle-precision-constant -include host/prefix.h -DBOTLIB -DNO_VM_COMPILED -DNO_WINDOW -DPRODUCT_VERSION=\"1.51d\" -DUSE_INTERNAL_JPEG -DUSE_LOCAL_HEADERS -DDEFAULT_BASEDIR=\"\" -I$S -I$S/zlib-1.2.11 -I$S/jpeg-8c -I$S/SDL2/include -I$GL -Icomponents/engine/port -Ihost/shim -I$IDF/components/heap/tlsf -I$IDF/components/heap/tlsf/include"
export M="$F -fPIC -fsingle-precision-constant"
cat > $O/one.sh <<'Y'
k=$1 f=$2 o=$O/$1/$(basename $2 | sed 's/\.[a-z]*$//').o
new() { [ -f $o ] && [ -f ${o%.o}.d ] || return 1; for d in $f $(sed 's/^[^:]*://;s/\\$//' ${o%.o}.d); do [ $o -nt $d ] || return 1; done; }
[ -z "$FORCE" ] && new && exit 0
case $k in engine) c="gcc $E";; game) c="gcc $M -DGAMEDLL -DQAGAME";; cgame) c="gcc $M -DCGAMEDLL -DCGAME";; ui) c="gcc $M -DUI -DUIDLL";; esac
case $f in *.cpp) c="g++ ${E/gnu11/gnu++98} -fpermissive -fno-exceptions -fno-rtti";; *softgl/*) c="$c -O3";; esac
$c -MMD -c $f -o $o 2> $o.err || { rm -f $o; echo "FAIL $f"; grep 'error' $o.err | head -4; }
Y
{
ls $S/client/{cl_cgame,cl_cin,cl_console,cl_input,cl_keys,cl_main,cl_net_chan,cl_parse,cl_scrn,cl_ui,cl_avi,snd_adpcm,snd_dma,snd_mem,snd_mix,snd_main,snd_codec,snd_codec_wav}.c \
 $S/qcommon/{ef_card,cm_load,cm_patch,cm_polylib,cm_test,cm_trace,cmd,common,cvar,files,md4,md5,msg,net_chan,net_ip,huffman,q_math,q_shared,unzip,ioapi,puff,vm,vm_interpreted}.c \
 $S/server/*.c $S/botlib/*.c $S/renderer/*.c $S/splines/{math_angles,math_matrix,math_quaternion,math_vector,q_parse,splines,util_str}.cpp $S/zlib-1.2.11/*.c $S/jpeg-8c/j*.c \
 $S/sys/{sys_unix,con_log}.c $GL/{softgl,raster,pack4}.c host/*.c components/engine/port/{ef_tour,ef_ticks,ef_pad,ef_small,rt_ui}.c 2>/dev/null | grep -v 'tr_subs\|tr_bloom\|jpegtran\|cl_curl\|/gz\|jmemdos\|jmemmac\|jmemname\|jmemansi\|jmemdosa\|jload\|jstore' | sed 's/^/engine /'
ls $S/game/*.c | grep -v 'g_syscalls.asm\|ai_team_\|g_rankings' | sed 's/^/game /'; echo "game $S/qcommon/q_math.c"; echo "game $S/qcommon/q_shared.c"
ls $S/cgame/*.c | sed 's/^/cgame /'; for f in bg_animation bg_misc bg_pmove bg_slidemove bg_lib; do echo "cgame $S/game/$f.c"; done; echo "cgame $S/ui/ui_shared.c"; echo "cgame $S/qcommon/q_math.c"; echo "cgame $S/qcommon/q_shared.c"
ls $S/ui/*.c | sed 's/^/ui /'; for f in bg_misc bg_lib; do echo "ui $S/game/$f.c"; done; echo "ui $S/qcommon/q_math.c"; echo "ui $S/qcommon/q_shared.c"
} > $O/list
xargs -P${JOBS:-2} -L1 bash $O/one.sh < $O/list
for k in game:qagame cgame:cgame ui:ui; do n=${k#*:}; k=${k%:*}
 gcc -m32 $LDX -shared -Wl,-Bsymbolic -o $O/$n.sp.x86.so $(sed -n "s/^$k //p" $O/list | sed 's/.*\///;s/\.[a-z]*$/.o/' | sort -u | sed "s|^|$O/$k/|") -lm 2>&1 | grep -v warning | head; done
g++ -m32 $LDX -no-pie -rdynamic -o $O/rtcwsp $(sed -n "s/^engine //p" $O/list | sed 's/.*\///;s/\.[a-z]*$/.o/' | sort -u | sed "s|^|$O/engine/|") -lm -ldl -lpthread 2>&1 | grep -o 'undefined reference to.*\|multiple definition.*\|cannot find.*' | sort | uniq -c | sort -rn | head -${N:-60}
