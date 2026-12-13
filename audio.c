/* ==========================================================================
 * Neon Lander - audio procedurale
 * Tutto e' sintetizzato in tempo reale (nessun file audio):
 *  - colonna sonora techno "spaziale" a 118 BPM in La minore: pad lenti
 *    filtrati, basso in levare, cassa morbida, hi-hat leggeri, arpeggio
 *    con eco ping-pong. Sezioni che si alternano (intro, groove, pieno,
 *    pausa). Volume basso, non invasiva.
 *  - effetti: motore (rumore filtrato), esplosione, atterraggio, bonus,
 *    spari, allarmi, jingle di vittoria e di game over.
 * Il sintetizzatore e' portabile: su PC si compila per generare WAV di test.
 * ========================================================================== */
#include "audio.h"
#include <math.h>
#include <string.h>
#ifdef __psp__
#include <pspkernel.h>
#include <pspaudio.h>
#endif

#define SR   44100.0f
#define PI2  6.2831853f

/* ---------- utilita' ---------- */
static unsigned nzS = 0x2545F491u;
static inline float noise(void) {
    nzS ^= nzS << 13; nzS ^= nzS >> 17; nzS ^= nzS << 5;
    return (float)(int)nzS * (1.0f / 2147483648.0f);
}
static unsigned rS = 0x9E3779B9u;
static unsigned rr(void) { rS ^= rS << 13; rS ^= rS >> 17; rS ^= rS << 5; return rS; }

#define SINN 1024
static float sinTab[SINN + 1];
static inline float fsin(float ph) {               /* ph in [0,1) */
    float f = ph * (float)SINN, t;
    int i = (int)f;
    t = f - (float)i;
    i &= SINN - 1;
    return sinTab[i] + (sinTab[i + 1] - sinTab[i]) * t;
}
static inline float blep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
static inline float sawB(float ph, float dt) { return 2.0f * ph - 1.0f - blep(ph, dt); }
static inline float wrap(float p) { return p >= 1.0f ? p - 1.0f : p; }
static float mtof(float m) { return 440.0f * powf(2.0f, (m - 69.0f) / 12.0f); }
static float decayMul(float perSec) { return expf(-perSec / SR); }

typedef struct { float lp, bp; } SVF;
static inline float cutF(float fc) {
    float f = PI2 * fc / SR;
    return f > 0.95f ? 0.95f : f;
}
static inline float svfLP(SVF *s, float in, float f, float damp) {
    float hp;
    s->lp += f * s->bp;
    hp = in - s->lp - damp * s->bp;
    s->bp += f * hp;
    return s->lp;
}

/* ==========================================================================
 * EFFETTI: voci generiche one-shot
 * ========================================================================== */
enum { W_SINE, W_SQUARE, W_SAW, W_TRI, W_NOISE };
typedef struct {
    int on, wave, delay, len, filt;
    float ph, f, fEnd, fMul;
    float amp, aMul, att, attInc;
    float panL, panR;
    float cut, cutEnd, cutMul;
    float vibDepth, vibPh, vibRate;
    SVF s;
} SV;
#define NSV 24
static SV voices[NSV];

#define QN 64
static SV queue[QN];
static volatile int qW, qR;

static void push(SV *v) {
    int n = (qW + 1) % QN;
    if (n == qR) return;                 /* coda piena: scarta */
    queue[qW] = *v;
#ifdef __GNUC__
    __asm__ __volatile__("" ::: "memory");   /* la voce e' scritta prima dell'indice */
#endif
    qW = n;
}

static void vInit(SV *v, int wave, float f, float amp, float decayPerSec, float lenSec, float pan) {
    memset(v, 0, sizeof(*v));
    v->on = 1; v->wave = wave; v->f = f; v->fEnd = f; v->fMul = 1.0f;
    v->amp = amp; v->aMul = decayMul(decayPerSec);
    v->att = 0.0f; v->attInc = 1.0f / (0.004f * SR);
    v->len = (int)(lenSec * SR);
    if (pan < -1.0f) pan = -1.0f;
    if (pan > 1.0f) pan = 1.0f;
    v->panL = 0.5f * (1.0f - pan) + 0.25f; v->panR = 0.5f * (1.0f + pan) + 0.25f;
    v->cutMul = 1.0f;
}
static void vGlide(SV *v, float fEnd, float ratePerSec) { v->fEnd = fEnd; v->fMul = decayMul(ratePerSec); }
static void vFilt(SV *v, float cut, float cutEnd, float ratePerSec) {
    v->filt = 1; v->cut = cut; v->cutEnd = cutEnd; v->cutMul = decayMul(ratePerSec);
}
static void vDelay(SV *v, float sec) { v->delay = (int)(sec * SR); }

