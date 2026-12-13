/* Genera la musica del menu PSP (SND0) dal sintetizzatore del gioco:
 * WAV 44.1 kHz stereo con dissolvenza in entrata e in uscita.
 * Uso: snd0_render out.wav [secondi] */
#include <stdio.h>
#include <stdlib.h>
#include "../audio.h"

static void wr32(FILE *f, unsigned v) { fwrite(&v, 4, 1, f); }
static void wr16(FILE *f, unsigned short v) { fwrite(&v, 2, 1, f); }

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "snd0.wav";
    double secs = argc > 2 ? atof(argv[2]) : 30.0;
    int total = (int)(secs * 44100.0), done = 0, blk = 1024, i;
    int fadeIn = 44100 * 3 / 2, fadeOut = 44100 * 4;
    short buf[2048];
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    fwrite("RIFF", 1, 4, f); wr32(f, 36 + total * 4); fwrite("WAVEfmt ", 1, 8, f);
    wr32(f, 16); wr16(f, 1); wr16(f, 2); wr32(f, 44100); wr32(f, 44100 * 4); wr16(f, 4); wr16(f, 16);
    fwrite("data", 1, 4, f); wr32(f, total * 4);
    audioInit();
    audioMusic(MUS_TITLE);
    while (done < total) {
        int n = total - done < blk ? total - done : blk;
        synthRender(buf, n);
        for (i = 0; i < n; i++) {
            int p = done + i;
            double g = 1.0;
            if (p < fadeIn) g = (double)p / fadeIn;
            if (p > total - fadeOut) g = (double)(total - p) / fadeOut;
            buf[2 * i] = (short)(buf[2 * i] * g);
            buf[2 * i + 1] = (short)(buf[2 * i + 1] * g);
        }
        fwrite(buf, 4, n, f);
        done += n;
    }
    fclose(f);
    printf("scritto %s (%.1f s)\n", path, secs);
    return 0;
}
