/* Test su PC del sintetizzatore: genera test_audio.wav (musica + effetti). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../audio.h"

static void wr32(FILE *f, unsigned v) { fwrite(&v, 4, 1, f); }
static void wr16(FILE *f, unsigned short v) { fwrite(&v, 2, 1, f); }

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "test_audio.wav";
    int secs = 70, blk = 1024, total = secs * 44100, done = 0, sec = -1;
    short *buf = (short *)malloc(sizeof(short) * 2 * blk);
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    fwrite("RIFF", 1, 4, f); wr32(f, 36 + total * 4); fwrite("WAVEfmt ", 1, 8, f);
    wr32(f, 16); wr16(f, 1); wr16(f, 2); wr32(f, 44100); wr32(f, 44100 * 4); wr16(f, 4); wr16(f, 16);
    fwrite("data", 1, 4, f); wr32(f, total * 4);
    audioInit();
    audioMusic(MUS_TITLE);
    while (done < total) {
        int s = done / 44100, n = total - done < blk ? total - done : blk;
        if (s != sec) {
            sec = s;
            /* copione: 0-12 titolo, poi partita */
            if (s == 12) { audioSfx(SFX_START, 0); audioMusic(MUS_GAME); audioSfx(SFX_LEVEL, 0); }
            if (s >= 14 && s < 18) audioEngine(1.0f); else if (s >= 18 && s < 20) audioEngine(0.5f); else audioEngine(0.0f);
            if (s == 20) audioSfx(SFX_SHOT, -0.6f);
            if (s == 21) audioSfx(SFX_MINE_ARM, 0.4f);
            if (s == 22) audioSfx(SFX_FUEL, 0);
            if (s == 24) audioSfx(SFX_SHIELD_ON, 0);
            if (s == 26) audioSfx(SFX_SHIELD_HIT, 0);
            if (s == 28 || s == 29) audioSfx(SFX_ALARM, 0);
            if (s == 31) { audioSfx(SFX_LAND, 0); audioSfx(SFX_PERFECT, 0); audioDuck(0.35f); audioSfx(SFX_VICTORY, 0); }
            if (s == 35) audioDuck(1.0f);
            if (s == 37) audioSfx(SFX_LIFE, 0);
            if (s == 40) audioSfx(SFX_EXPLODE, 0);
            if (s == 44) { audioMusic(MUS_OFF); audioSfx(SFX_GAMEOVER, 0); }
            if (s == 48) audioMusic(MUS_GAME);
        }
        synthRender(buf, n);
        fwrite(buf, 4, n, f);
        done += n;
    }
    fclose(f);
    printf("scritto %s\n", path);
    return 0;
}