static void pluck(float midi, float delay, float amp, float pan, int wave, float dec, float len) {
    SV v;
    vInit(&v, wave, mtof(midi), amp, dec, len, pan);
    vFilt(&v, 5000.0f, 900.0f, 6.0f);
    vDelay(&v, delay);
    push(&v);
}

void audioSfx(int id, float pan) {
    SV v;
    int i;
    switch (id) {
    case SFX_UI:
        vInit(&v, W_SINE, 1320.0f, 0.22f, 40.0f, 0.07f, pan); push(&v);
        break;
    case SFX_START:
        vInit(&v, W_SINE, 660.0f, 0.2f, 12.0f, 0.2f, pan); push(&v);
        vInit(&v, W_SINE, 990.0f, 0.2f, 8.0f, 0.3f, pan); vDelay(&v, 0.08f); push(&v);
        break;
    case SFX_EXPLODE:
        vInit(&v, W_NOISE, 0.0f, 0.95f, 1.6f, 2.2f, pan); vFilt(&v, 5000.0f, 90.0f, 2.8f); push(&v);
        vInit(&v, W_SINE, 85.0f, 0.85f, 3.5f, 1.2f, pan); vGlide(&v, 28.0f, 3.0f); push(&v);
        vInit(&v, W_NOISE, 0.0f, 0.35f, 22.0f, 0.25f, pan); push(&v);
        break;
    case SFX_LAND:
    case SFX_SAFE_LAND:
        vInit(&v, W_SINE, 115.0f, id == SFX_LAND ? 0.6f : 0.4f, 16.0f, 0.35f, pan); vGlide(&v, 45.0f, 18.0f); push(&v);
        vInit(&v, W_NOISE, 0.0f, 0.22f, 22.0f, 0.25f, pan); vFilt(&v, 900.0f, 200.0f, 8.0f); push(&v);
        break;
    case SFX_PERFECT:
        vInit(&v, W_SINE, 1318.5f, 0.16f, 2.6f, 1.6f, pan); vDelay(&v, 0.05f); push(&v);
        vInit(&v, W_SINE, 1975.5f, 0.13f, 2.8f, 1.6f, pan); vDelay(&v, 0.12f); push(&v);
        vInit(&v, W_SINE, 2637.0f, 0.06f, 3.0f, 1.4f, pan); vDelay(&v, 0.19f); push(&v);
        break;
    case SFX_FUEL:
        for (i = 0; i < 3; i++) {
            vInit(&v, W_SQUARE, i == 0 ? 523.3f : (i == 1 ? 659.3f : 784.0f), 0.10f, 10.0f, 0.12f, pan);
            vFilt(&v, 3200.0f, 1500.0f, 6.0f); vDelay(&v, 0.065f * (float)i); push(&v);
        }
        break;
    case SFX_LIFE: {
        static const float N[7] = { 72, 76, 79, 84, 88, 91, 96 };
        for (i = 0; i < 7; i++) {
            vInit(&v, W_SINE, mtof(N[i]), 0.15f, 4.0f, 0.9f, pan + (i & 1 ? 0.3f : -0.3f));
            vDelay(&v, 0.055f * (float)i); push(&v);
        }
        vInit(&v, W_NOISE, 0.0f, 0.05f, 2.5f, 1.0f, pan); vFilt(&v, 9000.0f, 6000.0f, 1.0f); push(&v);
        break;
    }
    case SFX_GUN:
        /* colpo del cannoncino: piccolo e morbido, non invadente */
        vInit(&v, W_TRI, 1500.0f, 0.10f, 14.0f, 0.12f, pan); vGlide(&v, 500.0f, 18.0f); push(&v);
        vInit(&v, W_NOISE, 0.0f, 0.04f, 30.0f, 0.06f, pan); vFilt(&v, 4000.0f, 1500.0f, 20.0f); push(&v);
        break;
    case SFX_DEFLECT:
        vInit(&v, W_SINE, 2200.0f, 0.09f, 8.0f, 0.25f, pan); vGlide(&v, 3300.0f, 6.0f); push(&v);
        vInit(&v, W_SINE, 3300.0f, 0.04f, 8.0f, 0.25f, pan); vDelay(&v, 0.03f); push(&v);
        break;
    case SFX_UPGRADE:
        vInit(&v, W_TRI, 523.3f, 0.14f, 3.5f, 0.5f, pan); push(&v);
        vInit(&v, W_TRI, 659.3f, 0.13f, 3.5f, 0.5f, pan); vDelay(&v, 0.08f); push(&v);
        vInit(&v, W_TRI, 784.0f, 0.12f, 3.5f, 0.5f, pan); vDelay(&v, 0.16f); push(&v);
        vInit(&v, W_SQUARE, 1046.5f, 0.06f, 2.5f, 0.8f, pan); vDelay(&v, 0.24f); vFilt(&v, 3000.0f, 1200.0f, 2.0f); push(&v);
        break;
    case SFX_BOMB:
        /* onda d'urto: tonfo profondo, soffio che si apre, coda metallica */
        vInit(&v, W_SINE, 70.0f, 0.95f, 2.2f, 1.6f, pan); vGlide(&v, 24.0f, 2.5f); push(&v);
        vInit(&v, W_NOISE, 0.0f, 0.7f, 2.4f, 1.4f, pan); vFilt(&v, 300.0f, 7000.0f, 3.0f); push(&v);
        vInit(&v, W_SAW, 220.0f, 0.12f, 3.0f, 0.9f, pan); vGlide(&v, 55.0f, 4.0f); vFilt(&v, 2500.0f, 300.0f, 4.0f); push(&v);
        vInit(&v, W_SINE, 1760.0f, 0.05f, 4.0f, 0.8f, pan); vGlide(&v, 880.0f, 3.0f); vDelay(&v, 0.05f); push(&v);
        break;
    case SFX_SHIELD_ON:
        vInit(&v, W_SINE, 300.0f, 0.2f, 3.0f, 0.6f, pan); vGlide(&v, 1100.0f, 6.0f);
        v.vibDepth = 0.02f; v.vibRate = 18.0f / SR; push(&v);
        vInit(&v, W_TRI, 600.0f, 0.08f, 3.0f, 0.6f, pan); vGlide(&v, 2200.0f, 6.0f); push(&v);
        break;
    case SFX_SHIELD_HIT:
        vInit(&v, W_SINE, 523.0f, 0.18f, 5.0f, 0.8f, pan); push(&v);
        vInit(&v, W_SINE, 737.0f, 0.13f, 6.0f, 0.7f, pan); push(&v);
        vInit(&v, W_SINE, 1187.0f, 0.10f, 7.0f, 0.6f, pan); push(&v);
        vInit(&v, W_NOISE, 0.0f, 0.3f, 25.0f, 0.2f, pan); vFilt(&v, 3500.0f, 800.0f, 10.0f); push(&v);
        break;
    case SFX_SHOT:
        vInit(&v, W_SQUARE, 1100.0f, 0.09f, 9.0f, 0.24f, pan); vGlide(&v, 170.0f, 12.0f);
        vFilt(&v, 2600.0f, 900.0f, 8.0f); push(&v);
        break;
    case SFX_MINE_ARM:
        vInit(&v, W_SQUARE, 1480.0f, 0.06f, 20.0f, 0.05f, pan); vFilt(&v, 3000.0f, 3000.0f, 1.0f); push(&v);
        vInit(&v, W_SQUARE, 1480.0f, 0.06f, 20.0f, 0.05f, pan); vFilt(&v, 3000.0f, 3000.0f, 1.0f); vDelay(&v, 0.1f); push(&v);
        break;
    case SFX_ALARM:
        vInit(&v, W_SQUARE, 880.0f, 0.055f, 6.0f, 0.09f, pan); vFilt(&v, 2400.0f, 2400.0f, 1.0f); push(&v);
        vInit(&v, W_SQUARE, 660.0f, 0.055f, 6.0f, 0.09f, pan); vFilt(&v, 2400.0f, 2400.0f, 1.0f); vDelay(&v, 0.12f); push(&v);
        break;
    case SFX_LEVEL:
        vInit(&v, W_SINE, 440.0f, 0.12f, 3.0f, 0.9f, pan); push(&v);
        vInit(&v, W_SINE, 659.3f, 0.11f, 3.0f, 0.9f, pan); vDelay(&v, 0.12f); push(&v);
        vInit(&v, W_SINE, 880.0f, 0.10f, 3.0f, 1.0f, pan); vDelay(&v, 0.24f); push(&v);
        break;
    case SFX_VICTORY: {
        /* arpeggio luminoso in La maggiore + accordo che sfuma */
        static const float A[6] = { 69, 73, 76, 81, 85, 88 };
        for (i = 0; i < 6; i++) pluck(A[i], 0.09f * (float)i, 0.15f, (i & 1) ? 0.35f : -0.35f, W_SAW, 5.0f, 0.6f);
        for (i = 0; i < 3; i++) {
            vInit(&v, W_TRI, mtof(A[i + 3]), 0.085f, 1.3f, 2.4f, (float)(i - 1) * 0.5f);
            vDelay(&v, 0.56f); push(&v);
        }
        vInit(&v, W_SINE, mtof(45), 0.25f, 2.0f, 1.6f, 0.0f); vDelay(&v, 0.56f); push(&v);
        for (i = 0; i < 4; i++) {
            vInit(&v, W_SINE, mtof(93.0f + (float)(i * 3)), 0.035f, 5.0f, 0.4f, (i & 1) ? 0.7f : -0.7f);
            vDelay(&v, 0.7f + 0.11f * (float)i); push(&v);
        }
        break;
    }
    case SFX_GAMEOVER: {
        static const float G[5] = { 69, 67, 64, 60, 57 };
        for (i = 0; i < 5; i++) {
            vInit(&v, W_TRI, mtof(G[i]), 0.17f, i == 4 ? 1.0f : 3.0f, i == 4 ? 2.5f : 0.6f, 0.0f);
            vDelay(&v, 0.24f * (float)i); push(&v);
        }
        vInit(&v, W_SINE, mtof(33), 0.3f, 1.2f, 2.5f, 0.0f); vDelay(&v, 0.96f); push(&v);
        break;
    }
    default: break;
    }
}

