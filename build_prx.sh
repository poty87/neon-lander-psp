#!/bin/bash
# Build PRX per avviare il gioco da PSPLink (./nome.prx in pspsh).
# Uso: bash build_prx.sh nomefile.prx   (EXTRA_CFLAGS come in build.sh)
set -e
PSPDEV="${PSPDEV:-C:/pspdev}"
if command -v cygpath >/dev/null 2>&1; then export PATH="$(cygpath -u "$PSPDEV")/bin:$PATH"; else export PATH="$PSPDEV/bin:$PATH"; fi
cd "$(dirname "$0")"
OUT=${1:-neonlander.prx}
INC="-I$PSPDEV/psp/include -I$PSPDEV/psp/sdk/include"
LIB="-L$PSPDEV/psp/lib -L$PSPDEV/psp/sdk/lib"
CF="-O2 -Wall -Wextra -Wno-unused-parameter -D_PSP_FW_VERSION=600 ${EXTRA_CFLAGS:-} $INC"
psp-gcc $CF -c -o main.o main.c
psp-gcc $CF -ffast-math -c -o audio.o audio.c
psp-gcc main.o audio.o $PSPDEV/psp/sdk/lib/prxexports.o -o neonlander_prx.elf $LIB \
    -specs=$PSPDEV/psp/sdk/lib/prxspecs -Wl,-q,-T$PSPDEV/psp/sdk/lib/linkfile.prx \
    -lpspgu -lpspge -lpspdisplay -lpspctrl -lpsppower -lpsputility -lpspaudio -lm
psp-fixup-imports neonlander_prx.elf
psp-prxgen neonlander_prx.elf "$OUT"
echo "PRX OK: $OUT"
