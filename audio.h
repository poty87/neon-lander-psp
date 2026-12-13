/* Neon Lander - audio procedurale (musica techno spaziale + effetti sintetizzati) */
#ifndef NL_AUDIO_H
#define NL_AUDIO_H

enum {
    SFX_UI, SFX_START, SFX_EXPLODE, SFX_LAND, SFX_PERFECT, SFX_SAFE_LAND,
    SFX_FUEL, SFX_LIFE, SFX_SHIELD_ON, SFX_SHIELD_HIT, SFX_SHOT, SFX_MINE_ARM,
    SFX_ALARM, SFX_LEVEL, SFX_VICTORY, SFX_GAMEOVER, SFX_BOMB, SFX_GUN, SFX_DEFLECT, SFX_UPGRADE
};
enum { MUS_OFF, MUS_TITLE, MUS_GAME };

void audioInit(void);
void audioShutdown(void);
void audioSfx(int id, float pan);          /* pan -1 (sx) .. +1 (dx) */
void audioEngine(float level);             /* spinta 0..1, chiamata ogni frame */
void audioMusic(int mode);
void audioDuck(float level);               /* volume musica 0..1 (pausa, vittoria) */

/* sintetizzatore (usato anche dal test su PC) */
void synthRender(short *out, int frames);  /* stereo interleaved */
void synthReset(void);

#endif

#ifdef NL_PROF
extern volatile unsigned audioProfUs;   /* tempo di sintesi per blocco (us) */
#endif