/* ==========================================================================
 * MUSICA
 * ========================================================================== */
static volatile int musMode = MUS_OFF;
static volatile float duckTarget = 1.0f;
static volatile float engTarget = 0.0f;
static float musGain, engLvl;

void audioMusic(int mode) { musMode = mode; }
void audioDuck(float level) { duckTarget = level; }
void audioEngine(float level) { engTarget = level; }

#define STEP_LEN 5605          /* 1/16 a 118 BPM */
static int stepPos, step;

/* accordi (2 battute ciascuno): Am9, Fmaj7, Cmaj7, Em7 */
static const float CH_BASS[4] = { 45, 41, 48, 40 };
static const float CH_PAD[4][4] = {
    { 57, 60, 64, 71 }, { 53, 57, 60, 64 }, { 55, 60, 64, 71 }, { 52, 55, 59, 62 }
};

/* cassa */
static float kPh, kF, kEnv, kFm, kEm;
/* hat */
static float hEnv, hMul; static SVF hS;
/* clap */
static float cEnv, cMul; static SVF cS;
/* basso */
static float bPh, bF, bEnv, bFe, bEm, bFm; static SVF bS;
/* pad */
static float pPh[8], pF[8], pT[8], pLfo; static SVF pSL, pSR;
/* arpeggio + eco */
static float aPh, aF, aEnv, aFe, aEm, aFm; static SVF aS;
static int arpPat[16], arpMode;
#define DLEN (STEP_LEN * 3)
static float dL[DLEN], dR[DLEN];
static int dPos;
/* motore */
static SVF eS, eS2; static float ePh;

