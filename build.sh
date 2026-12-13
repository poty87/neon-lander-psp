#!/bin/bash
# Build Neon Lander PSP (pipeline pspdev-win, user-mode: NIENTE -lpspkernel)
set -e
PSPDEV="${PSPDEV:-C:/pspdev}"
if command -v cygpath >/dev/null 2>&1; then export PATH="$(cygpath -u "$PSPDEV")/bin:$PATH"; else export PATH="$PSPDEV/bin:$PATH"; fi
cd "$(dirname "$0")"
INC="-I$PSPDEV/psp/include -I$PSPDEV/psp/sdk/include"
LIB="-L$PSPDEV/psp/lib -L$PSPDEV/psp/sdk/lib"
CF="-O2 -Wall -Wextra -Wno-unused-parameter -D_PSP_FW_VERSION=600 ${EXTRA_CFLAGS:-} $INC"
psp-gcc $CF -c -o main.o main.c
psp-gcc $CF -ffast-math -c -o audio.o audio.c
psp-gcc main.o audio.o -o neonlander.elf $LIB -Wl,-zmax-page-size=128 -lpspgu -lpspge -lpspdisplay -lpspctrl -lpsppower -lpsputility -lpspaudio -lm
psp-fixup-imports neonlander.elf
mksfoex -d MEMSIZE=1 'Neon Lander' PARAM.SFO
psp-strip neonlander.elf -o neonlander_strip.elf
pack-pbp EBOOT.PBP PARAM.SFO ICON0.PNG NULL NULL PIC1.PNG SND0.AT3 neonlander_strip.elf NULL
echo "BUILD OK"
ls -l EBOOT.PBP