static int flags;
enum { F_PAD = 1, F_BASS = 2, F_KICK = 4, F_HAT = 8, F_ARP = 16, F_CLAP = 32, F_ARP8 = 64, F_HATL = 128 };

static void newArp(void) {
    int i;
    arpMode = (int)(rr() % 4);
    for (i = 0; i < 16; i++) {
        switch (arpMode) {
        case 0: arpPat[i] = i % 4; break;                              /* su */
        case 1: arpPat[i] = 3 - (i % 4); break;                        /* giu */
        case 2: { int k = i % 6; arpPat[i] = k < 4 ? k : 6 - k; break; } /* su-giu */
        default: arpPat[i] = (int)(rr() % 5); break;                   /* casuale (4 = ottava) */
        }
    }
}

static void sectionFlags(int bar) {
    int sec = bar / 8;
    if (musMode == MUS_TITLE) {
        flags = F_PAD | F_ARP8 | ((bar % 16) >= 8 ? F_HATL : 0);
        return;
    }
    if (sec == 0) { flags = F_PAD | F_ARP8; return; }
    switch ((sec - 1) % 4) {
    case 0: flags = F_PAD | F_BASS | F_KICK | F_HAT; break;
    case 1: flags = F_PAD | F_BASS | F_KICK | F_HAT | F_ARP | F_CLAP; break;
    case 2: flags = F_PAD | F_ARP8 | F_HATL; break;
    default: flags = F_PAD | F_BASS | F_KICK | F_HAT | F_ARP; break;
    }
}

static void onStep(void) {
    int s = step % 16, bar = step / 16, ch = (bar / 2) % 4, i;
    if (s == 0) {
        if (bar % 8 == 0) newArp();
        sectionFlags(bar);
        if (bar % 2 == 0)
            for (i = 0; i < 8; i++) pT[i] = mtof(CH_PAD[ch][i & 3]) * (i < 4 ? 0.996f : 1.004f);
    }
    if ((flags & F_KICK) && (s % 4) == 0) { kEnv = 1.0f; kF = 160.0f; kPh = 0.0f; }
    if (flags & (F_HAT | F_HATL)) {
        if ((s % 4) == 2) { hEnv = (flags & F_HAT) ? 1.0f : 0.6f; hMul = decayMul(16.0f); }
        else if ((flags & F_HAT) && (s & 1)) { hEnv = 0.45f; hMul = decayMul(70.0f); }
    }
    if ((flags & F_CLAP) && (s == 4 || s == 12)) { cEnv = 1.0f; cMul = decayMul(14.0f); }
    if ((flags & F_BASS) && (s % 4 == 2 || ((flags & F_ARP) && s == 15) || ((bar & 1) && s == 11))) {
        bF = mtof(CH_BASS[ch] + ((s == 14 && (bar & 3) == 3) ? 12.0f : 0.0f));
        bEnv = 1.0f; bFe = 1.0f;
    }
    if (((flags & F_ARP) || ((flags & F_ARP8) && !(s & 1)))) {
        int k = arpPat[s];
        float m = k < 4 ? CH_PAD[ch][k] + 12.0f : CH_PAD[ch][0] + 24.0f;
        aF = mtof(m); aEnv = 1.0f; aFe = 1.0f;
    }
}

void synthReset(void) {
    int i;
    for (i = 0; i <= SINN; i++) sinTab[i] = sinf(PI2 * (float)i / (float)SINN);
    memset(voices, 0, sizeof(voices));
    qW = qR = 0;
    stepPos = 0; step = 0;
    kFm = decayMul(30.0f); kEm = decayMul(7.0f);
    bEm = decayMul(5.5f); bFm = decayMul(13.0f);
    aEm = decayMul(9.0f); aFm = decayMul(16.0f);
    kEnv = hEnv = cEnv = bEnv = aEnv = 0.0f;
    for (i = 0; i < 8; i++) { pF[i] = pT[i] = mtof(CH_PAD[0][i & 3]); pPh[i] = (float)i * 0.13f; }
    memset(dL, 0, sizeof(dL)); memset(dR, 0, sizeof(dR)); dPos = 0;
    musGain = 0.0f; engLvl = 0.0f;
    newArp();
    sectionFlags(0);
}

static inline float softclip(float x) {
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

void synthRender(short *out, int frames) {
    int n, i;
    float musTarget;
    /* nuove voci dalla coda */
    while (qR != qW) {
        for (i = 0; i < NSV; i++) if (!voices[i].on) break;
        if (i == NSV) {                   /* ruba la voce piu' debole */
            int w = 0;
            for (i = 1; i < NSV; i++) if (voices[i].amp < voices[w].amp) w = i;
            i = w;
        }
        voices[i] = queue[qR];
        qR = (qR + 1) % QN;
    }
    musTarget = (musMode == MUS_OFF ? 0.0f : (musMode == MUS_TITLE ? 0.75f : 0.55f)) * duckTarget;

    for (n = 0; n < frames; n++) {
        float L = 0.0f, R = 0.0f, m, x;
        /* ---- sequencer ---- */
        if (musMode != MUS_OFF) {
            if (stepPos == 0) onStep();
            if (++stepPos >= STEP_LEN) { stepPos = 0; step++; }
        }
        musGain += (musTarget - musGain) * 0.00008f;

        if (musGain > 0.0005f) {
            float mL = 0.0f, mR = 0.0f;
            /* cassa */
            if (kEnv > 0.0003f) {
                kF = 46.0f + (kF - 46.0f) * kFm;
                kPh = wrap(kPh + kF / SR);
                x = fsin(kPh) * kEnv * 0.55f;
                mL += x; mR += x;
                kEnv *= kEm;
            }
            /* hat */
            if (hEnv > 0.0005f) {
                float nz = noise();
                x = (nz - svfLP(&hS, nz, 0.55f, 1.0f)) * hEnv * 0.05f;
                mL += x * 0.8f; mR += x * 1.1f;
                hEnv *= hMul;
            }
            /* clap */
            if (cEnv > 0.0005f) {
                float nz = noise();
                svfLP(&cS, nz, cutF(1500.0f), 0.5f);
                x = cS.bp * cEnv * 0.12f;
                mL += x; mR += x;
                cEnv *= cMul;
            }
            /* basso */
            if (bEnv > 0.0005f) {
                float dt = bF / SR;
                bPh = wrap(bPh + dt);
                x = svfLP(&bS, sawB(bPh, dt), cutF(110.0f + 900.0f * bFe), 0.7f) * bEnv * 0.30f;
                mL += x; mR += x;
                bEnv *= bEm; bFe *= bFm;
            }
            /* pad: 8 saw stonate, filtro che respira */
            {
                float sL = 0.0f, sR = 0.0f, fc;
                for (i = 0; i < 8; i++) {
                    float dt;
                    pF[i] += (pT[i] - pF[i]) * 0.00012f;
                    dt = pF[i] / SR;
                    pPh[i] = wrap(pPh[i] + dt);
                    if (i < 4) sL += sawB(pPh[i], dt); else sR += sawB(pPh[i], dt);
                }
                pLfo = wrap(pLfo + 0.06f / SR);
                fc = cutF(520.0f + 380.0f * fsin(pLfo));
                x = (flags & F_PAD) ? 0.055f : 0.0f;
                mL += svfLP(&pSL, sL, fc, 0.9f) * x;
                mR += svfLP(&pSR, sR, fc, 0.9f) * x;
            }
            /* arpeggio con eco ping-pong */
            {
                float a = 0.0f, eL, eR;
                if (aEnv > 0.0005f) {
                    float dt = aF / SR, sq;
                    aPh = wrap(aPh + dt);
                    sq = sawB(aPh, dt) - sawB(wrap(aPh + 0.5f), dt);    /* onda quadra */
                    a = svfLP(&aS, sq, cutF(700.0f + 2600.0f * aFe), 0.8f) * aEnv * 0.075f;
                    aEnv *= aEm; aFe *= aFm;
                }
                eL = dL[dPos]; eR = dR[dPos];
                dL[dPos] = a + eR * 0.45f;
                dR[dPos] = eL * 0.45f;
                if (++dPos >= DLEN) dPos = 0;
                mL += a + eL * 0.5f; mR += a * 0.8f + eR * 0.6f;
            }
            L += mL * musGain; R += mR * musGain;
        }

        /* ---- motore ---- */
        engLvl += (engTarget - engLvl) * 0.0012f;
        if (engLvl > 0.002f) {
            float nz = noise(), rumble;
            m = svfLP(&eS, nz, cutF(220.0f + 1300.0f * engLvl), 0.6f);
            m = svfLP(&eS2, m, cutF(260.0f + 1500.0f * engLvl), 0.8f);
            ePh = wrap(ePh + (42.0f + 18.0f * engLvl) / SR);
            rumble = fsin(ePh) * (0.6f + 0.4f * nz);
            x = (m * 1.6f + rumble * 0.35f) * engLvl * 0.30f;
            L += x; R += x;
        }

        /* ---- voci effetti ---- */
        for (i = 0; i < NSV; i++) {
            SV *v = &voices[i];
            float s, ph;
            if (!v->on) continue;
            if (v->delay > 0) { v->delay--; continue; }
            if (v->len-- <= 0 || v->amp < 0.0002f) { v->on = 0; continue; }
            v->f = v->fEnd + (v->f - v->fEnd) * v->fMul;
            ph = v->f / SR;
            if (v->vibDepth > 0.0f) { v->vibPh = wrap(v->vibPh + v->vibRate); ph *= 1.0f + v->vibDepth * fsin(v->vibPh); }
            v->ph = wrap(v->ph + ph);
            switch (v->wave) {
            case W_SINE:   s = fsin(v->ph); break;
            case W_SQUARE: s = sawB(v->ph, ph) - sawB(wrap(v->ph + 0.5f), ph); break;
            case W_SAW:    s = sawB(v->ph, ph); break;
            case W_TRI:    s = 4.0f * (v->ph < 0.5f ? v->ph : 1.0f - v->ph) - 1.0f; break;
            default:       s = noise(); break;
            }
            if (v->filt) {
                v->cut = v->cutEnd + (v->cut - v->cutEnd) * v->cutMul;
                s = svfLP(&v->s, s, cutF(v->cut), 0.7f);
            }
            if (v->att < 1.0f) { v->att += v->attInc; if (v->att > 1.0f) v->att = 1.0f; }
            s *= v->amp * v->att;
            v->amp *= v->aMul;
            /* coda morbida negli ultimi 10 ms */
            if (v->len < 441) s *= (float)v->len / 441.0f;
            L += s * v->panL; R += s * v->panR;
        }

        L = softclip(L * 1.25f); R = softclip(R * 1.25f);
        out[2 * n] = (short)(L * 30000.0f);
        out[2 * n + 1] = (short)(R * 30000.0f);
    }
}

/* ==========================================================================
 * Uscita audio PSP (thread dedicato)
 * ========================================================================== */
#ifdef __psp__
#define ABUF 256              /* blocchi corti: il thread audio ruba poco tempo per volta */
static short __attribute__((aligned(64))) abuf[2][ABUF * 2];
static int audCh = -1, audTh = -1;
static volatile int audRun;
#ifdef NL_PROF
volatile unsigned audioProfUs;
#endif

static int audioThread(SceSize args, void *argp) {
    int b = 0;
    (void)args; (void)argp;
    {   /* FPU: azzera i numeri denormali invece di gestirli (lentissimi) */
        unsigned fcr;
        __asm__ __volatile__("cfc1 %0, $31" : "=r"(fcr));
        fcr |= 1u << 24;
        __asm__ __volatile__("ctc1 %0, $31" : : "r"(fcr));
    }
    while (audRun) {
#ifdef NL_PROF
        unsigned t0 = sceKernelGetSystemTimeLow();
        synthRender(abuf[b], ABUF);
        {
            unsigned dt = sceKernelGetSystemTimeLow() - t0;
            audioProfUs = (audioProfUs * 7 + dt) / 8;
        }
#else
        synthRender(abuf[b], ABUF);
#endif
        sceKernelDcacheWritebackRange(abuf[b], sizeof(abuf[b]));
        sceAudioOutputPannedBlocking(audCh, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX, abuf[b]);
        b ^= 1;
    }
    return 0;
}

void audioInit(void) {
    synthReset();
    audCh = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, ABUF, PSP_AUDIO_FORMAT_STEREO);
    if (audCh < 0) return;
    audRun = 1;
    audTh = sceKernelCreateThread("nl_audio", audioThread, 0x12, 0x10000, PSP_THREAD_ATTR_USER, 0);
    if (audTh >= 0) sceKernelStartThread(audTh, 0, 0);
}

void audioShutdown(void) {
    SceUInt to = 500000;
    if (audTh < 0) return;
    audRun = 0;
    sceKernelWaitThreadEnd(audTh, &to);
    sceAudioChRelease(audCh);
    audTh = -1;
}
#else
void audioInit(void) { synthReset(); }
void audioShutdown(void) {}
#endif
