/* ==========================================================================
 * NEON LANDER PSP
 * Gioco arcade di atterraggio al neon per PSP. Rendering hardware con la GPU (sceGu):
 * linee con alone additivo, sfumature, parallasse, particelle.
 *
 * Mondo procedurale continuo: ogni livello parte dalla base su cui sei
 * atterrato. Nemici (droni, mine, cacciatori, torrette), bonus, armi di bordo
 * potenziabili con i punti, navicelle sbloccabili, modalita' normale/hardcore.
 * Colonna sonora ed effetti sintetizzati in tempo reale (audio.c).
 *
 * Controlli: SX/DX o analogico ruota, X propulsore, QUADRATO spinta fine,
 * O bomba, TRIANGOLO studio mappa, START pausa.
 * ========================================================================== */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <psppower.h>
#include <pspiofilemgr.h>
#include <psputility.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "audio.h"

PSP_MODULE_INFO("NeonLander", 0, 2, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);

#define SCR_W 480
#define SCR_H 272
#define BUF_W 512
#define WORLD_H 272.0f
#define GSTEP 4
#define GMAX 640

/* fisica (unita: pixel e frame a 60 Hz) */
#define THRUST    0.120f
#define ROT_SPD   0.055f
#define FUEL_BURN 0.23f      /* 100 di carburante = ~7.2 s di spinta piena */
#define VMAX      4.0f

static int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static float angNorm(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

/* ---------- random ---------- */
static unsigned rngS = 1;        /* generazione livelli (deterministico) */
static unsigned fxS = 7;         /* effetti visivi */
static unsigned rnd(void) { rngS ^= rngS << 13; rngS ^= rngS >> 17; rngS ^= rngS << 5; return rngS; }
static float frand(void) { return (float)(rnd() & 0xFFFFFF) / 16777216.0f; }
static float frange(float a, float b) { return a + (b - a) * frand(); }
static int irange(int a, int b) { return a + (int)(rnd() % (unsigned)(b - a + 1)); }
static unsigned fxr(void) { fxS ^= fxS << 13; fxS ^= fxS >> 17; fxS ^= fxS << 5; return fxS; }
static float fxf(float a, float b) { return a + (b - a) * ((float)(fxr() & 0xFFFF) / 65536.0f); }

/* ---------- colori (GU: 0xAABBGGRR) ---------- */
#define RGBA(r, g, b, a) ((unsigned)((((unsigned)(a) & 255u) << 24) | (((unsigned)(b) & 255u) << 16) | \
                                     (((unsigned)(g) & 255u) << 8) | ((unsigned)(r) & 255u)))
static unsigned colA(unsigned c, int a) { return (c & 0x00FFFFFFu) | ((unsigned)clampi(a, 0, 255) << 24); }
static unsigned colMix(unsigned a, unsigned b, float t) {
    int i; unsigned out = 0;
    for (i = 0; i < 32; i += 8) {
        int ca = (int)((a >> i) & 255u), cb = (int)((b >> i) & 255u);
        out |= (unsigned)clampi((int)(ca + (cb - ca) * t), 0, 255) << i;
    }
    return out;
}

static const unsigned C_WHITE = RGBA(240, 250, 255, 255);
static const unsigned C_DIM   = RGBA(120, 140, 160, 255);
static const unsigned C_TXT   = RGBA(215, 232, 245, 255);
static const unsigned C_GOOD  = RGBA(80, 255, 140, 255);
static const unsigned C_BAD   = RGBA(255, 70, 60, 255);
static const unsigned C_WARNC = RGBA(255, 200, 50, 255);
static const unsigned C_MSG   = RGBA(255, 240, 170, 255);
static const unsigned C_FLAME = RGBA(255, 150, 40, 255);
static const unsigned C_FLAME2= RGBA(255, 235, 150, 255);
static const unsigned C_DRONE = RGBA(255, 50, 220, 255);
static const unsigned C_MINE  = RGBA(255, 130, 30, 255);
static const unsigned C_HUNT  = RGBA(255, 40, 80, 255);
static const unsigned C_SHOT  = RGBA(255, 120, 170, 255);
static const unsigned C_TURR  = RGBA(255, 95, 40, 255);
static const unsigned C_BOMB  = RGBA(205, 150, 255, 255);
static const unsigned C_GUN   = RGBA(255, 225, 80, 255);
static const unsigned C_ORB   = RGBA(110, 255, 225, 255);

static unsigned padColor(int m) {
    return m == 1 ? RGBA(60, 255, 130, 255) : (m == 2 ? RGBA(255, 210, 40, 255) : RGBA(255, 70, 70, 255));
}

typedef struct {
    unsigned line, glow, fillTop, fillMid, fillBot, skyTop, skyBot, mtnFar, mtnNear, planet;
} Pal;
static const Pal PALS[4] = {
    /* ciano */
    { RGBA(160, 248, 255, 255), RGBA(0, 200, 255, 255), RGBA(8, 44, 62, 255), RGBA(3, 16, 26, 255), RGBA(1, 3, 8, 255),
      RGBA(5, 3, 20, 255), RGBA(4, 20, 38, 255), RGBA(12, 28, 54, 255), RGBA(7, 17, 34, 255), RGBA(70, 150, 255, 255) },
    /* viola */
    { RGBA(230, 195, 255, 255), RGBA(150, 80, 255, 255), RGBA(36, 16, 64, 255), RGBA(14, 6, 28, 255), RGBA(3, 1, 8, 255),
      RGBA(9, 3, 22, 255), RGBA(28, 8, 44, 255), RGBA(36, 16, 62, 255), RGBA(22, 10, 42, 255), RGBA(255, 120, 200, 255) },
    /* azzurro ghiaccio */
    { RGBA(205, 228, 255, 255), RGBA(70, 130, 255, 255), RGBA(14, 28, 68, 255), RGBA(5, 11, 30, 255), RGBA(1, 2, 8, 255),
      RGBA(2, 4, 16, 255), RGBA(8, 22, 50, 255), RGBA(16, 32, 72, 255), RGBA(10, 20, 46, 255), RGBA(120, 255, 220, 255) },
    /* argento lunare */
    { RGBA(235, 240, 248, 255), RGBA(130, 150, 185, 255), RGBA(30, 34, 44, 255), RGBA(12, 13, 18, 255), RGBA(2, 2, 4, 255),
      RGBA(3, 3, 8, 255), RGBA(14, 16, 26, 255), RGBA(26, 28, 40, 255), RGBA(16, 17, 26, 255), RGBA(255, 170, 90, 255) },
};
static const Pal *pal = &PALS[0];

/* ==========================================================================
 * GPU: display list, texture, batch di triangoli
 * ========================================================================== */
static unsigned int __attribute__((aligned(16))) gList[262144];

typedef struct { float u, v; unsigned c; float x, y, z; } TV;
/* Vertici trasformati (proiezione ortografica) invece del "through mode":
 * sulla PSP vera in through mode le coordinate negative (oggetti che escono
 * dal bordo sinistro/superiore) si avvolgono e producono triangoli "tirati".
 * Con la trasformazione la GPU usa la guard band e taglia correttamente.
 * -DNL_THROUGH ripristina il vecchio modo (per confronto). */
#ifdef NL_THROUGH
#define TVF (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#else
#define TVF (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)
#endif
#define VPOOL 40000
static TV __attribute__((aligned(16))) vpool[VPOOL];
static int vpUsed, vbStart;
#ifdef NL_PROF
static int profBatches;
#endif

/* texture a 8 bit con palette (bianco, alfa = indice): identiche alle 8888 ma
 * 4 volte piu' piccole, swizzlate e in VRAM -> stanno nella cache texture della GPU */
static unsigned char __attribute__((aligned(16))) texGlow[64 * 64];
static unsigned char __attribute__((aligned(16))) texFont[128 * 64];
static void *vtGlow, *vtFont;
#include "title_tex.h"                /* logo NEON LANDER e sottotitolo della locandina */
static void *vtTT, *vtTTG, *vtTS[2], *vtTSG[2];   /* sottotitolo: [0] italiano, [1] inglese */

/* testi del gioco: lang.h e' generato da tools/lang (it.json, en.json) */
#include "lang.h"
enum { LANG_IT, LANG_EN };
static int lang = LANG_EN;
#define T(id) (STR[lang][id])
static unsigned *vClut;

enum { TX_NONE, TX_GLOW, TX_FONT, TX_TT, TX_TTG, TX_TS, TX_TSG };
enum { BL_ALPHA, BL_ADD };
static int curTx = -1, curBl = -1;

static void flushBatch(void) {
    int n = vpUsed - vbStart;
    if (n > 0) {
        /* sceGuDrawArray fa partire subito la GPU (aggiorna lo stall address):
         * i vertici vanno scritti in RAM adesso, non a fine fotogramma,
         * altrimenti la GPU legge dati vecchi rimasti nella cache CPU. */
        sceKernelDcacheWritebackRange(&vpool[vbStart], (unsigned)n * sizeof(TV));
        sceGuDrawArray(GU_TRIANGLES, TVF, n, 0, &vpool[vbStart]);
#ifdef NL_PROF
        profBatches++;
#endif
    }
    vbStart = vpUsed;
}

static void setState(int tx, int bl) {
    if (tx == curTx && bl == curBl) return;
    flushBatch();
    if (tx != curTx) {
        if (tx == TX_NONE) {
            sceGuDisable(GU_TEXTURE_2D);
        } else {
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexMode(GU_PSM_T8, 0, 0, 1);
            if (tx == TX_GLOW) {
                sceGuTexImage(0, 64, 64, 64, vtGlow);
                sceGuTexFilter(GU_LINEAR, GU_LINEAR);
#ifndef NL_THROUGH
                sceGuTexScale(1.0f / 64.0f, 1.0f / 64.0f);   /* UV in texel -> 0..1 */
#endif
            } else if (tx == TX_FONT) {
                sceGuTexImage(0, 128, 64, 128, vtFont);
                sceGuTexFilter(GU_NEAREST, GU_NEAREST);
#ifndef NL_THROUGH
                sceGuTexScale(1.0f / 128.0f, 1.0f / 64.0f);
#endif
            } else {
                int h = (tx == TX_TT || tx == TX_TTG) ? 128 : 32;
                void *pt = tx == TX_TT ? vtTT : (tx == TX_TTG ? vtTTG : (tx == TX_TS ? vtTS[lang] : vtTSG[lang]));
                sceGuTexImage(0, 512, h, 512, pt);
                if (tx == TX_TS) sceGuTexFilter(GU_NEAREST, GU_NEAREST);   /* font a pixel: nitido */
                else sceGuTexFilter(GU_LINEAR, GU_LINEAR);
#ifndef NL_THROUGH
                sceGuTexScale(1.0f / 512.0f, 1.0f / (float)h);
#endif
            }
#ifndef NL_THROUGH
            sceGuTexOffset(0.0f, 0.0f);
#endif
            sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
            sceGuTexWrap(GU_CLAMP, GU_CLAMP);
            sceGuTexFlush();
        }
        curTx = tx;
    }
    if (bl != curBl) {
        if (bl == BL_ADD) sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
        else sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        curBl = bl;
    }
}

static TV *vAlloc(int n) {
    TV *p;
    if (vpUsed + n > VPOOL) return 0;
    p = &vpool[vpUsed];
    vpUsed += n;
    return p;
}

static inline void V(TV *p, float u, float v, unsigned c, float x, float y) {
    p->u = u; p->v = v; p->c = c; p->x = x; p->y = y; p->z = 0.0f;
}

/* quad generico (vertici in ordine attorno al perimetro) */
static void quad4(float x0, float y0, float u0, float v0, unsigned c0,
                  float x1, float y1, float u1, float v1, unsigned c1,
                  float x2, float y2, float u2, float v2, unsigned c2,
                  float x3, float y3, float u3, float v3, unsigned c3) {
    TV *p = vAlloc(6);
    if (!p) return;
    V(p + 0, u0, v0, c0, x0, y0); V(p + 1, u1, v1, c1, x1, y1); V(p + 2, u2, v2, c2, x2, y2);
    V(p + 3, u0, v0, c0, x0, y0); V(p + 4, u2, v2, c2, x2, y2); V(p + 5, u3, v3, c3, x3, y3);
}

/* rettangolo con sfumatura verticale (senza texture) */
static void rectG(float x, float y, float w, float h, unsigned ct, unsigned cb, int bl) {
    setState(TX_NONE, bl);
    quad4(x, y, 0, 0, ct, x + w, y, 0, 0, ct, x + w, y + h, 0, 0, cb, x, y + h, 0, 0, cb);
}
static void rect(float x, float y, float w, float h, unsigned c) { rectG(x, y, w, h, c, c, BL_ALPHA); }

static void tri(float x0, float y0, float x1, float y1, float x2, float y2, unsigned c, int bl) {
    TV *p;
    setState(TX_NONE, bl);
    p = vAlloc(3);
    if (!p) return;
    V(p + 0, 0, 0, c, x0, y0); V(p + 1, 0, 0, c, x1, y1); V(p + 2, 0, 0, c, x2, y2);
}

/* punto luminoso (sprite radiale) */
static void glowDot(float x, float y, float r, unsigned c) {
    if (x < -r || x > SCR_W + r || y < -r || y > SCR_H + r) return;
    setState(TX_GLOW, BL_ADD);
    quad4(x - r, y - r, 0, 0, c, x + r, y - r, 64, 0, c, x + r, y + r, 64, 64, c, x - r, y + r, 0, 64, c);
}

/* linea neon: quad orientato con profilo gaussiano + cappucci arrotondati */
static void glowLine(float x0, float y0, float x1, float y1, float w, unsigned c) {
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    float r = w * 0.5f, ux, uy, nx, ny, ex, ey;
    if (len < 0.0001f) { ux = 1.0f; uy = 0.0f; } else { ux = dx / len; uy = dy / len; }
    nx = -uy * r; ny = ux * r; ex = ux * r; ey = uy * r;
    setState(TX_GLOW, BL_ADD);
    /* cappuccio iniziale */
    quad4(x0 - ex + nx, y0 - ey + ny, 0, 0, c, x0 - ex - nx, y0 - ey - ny, 64, 0, c,
          x0 - nx, y0 - ny, 64, 32, c, x0 + nx, y0 + ny, 0, 32, c);
    /* corpo */
    quad4(x0 + nx, y0 + ny, 0, 32, c, x0 - nx, y0 - ny, 64, 32, c,
          x1 - nx, y1 - ny, 64, 32, c, x1 + nx, y1 + ny, 0, 32, c);
    /* cappuccio finale */
    quad4(x1 + nx, y1 + ny, 0, 32, c, x1 - nx, y1 - ny, 64, 32, c,
          x1 + ex - nx, y1 + ey - ny, 64, 64, c, x1 + ex + nx, y1 + ey + ny, 0, 64, c);
}

/* polilinea neon continua con giunti a mitra (niente punti sovrapposti) */
static float pOx[1100], pOy[1100];
static void glowPoly(const float *xs, const float *ys, int n, float w, unsigned c) {
    int i;
    float r = w * 0.5f;
    if (n < 2) return;
    if (n > 1100) n = 1100;
    for (i = 0; i < n; i++) {
        float ax, ay, bx, by, l, mx, my, ml, d;
        int ia = i > 0 ? i - 1 : i, ib = i < n - 1 ? i + 1 : i;
        if (i > 0) { ax = xs[i] - xs[ia]; ay = ys[i] - ys[ia]; } else { ax = xs[ib] - xs[i]; ay = ys[ib] - ys[i]; }
        if (i < n - 1) { bx = xs[ib] - xs[i]; by = ys[ib] - ys[i]; } else { bx = ax; by = ay; }
        l = sqrtf(ax * ax + ay * ay); if (l < 0.0001f) l = 1.0f; ax /= l; ay /= l;
        l = sqrtf(bx * bx + by * by); if (l < 0.0001f) l = 1.0f; bx /= l; by /= l;
        mx = -(ay + by); my = (ax + bx);
        ml = sqrtf(mx * mx + my * my);
        if (ml < 0.0001f) { mx = -ay; my = ax; ml = 1.0f; }
        mx /= ml; my /= ml;
        d = mx * (-by) + my * bx;
        if (d < 0.4f) d = 0.4f;
        pOx[i] = mx * r / d; pOy[i] = my * r / d;
    }
    setState(TX_GLOW, BL_ADD);
    for (i = 0; i < n - 1; i++) {
        quad4(xs[i] + pOx[i], ys[i] + pOy[i], 0, 32, c,
              xs[i] - pOx[i], ys[i] - pOy[i], 64, 32, c,
              xs[i + 1] - pOx[i + 1], ys[i + 1] - pOy[i + 1], 64, 32, c,
              xs[i + 1] + pOx[i + 1], ys[i + 1] + pOy[i + 1], 0, 32, c);
    }
}

/* cerchio neon (anello) */
static void glowRing(float cx, float cy, float r, int seg, float w, unsigned c) {
    static float xs[49], ys[49];
    int i;
    if (seg > 48) seg = 48;
    for (i = 0; i <= seg; i++) {
        float a = (float)i * 6.2831853f / (float)seg;
        xs[i] = cx + cosf(a) * r; ys[i] = cy + sinf(a) * r;
    }
    glowPoly(xs, ys, seg + 1, w, c);
}

/* disco pieno con sfumatura radiale (senza texture) */
static void discG(float cx, float cy, float r, unsigned cin, unsigned cout, int bl) {
    int i, seg = 28;
    TV *p;
    setState(TX_NONE, bl);
    p = vAlloc(seg * 3);
    if (!p) return;
    for (i = 0; i < seg; i++) {
        float a0 = (float)i * 6.2831853f / seg, a1 = (float)(i + 1) * 6.2831853f / seg;
        V(p++, 0, 0, cin, cx, cy);
        V(p++, 0, 0, cout, cx + cosf(a0) * r, cy + sinf(a0) * r);
        V(p++, 0, 0, cout, cx + cosf(a1) * r, cy + sinf(a1) * r);
    }
}

/* ---------- font 5x7 ---------- */
static void glyph(unsigned char c, unsigned char r[7]) {
    int i;
    for (i = 0; i < 7; i++) r[i] = 0;
    if (c >= 'a' && c <= 'z' && c != 'x') c = (unsigned char)(c - 32);
    switch (c) {
    case 'A': r[0]=0x0E;r[1]=0x11;r[2]=0x11;r[3]=0x1F;r[4]=0x11;r[5]=0x11;r[6]=0x11; break;
    case 'B': r[0]=0x1E;r[1]=0x11;r[2]=0x11;r[3]=0x1E;r[4]=0x11;r[5]=0x11;r[6]=0x1E; break;
    case 'C': r[0]=0x0E;r[1]=0x11;r[2]=0x10;r[3]=0x10;r[4]=0x10;r[5]=0x11;r[6]=0x0E; break;
    case 'D': r[0]=0x1E;r[1]=0x11;r[2]=0x11;r[3]=0x11;r[4]=0x11;r[5]=0x11;r[6]=0x1E; break;
    case 'E': r[0]=0x1F;r[1]=0x10;r[2]=0x10;r[3]=0x1E;r[4]=0x10;r[5]=0x10;r[6]=0x1F; break;
    case 'F': r[0]=0x1F;r[1]=0x10;r[2]=0x10;r[3]=0x1E;r[4]=0x10;r[5]=0x10;r[6]=0x10; break;
    case 'G': r[0]=0x0E;r[1]=0x11;r[2]=0x10;r[3]=0x13;r[4]=0x11;r[5]=0x11;r[6]=0x0F; break;
    case 'H': r[0]=0x11;r[1]=0x11;r[2]=0x11;r[3]=0x1F;r[4]=0x11;r[5]=0x11;r[6]=0x11; break;
    case 'I': r[0]=0x0E;r[1]=0x04;r[2]=0x04;r[3]=0x04;r[4]=0x04;r[5]=0x04;r[6]=0x0E; break;
    case 'J': r[0]=0x07;r[1]=0x02;r[2]=0x02;r[3]=0x02;r[4]=0x02;r[5]=0x12;r[6]=0x0C; break;
    case 'K': r[0]=0x11;r[1]=0x12;r[2]=0x14;r[3]=0x18;r[4]=0x14;r[5]=0x12;r[6]=0x11; break;
    case 'L': r[0]=0x10;r[1]=0x10;r[2]=0x10;r[3]=0x10;r[4]=0x10;r[5]=0x10;r[6]=0x1F; break;
    case 'M': r[0]=0x11;r[1]=0x1B;r[2]=0x15;r[3]=0x15;r[4]=0x11;r[5]=0x11;r[6]=0x11; break;
    case 'N': r[0]=0x11;r[1]=0x19;r[2]=0x15;r[3]=0x13;r[4]=0x11;r[5]=0x11;r[6]=0x11; break;
    case 'O': r[0]=0x0E;r[1]=0x11;r[2]=0x11;r[3]=0x11;r[4]=0x11;r[5]=0x11;r[6]=0x0E; break;
    case 'P': r[0]=0x1E;r[1]=0x11;r[2]=0x11;r[3]=0x1E;r[4]=0x10;r[5]=0x10;r[6]=0x10; break;
    case 'Q': r[0]=0x0E;r[1]=0x11;r[2]=0x11;r[3]=0x11;r[4]=0x15;r[5]=0x12;r[6]=0x0D; break;
    case 'R': r[0]=0x1E;r[1]=0x11;r[2]=0x11;r[3]=0x1E;r[4]=0x14;r[5]=0x12;r[6]=0x11; break;
    case 'S': r[0]=0x0F;r[1]=0x10;r[2]=0x10;r[3]=0x0E;r[4]=0x01;r[5]=0x01;r[6]=0x1E; break;
    case 'T': r[0]=0x1F;r[1]=0x04;r[2]=0x04;r[3]=0x04;r[4]=0x04;r[5]=0x04;r[6]=0x04; break;
    case 'U': r[0]=0x11;r[1]=0x11;r[2]=0x11;r[3]=0x11;r[4]=0x11;r[5]=0x11;r[6]=0x0E; break;
    case 'V': r[0]=0x11;r[1]=0x11;r[2]=0x11;r[3]=0x11;r[4]=0x0A;r[5]=0x0A;r[6]=0x04; break;
    case 'W': r[0]=0x11;r[1]=0x11;r[2]=0x11;r[3]=0x15;r[4]=0x15;r[5]=0x1B;r[6]=0x11; break;
    case 'X': r[0]=0x11;r[1]=0x11;r[2]=0x0A;r[3]=0x04;r[4]=0x0A;r[5]=0x11;r[6]=0x11; break;
    case 'Y': r[0]=0x11;r[1]=0x11;r[2]=0x0A;r[3]=0x04;r[4]=0x04;r[5]=0x04;r[6]=0x04; break;
    case 'Z': r[0]=0x1F;r[1]=0x01;r[2]=0x02;r[3]=0x04;r[4]=0x08;r[5]=0x10;r[6]=0x1F; break;
    case '0': r[0]=0x0E;r[1]=0x11;r[2]=0x13;r[3]=0x15;r[4]=0x19;r[5]=0x11;r[6]=0x0E; break;
    case '1': r[0]=0x04;r[1]=0x0C;r[2]=0x04;r[3]=0x04;r[4]=0x04;r[5]=0x04;r[6]=0x0E; break;
    case '2': r[0]=0x0E;r[1]=0x11;r[2]=0x01;r[3]=0x02;r[4]=0x04;r[5]=0x08;r[6]=0x1F; break;
    case '3': r[0]=0x1E;r[1]=0x01;r[2]=0x01;r[3]=0x0E;r[4]=0x01;r[5]=0x01;r[6]=0x1E; break;
    case '4': r[0]=0x02;r[1]=0x06;r[2]=0x0A;r[3]=0x12;r[4]=0x1F;r[5]=0x02;r[6]=0x02; break;
    case '5': r[0]=0x1F;r[1]=0x10;r[2]=0x1E;r[3]=0x01;r[4]=0x01;r[5]=0x11;r[6]=0x0E; break;
    case '6': r[0]=0x06;r[1]=0x08;r[2]=0x10;r[3]=0x1E;r[4]=0x11;r[5]=0x11;r[6]=0x0E; break;
    case '7': r[0]=0x1F;r[1]=0x01;r[2]=0x02;r[3]=0x04;r[4]=0x08;r[5]=0x08;r[6]=0x08; break;
    case '8': r[0]=0x0E;r[1]=0x11;r[2]=0x11;r[3]=0x0E;r[4]=0x11;r[5]=0x11;r[6]=0x0E; break;
    case '9': r[0]=0x0E;r[1]=0x11;r[2]=0x11;r[3]=0x0F;r[4]=0x01;r[5]=0x02;r[6]=0x0C; break;
    case '%': r[0]=0x19;r[1]=0x1A;r[2]=0x02;r[3]=0x04;r[4]=0x08;r[5]=0x0B;r[6]=0x13; break;
    case '/': r[0]=0x01;r[1]=0x02;r[2]=0x02;r[3]=0x04;r[4]=0x08;r[5]=0x08;r[6]=0x10; break;
    case ':': r[0]=0x00;r[1]=0x0C;r[2]=0x0C;r[3]=0x00;r[4]=0x0C;r[5]=0x0C;r[6]=0x00; break;
    case '+': r[0]=0x00;r[1]=0x04;r[2]=0x04;r[3]=0x1F;r[4]=0x04;r[5]=0x04;r[6]=0x00; break;
    case '-': r[0]=0x00;r[1]=0x00;r[2]=0x00;r[3]=0x0E;r[4]=0x00;r[5]=0x00;r[6]=0x00; break;
    case '.': r[0]=0x00;r[1]=0x00;r[2]=0x00;r[3]=0x00;r[4]=0x00;r[5]=0x0C;r[6]=0x0C; break;
    case ',': r[0]=0x00;r[1]=0x00;r[2]=0x00;r[3]=0x00;r[4]=0x0C;r[5]=0x04;r[6]=0x08; break;
    case '!': r[0]=0x04;r[1]=0x04;r[2]=0x04;r[3]=0x04;r[4]=0x04;r[5]=0x00;r[6]=0x04; break;
    case '?': r[0]=0x0E;r[1]=0x11;r[2]=0x01;r[3]=0x02;r[4]=0x04;r[5]=0x00;r[6]=0x04; break;
    case '\'': r[0]=0x04;r[1]=0x04;r[2]=0x08;r[3]=0x00;r[4]=0x00;r[5]=0x00;r[6]=0x00; break;
    case '(': r[0]=0x02;r[1]=0x04;r[2]=0x08;r[3]=0x08;r[4]=0x08;r[5]=0x04;r[6]=0x02; break;
    case ')': r[0]=0x08;r[1]=0x04;r[2]=0x02;r[3]=0x02;r[4]=0x02;r[5]=0x04;r[6]=0x08; break;
    case '<': r[0]=0x02;r[1]=0x04;r[2]=0x08;r[3]=0x10;r[4]=0x08;r[5]=0x04;r[6]=0x02; break;
    case '>': r[0]=0x08;r[1]=0x04;r[2]=0x02;r[3]=0x01;r[4]=0x02;r[5]=0x04;r[6]=0x08; break;
    case '=': r[0]=0x00;r[1]=0x00;r[2]=0x1F;r[3]=0x00;r[4]=0x1F;r[5]=0x00;r[6]=0x00; break;
    case '*': r[0]=0x00;r[1]=0x15;r[2]=0x0E;r[3]=0x1F;r[4]=0x0E;r[5]=0x15;r[6]=0x00; break;
    case 'x': r[0]=0x00;r[1]=0x00;r[2]=0x11;r[3]=0x0A;r[4]=0x04;r[5]=0x0A;r[6]=0x11; break;
    case 128: r[0]=0x0C;r[1]=0x12;r[2]=0x12;r[3]=0x0C;r[4]=0x00;r[5]=0x00;r[6]=0x00; break; /* grado */
    case 129: r[0]=0x00;r[1]=0x00;r[2]=0x00;r[3]=0x0C;r[4]=0x0C;r[5]=0x00;r[6]=0x00; break; /* punto medio */
    default: break;
    }
}

static int glyphCell(unsigned char c) {
    if (c >= 32 && c < 128) return c - 32;
    if (c == 128) return 96;
    if (c == 129) return 97;
    return 0;
}

static void initTextures(void) {
    int x, y, i;
    for (y = 0; y < 64; y++) {
        for (x = 0; x < 64; x++) {
            float dx = ((float)x + 0.5f - 32.0f) / 32.0f, dy = ((float)y + 0.5f - 32.0f) / 32.0f;
            float d2 = dx * dx + dy * dy, a = 0.0f;
            if (d2 < 1.0f) a = expf(-4.0f * d2) * (1.0f - d2);
            texGlow[y * 64 + x] = (unsigned char)(int)(a * 255.0f + 0.5f);
        }
    }
    memset(texFont, 0, sizeof(texFont));
    for (i = 0; i < 98; i++) {
        unsigned char ch = (unsigned char)(i < 96 ? i + 32 : 128 + (i - 96));
        unsigned char r[7];
        int cx = (i % 16) * 8, cy = (i / 16) * 8, row, col;
        glyph(ch, r);
        for (row = 0; row < 7; row++)
            for (col = 0; col < 5; col++)
                if (r[row] & (1 << (4 - col))) texFont[(cy + row) * 128 + cx + col] = 255;
    }
}

/* copia una texture T8 in VRAM in formato swizzle (blocchi 16 byte x 8 righe) */
static void swizzleT8(unsigned char *dst, const unsigned char *src, int w, int h) {
    int by, bx, row;
    for (by = 0; by < h / 8; by++)
        for (bx = 0; bx < w / 16; bx++)
            for (row = 0; row < 8; row++) {
                memcpy(dst, src + (by * 8 + row) * w + bx * 16, 16);
                dst += 16;
            }
}

static void uploadTextures(void) {
    int i;
    vtGlow = guGetStaticVramTexture(64, 64, GU_PSM_T8);
    vtFont = guGetStaticVramTexture(128, 64, GU_PSM_T8);
    vClut = (unsigned *)guGetStaticVramTexture(256, 1, GU_PSM_8888);
    swizzleT8((unsigned char *)vtGlow, texGlow, 64, 64);
    swizzleT8((unsigned char *)vtFont, texFont, 128, 64);
    vtTT = guGetStaticVramTexture(512, 128, GU_PSM_T8);
    vtTTG = guGetStaticVramTexture(512, 128, GU_PSM_T8);
    for (i = 0; i < 2; i++) {
        vtTS[i] = guGetStaticVramTexture(512, 32, GU_PSM_T8);
        vtTSG[i] = guGetStaticVramTexture(512, 32, GU_PSM_T8);
    }
    swizzleT8((unsigned char *)vtTT, TT_CORE, 512, 128);
    swizzleT8((unsigned char *)vtTTG, TT_GLOW, 512, 128);
    swizzleT8((unsigned char *)vtTS[0], TS_CORE, 512, 32);
    swizzleT8((unsigned char *)vtTSG[0], TS_GLOW, 512, 32);
    swizzleT8((unsigned char *)vtTS[1], TS_CORE_EN, 512, 32);
    swizzleT8((unsigned char *)vtTSG[1], TS_GLOW_EN, 512, 32);
    for (i = 0; i < 256; i++) vClut[i] = RGBA(255, 255, 255, i);
    sceKernelDcacheWritebackAll();
}

static int textW(const char *s, int scale) {
    int n = (int)strlen(s);
    return n > 0 ? (n * 6 - 1) * scale : 0;
}

static void textB(float x, float y, const char *s, int scale, unsigned c, int bl) {
    float sx = (float)(int)x, sy = (float)(int)y;
    setState(TX_FONT, bl);
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch != ' ') {
            int cell = glyphCell(ch);
            float u = (float)((cell % 16) * 8), v = (float)((cell / 16) * 8);
            float w = 5.0f * scale, h = 7.0f * scale;
            quad4(sx, sy, u, v, c, sx + w, sy, u + 5, v, c, sx + w, sy + h, u + 5, v + 7, c, sx, sy + h, u, v + 7, c);
        }
        sx += 6.0f * scale;
    }
}
static void text(float x, float y, const char *s, int scale, unsigned c) { textB(x, y, s, scale, c, BL_ALPHA); }
static void textC(float y, const char *s, int scale, unsigned c) { text((SCR_W - textW(s, scale)) / 2, y, s, scale, c); }
static void textR(float xr, float y, const char *s, int scale, unsigned c) { text(xr - textW(s, scale), y, s, scale, c); }
/* testo con alone luminoso (copie additive sfalsate) */
static void textGlowC(float y, const char *s, int scale, unsigned core, unsigned glow) {
    float x = (float)((SCR_W - textW(s, scale)) / 2);
    int k;
    static const float OX[8] = { -1, 1, 0, 0, -1, 1, -1, 1 }, OY[8] = { 0, 0, -1, 1, -1, -1, 1, 1 };
    for (k = 0; k < 8; k++) textB(x + OX[k] * 2.0f, y + OY[k] * 2.0f, s, scale, colA(glow, 34), BL_ADD);
    for (k = 0; k < 4; k++) textB(x + OX[k], y + OY[k], s, scale, colA(glow, 90), BL_ADD);
    textB(x, y, s, scale, core, BL_ALPHA);
}

/* ==========================================================================
 * MONDO: terreno (heightmap con passo 4 px), soffitti (caverne), basi
 * ========================================================================== */
static float gy[GMAX];           /* quota terreno (y schermo, verso il basso) */
static float gc[GMAX];           /* quota soffitto (0 = nessun soffitto) */
static int gN;
static float worldW;

typedef struct { float x0, x1, y; int mult; } Pad;
static Pad pads[3];
static int nPads;
static int hasCave;

enum { EN_DRONE, EN_MINE, EN_HUNTER, EN_TURRET };
static unsigned enColor(int t) { return t == EN_DRONE ? C_DRONE : (t == EN_MINE ? C_MINE : (t == EN_HUNTER ? C_HUNT : C_TURR)); }
typedef struct {
    int type, alive, armed, timer;
    float x, y, vx, vy;
    float hx, hy, range, phase, speed, rot;
    float ox, oy;                    /* posizione al fotogramma prima (per la mira) */
} Enemy;
#define MAXEN 24
static Enemy ens[MAXEN];
static int nEns;

typedef struct { float x, y, vx, vy; int life; } Shot;
#define MAXSHOT 24
static Shot shots[MAXSHOT];

static int level, lives, score;
static float gravity, landVY, landVX, angleLim;
static unsigned gameSeed;

static float groundAt(float x) {
    float fi, t; int i;
    if (x <= 0.0f) return gy[0];
    fi = x / (float)GSTEP; i = (int)fi;
    if (i >= gN - 1) return gy[gN - 1];
    t = fi - (float)i;
    return gy[i] + (gy[i + 1] - gy[i]) * t;
}
static float ceilAt(float x) {
    float fi, t; int i;
    if (x <= 0.0f || !hasCave) return 0.0f;
    fi = x / (float)GSTEP; i = (int)fi;
    if (i >= gN - 1) return 0.0f;
    t = fi - (float)i;
    return gc[i] + (gc[i + 1] - gc[i]) * t;
}

/* rumore 1D a valori (lattice) */
static float lat[3][64];
static float vnoise(int o, float x) {
    int i = (int)floorf(x);
    float t = x - (float)i, a, b;
    t = t * t * (3.0f - 2.0f * t);
    a = lat[o][i & 63]; b = lat[o][(i + 1) & 63];
    return a + (b - a) * t;
}

static void flattenRange(int i0, int i1, float y, int sh) {
    int i, k;
    for (i = i0; i <= i1; i++) if (i >= 0 && i < gN) gy[i] = y;
    for (k = 1; k <= sh; k++) {
        float t = (float)k / (float)(sh + 1);
        t = t * t * (3.0f - 2.0f * t);
        if (i0 - k >= 0 && i0 - k < gN) gy[i0 - k] = lerpf(y, gy[i0 - k], t);
        if (i1 + k >= 0 && i1 + k < gN) gy[i1 + k] = lerpf(y, gy[i1 + k], t);
    }
}

/* muro/rilievo: sale ripido per rin campioni, cima per top, scende per rout */
static void raiseWall(int start, int dir, float baseY, float h, int rin, int top, int rout) {
    int k, tot = rin + top + rout;
    for (k = 0; k < tot; k++) {
        int i = start + dir * k;
        float f, y;
        if (i < 0 || i >= gN) break;
        if (k < rin) f = (float)(k + 1) / (float)rin;
        else if (k < rin + top) f = 1.0f - frand() * 0.08f;
        else f = 1.0f - (float)(k - rin - top + 1) / (float)(rout + 1);
        y = baseY - h * f;
        if (y < gy[i]) gy[i] = y;
    }
}

static float avgGround(int i0, int i1) {
    int i, n = 0; float s = 0.0f;
    for (i = i0; i <= i1; i++) if (i >= 0 && i < gN) { s += gy[i]; n++; }
    return n ? s / (float)n : 200.0f;
}

static void makePad(int idx, int mult, float cx, int L, int cave) {
    float w, y, avg, h;
    int hw, ic, i0, i1, i;
    /* tg: 0 al livello 1, 1 dal livello 15 in poi: le strettoie si chiudono piano */
    float tg = clampf((float)(L - 1) / 14.0f, 0.0f, 1.0f);
    if (mult == 1) w = lerpf(60.0f, 40.0f, tg);
    else if (mult == 2) w = lerpf(50.0f, 34.0f, tg);
    else w = lerpf(44.0f, 30.0f, tg);
    hw = (int)(w / (2.0f * GSTEP) + 0.5f);
    ic = (int)(cx / GSTEP);
    i0 = ic - hw; i1 = ic + hw;
    avg = avgGround(i0 - 2, i1 + 2);

    if (mult == 1) {
        y = clampf(avg, 130.0f, 238.0f);
        flattenRange(i0, i1, y, 7);
    } else if (mult == 2) {
        int side = (int)(rnd() & 1);
        y = clampf(avg, 120.0f, 236.0f);
        flattenRange(i0, i1, y, 4);
        int gap = 2 + (int)((1.0f - tg) * 3.0f);
        h = 24.0f + 4.0f * L; if (h > 80.0f) h = 80.0f;
        if (h > y - 40.0f) h = y - 40.0f;
        if (side) raiseWall(i1 + gap, 1, y, h, 2, 3, 7);
        else raiseWall(i0 - gap, -1, y, h, 2, 3, 7);
        if (L >= 6) {
            if (side) raiseWall(i0 - gap - 1, -1, y, h * 0.6f, 2, 2, 6);
            else raiseWall(i1 + gap + 1, 1, y, h * 0.6f, 2, 2, 6);
        }
    } else if (!cave) {
        /* canyon: base in fondo a un pozzo stretto */
        /* pozzo: margine ai lati della base da 24 px (liv. 1) a 12 px (liv. 15) */
        int gap = 3 + (int)((1.0f - tg) * 3.0f);
        y = clampf(avg + 18.0f, 150.0f, 248.0f);
        flattenRange(i0 - gap, i1 + gap, y, 0);
        h = 40.0f + 6.0f * L; if (h > 110.0f) h = 110.0f;
        if (h > y - 38.0f) h = y - 38.0f;
        raiseWall(i1 + gap, 1, y, h, 1, 3 + (int)(rnd() % 3), 8);
        raiseWall(i0 - gap, -1, y, h * frange(0.85f, 1.0f), 1, 3 + (int)(rnd() % 3), 8);
    } else {
        /* caverna: corridoio basso con soffitto e stalattiti, si entra di lato */
        float clear = lerpf(74.0f, 48.0f, tg), cy0;
        int a, b, k;
        y = clampf(avg, 178.0f, 240.0f);
        flattenRange(i0 - 30, i1 + 30, y, 8);
        {
            float ph1 = frange(0.0f, 6.28f), ph2 = frange(0.0f, 6.28f);
            for (i = i0 - 30; i <= i1 + 30; i++) {
                if (i < 0 || i >= gN) continue;
                if (i < i0 - 3 || i > i1 + 3)
                    gy[i] += 2.5f * sinf((float)i * 0.33f + ph1) + 1.5f * sinf((float)i * 0.71f + ph2);
            }
        }
        cy0 = y - clear;
        a = i0 - 26; b = i1 + 26;
        for (i = a - 8; i <= b + 8; i++) {
            float v;
            if (i < 0 || i >= gN) continue;
            if (i < a) v = cy0 * (1.0f - (float)(a - i) / 8.0f);
            else if (i > b) v = cy0 * (1.0f - (float)(i - b) / 8.0f);
            else v = cy0 - 2.5f - 2.5f * sinf((float)i * 0.42f + cy0);
            if (v > gc[i]) gc[i] = v;
        }
        /* stalattiti lontane dalla base */
        for (k = 0; k < 2; k++) {
            int c = (k == 0) ? irange(a + 2, i0 - 6) : irange(i1 + 6, b - 2);
            float dep = frange(6.0f, 8.0f + 0.6f * L);
            if (c - 1 >= 0 && c + 1 < gN) {
                gc[c] += dep; gc[c - 1] += dep * 0.5f; gc[c + 1] += dep * 0.5f;
            }
        }
        for (i = a - 8; i <= b + 8; i++) {
            if (i < 0 || i >= gN) continue;
            if (gc[i] > 0.0f && gy[i] < gc[i] + 30.0f) gy[i] = gc[i] + 30.0f;
        }
        for (i = i0; i <= i1; i++) gy[i] = y;
        hasCave = 1;
    }
    pads[idx].x0 = (float)(i0 * GSTEP);
    pads[idx].x1 = (float)(i1 * GSTEP);
    pads[idx].y = y;
    pads[idx].mult = mult;
}

/* ---------- mondo continuo ----------
 * Ogni livello parte dalla base su cui sei appena atterrato: il tratto di
 * terreno attorno ad essa viene copiato all'inizio del nuovo livello
 * (CARRY_L a sinistra, CARRY_R a destra) e il resto e' generato da capo. */
#define CARRY_L 220
#define CARRY_R 64
#define CARRY_N ((CARRY_L + CARRY_R) / GSTEP + 1)
static Pad startPad;             /* base di partenza (quella dell'atterraggio precedente) */
static float carryEndX;          /* fine del tratto copiato */
static float worldOrigin;        /* scorrimento accumulato (parallasse dello sfondo) */

/* bonus */
enum { BN_LIFE, BN_FUEL, BN_SHIELD, BN_SHOCK, BN_BOMB, BN_GUN, BN_ORBIT };
typedef struct { int type, alive; float x, y, hx, hy, phase, range, speed; } Bonus;
#define MAXBON 10
static Bonus bons[MAXBON], bonsInit[MAXBON];

/* armi permanenti per la partita in corso (si perdono col game over) */
static int hasGun, hasOrbit, wpnLv;
static float gunA, orbA;
static int gunCd;
#define WPN_MAXLV 5
static const int WPN_PTS[WPN_MAXLV] = { 0, 2500, 6000, 11000, 18000 };   /* punti partita per livello armi */
typedef struct { float x, y, vx, vy; int life; } PShot;
#define MAXPSHOT 20
static PShot pshots[MAXPSHOT];
static int nBons;
static Enemy ensInit[MAXEN];

/* nessun nemico entro 'sep' px (in orizzontale) da un altro: niente sbarramenti */
static int enemyNear(float x, float sep) {
    int i;
    for (i = 0; i < nEns; i++) if (fabsf(ens[i].hx - x) < sep) return 1;
    return 0;
}

static int placeFlyer(float *ox, float *oy, float range, float above0, float above1) {
    int tries;
    for (tries = 0; tries < 30; tries++) {
        float cx = frange(carryEndX + 140.0f, worldW - 90.0f), mg = 999.0f, x, y;
        int bad = 0, p;
        for (x = cx - range - 12.0f; x <= cx + range + 12.0f; x += 8.0f) {
            float g = groundAt(x);
            if (g < mg) mg = g;
            if (ceilAt(x) > 2.0f) bad = 1;
        }
        if (bad) continue;
        y = mg - frange(above0, above1);
        if (y < 34.0f) y = 34.0f;
        if (mg - y < 26.0f) continue;
        /* deve restare un passaggio largo almeno 60 px sopra o sotto il nemico:
         * niente nemici sulle creste delle montagne o nelle gole */
        if (mg < 100.0f) continue;
        if ((y - 16.0f) - 14.0f < 60.0f && mg - (y + 16.0f) < 60.0f) continue;
        if (enemyNear(cx, range + 70.0f)) continue;
        /* niente nemici fermi esattamente sopra una base */
        for (p = 0; p < nPads; p++) {
            float pc = (pads[p].x0 + pads[p].x1) * 0.5f;
            if (range < 20.0f && fabsf(cx - pc) < 40.0f) bad = 1;
        }
        if (bad) continue;
        *ox = cx; *oy = y;
        return 1;
    }
    return 0;
}

static void addEnemy(int type, int L) {
    Enemy *e;
    float x, y, lv = (float)L;
    if (nEns >= MAXEN) return;
    e = &ens[nEns];
    memset(e, 0, sizeof(*e));
    e->type = type;
    if (type == EN_DRONE) {
        e->range = frange(50.0f, 110.0f);
        if (!placeFlyer(&x, &y, e->range, 28.0f, 85.0f)) return;
        e->speed = (0.55f + 0.07f * lv) / e->range;
        if (e->speed * e->range > 1.7f) e->speed = 1.7f / e->range;
    } else if (type == EN_MINE) {
        e->range = 0.0f;
        if (!placeFlyer(&x, &y, 10.0f, 40.0f, 120.0f)) return;
        e->speed = 0.38f + 0.04f * lv;
        if (e->speed > 0.95f) e->speed = 0.95f;
    } else {
        e->range = frange(40.0f, 90.0f);
        if (!placeFlyer(&x, &y, e->range, 70.0f, 130.0f)) return;
        e->speed = 0.35f / e->range;
        e->timer = irange(60, 160);
    }
    e->hx = x; e->hy = y; e->x = x; e->y = y;
    e->phase = frange(0.0f, 6.28f);
    e->alive = 1;
    nEns++;
}

static void addTurret(int L) {
    int tries, p;
    Enemy *e;
    if (nEns >= MAXEN) return;
    for (tries = 0; tries < 40; tries++) {
        float x = frange(carryEndX + 170.0f, worldW - 60.0f), g = groundAt(x);
        int bad = 0;
        if (fabsf(groundAt(x - 7.0f) - g) > 5.0f || fabsf(groundAt(x + 7.0f) - g) > 5.0f) continue;
        if (g < 70.0f) continue;
        if (ceilAt(x - 30.0f) > 2.0f || ceilAt(x) > 2.0f || ceilAt(x + 30.0f) > 2.0f) continue;
        for (p = 0; p < nPads; p++) if (fabsf(x - (pads[p].x0 + pads[p].x1) * 0.5f) < 110.0f) bad = 1;
        if (bad || enemyNear(x, 110.0f)) continue;
        e = &ens[nEns];
        memset(e, 0, sizeof(*e));
        e->type = EN_TURRET;
        e->hx = e->x = x; e->hy = g; e->y = g - 6.0f;
        e->rot = -1.5707963f;
        e->timer = irange(60, 140);
        e->alive = 1;
        nEns++;
        (void)L;
        return;
    }
}

/* posto per un bonus: in volo sopra il terreno, lontano da altri bonus e non
 * proprio addosso a un nemico (i bonus NON seguono le regole dei passaggi) */
static int placeBonus(float *ox, float *oy, float range, float above0, float above1) {
    int tries, i, p;
    for (tries = 0; tries < 80; tries++) {
        float cx = frange(carryEndX + 110.0f, worldW - 60.0f), mg = 999.0f, x, y;
        int bad = 0;
        for (x = cx - range - 10.0f; x <= cx + range + 10.0f; x += 8.0f) {
            float g = groundAt(x);
            if (g < mg) mg = g;
            if (ceilAt(x) > 2.0f) bad = 1;
        }
        if (bad) continue;
        y = mg - frange(above0, above1);
        if (y < 48.0f) y = 48.0f;
        if (mg - y < 20.0f) continue;
        for (i = 0; i < nBons; i++) if (fabsf(bons[i].hx - cx) < 70.0f) bad = 1;
        if (tries < 60)
            for (i = 0; i < nEns; i++)
                if (fabsf(ens[i].hx - cx) < ens[i].range + 26.0f && fabsf(ens[i].hy - y) < 34.0f) bad = 1;
        for (p = 0; p < nPads; p++) if (fabsf(cx - (pads[p].x0 + pads[p].x1) * 0.5f) < 45.0f) bad = 1;
        if (bad) continue;
        *ox = cx; *oy = y;
        return 1;
    }
    return 0;
}

static void addBonus(int type) {
    Bonus *b;
    float x, y;
    if (nBons >= MAXBON) return;
    b = &bons[nBons];
    memset(b, 0, sizeof(*b));
    b->type = type;
    if (type == BN_LIFE) {
        /* stella: vola alta nel cielo con ampie oscillazioni */
        b->range = frange(140.0f, 240.0f);
        if (!placeBonus(&x, &y, 20.0f, 80.0f, 150.0f)) return;
        b->speed = 0.9f / b->range;
    } else if (type != BN_SHIELD) {
        b->range = 0.0f;
        if (!placeBonus(&x, &y, 10.0f, 22.0f, 70.0f)) return;
    } else {
        b->range = frange(20.0f, 50.0f);
        if (!placeBonus(&x, &y, b->range, 40.0f, 100.0f)) return;
        b->speed = 0.4f / b->range;
    }
    b->hx = x; b->hy = y; b->x = x; b->y = y;
    b->phase = frange(0.0f, 6.28f);
    b->alive = 1;
    nBons++;
}

static float tmpGy[GMAX], tmpGc[GMAX];

/* c'e' un soffitto di caverna vicino? (i rilievi non devono chiudere il corridoio) */
static int caveNear(int ic, int hw) {
    int i;
    for (i = ic - hw - 6; i <= ic + hw + 6; i++) if (i >= 0 && i < gN && gc[i] > 0.0f) return 1;
    return 0;
}

/* genera il livello L. carry = indice della base su cui si e' atterrati (o -1
 * per il primo livello). Ritorna lo spostamento delle coordinate X (vecchio
 * mondo -> nuovo mondo) da applicare a navicella, camera ed effetti. */
static float genLevel(int L, unsigned seed, int carry) {
    int i, idx, k, nd, nm, nh, cave, carryHasCave = 0;
    float A1, A2, A3, shift = 0.0f, padCx, padW, padY;
    int mults[3] = { 1, 2, 3 };
    float lv = (float)L;

    rngS = seed ^ ((unsigned)L * 0x9E3779B9u);
    if (!rngS) rngS = 1;
    for (k = 0; k < 3; k++) for (i = 0; i < 64; i++) lat[k][i] = frange(-1.0f, 1.0f);

    /* --- tratto iniziale: copia attorno alla base di arrivo --- */
    if (carry >= 0) {
        Pad *p = &pads[carry];
        int src0;
        float c = (p->x0 + p->x1) * 0.5f;
        src0 = (int)floorf((c - (float)CARRY_L) / GSTEP);
        memcpy(tmpGy, gy, sizeof(gy)); memcpy(tmpGc, gc, sizeof(gc));
        for (i = 0; i < CARRY_N; i++) {
            int si = src0 + i;
            if (si < 0) si = 0;
            if (si > gN - 1) si = gN - 1;
            gy[i] = tmpGy[si];
            gc[i] = hasCave ? tmpGc[si] : 0.0f;
            if (gc[i] > 0.0f) carryHasCave = 1;
        }
        shift = (float)(src0 * GSTEP);
        padW = p->x1 - p->x0; padY = p->y; padCx = c - shift;
        startPad.x0 = p->x0 - shift; startPad.x1 = p->x1 - shift; startPad.y = p->y; startPad.mult = p->mult;
    } else {
        padW = 48.0f; padY = 205.0f; padCx = (float)CARRY_L;
        for (i = 0; i < CARRY_N; i++) {
            gy[i] = 212.0f + 7.0f * sinf((float)i * 0.11f) + 3.0f * sinf((float)i * 0.37f);
            gc[i] = 0.0f;
        }
        {
            int ic = (int)(padCx / GSTEP), hw = (int)(padW / (2 * GSTEP));
            for (i = ic - hw; i <= ic + hw; i++) gy[i] = padY;
            for (k = 1; k <= 8; k++) {
                float t = (float)k / 9.0f;
                gy[ic - hw - k] = lerpf(padY, gy[ic - hw - k], t);
                gy[ic + hw + k] = lerpf(padY, gy[ic + hw + k], t);
            }
            startPad.x0 = (float)((ic - hw) * GSTEP); startPad.x1 = (float)((ic + hw) * GSTEP);
        }
        startPad.y = padY; startPad.mult = 0;
    }
    (void)padW; (void)padY;
    carryEndX = (float)((CARRY_N - 1) * GSTEP);

    worldW = carryEndX + 1080.0f + (float)(L - 1 < 10 ? L - 1 : 10) * 110.0f;
    gN = (int)(worldW / GSTEP) + 1;
    if (gN > GMAX) { gN = GMAX; worldW = (float)((gN - 1) * GSTEP); }

    /* difficolta: cresce a ogni livello (con tetti ragionevoli) */
    gravity = 0.034f + (float)(L - 1 < 12 ? L - 1 : 12) * 0.0021f;
    landVY = 1.05f - 0.035f * (lv - 1.0f); if (landVY < 0.72f) landVY = 0.72f;
    landVX = 0.80f - 0.028f * (lv - 1.0f); if (landVX < 0.52f) landVX = 0.52f;
    angleLim = ((L < 6) ? 0.21f : (L < 10 ? 0.175f : 0.16f)) + 0.0175f;   /* +1 grado di tolleranza */
#ifdef NL_SOFTTEST
    landVY = 9.0f; landVX = 9.0f;      /* solo per provare la sosta sul terreno */
#endif
    pal = &PALS[(L - 1) % 4];

    /* --- terreno nuovo: punti chiave casuali interpolati (look vettoriale) --- */
    A1 = 30.0f + 6.0f * lv; if (A1 > 85.0f) A1 = 85.0f;
    A2 = 10.0f + 3.5f * lv; if (A2 > 40.0f) A2 = 40.0f;
    A3 = 2.0f + 1.5f * lv;  if (A3 > 14.0f) A3 = 14.0f;
    {
        int prev = CARRY_N - 1;
        float prevY = gy[prev], y0 = gy[prev];
        while (prev < gN - 1) {
            int nxt = prev + (L < 5 ? irange(3, 9) : irange(2, 7));
            float x, y, t;
            if (nxt > gN - 1) nxt = gN - 1;
            x = (float)(nxt * GSTEP);
            y = 195.0f + vnoise(0, x / 300.0f) * A1 + vnoise(1, x / 100.0f) * A2 + vnoise(2, x / 34.0f) * A3
                + frange(-A3, A3) * 0.6f;
            /* raccordo dolce con il tratto copiato */
            t = clampf((x - carryEndX) / 220.0f, 0.0f, 1.0f);
            y = lerpf(y0, y, t * t * (3.0f - 2.0f * t));
            y = clampf(y, 44.0f, 258.0f);
            for (i = prev + 1; i <= nxt; i++) {
                float tt = (float)(i - prev) / (float)(nxt - prev);
                gy[i] = prevY + (y - prevY) * tt;
            }
            prev = nxt; prevY = y;
        }
    }
    for (i = CARRY_N; i < gN; i++) gc[i] = 0.0f;
    /* se il tratto copiato era in caverna, il soffitto si apre verso destra */
    if (carryHasCave) {
        for (k = 0; k < 10; k++) {
            i = CARRY_N - 1 - k;
            gc[i] *= (float)k / 10.0f;
        }
    }
    hasCave = carryHasCave;

    /* --- basi: tre posizioni dopo il tratto iniziale, moltiplicatori mescolati --- */
    for (i = 2; i > 0; i--) { int j = (int)(rnd() % (unsigned)(i + 1)); int t = mults[i]; mults[i] = mults[j]; mults[j] = t; }
    cave = (L >= 4) && ((rnd() & 1) || (L % 3 == 1));
    nPads = 3;
    for (idx = 0; idx < 3; idx++) {
        static const float SL[3] = { 0.22f, 0.53f, 0.84f };
        float cx = carryEndX + SL[idx] * (worldW - carryEndX) + frange(-30.0f, 30.0f);
        makePad(idx, mults[idx], cx, L, cave && mults[idx] == 3);
    }

    /* --- rilievi: ogni livello ha un tema, la quantita' cresce col livello ---
     * 0 catena montuosa (grandi montagne da scavalcare)
     * 1 foresta di guglie (picchi sottili)
     * 2 altopiani (mesas piatte: anche buoni posti per sostare) */
    {
        int theme = (L <= 1) ? 2 : (int)(rnd() % 3);
        int nRidge = 0, nSpire = 0, nMesa = 0, n, tries;
        float lv2 = (float)(L < 14 ? L : 14);
        if (L >= 2) nRidge = 1 + (L - 2) / 4;
        if (L >= 3) nSpire = 1 + (L - 3) / 4;
        nMesa = 1 + L / 5;
        if (theme == 0) nRidge += 1 + L / 6;
        else if (theme == 1) nSpire += 1 + L / 5;
        else nMesa += 1;
        if (nRidge > 4) nRidge = 4;
        if (nSpire > 5) nSpire = 5;
        if (nMesa > 3) nMesa = 3;

        /* montagne: dorsali larghe, alte fino quasi al cielo ai livelli alti */
        for (n = 0, tries = 0; n < nRidge && tries < 40; tries++) {
            float x = frange(carryEndX + 150.0f, worldW - 90.0f), H, base;
            int ok = 1, p, ic, hw;
            for (p = 0; p < nPads; p++) {
                float pc = (pads[p].x0 + pads[p].x1) * 0.5f;
                if (fabsf(x - pc) < (hasCave && pads[p].mult == 3 ? 240.0f : 150.0f)) ok = 0;
            }
            if (!ok) continue;
            ic = (int)(x / GSTEP); hw = irange(14, 24);
            if (caveNear(ic, hw)) continue;
            base = gy[ic];
            H = frange(40.0f + 6.0f * lv2, 60.0f + 9.0f * lv2);
            if (base - H < 52.0f) H = base - 52.0f;
            for (k = -hw; k <= hw; k++) {
                int ii = ic + k;
                float d = (float)(k < 0 ? -k : k) / (float)hw, f, yy;
                if (ii < CARRY_N || ii >= gN) continue;
                f = 0.5f + 0.5f * cosf(d * 3.14159265f);
                f = f * (0.92f + 0.08f * sinf((float)ii * 1.7f));     /* cresta un po' frastagliata */
                yy = base - H * f;
                if (yy < gy[ii]) gy[ii] = yy;
            }
            n++;
        }
        /* altopiani: fianchi ripidi e cima piatta */
        for (n = 0, tries = 0; n < nMesa && tries < 40; tries++) {
            float x = frange(carryEndX + 120.0f, worldW - 80.0f), H, top;
            int ok = 1, p, ic, hw, sl;
            for (p = 0; p < nPads; p++) {
                float pc = (pads[p].x0 + pads[p].x1) * 0.5f;
                if (fabsf(x - pc) < (hasCave && pads[p].mult == 3 ? 230.0f : 130.0f)) ok = 0;
            }
            if (!ok) continue;
            ic = (int)(x / GSTEP); hw = irange(6, 12); sl = irange(2, 4);
            if (caveNear(ic, hw + sl)) continue;
            H = frange(30.0f, 40.0f + 4.0f * lv2);
            top = avgGround(ic - hw, ic + hw) - H;
            if (top < 60.0f) top = 60.0f;
            for (k = -hw - sl; k <= hw + sl; k++) {
                int ii = ic + k, e = (k < 0 ? -k : k) - hw;
                float yy = e <= 0 ? top : lerpf(top, gy[ii < gN ? ii : gN - 1], (float)e / (float)(sl + 1));
                if (ii < CARRY_N || ii >= gN) continue;
                if (yy < gy[ii]) gy[ii] = yy;
            }
            n++;
        }
        /* guglie: picchi sottili */
        for (n = 0, tries = 0; n < nSpire && tries < 60; tries++) {
            float x = frange(carryEndX + 130.0f, worldW - 60.0f), h;
            int ok = 1, p, ic, hw;
            for (p = 0; p < nPads; p++) {
                float pc = (pads[p].x0 + pads[p].x1) * 0.5f;
                if (fabsf(x - pc) < (hasCave && pads[p].mult == 3 ? 210.0f : 110.0f)) ok = 0;
            }
            if (!ok) continue;
            ic = (int)(x / GSTEP); hw = irange(2, 3);
            if (caveNear(ic, hw)) continue;
            h = frange(40.0f, 50.0f + 6.0f * lv2);
            if (gy[ic] - h < 44.0f) h = gy[ic] - 44.0f;
            for (k = -hw; k <= hw; k++) {
                int ii = ic + k;
                float f = 1.0f - (float)(k < 0 ? -k : k) / (float)(hw + 1);
                if (ii >= CARRY_N && ii < gN) { float yy = gy[ic] - h * f; if (yy < gy[ii]) gy[ii] = yy; }
            }
            n++;
        }
    }
    for (i = CARRY_N; i < gN; i++) gy[i] = clampf(gy[i], 36.0f, 262.0f);

    /* --- nemici: sempre di piu', sempre piu' veloci --- */
    nEns = 0;
    nd = (L >= 2) ? 1 + L / 2 : 0;     if (nd > 5) nd = 5;
    nm = (L >= 3) ? L - 2 : 0;         if (nm > 4) nm = 4;
    nh = (L >= 5) ? (L - 3) / 2 : 0;   if (nh > 3) nh = 3;
    {
        int nt = (L >= 4) ? 1 + (L - 4) / 3 : 0;
        if (nt > 3) nt = 3;
        for (i = 0; i < nt; i++) addTurret(L);
    }
    for (i = 0; i < nh; i++) addEnemy(EN_HUNTER, L);
    for (i = 0; i < nd; i++) addEnemy(EN_DRONE, L);
    for (i = 0; i < nm; i++) addEnemy(EN_MINE, L);
    memcpy(ensInit, ens, sizeof(ens));
    for (i = 0; i < MAXSHOT; i++) shots[i].life = 0;

    /* --- bonus --- */
    nBons = 0;
    /* armi permanenti: finche' non le hai tornano a comparire */
    if (!hasGun && L >= 3 && (L >= 5 || (rnd() % 100) < 60)) addBonus(BN_GUN);
    if (!hasOrbit && L >= 5 && (L >= 8 || (rnd() % 100) < 50)) addBonus(BN_ORBIT);
    /* primi livelli: vita e carburante; poi soprattutto potenziamenti */
    {
        int pf = L <= 4 ? 100 : (L <= 9 ? 50 : 35);       /* secondo fuel */
        int pl = L == 1 ? 40 : (L <= 5 ? 75 : (L % 3 == 0 ? 100 : 20));
        int pt = L < 3 ? 0 : (L < 6 ? 30 : (L < 10 ? 50 : 60));  /* scudo / ammortizzatori */
        int pb = L < 4 ? 0 : (L < 6 ? 30 : (L < 10 ? 50 : 60));  /* bomba */
        addBonus(BN_FUEL);
        if (L >= 2 && (int)(rnd() % 100) < pf) addBonus(BN_FUEL);
        if ((int)(rnd() % 100) < pl) addBonus(BN_LIFE);
        if ((int)(rnd() % 100) < pt) addBonus(BN_SHIELD);
        if ((int)(rnd() % 100) < pt) addBonus(BN_SHOCK);
        if ((int)(rnd() % 100) < pb) addBonus(BN_BOMB);
    }
    memcpy(bonsInit, bons, sizeof(bons));
    return shift;
}

/* ==========================================================================
 * STATO DI GIOCO
 * ========================================================================== */
enum { ST_TITLE, ST_INTRO, ST_PLAY, ST_PAUSE, ST_LANDED, ST_CRASH, ST_GAMEOVER, ST_STUDY, ST_SETTINGS };
static int state, stateT;
static unsigned tick;

static float shX, shY, shVX, shVY, shA, thrustNow;
static float fuel, fuelAtStart;
static int landedPad = -1;
static char crashWhy[40];
static char msg1[48], msg2[48], msg3[48];
static int perfectLand;
static int recScore, recLevel, newRecord;
static int recStreak, gameStartLv;   /* serie: livelli superati in una partita iniziata dal livello 1 */
static int startLevel = 1;
static int hardcore;             /* 1 = al game over si riparte dal livello 1 */

static float camX = 240.0f, camY = 136.0f, camZ = 1.0f;
static float shake, shakeX, shakeY, flash;

static inline float WX(float x) { return (x - camX) * camZ + 240.0f + shakeX; }
static inline float WY(float y) { return (y - camY) * camZ + 136.0f + shakeY; }

/* particelle */
#define P_COLLIDE 1
#define P_GRAV    2
typedef struct { float x, y, vx, vy, size; int life, maxLife, flags; unsigned c; } Part;
#define MAXP 450
static Part parts[MAXP];
static int pNext;

static void addPart(float x, float y, float vx, float vy, int life, float size, unsigned c, int flags) {
    Part *p = &parts[pNext];
    pNext = (pNext + 1) % MAXP;
    p->x = x; p->y = y; p->vx = vx; p->vy = vy; p->life = life; p->maxLife = life;
    p->size = size; p->c = c; p->flags = flags;
}

/* rottami della navicella */
typedef struct { float cx, cy, hx, hy, vx, vy, a, va; int life; } Debris;
#define MAXDEB 16
static Debris debs[MAXDEB];
static int nDebs;

/* onde d'urto */
typedef struct { float x, y, r, vr; int life, maxLife; unsigned c; } Ring;
#define MAXRING 6
static Ring rings[MAXRING];

static void addRing(float x, float y, float vr, int life, unsigned c) {
    int i;
    for (i = 0; i < MAXRING; i++) if (rings[i].life <= 0) {
        rings[i].x = x; rings[i].y = y; rings[i].r = 2.0f; rings[i].vr = vr;
        rings[i].life = life; rings[i].maxLife = life; rings[i].c = c;
        return;
    }
}

/* navicelle (coordinate locali, y verso il basso): tutte nello stesso ingombro
 * (punta a y=-8, piedi a y=9, larghezza +-9.5), quindi stesse collisioni */
#define SHIP_MAXSEG 16
typedef struct {
    const char *name;
    int unlock;                      /* punti totali (tutte le partite) per sbloccarla */
    unsigned glow;                   /* colore dell'alone; 0 = arcobaleno */
    float ox, oy, orad;              /* oblo' */
    int nseg;
    float seg[SHIP_MAXSEG][4];
} ShipDef;
static const ShipDef SHIPS[] = {
    { "ARGO", 0, RGBA(0, 200, 255, 255), 0.0f, -3.5f, 2.3f, 11, {
        { -3.5f, -8.0f,  3.5f, -8.0f },
        { -3.5f, -8.0f, -5.3f, -2.0f }, { -5.3f, -2.0f, -6.0f, 5.0f },
        {  3.5f, -8.0f,  5.3f, -2.0f }, {  5.3f, -2.0f,  6.0f, 5.0f },
        { -6.0f,  5.0f,  6.0f,  5.0f },
        { -6.0f,  5.0f, -8.0f,  9.0f }, {  6.0f,  5.0f,  8.0f, 9.0f },
        { -9.5f,  9.0f, -6.5f,  9.0f }, {  6.5f,  9.0f,  9.5f, 9.0f },
        {  0.0f, -0.5f,  0.0f,  2.0f } } },
    { "VESPA", 6000, RGBA(255, 60, 200, 255), 0.0f, -2.5f, 1.8f, 11, {
        {  0.0f, -8.0f, -4.0f, -3.0f }, {  0.0f, -8.0f,  4.0f, -3.0f },
        { -4.0f, -3.0f, -5.5f,  5.0f }, {  4.0f, -3.0f,  5.5f,  5.0f },
        { -5.5f,  5.0f,  5.5f,  5.0f },
        { -4.8f,  0.0f, -8.5f,  5.0f }, {  4.8f,  0.0f,  8.5f,  5.0f },
        { -4.0f,  5.0f, -7.0f,  9.0f }, {  4.0f,  5.0f,  7.0f,  9.0f },
        { -9.0f,  9.0f, -5.0f,  9.0f }, {  5.0f,  9.0f,  9.0f,  9.0f } } },
    { "FALCO", 15000, RGBA(60, 255, 120, 255), 0.0f, 0.0f, 0.0f, 12, {
        { -2.0f, -8.0f,  2.0f, -8.0f },
        { -2.0f, -8.0f, -7.0f,  2.0f }, {  2.0f, -8.0f,  7.0f,  2.0f },
        { -7.0f,  2.0f, -4.0f,  5.0f }, {  7.0f,  2.0f,  4.0f,  5.0f },
        { -4.0f,  5.0f,  4.0f,  5.0f },
        { -3.0f, -3.5f,  3.0f, -3.5f }, { -1.5f, -1.5f,  1.5f, -1.5f },
        { -4.0f,  5.0f, -8.0f,  9.0f }, {  4.0f,  5.0f,  8.0f,  9.0f },
        { -9.5f,  9.0f, -6.5f,  9.0f }, {  6.5f,  9.0f,  9.5f,  9.0f } } },
    { "ORBITA", 30000, RGBA(255, 200, 40, 255), 0.0f, -1.5f, 2.6f, 14, {
        { -2.3f, -7.0f,  2.3f, -7.0f }, {  2.3f, -7.0f,  5.5f, -3.8f },
        {  5.5f, -3.8f,  5.5f,  0.8f }, {  5.5f,  0.8f,  2.3f,  4.0f },
        {  2.3f,  4.0f, -2.3f,  4.0f }, { -2.3f,  4.0f, -5.5f,  0.8f },
        { -5.5f,  0.8f, -5.5f, -3.8f }, { -5.5f, -3.8f, -2.3f, -7.0f },
        { -4.0f,  3.0f, -8.0f,  9.0f }, {  4.0f,  3.0f,  8.0f,  9.0f },
        { -1.5f,  4.0f, -2.2f,  5.8f }, {  1.5f,  4.0f,  2.2f,  5.8f },
        { -9.5f,  9.0f, -6.5f,  9.0f }, {  6.5f,  9.0f,  9.5f,  9.0f } } },
    { "SPETTRO", 50000, RGBA(255, 80, 40, 255), 0.0f, -3.0f, 1.6f, 14, {
        { -5.0f, -8.0f, -7.0f, -3.0f }, { -7.0f, -3.0f, -7.0f,  5.0f },
        { -5.0f, -8.0f, -3.0f, -3.0f }, { -3.0f, -3.0f, -3.0f,  5.0f },
        {  5.0f, -8.0f,  7.0f, -3.0f }, {  7.0f, -3.0f,  7.0f,  5.0f },
        {  5.0f, -8.0f,  3.0f, -3.0f }, {  3.0f, -3.0f,  3.0f,  5.0f },
        { -3.0f,  0.0f,  3.0f,  0.0f }, { -7.0f,  5.0f,  7.0f,  5.0f },
        { -6.0f,  5.0f, -8.0f,  9.0f }, {  6.0f,  5.0f,  8.0f,  9.0f },
        { -9.5f,  9.0f, -6.5f,  9.0f }, {  6.5f,  9.0f,  9.5f,  9.0f } } },
    { "AURORA", 80000, 0, 0.0f, -3.5f, 2.3f, 15, {
        { -3.5f, -8.0f,  3.5f, -8.0f },
        { -3.5f, -8.0f, -5.3f, -2.0f }, { -5.3f, -2.0f, -6.0f, 5.0f },
        {  3.5f, -8.0f,  5.3f, -2.0f }, {  5.3f, -2.0f,  6.0f, 5.0f },
        { -6.0f,  5.0f,  6.0f,  5.0f },
        { -5.3f, -2.0f, -9.0f,  2.5f }, { -9.0f,  2.5f, -6.0f,  4.0f },
        {  5.3f, -2.0f,  9.0f,  2.5f }, {  9.0f,  2.5f,  6.0f,  4.0f },
        { -6.0f,  5.0f, -8.0f,  9.0f }, {  6.0f,  5.0f,  8.0f, 9.0f },
        { -9.5f,  9.0f, -6.5f,  9.0f }, {  6.5f,  9.0f,  9.5f, 9.0f },
        { -2.0f,  2.0f,  2.0f,  2.0f } } },
};
#define NSHIPS ((int)(sizeof(SHIPS) / sizeof(SHIPS[0])))
static int curShip, selShip, totalPts;
static int shipUnlocked(int i) {
#ifdef NL_DEBUG
    (void)i; return 1;
#else
    return totalPts >= SHIPS[i].unlock;
#endif
}
static const char *shipName(int i) { return T(S_SHIP_0 + i); }
#define SHIP_SEG (SHIPS[curShip].seg)
#define SHIP_NSEG (SHIPS[curShip].nseg)
static unsigned hueCol(float h, int a);
static unsigned shipGlowOf(int i) {
    return SHIPS[i].glow ? SHIPS[i].glow : hueCol((float)tick * 0.006f, 255);
}
#define C_SHIPG (shipGlowOf(curShip))
static const float HULL[][2] = {
    { -8.0f, 9.0f }, { 8.0f, 9.0f }, { -6.0f, 5.0f }, { 6.0f, 5.0f }, { 0.0f, 5.0f },
    { -5.5f, -1.0f }, { 5.5f, -1.0f }, { -3.5f, -8.0f }, { 3.5f, -8.0f }, { 0.0f, -8.0f },
};
#define HULL_N 10

/* ---------- salvataggio record ---------- */
typedef struct { unsigned magic, score, level, check; } RecData;
typedef struct { unsigned magic, score, level, total, ship, check; } RecData3;
typedef struct { unsigned magic, score, level, total, ship, streak, check; } RecData4;
#define REC_MAGIC 0x4E4C3202u
#define REC_MAGIC3 0x4E4C3303u
#define REC_MAGIC4 0x4E4C3404u
static char savePath[192];

static void initSavePath(int argc, char **argv) {
    if (argc > 0 && argv && argv[0] && strlen(argv[0]) < sizeof(savePath) - 24) {
        char *p;
        strcpy(savePath, argv[0]);
        p = strrchr(savePath, '/');
        if (p) { strcpy(p + 1, "NEONLANDER.SAV"); return; }
    }
    sceIoMkdir("ms0:/PSP/SAVEDATA", 0777);
    sceIoMkdir("ms0:/PSP/SAVEDATA/NEONLANDER", 0777);
    strcpy(savePath, "ms0:/PSP/SAVEDATA/NEONLANDER/RECORD2.BIN");
}
static unsigned recCheck(const RecData3 *r) { return r->score ^ (r->level * 7u) ^ (r->total * 13u) ^ (r->ship * 31u) ^ 0x5A5AA5A5u; }
static unsigned recCheck4(const RecData4 *r) {
    return r->score ^ (r->level * 7u) ^ (r->total * 13u) ^ (r->ship * 31u) ^ (r->streak * 61u) ^ 0x3C3CC3C3u;
}
/* lingua: finche' non la scegli nelle impostazioni segue quella della PSP
 * (italiano se la console e' in italiano, altrimenti inglese) */
static int langSaved;
static void systemLang(void) {
    int v = 0;
    if (sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &v) >= 0 && v == PSP_SYSTEMPARAM_LANGUAGE_ITALIAN)
        lang = LANG_IT;
    else lang = LANG_EN;
}
static void loadRecord(void) {
    union { RecData4 r4; RecData3 r3; RecData r1; } u;
    int n;
    SceUID f = sceIoOpen(savePath, PSP_O_RDONLY, 0);
    recScore = 0; recLevel = 0; totalPts = 0; curShip = 0; recStreak = 0;
    langSaved = 0;
    systemLang();
    if (f < 0) return;
    memset(&u, 0, sizeof(u));
    n = sceIoRead(f, &u, sizeof(u));
    if (n == (int)sizeof(RecData4) && u.r4.magic == REC_MAGIC4 && u.r4.check == recCheck4(&u.r4)) {
        recScore = (int)u.r4.score; recLevel = (int)u.r4.level; totalPts = (int)u.r4.total;
        curShip = (int)(u.r4.ship & 0xFFu) < NSHIPS ? (int)(u.r4.ship & 0xFFu) : 0;
        hardcore = (int)((u.r4.ship >> 8) & 1u);
        startLevel = (int)(u.r4.ship >> 16);
        if ((u.r4.ship >> 9) & 3u) { lang = (int)((u.r4.ship >> 9) & 3u) - 1; langSaved = 1; }
        if (startLevel < 1) startLevel = 1;
        recStreak = (int)u.r4.streak;
    } else if (n == (int)sizeof(RecData3) && u.r3.magic == REC_MAGIC3 && u.r3.check == recCheck(&u.r3)) {
        recScore = (int)u.r3.score; recLevel = (int)u.r3.level; totalPts = (int)u.r3.total;
        curShip = (int)u.r3.ship < NSHIPS ? (int)u.r3.ship : 0;
    } else if (n == (int)sizeof(RecData) && u.r1.magic == REC_MAGIC &&
               u.r1.check == (u.r1.score ^ u.r1.level ^ 0xA5A5A5A5u)) {   /* vecchio formato */
        recScore = (int)u.r1.score; recLevel = (int)u.r1.level; totalPts = recScore;
    }
    if (!shipUnlocked(curShip)) curShip = 0;
    selShip = curShip;
    if (lang < 0 || lang >= NLANG) lang = LANG_EN;
    sceIoClose(f);
}
static void saveRecord(void) {
    RecData4 rd;
    SceUID f;
    rd.magic = REC_MAGIC4; rd.score = (unsigned)recScore; rd.level = (unsigned)recLevel;
    rd.total = (unsigned)totalPts; rd.streak = (unsigned)recStreak;
    rd.ship = (unsigned)curShip | ((unsigned)hardcore << 8) | ((unsigned)startLevel << 16) |
              (langSaved ? (unsigned)(lang + 1) << 9 : 0u);
    rd.check = recCheck4(&rd);
    f = sceIoOpen(savePath, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (f < 0) return;
    sceIoWrite(f, &rd, sizeof(rd));
    sceIoClose(f);
}

/* punti totali (tutte le partite): sbloccano le navicelle */
static int unlockedNow = -1;
static void addTotal(int pts) {
    int i, before = totalPts;
    totalPts += pts;
    unlockedNow = -1;
    for (i = 0; i < NSHIPS; i++)
        if (SHIPS[i].unlock > before && SHIPS[i].unlock <= totalPts) unlockedNow = i;
}

/* ---------- flusso partita ---------- */
static int sitting;              /* appoggiati sulla base di partenza */
static int shield, invuln;       /* scudo attivo, frame di invulnerabilita' */
static int shocks;               /* ammortizzatori: assorbono un atterraggio duro */
static int bombs;                /* bombe a onda d'urto (tasto O) */
static float bombX, bombY, bombR; static int bombT;
#define BOMB_RMAX 125.0f
#define BOMB_FR 26
static int stuckT;               /* fermi a terra senza carburante */
#define C_SHOCK RGBA(255, 150, 60, 255)
static int bannerT;              /* banner "LIVELLO N" sopra il gioco */
static int alarmT;
static char popTxt[32]; static float popX, popY; static int popT; static unsigned popC;

static float panOf(float wx) { return clampf((WX(wx) - 240.0f) / 240.0f, -1.0f, 1.0f); }

static void popup(float x, float y, const char *t, unsigned c) {
    strncpy(popTxt, t, sizeof(popTxt) - 1); popTxt[sizeof(popTxt) - 1] = 0;
    popX = x; popY = y; popT = 90; popC = c;
}

static void resetShip(void) {
    shX = (startPad.x0 + startPad.x1) * 0.5f;
    shY = startPad.y - 9.0f;
    shVX = 0.0f; shVY = 0.0f; shA = 0.0f; thrustNow = 0.0f;
    sitting = 1;
}

static void clearFx(void) {
    int i;
    for (i = 0; i < MAXP; i++) parts[i].life = 0;
    for (i = 0; i < MAXRING; i++) rings[i].life = 0;
    nDebs = 0; flash = 0.0f; shake = 0.0f; popT = 0;
}

static void snapCamera(void) {
    camZ = 1.0f; camY = 136.0f;
    camX = clampf(shX + 120.0f, 240.0f, worldW - 240.0f);
}

/* primo livello o livello successivo che parte dalla base appena conquistata */
static void beginLevel(int carry) {
    int i;
    float shift = genLevel(level, gameSeed, carry);
    if (carry >= 0) {
        /* stesso punto del mondo: sposta tutto senza stacchi visivi */
        camX -= shift; worldOrigin += shift;
        for (i = 0; i < MAXP; i++) parts[i].x -= shift;
        for (i = 0; i < MAXRING; i++) rings[i].x -= shift;
        resetShip();
    } else {
        resetShip();
        clearFx();
        snapCamera();
    }
    fuelAtStart = fuel;
    memset(pshots, 0, sizeof(pshots));
    invuln = 0; stuckT = 0; bombT = 0; /* scudo, ammortizzatori e bombe restano finche' non si usano */
    landedPad = -1;
    bannerT = 240;
    audioSfx(SFX_LEVEL, 0.0f);
    audioDuck(1.0f);
    state = ST_PLAY; stateT = 0;
}

/* dopo uno schianto: stesso livello, stesso terreno, nemici e bonus ripristinati */
static void retryLevel(void) {
    int i;
    memcpy(ens, ensInit, sizeof(ens));
    memcpy(bons, bonsInit, sizeof(bons));
    for (i = 0; i < nBons; i++)                   /* armi gia' prese: non ricompaiono */
        if ((bons[i].type == BN_GUN && hasGun) || (bons[i].type == BN_ORBIT && hasOrbit)) bons[i].alive = 0;
    for (i = 0; i < MAXSHOT; i++) shots[i].life = 0;
    memset(pshots, 0, sizeof(pshots));
    fuel = fuelAtStart < 50.0f ? 50.0f : fuelAtStart;
    resetShip();
    clearFx();
    snapCamera();
    invuln = 0; stuckT = 0; bombT = 0;
    bannerT = 200;
    audioDuck(1.0f);
    state = ST_PLAY; stateT = 0;
}

static void startGame(void) {
    gameSeed = (unsigned)sceKernelGetSystemTimeLow() | 1u;
    if (hardcore) startLevel = 1;
    level = startLevel; lives = 3; score = 0; fuel = 100.0f; newRecord = 0;
    gameStartLv = startLevel;
    worldOrigin = 0.0f;
    shield = 0; shocks = 0; bombs = 0; bombT = 0;
    hasGun = 0; hasOrbit = 0; wpnLv = 1; gunA = -1.5707963f; orbA = 0.0f; gunCd = 0;
    memset(pshots, 0, sizeof(pshots));
#ifdef NL_DEBUG
    bombs = 2; hasGun = 1; hasOrbit = 1;
#endif
    audioSfx(SFX_START, 0.0f);
    audioMusic(MUS_GAME);
    beginLevel(-1);
}

/* si puo ripartire da qualsiasi livello gia raggiunto */
static int maxStartLevel(void) {
#ifdef NL_DEBUG
    return 20;
#else
    return recLevel > 1 ? recLevel : 1;
#endif
}

static void enterTitle(void) {
    genLevel(4, 0x13579BDu, -1);
    pal = &PALS[0];
    clearFx();
    nBons = 0;
    camZ = 1.0f; camY = 136.0f; camX = 240.0f;
    audioEngine(0.0f);
    audioDuck(1.0f);
    audioMusic(MUS_TITLE);
    selShip = curShip;
    state = ST_TITLE; stateT = 0;
}

static void spawnExplosion(float x, float y, unsigned col) {
    int i;
    float c = cosf(shA), s = sinf(shA);
    for (i = 0; i < 70; i++) {
        float a = fxf(0.0f, 6.2831f), sp = fxf(0.6f, 3.2f);
        unsigned pc = (i % 3 == 0) ? C_FLAME2 : (i % 3 == 1 ? C_FLAME : col);
        addPart(x, y, cosf(a) * sp + shVX * 0.3f, sinf(a) * sp - 0.6f + shVY * 0.3f, (int)fxf(35.0f, 80.0f),
                fxf(2.0f, 4.5f), pc, P_COLLIDE | P_GRAV);
    }
    nDebs = 0;
    for (i = 0; i < SHIP_NSEG && nDebs < MAXDEB; i++) {
        Debris *d = &debs[nDebs++];
        float lx0 = SHIP_SEG[i][0], ly0 = SHIP_SEG[i][1], lx1 = SHIP_SEG[i][2], ly1 = SHIP_SEG[i][3];
        float mx = (lx0 + lx1) * 0.5f, my = (ly0 + ly1) * 0.5f, ang;
        d->cx = x + mx * c - my * s; d->cy = y + mx * s + my * c;
        d->hx = ((lx1 - lx0) * c - (ly1 - ly0) * s) * 0.5f;
        d->hy = ((lx1 - lx0) * s + (ly1 - ly0) * c) * 0.5f;
        ang = atan2f(d->cy - y, d->cx - x) + fxf(-0.5f, 0.5f);
        d->vx = cosf(ang) * fxf(0.8f, 2.2f) + shVX * 0.3f;
        d->vy = sinf(ang) * fxf(0.8f, 2.2f) - 1.0f;
        d->a = 0.0f; d->va = fxf(-0.25f, 0.25f);
        d->life = (int)fxf(80.0f, 120.0f);
    }
    addRing(x, y, 2.2f, 30, C_FLAME2);
    addRing(x, y, 1.2f, 45, col);
    shake = 7.0f; flash = 1.0f;
}

static void doCrash(const char *why) {
#ifdef NL_GOD
    /* build vetrina per gli screenshot: niente schianti, la navicella rimbalza */
    (void)why;
    shVY = -1.2f; shVX *= 0.5f; shY -= 4.0f; shA *= 0.5f;
    return;
#endif
    strncpy(crashWhy, why, sizeof(crashWhy) - 1);
    crashWhy[sizeof(crashWhy) - 1] = 0;
    spawnExplosion(shX, shY, C_SHIPG);
    shield = 0;                      /* lo scudo si perde nello schianto */
    sitting = 0;
    audioEngine(0.0f);
    audioSfx(SFX_EXPLODE, panOf(shX));
    audioDuck(0.45f);
    thrustNow = 0.0f;
    state = ST_CRASH; stateT = 0;
}

static void doLand(int pi) {
    Pad *p = &pads[pi];
    float soft = 1.0f - clampf(shVY / landVY, 0.0f, 1.0f);
    float pc = (p->x0 + p->x1) * 0.5f, hw = (p->x1 - p->x0) * 0.5f;
    float cen = 1.0f - clampf(fabsf(shX - pc) / hw, 0.0f, 1.0f);
    int base = 100 + 25 * (level - 1);
    int pts = p->mult * base + (int)(soft * 50.0f + cen * 50.0f) * p->mult;
    int refuel = p->mult == 1 ? 30 : (p->mult == 2 ? 45 : 65);
    int i;
    perfectLand = (soft > 0.55f && cen > 0.65f);
    if (perfectLand) pts += 100 * p->mult;
    score += pts;
    if (gameStartLv == 1 && level > recStreak) recStreak = level;
    fuel += (float)refuel; if (fuel > 100.0f) fuel = 100.0f;
    shY = p->y - 9.0f; shVX = 0.0f; shVY = 0.0f; shA = 0.0f; thrustNow = 0.0f;
    landedPad = pi;
    snprintf(msg1, sizeof(msg1), "%s", perfectLand ? T(S_LAND_PERFECT) : T(S_LAND_DONE));
    snprintf(msg2, sizeof(msg2), T(S_LAND_PTS), pts, p->mult);
    snprintf(msg3, sizeof(msg3), T(S_LAND_FUEL), refuel);
    for (i = 0; i < 40; i++) {
        float x = fxf(p->x0, p->x1);
        addPart(x, p->y - 1.0f, fxf(-0.6f, 0.6f), fxf(-2.4f, -0.6f), (int)fxf(30.0f, 60.0f), fxf(1.5f, 3.0f),
                padColor(p->mult), P_GRAV);
    }
    addRing(shX, p->y, 1.5f, 34, padColor(p->mult));
    audioEngine(0.0f);
    audioSfx(SFX_LAND, panOf(shX));
    if (perfectLand) audioSfx(SFX_PERFECT, panOf(shX));
    audioDuck(0.3f);
    audioSfx(SFX_VICTORY, 0.0f);
    state = ST_LANDED; stateT = 0;
}

static int footOn(float flx, float fly, float frx, float fry, const Pad *p) {
    float lo = flx < frx ? flx : frx, hi = flx < frx ? frx : flx;
    return lo >= p->x0 - 1.5f && hi <= p->x1 + 1.5f && fabsf(fly - p->y) < 7.0f && fabsf(fry - p->y) < 7.0f;
}

/* velocita' di contatto: entro i limiti, oppure assorbita dagli ammortizzatori */
static int touchdownOk(void) {
    int fastV = shVY > landVY, fastH = fabsf(shVX) > landVX;
    if (!fastV && !fastH) return 1;
    if (shocks && shVY <= landVY * 2.3f && fabsf(shVX) <= landVX * 2.0f) {
        shocks = 0;
        popup(shX, shY - 18.0f, T(S_SHOCKS_USED), C_SHOCK);
        addRing(shX, shY + 9.0f, 1.6f, 28, C_SHOCK);
        audioSfx(SFX_SHIELD_HIT, panOf(shX));
        shake = 2.5f;
        return 1;
    }
    doCrash(fastV ? T(S_CRASH_FAST) : T(S_CRASH_DRIFT));
    return 0;
}

static int checkCollision(void) {
    float c = cosf(shA), s = sinf(shA);
    int i, hitG = 0, hitC = 0, onPad = -1;
    float flx, fly, frx, fry, gL, gR, slope;
    for (i = 0; i < HULL_N; i++) {
        float wx = shX + HULL[i][0] * c - HULL[i][1] * s;
        float wy = shY + HULL[i][0] * s + HULL[i][1] * c;
        float cv;
        if (wy >= groundAt(wx)) hitG = 1;
        cv = ceilAt(wx);
        if (cv > 2.0f && wy <= cv) hitC = 1;
    }
    if (hitC) { doCrash(T(S_CRASH_CEILING)); return 1; }
    if (!hitG) return 0;
    flx = shX - 8.0f * c - 9.0f * s; fly = shY - 8.0f * s + 9.0f * c;
    frx = shX + 8.0f * c - 9.0f * s; fry = shY + 8.0f * s + 9.0f * c;
    for (i = 0; i < nPads; i++) if (footOn(flx, fly, frx, fry, &pads[i])) onPad = i;
    if (onPad >= 0) {
        if (fabsf(angNorm(shA)) > angleLim) { doCrash(T(S_CRASH_TILT)); return 1; }
        if (!touchdownOk()) return 1;
        doLand(onPad);
        return 1;
    }
    /* terreno qualsiasi: ci si puo' fermare se l'appoggio e' morbido e sulle zampe */
    if (fuel <= 0.0f && shVY > landVY) { doCrash(T(S_CRASH_NOFUEL)); return 1; }
    gL = groundAt(flx); gR = groundAt(frx);
    slope = atan2f(gR - gL, frx - flx);
    /* prima i limiti di assetto e velocita' (messaggi piu' chiari), poi la geometria */
    if (fly < gL - 6.0f || fry < gR - 6.0f) { doCrash(T(S_CRASH_GROUND)); return 1; }
    if (fabsf(slope) > 0.30f) { doCrash(T(S_CRASH_STEEP)); return 1; }
    if (fabsf(angNorm(shA - slope)) > angleLim) { doCrash(T(S_CRASH_TILT)); return 1; }
    if (!touchdownOk()) return 1;
    for (i = 2; i < HULL_N; i++) {
        float wx = shX + HULL[i][0] * c - HULL[i][1] * s;
        float wy = shY + HULL[i][0] * s + HULL[i][1] * c;
        if (wy > groundAt(wx) + 3.0f) { doCrash(T(S_CRASH_GROUND)); return 1; }
    }
    shA = slope;
    shY = (gL + gR) * 0.5f - 9.0f * cosf(slope);
    shVX = 0.0f; shVY = 0.0f; sitting = 1;
    audioSfx(SFX_SAFE_LAND, panOf(shX));
    if (fabsf(shX - (startPad.x0 + startPad.x1) * 0.5f) > 40.0f) popup(shX, shY - 20.0f, T(S_RESTING), C_DIM);
    return 1;
}

static void emitExhaust(float th) {
    float c = cosf(shA), s = sinf(shA);
    float nx = shX - 6.5f * s, ny = shY + 6.5f * c;   /* ugello (0, 6.5) */
    float ex = -s, ey = c;                            /* direzione scarico */
    int k, n = th > 0.6f ? 3 : 1;
    float d;
    for (k = 0; k < n; k++) {
        float sp = fxf(1.6f, 2.8f), spr = fxf(-0.35f, 0.35f);
        float dx = ex * cosf(spr) - ey * sinf(spr), dy = ex * sinf(spr) + ey * cosf(spr);
        unsigned col = (fxr() & 1) ? C_FLAME : C_FLAME2;
        addPart(nx, ny, shVX + dx * sp, shVY + dy * sp, (int)fxf(12.0f, 24.0f), fxf(2.2f, 3.6f), col, P_COLLIDE);
    }
    /* polvere sollevata vicino al suolo */
    for (d = 4.0f; d < 60.0f; d += 4.0f) {
        float px = nx + ex * d, py = ny + ey * d;
        if (py >= groundAt(px)) {
            float k2 = (1.0f - d / 60.0f) * th;
            int j;
            for (j = 0; j < 2; j++) {
                float dir = (fxr() & 1) ? 1.0f : -1.0f;
                addPart(px, groundAt(px) - 1.0f, dir * fxf(0.8f, 2.4f) * k2, -fxf(0.1f, 0.6f) * k2,
                        (int)fxf(20.0f, 40.0f), fxf(2.0f, 3.2f), colA(pal->glow, 160), P_COLLIDE);
            }
            break;
        }
    }
}

static void updateShipPhysics(unsigned btn, int lx) {
    float rot = 0.0f, th = 0.0f, sp;
    int s;
    if (btn & PSP_CTRL_LEFT) rot -= 1.0f;
    if (btn & PSP_CTRL_RIGHT) rot += 1.0f;
    if (lx < 128 - 40 || lx > 128 + 40) rot += (float)(lx - 128) / 127.0f;
    rot = clampf(rot, -1.0f, 1.0f);
    if (btn & (PSP_CTRL_CROSS | PSP_CTRL_RTRIGGER)) th = 1.0f;
    else if (btn & PSP_CTRL_SQUARE) th = 0.5f;
    if (fuel <= 0.0f) th = 0.0f;
    thrustNow = th;
    if (sitting) {
        /* fermi sulla base: si decolla solo con il propulsore */
        if (th <= 0.0f) { audioEngine(0.0f); return; }
        sitting = 0;
        if (bannerT > 20) bannerT = 20;      /* motori accesi: il banner sparisce */
        shVY = -0.35f;
        shY -= 1.5f;
    }
    shA = angNorm(shA + rot * ROT_SPD);
    audioEngine(th);
#ifdef NL_PROF
    { extern float profThrust; profThrust = th; }
#endif
    if (th > 0.0f) {
        shVX += sinf(shA) * THRUST * th;
        shVY -= cosf(shA) * THRUST * th;
        fuel -= FUEL_BURN * th;
        if (fuel < 0.0f) fuel = 0.0f;
        emitExhaust(th);
    }
    shVY += gravity;
    sp = sqrtf(shVX * shVX + shVY * shVY);
    if (sp > VMAX) { shVX *= VMAX / sp; shVY *= VMAX / sp; }
    for (s = 0; s < 2; s++) {
        shX += shVX * 0.5f; shY += shVY * 0.5f;
        if (shX < 12.0f) { shX = 12.0f; if (shVX < 0.0f) shVX = 0.0f; }
        if (shX > worldW - 12.0f) { shX = worldW - 12.0f; if (shVX > 0.0f) shVX = 0.0f; }
        if (shY < 14.0f) { shY = 14.0f; if (shVY < 0.0f) shVY = 0.0f; }
        if (checkCollision()) return;
    }
}

static void fireShot(Enemy *e) {
    int i;
    float dx = shX - e->x, dy = shY - e->y, d = sqrtf(dx * dx + dy * dy), sp;
    if (d < 1.0f) return;
    sp = 1.0f + 0.05f * level; if (sp > 1.7f) sp = 1.7f;
    for (i = 0; i < MAXSHOT; i++) if (shots[i].life <= 0) {
        shots[i].x = e->x; shots[i].y = e->y;
        shots[i].vx = dx / d * sp; shots[i].vy = dy / d * sp;
        if (e->type == EN_TURRET) {                     /* esce dalla canna */
            shots[i].x = e->x + cosf(e->rot) * 11.0f; shots[i].y = e->y + sinf(e->rot) * 11.0f;
            shots[i].vx = cosf(e->rot) * sp; shots[i].vy = sinf(e->rot) * sp;
        }
        audioSfx(SFX_SHOT, panOf(e->x));
        shots[i].life = 260;
        return;
    }
}

static void updateEnemies(int active) {
    int i;
    for (i = 0; i < nEns; i++) {
        Enemy *e = &ens[i];
        float dx, dy, d;
        if (!e->alive) continue;
        e->ox = e->x; e->oy = e->y;
        dx = shX - e->x; dy = shY - e->y; d = sqrtf(dx * dx + dy * dy);
        e->rot += 0.04f;
        if (e->type == EN_DRONE) {
            e->phase += e->speed;
            e->x = e->hx + sinf(e->phase) * e->range;
            e->y = e->hy + sinf(e->phase * 2.7f) * 5.0f;
        } else if (e->type == EN_MINE) {
            if (active && d < 130.0f && d > 0.5f) {
                if (!e->armed) audioSfx(SFX_MINE_ARM, panOf(e->x));
                e->vx += dx / d * 0.014f; e->vy += dy / d * 0.014f; e->armed = 1;
            } else {
                e->vx *= 0.97f; e->vy *= 0.97f; e->armed = 0;
                e->vy += (e->hy - e->y) * 0.0006f;
                e->vy += sinf((float)tick * 0.03f + e->phase) * 0.004f;
            }
            {
                float sp = sqrtf(e->vx * e->vx + e->vy * e->vy);
                if (sp > e->speed) { e->vx *= e->speed / sp; e->vy *= e->speed / sp; }
            }
            e->x += e->vx; e->y += e->vy;
            if (e->y > groundAt(e->x) - 9.0f) { e->y = groundAt(e->x) - 9.0f; if (e->vy > 0.0f) e->vy = 0.0f; }
            if (ceilAt(e->x) > 2.0f && e->y < ceilAt(e->x) + 9.0f) { e->y = ceilAt(e->x) + 9.0f; if (e->vy < 0.0f) e->vy = 0.0f; }
        } else if (e->type == EN_TURRET) {
            /* torretta: la canna segue la navicella, spara se la vede */
            float want = atan2f(dy, dx), da;
            if (want > -0.15f) want = (dx < 0.0f) ? -3.0f : -0.15f;   /* solo verso l'alto */
            da = angNorm(want - e->rot);
            e->rot += clampf(da, -0.05f, 0.05f);
            if (active && d < 250.0f) {
                e->timer--;
                if (e->timer <= 0) {
                    int iv = 200 - 8 * level, k, clear = 1;
                    if (iv < 100) iv = 100;
                    for (k = 1; k < 16; k++) {                 /* linea di tiro libera? */
                        float px = e->x + dx * (float)k / 16.0f, py = e->y + dy * (float)k / 16.0f;
                        if (py > groundAt(px) - 1.0f) { clear = 0; break; }
                    }
                    if (clear && fabsf(angNorm(want - e->rot)) < 0.25f) { fireShot(e); e->timer = iv; }
                    else e->timer = 12;
                }
            } else if (e->timer < 40) e->timer = 40;
        } else {
            e->phase += e->speed;
            e->x = e->hx + sinf(e->phase) * e->range;
            e->y = e->hy + sinf(e->phase * 1.9f) * 8.0f;
            if (active && d < 300.0f) {
                e->timer--;
                if (e->timer <= 0) {
                    int iv = 170 - 10 * level; if (iv < 90) iv = 90;
                    fireShot(e);
                    e->timer = iv;
                }
            } else if (e->timer < 40) e->timer = 40;
        }
        if (active) {
            float rr = (e->type == EN_HUNTER || e->type == EN_TURRET ? 8.0f : 7.0f) + 7.0f;
            if (d < rr && invuln > 0) continue;
            if (d < rr && shield) {
                int k;
                unsigned ec = enColor(e->type);
                e->alive = 0; shield = 0; invuln = 70;
                addRing(e->x, e->y, 2.0f, 30, ec);
                addRing(shX, shY, 1.6f, 30, RGBA(90, 170, 255, 255));
                for (k = 0; k < 24; k++) addPart(e->x, e->y, fxf(-2.0f, 2.0f), fxf(-2.0f, 2.0f), (int)fxf(20.0f, 45.0f), 2.6f, ec, P_GRAV);
                score += 50 * level;
                popup(e->x, e->y - 12.0f, T(S_SHIELD_HIT), RGBA(120, 190, 255, 255));
                audioSfx(SFX_SHIELD_HIT, panOf(e->x));
                shake = 3.0f;
                continue;
            }
            if (d < rr) {
                e->alive = 0;
                addRing(e->x, e->y, 1.8f, 26, enColor(e->type));
                doCrash(e->type == EN_DRONE ? T(S_CRASH_DRONE) :
                        (e->type == EN_MINE ? T(S_CRASH_MINE) :
                         (e->type == EN_HUNTER ? T(S_CRASH_HUNTER) : T(S_CRASH_TURRET))));
                return;
            }
        }
    }
    for (i = 0; i < MAXSHOT; i++) {
        Shot *s = &shots[i];
        if (s->life <= 0) continue;
        s->x += s->vx; s->y += s->vy; s->life--;
        if ((tick & 1) == 0) addPart(s->x, s->y, 0.0f, 0.0f, 14, 2.6f, colA(C_SHOT, 200), 0);
        if (s->y >= groundAt(s->x) || (ceilAt(s->x) > 2.0f && s->y <= ceilAt(s->x)) || s->x < 0.0f || s->x > worldW || s->y < -20.0f) {
            int k;
            for (k = 0; k < 6; k++) addPart(s->x, s->y - 1.0f, fxf(-1.0f, 1.0f), fxf(-1.4f, 0.0f), 18, 2.0f, C_SHOT, P_GRAV);
            s->life = 0;
            continue;
        }
        if (active) {
            float dx = shX - s->x, dy = shY - s->y;
            if (dx * dx + dy * dy < 10.0f * 10.0f && invuln <= 0) {
                s->life = 0;
                if (shield) {
                    shield = 0; invuln = 70;
                    addRing(shX, shY, 1.6f, 30, RGBA(90, 170, 255, 255));
                    popup(shX, shY - 16.0f, T(S_SHIELD_HIT), RGBA(120, 190, 255, 255));
                    audioSfx(SFX_SHIELD_HIT, panOf(shX));
                    shake = 3.0f;
                    continue;
                }
                doCrash(T(S_CRASH_SHOT));
                return;
            }
        }
    }
}

/* ---------- armi di bordo ---------- */
static int wpnLevelFor(int sc) {
    int l = 1;
    while (l < WPN_MAXLV && sc >= WPN_PTS[l]) l++;
    return l;
}
static int orbCount(void) { return wpnLv >= 5 ? 3 : (wpnLv >= 3 ? 2 : 1); }
static float orbRadius(void) { return wpnLv >= 4 ? 26.0f : 23.0f; }
static float orbPos(int i, float *x, float *y) {
    float a = orbA + (float)i * 6.2831853f / (float)orbCount();
    *x = shX + cosf(a) * orbRadius(); *y = shY + sinf(a) * orbRadius();
    return a;
}
/* punto di aggancio del cannoncino (sopra la cupola) */
static void gunPivot(float *x, float *y) {
    float c = cosf(shA), s = sinf(shA);
    *x = shX - (-9.0f) * s; *y = shY + (-9.0f) * c;
}
static int lineClear(float x0, float y0, float x1, float y1) {
    int k;
    for (k = 1; k < 12; k++) {
        float px = x0 + (x1 - x0) * (float)k / 12.0f, py = y0 + (y1 - y0) * (float)k / 12.0f;
        float cg = ceilAt(px);
        if (py > groundAt(px) - 1.0f || (cg > 2.0f && py < cg)) return 0;
    }
    return 1;
}
static void addPShot(float x, float y, float vx, float vy) {
    int i;
    for (i = 0; i < MAXPSHOT; i++) if (pshots[i].life <= 0) {
        pshots[i].x = x; pshots[i].y = y; pshots[i].vx = vx; pshots[i].vy = vy; pshots[i].life = 150;
        return;
    }
}
static void killEnemy(Enemy *e, int pts, const char *txt) {
    int k;
    unsigned ec = enColor(e->type);
    e->alive = 0;
    score += pts;
    addRing(e->x, e->y, 2.0f, 26, ec);
    for (k = 0; k < 16; k++) addPart(e->x, e->y, fxf(-2.0f, 2.0f), fxf(-2.4f, 1.0f), (int)fxf(20.0f, 42.0f), 2.5f, ec, P_GRAV);
    if (txt) popup(e->x, e->y - 12.0f, txt, ec);
    audioSfx(SFX_SHIELD_HIT, panOf(e->x));
}

static void updateWeapons(int active) {
    int i, j, nl = wpnLevelFor(score);
    if (nl > wpnLv) {
        wpnLv = nl;
        if (hasGun || hasOrbit) {
            char b[32];
            snprintf(b, sizeof(b), T(S_WEAPONS_UP), wpnLv);
            popup(shX, shY - 26.0f, b, C_GUN);
            audioSfx(SFX_UPGRADE, 0.0f);
        }
    }
    /* --- cannoncino: mira automatica, lento e impreciso all'inizio --- */
    if (hasGun) {
        static const float SP[WPN_MAXLV]   = { 1.5f, 2.0f, 2.6f, 3.2f, 3.8f };    /* velocita' proiettile */
        static const int   CD[WPN_MAXLV]   = { 75, 58, 44, 33, 25 };              /* fotogrammi tra i colpi */
        static const float ERR[WPN_MAXLV]  = { 0.28f, 0.17f, 0.09f, 0.04f, 0.0f }; /* errore di mira (rad) */
        static const float LEAD[WPN_MAXLV] = { 0.0f, 0.0f, 0.5f, 0.85f, 1.0f };   /* anticipo sul bersaglio */
        static const float TURN[WPN_MAXLV] = { 0.05f, 0.07f, 0.09f, 0.11f, 0.14f };
        int lv = wpnLv - 1;
        float px, py, best = 170.0f + 15.0f * (float)wpnLv, want = shA - 1.5707963f, rel;
        Enemy *tg = 0;
        gunPivot(&px, &py);
        if (gunCd > 0) gunCd--;
        if (active) {
            for (i = 0; i < nEns; i++) {
                Enemy *e = &ens[i];
                float dx = e->x - px, dy = e->y - py, d = sqrtf(dx * dx + dy * dy);
                if (!e->alive || d >= best || !lineClear(px, py, e->x, e->y)) continue;
                best = d; tg = e;
            }
        }
        if (tg) {
            float tx = tg->x, ty = tg->y, vx = tg->x - tg->ox, vy = tg->y - tg->oy, t;
            for (j = 0; j < 2; j++) {               /* anticipo: dove sara' quando arriva il colpo */
                float dx = tx - px, dy = ty - py;
                t = sqrtf(dx * dx + dy * dy) / SP[lv];
                tx = tg->x + vx * t * LEAD[lv]; ty = tg->y + vy * t * LEAD[lv];
            }
            want = atan2f(ty - py, tx - px);
        }
        /* il cannoncino non punta dentro lo scafo */
        rel = clampf(angNorm(want - (shA - 1.5707963f)), -1.9f, 1.9f);
        want = shA - 1.5707963f + rel;
        gunA += clampf(angNorm(want - gunA), -TURN[lv], TURN[lv]);
        if (tg && gunCd <= 0 && fabsf(angNorm(want - gunA)) < 0.12f &&
            fabsf(angNorm(atan2f(tg->y - py, tg->x - px) - want)) < 1.2f) {
            float a = gunA + fxf(-ERR[lv], ERR[lv]);
            float mx = px + cosf(gunA) * 8.0f, my = py + sinf(gunA) * 8.0f;
            addPShot(mx, my, cosf(a) * SP[lv] + shVX * 0.5f, sinf(a) * SP[lv] + shVY * 0.5f);
            addPart(mx, my, cosf(gunA) * 0.8f, sinf(gunA) * 0.8f, 10, 3.0f, C_GUN, 0);
            audioSfx(SFX_GUN, panOf(px));
            gunCd = CD[lv];
        }
    }
    /* --- scudo orbitale: devia i colpi e distrugge chi tocca --- */
    if (hasOrbit) {
        orbA += 0.045f + 0.012f * (float)wpnLv;
        if (orbA > 6.2831853f) orbA -= 6.2831853f;
        if (active) {
            int n = orbCount();
            for (j = 0; j < n; j++) {
                float ox, oy;
                orbPos(j, &ox, &oy);
                for (i = 0; i < MAXSHOT; i++) {
                    Shot *sh = &shots[i];
                    float dx = sh->x - ox, dy = sh->y - oy;
                    if (sh->life <= 0 || dx * dx + dy * dy > 8.0f * 8.0f) continue;
                    {   /* deviato: torna indietro come colpo nostro */
                        float rx = sh->x - shX, ry = sh->y - shY, rl = sqrtf(rx * rx + ry * ry) + 0.01f;
                        float sp = sqrtf(sh->vx * sh->vx + sh->vy * sh->vy) * 1.3f;
                        addPShot(sh->x, sh->y, rx / rl * sp, ry / rl * sp);
                        sh->life = 0;
                        addRing(ox, oy, 1.4f, 16, C_ORB);
                        audioSfx(SFX_DEFLECT, panOf(ox));
                    }
                }
                for (i = 0; i < nEns; i++) {
                    Enemy *e = &ens[i];
                    float dx = e->x - ox, dy = e->y - oy;
                    if (e->alive && dx * dx + dy * dy < 13.0f * 13.0f) killEnemy(e, 30 * level, 0);
                }
            }
        }
    }
    /* --- proiettili nostri --- */
    for (i = 0; i < MAXPSHOT; i++) {
        PShot *p = &pshots[i];
        if (p->life <= 0) continue;
        p->x += p->vx; p->y += p->vy; p->life--;
        if ((tick & 1) == 0) addPart(p->x, p->y, 0.0f, 0.0f, 12, 2.2f, colA(C_GUN, 170), 0);
        if (p->y >= groundAt(p->x) || (ceilAt(p->x) > 2.0f && p->y <= ceilAt(p->x)) ||
            p->x < 0.0f || p->x > worldW || p->y < -20.0f) {
            int k;
            for (k = 0; k < 5; k++) addPart(p->x, p->y - 1.0f, fxf(-1.0f, 1.0f), fxf(-1.4f, 0.0f), 16, 1.8f, C_GUN, P_GRAV);
            p->life = 0;
            continue;
        }
        if (!active) continue;
        for (j = 0; j < nEns; j++) {
            Enemy *e = &ens[j];
            float dx = e->x - p->x, dy = e->y - p->y;
            if (e->alive && dx * dx + dy * dy < 10.0f * 10.0f) {
                killEnemy(e, 30 * level, 0);
                p->life = 0;
                break;
            }
        }
    }
}

static void drawWeapons(void) {
    int i;
    float z = camZ;
    setState(TX_GLOW, BL_ADD);
    for (i = 0; i < MAXPSHOT; i++) {
        PShot *p = &pshots[i];
        if (p->life <= 0) continue;
        glowDot(WX(p->x), WY(p->y), 8.0f * z, colA(C_GUN, 160));
        glowDot(WX(p->x), WY(p->y), 3.0f * z, colA(C_WHITE, 255));
    }
    if (state != ST_PLAY && state != ST_LANDED && state != ST_PAUSE && state != ST_STUDY) return;
    if (hasGun) {
        static float dx[8], dy[8];
        float px, py, c = cosf(shA), s = sinf(shA), ca = cosf(gunA), sa = sinf(gunA), sx, sy;
        int k, pass;
        gunPivot(&px, &py);
        sx = WX(px); sy = WY(py);
        /* cupoletta orientata con la navicella */
        for (k = 0; k <= 6; k++) {
            float a = 3.14159265f + (float)k * 3.14159265f / 6.0f;
            float lx = cosf(a) * 3.0f, ly = sinf(a) * 3.0f + 1.0f;
            dx[k] = sx + (lx * c - ly * s) * z; dy[k] = sy + (lx * s + ly * c) * z;
        }
        for (pass = 0; pass < 2; pass++) {
            float w = pass == 0 ? 5.0f * z : 1.8f * z;
            unsigned col = pass == 0 ? colA(C_SHIPG, 60) : colA(C_WHITE, 255);
            glowLine(sx + ca * 1.5f * z, sy + sa * 1.5f * z, sx + ca * 8.0f * z, sy + sa * 8.0f * z, pass == 0 ? 5.0f * z : 2.0f * z,
                     pass == 0 ? colA(C_GUN, 90) : colA(C_GUN, 255));
            glowPoly(dx, dy, 7, w, col);
        }
    }
    if (hasOrbit) {
        int n = orbCount();
        glowRing(WX(shX), WY(shY), orbRadius() * z, 40, 1.2f, colA(C_ORB, 40));
        for (i = 0; i < n; i++) {
            float ox, oy, a = orbPos(i, &ox, &oy), t;
            for (t = 1.0f; t <= 3.0f; t += 1.0f) {          /* scia */
                float aa = a - t * 0.16f;
                glowDot(WX(shX + cosf(aa) * orbRadius()), WY(shY + sinf(aa) * orbRadius()), (6.0f - t) * z,
                        colA(C_ORB, (int)(110 - 30 * t)));
            }
            glowDot(WX(ox), WY(oy), 13.0f * z, colA(C_ORB, 90));
            glowDot(WX(ox), WY(oy), 4.5f * z, colA(C_WHITE, 255));
        }
    }
}

/* bomba: onda d'urto circolare che distrugge nemici e proiettili nel raggio */
static void fireBomb(void) {
    int k;
    if (bombs <= 0 || bombT > 0) return;
    bombs--;
    bombX = shX; bombY = shY; bombR = 6.0f; bombT = BOMB_FR;
    flash = 0.6f; shake = 5.0f;
    for (k = 0; k < 40; k++) {
        float a = fxf(0.0f, 6.2831f), sp = fxf(2.0f, 4.5f);
        addPart(shX, shY, cosf(a) * sp, sinf(a) * sp, (int)fxf(18.0f, 34.0f), fxf(2.0f, 3.5f), (k & 1) ? C_BOMB : C_WHITE, 0);
    }
    audioSfx(SFX_BOMB, 0.0f);
}

static void updateBomb(void) {
    int i;
    float t;
    if (bombT <= 0) return;
    bombT--;
    t = 1.0f - (float)bombT / (float)BOMB_FR;
    bombR = BOMB_RMAX * (1.0f - (1.0f - t) * (1.0f - t));          /* rallenta allargandosi */
    for (i = 0; i < nEns; i++) {
        Enemy *e = &ens[i];
        float dx = e->x - bombX, dy = e->y - bombY;
        int k;
        if (!e->alive || dx * dx + dy * dy > (bombR + 8.0f) * (bombR + 8.0f)) continue;
        e->alive = 0;
        score += 75 * level;
        addRing(e->x, e->y, 2.0f, 28, enColor(e->type));
        for (k = 0; k < 18; k++) addPart(e->x, e->y, fxf(-2.0f, 2.0f), fxf(-2.4f, 1.0f), (int)fxf(20.0f, 45.0f), 2.6f,
                                         enColor(e->type), P_GRAV | P_COLLIDE);
        audioSfx(SFX_SHIELD_HIT, panOf(e->x));
    }
    for (i = 0; i < MAXSHOT; i++) {
        float dx = shots[i].x - bombX, dy = shots[i].y - bombY;
        if (shots[i].life > 0 && dx * dx + dy * dy < bombR * bombR) shots[i].life = 0;
    }
}

static unsigned hueCol(float h, int a);
static void updateBonuses(int active) {
    int i;
    for (i = 0; i < nBons; i++) {
        Bonus *b = &bons[i];
        float dx, dy, g;
        if (!b->alive) continue;
        if (b->type == BN_LIFE) {
            b->phase += b->speed;
            b->x = b->hx + sinf(b->phase) * b->range;
            b->y = b->hy + sinf(b->phase * 2.3f) * 22.0f;
            if (b->y < 58.0f) b->y = 58.0f;
            if ((tick & 3) == 0) addPart(b->x, b->y, fxf(-0.3f, 0.3f), fxf(0.1f, 0.5f), 26, 2.2f,
                                         hueCol((float)tick * 0.008f + fxf(-0.1f, 0.1f), 200), 0);
        } else if (b->type == BN_FUEL || b->type == BN_SHOCK || b->type == BN_BOMB) {
            b->phase += 0.04f;
            b->x = b->hx; b->y = b->hy + sinf(b->phase) * 4.0f;
        } else {
            b->phase += b->speed;
            b->x = b->hx + sinf(b->phase) * b->range;
            b->y = b->hy + cosf(b->phase * 1.3f) * 10.0f;
        }
        g = groundAt(b->x) - 14.0f;
        if (b->y > g) b->y = g;
        if (!active) continue;
        dx = shX - b->x; dy = shY - b->y;
        if (dx * dx + dy * dy < 15.0f * 15.0f) {
            int k;
            unsigned c;
            b->alive = 0;
            if (b->type == BN_LIFE) {
                if (lives < 6) lives++;
                c = RGBA(255, 230, 120, 255);
                popup(b->x, b->y - 14.0f, T(S_BN_LIFE), c);
                audioSfx(SFX_LIFE, panOf(b->x));
            } else if (b->type == BN_FUEL) {
                fuel += 30.0f; if (fuel > 100.0f) fuel = 100.0f;
                c = RGBA(190, 255, 80, 255);
                popup(b->x, b->y - 14.0f, T(S_BN_FUEL), c);
                audioSfx(SFX_FUEL, panOf(b->x));
            } else if (b->type == BN_GUN) {
                hasGun = 1; gunA = shA - 1.5707963f; gunCd = 30;
                c = C_GUN;
                popup(b->x, b->y - 14.0f, T(S_BN_GUN), c);
                audioSfx(SFX_UPGRADE, panOf(b->x));
            } else if (b->type == BN_ORBIT) {
                hasOrbit = 1;
                c = C_ORB;
                popup(b->x, b->y - 14.0f, T(S_BN_ORBIT), c);
                audioSfx(SFX_UPGRADE, panOf(b->x));
            } else if (b->type == BN_BOMB) {
                if (bombs < 3) bombs++;
                c = C_BOMB;
                popup(b->x, b->y - 14.0f, T(S_BN_BOMB), c);
                audioSfx(SFX_SHIELD_ON, panOf(b->x));
            } else if (b->type == BN_SHOCK) {
                shocks = 1;
                c = C_SHOCK;
                popup(b->x, b->y - 14.0f, T(S_BN_SHOCKS), c);
                audioSfx(SFX_SHIELD_ON, panOf(b->x));
            } else {
                shield = 1;
                c = RGBA(90, 170, 255, 255);
                popup(b->x, b->y - 14.0f, T(S_BN_SHIELD), c);
                audioSfx(SFX_SHIELD_ON, panOf(b->x));
            }
            score += 25 * level;
            addRing(b->x, b->y, 2.0f, 28, c);
            for (k = 0; k < 20; k++) addPart(b->x, b->y, fxf(-1.6f, 1.6f), fxf(-1.6f, 1.6f), (int)fxf(20.0f, 40.0f), 2.4f, c, 0);
        }
    }
    if (popT > 0) { popT--; popY -= 0.35f; }
    if (invuln > 0) invuln--;
}

static void updateFx(void) {
    int i;
    for (i = 0; i < MAXP; i++) {
        Part *p = &parts[i];
        if (p->life <= 0) continue;
        p->life--;
        p->x += p->vx; p->y += p->vy;
        p->vx *= 0.985f; p->vy *= 0.985f;
        if (p->flags & P_GRAV) p->vy += 0.035f;
        if (p->flags & P_COLLIDE) {
            float g = groundAt(p->x);
            if (p->y >= g) { p->y = g - 0.5f; p->vy = -p->vy * 0.3f; p->vx *= 0.7f; }
        }
    }
    for (i = 0; i < nDebs; i++) {
        Debris *d = &debs[i];
        float g;
        if (d->life <= 0) continue;
        d->life--;
        d->cx += d->vx; d->cy += d->vy; d->vy += 0.04f; d->a += d->va;
        g = groundAt(d->cx);
        if (d->cy >= g - 1.0f) { d->cy = g - 1.0f; d->vy = -d->vy * 0.35f; d->vx *= 0.6f; d->va *= 0.6f; }
    }
    for (i = 0; i < MAXRING; i++) if (rings[i].life > 0) { rings[i].life--; rings[i].r += rings[i].vr; rings[i].vr *= 0.97f; }
    if (flash > 0.0f) { flash -= 0.08f; if (flash < 0.0f) flash = 0.0f; }
    if (shake > 0.05f) {
        shake *= 0.9f;
        shakeX = fxf(-1.0f, 1.0f) * shake; shakeY = fxf(-1.0f, 1.0f) * shake;
    } else { shake = 0.0f; shakeX = 0.0f; shakeY = 0.0f; }
}

static void updateCamera(int follow) {
    float alt, tz, tx, ty, hz, hv;
    if (!follow) return;
    alt = groundAt(shX) - (shY + 9.0f);
    if (alt > 110.0f) tz = 1.0f;
    else if (alt < 35.0f) tz = 1.55f;
    else tz = lerpf(1.55f, 1.0f, (alt - 35.0f) / 75.0f);
    if (ceilAt(shX) > 2.0f) tz = 1.55f;
    camZ += (tz - camZ) * 0.035f;
    hz = 240.0f / camZ; hv = 136.0f / camZ;
    tx = shX + shVX * 25.0f;
    if (worldW < 2.0f * hz) tx = worldW * 0.5f; else tx = clampf(tx, hz, worldW - hz);
    ty = clampf(shY + 10.0f, hv, WORLD_H - hv);
    camX += (tx - camX) * 0.1f;
    camY += (ty - camY) * 0.1f;
    camX = (worldW < 2.0f * hz) ? worldW * 0.5f : clampf(camX, hz, worldW - hz);
    camY = clampf(camY, hv, WORLD_H - hv);
}

/* ==========================================================================
 * RENDERING
 * ========================================================================== */
typedef struct { float x, y, ph; int layer; } Star;
#define NSTARS 150
static Star stars[NSTARS];
static float mtnA[256], mtnB[256];

static void initBackground(void) {
    int i, o;
    unsigned save = rngS;
    rngS = 0xC0FFEEu;
    for (i = 0; i < NSTARS; i++) {
        stars[i].x = frange(0.0f, 1600.0f);
        stars[i].y = frange(0.0f, 210.0f);
        stars[i].ph = frange(0.0f, 6.28f);
        stars[i].layer = (int)(rnd() % 3);
    }
    for (o = 0; o < 3; o++) for (i = 0; i < 64; i++) lat[o][i] = frange(-1.0f, 1.0f);
    for (i = 0; i < 256; i++) {
        float x = (float)i;
        float r1 = 1.0f - fabsf(vnoise(0, x / 21.0f)), r2 = 1.0f - fabsf(vnoise(1, x / 7.0f));
        mtnA[i] = r1 * 0.75f + r2 * 0.25f;
        r1 = 1.0f - fabsf(vnoise(2, x / 16.0f)); r2 = 1.0f - fabsf(vnoise(1, x / 5.0f + 40.0f));
        mtnB[i] = r1 * 0.7f + r2 * 0.3f;
    }
    rngS = save;
}

static float lineX[1200], lineY[1200];

static void drawMountainLayer(const float *arr, float par, float baseY, float amp, unsigned top, unsigned bot, unsigned edge) {
    int n = 0, k;
    float off = (camX + worldOrigin) * par, sx;
    for (sx = -16.0f; sx <= SCR_W + 16.0f; sx += 8.0f) {
        float wx = sx + off, fi = wx / 8.0f, t;
        int i = (int)floorf(fi);
        t = fi - (float)i;
        lineX[n] = sx;
        lineY[n] = baseY - amp * lerpf(arr[i & 255], arr[(i + 1) & 255], t);
        n++;
    }
    setState(TX_NONE, BL_ALPHA);
    for (k = 0; k < n - 1; k++)
        quad4(lineX[k], lineY[k], 0, 0, top, lineX[k + 1], lineY[k + 1], 0, 0, top,
              lineX[k + 1], (float)SCR_H, 0, 0, bot, lineX[k], (float)SCR_H, 0, 0, bot);
    glowPoly(lineX, lineY, n, 2.2f, edge);
}

static void drawSky(void) {
    int i;
    float t = (float)tick;
    rectG(0, 0, SCR_W, SCR_H, pal->skyTop, pal->skyBot, BL_ALPHA);
    /* stelle con parallasse e scintillio */
    for (i = 0; i < NSTARS; i++) {
        Star *s = &stars[i];
        float par = s->layer == 0 ? 0.04f : (s->layer == 1 ? 0.09f : 0.16f);
        float x = s->x - (camX + worldOrigin) * par, tw = 0.65f + 0.35f * sinf(t * 0.05f + s->ph * 3.0f);
        float r = s->layer == 2 ? 3.2f : (s->layer == 1 ? 2.4f : 1.8f);
        int a = (int)((s->layer == 2 ? 230 : (s->layer == 1 ? 170 : 110)) * tw);
        x = fmodf(x, 1600.0f); if (x < 0.0f) x += 1600.0f;
        if (x > SCR_W + 4.0f) continue;
        glowDot(x, s->y, r, RGBA(200, 220, 255, a));
    }
    /* pianeta: alone, disco sfumato, bordo illuminato e anello */
    {
        float px = 392.0f - fmodf((camX + worldOrigin) * 0.025f, 760.0f), py = 64.0f, r = 24.0f;
        if (px < -120.0f) px += 760.0f;
        unsigned pc = pal->planet;
        static float ax[40], ay[40];
        int k;
        glowDot(px, py, 78.0f, colA(pc, 38));
        discG(px, py, r, colMix(pal->skyTop, pc, 0.22f), colMix(pal->skyTop, pc, 0.08f), BL_ALPHA);
        for (k = 0; k <= 20; k++) {
            float a = 1.75f + (float)k * (2.4f / 20.0f);
            ax[k] = px + cosf(a) * r; ay[k] = py + sinf(a) * r;
        }
        glowPoly(ax, ay, 21, 5.0f, colA(pc, 150));
        glowPoly(ax, ay, 21, 1.8f, colA(colMix(pc, C_WHITE, 0.5f), 230));
        for (k = 0; k <= 36; k++) {
            float a = (float)k * 6.2831853f / 36.0f;
            float ex = cosf(a) * r * 1.85f, ey = sinf(a) * r * 0.38f;
            ax[k] = px + ex * 0.97f - ey * 0.24f; ay[k] = py + ex * 0.24f + ey * 0.97f;
        }
        glowPoly(ax, ay, 37, 1.6f, colA(pc, 110));
    }
    drawMountainLayer(mtnA, 0.18f, 214.0f, 70.0f, colA(pal->mtnFar, 255), colA(pal->skyBot, 255), colA(pal->glow, 40));
    drawMountainLayer(mtnB, 0.36f, 246.0f, 64.0f, colA(pal->mtnNear, 255), colA(pal->fillBot, 255), colA(pal->glow, 60));
}

/* costruisce la polilinea a schermo del terreno (salta i punti collineari) */
static int buildGroundLine(float *xs, float *ys, const float *src, int ia, int ib) {
    int i, n = 0;
    for (i = ia; i <= ib && n < 1150; i++) {
        if (i > ia && i < ib) {
            float d0 = src[i] - src[i - 1], d1 = src[i + 1] - src[i];
            if (fabsf(d0 - d1) < 0.02f) continue;
        }
        xs[n] = WX((float)(i * GSTEP));
        ys[n] = WY(src[i]);
        n++;
    }
    return n;
}

static void drawTerrain(void) {
    float hz = 240.0f / camZ;
    float xl = camX - hz - 16.0f, xr = camX + hz + 16.0f;
    int ia = (int)floorf(xl / GSTEP), ib = (int)ceilf(xr / GSTEP);
    int n = 0, k;
    float band = 34.0f * camZ;
    unsigned cT = pal->fillTop, cM = pal->fillMid, cB = pal->fillBot;
    if (ia < 0) ia = 0;
    if (ib > gN - 1) ib = gN - 1;
    if (xl < 0.0f) { lineX[n] = WX(xl); lineY[n] = WY(gy[0]); n++; }
    n += buildGroundLine(lineX + n, lineY + n, gy, ia, ib);
    if (xr > worldW) { lineX[n] = WX(xr); lineY[n] = WY(gy[gN - 1]); n++; }

    /* riempimento a due bande */
    setState(TX_NONE, BL_ALPHA);
    for (k = 0; k < n - 1; k++) {
        float x0 = lineX[k], y0 = lineY[k], x1 = lineX[k + 1], y1 = lineY[k + 1];
        float m0 = y0 + band, m1 = y1 + band;
        if (m0 > SCR_H) m0 = SCR_H;
        if (m1 > SCR_H) m1 = SCR_H;
        quad4(x0, y0, 0, 0, cT, x1, y1, 0, 0, cT, x1, m1, 0, 0, cM, x0, m0, 0, 0, cM);
        quad4(x0, m0, 0, 0, cM, x1, m1, 0, 0, cM, x1, SCR_H, 0, 0, cB, x0, SCR_H, 0, 0, cB);
    }
    /* strati (linee di livello) */
    {
        static float sy[1200];
        for (k = 0; k < n; k++) sy[k] = lineY[k] + 9.0f * camZ;
        glowPoly(lineX, sy, n, 1.6f, colA(pal->glow, 55));
        for (k = 0; k < n; k++) sy[k] = lineY[k] + 21.0f * camZ;
        glowPoly(lineX, sy, n, 1.4f, colA(pal->glow, 26));
    }
    /* contorno neon: alone + nucleo */
    glowPoly(lineX, lineY, n, 11.0f, colA(pal->glow, 95));
    glowPoly(lineX, lineY, n, 3.0f, colA(pal->line, 255));

    /* soffitti delle caverne */
    if (hasCave) {
        int i = ia;
        while (i <= ib) {
            int a, b;
            if (gc[i] <= 0.0f) { i++; continue; }
            a = i;
            while (i <= ib && gc[i] > 0.0f) i++;
            b = i - 1;
            if (a > 0) a--;
            if (b < gN - 1) b++;
            n = 0;
            for (k = a; k <= b && n < 1150; k++) { lineX[n] = WX((float)(k * GSTEP)); lineY[n] = WY(gc[k]); n++; }
            setState(TX_NONE, BL_ALPHA);
            for (k = 0; k < n - 1; k++) {
                float top = 0.0f;
                quad4(lineX[k], top, 0, 0, cB, lineX[k + 1], top, 0, 0, cB,
                      lineX[k + 1], lineY[k + 1], 0, 0, cT, lineX[k], lineY[k], 0, 0, cT);
            }
            glowPoly(lineX, lineY, n, 11.0f, colA(pal->glow, 95));
            glowPoly(lineX, lineY, n, 3.0f, colA(pal->line, 255));
            i = b + 1;
        }
    }
}

static void drawPads(void) {
    int i;
    for (i = 0; i < nPads; i++) {
        Pad *p = &pads[i];
        float x0 = WX(p->x0), x1 = WX(p->x1), y = WY(p->y);
        unsigned pc = padColor(p->mult);
        float pulse = 0.6f + 0.4f * sinf((float)tick * 0.06f + (float)i);
        char lab[8];
        int blink = ((tick / 24) + (unsigned)i) & 1;
        if (x1 < -40.0f || x0 > SCR_W + 40.0f) continue;
        if (state == ST_LANDED && landedPad == i) pulse = 1.0f + 0.5f * sinf((float)stateT * 0.3f);
        /* fascio di guida */
        setState(TX_NONE, BL_ADD);
        quad4(x0, y - 70.0f * camZ, 0, 0, colA(pc, 0), x1, y - 70.0f * camZ, 0, 0, colA(pc, 0),
              x1, y, 0, 0, colA(pc, (int)(46 * pulse)), x0, y, 0, 0, colA(pc, (int)(46 * pulse)));
        /* piattaforma */
        glowLine(x0, y, x1, y, 10.0f * camZ, colA(pc, 120));
        glowLine(x0, y, x1, y, 3.4f * camZ, colA(colMix(pc, C_WHITE, 0.35f), 255));
        /* paletti con luci */
        glowLine(x0, y, x0, y - 6.0f * camZ, 2.6f, colA(pc, 230));
        glowLine(x1, y, x1, y - 6.0f * camZ, 2.6f, colA(pc, 230));
        glowDot(x0, y - 7.0f * camZ, blink ? 7.0f : 4.0f, colA(pc, blink ? 255 : 120));
        glowDot(x1, y - 7.0f * camZ, blink ? 4.0f : 7.0f, colA(pc, blink ? 120 : 255));
        snprintf(lab, sizeof(lab), "x%d", p->mult);
        text((x0 + x1) * 0.5f - (float)textW(lab, 1) * 0.5f, y - 20.0f * camZ - 4.0f, lab, 1, pc);
    }
}

static void drawShipN(int idx, int locked, float x, float y, float ang, float sc, float th, int alpha) {
    const ShipDef *sd = &SHIPS[idx];
    unsigned gl = locked ? RGBA(90, 95, 120, 255) : shipGlowOf(idx);
    unsigned core = locked ? RGBA(120, 125, 150, 255) : colMix(C_WHITE, gl, 0.12f);
    float c = cosf(ang) * sc, s = sinf(ang) * sc;
    int i, pass;
    if (th > 0.0f) {
        float len = (7.0f + fxf(0.0f, 6.0f)) * th;
        float nx = x - 6.0f * s, ny = y + 6.0f * c;
        float fx = x - (6.0f + len) * s, fy = y + (6.0f + len) * c;
        glowDot(nx, ny, 9.0f * sc, colA(C_FLAME, (int)(120 * th)));
        glowLine(nx, ny, fx, fy, 6.5f * sc, colA(C_FLAME, 200));
        glowLine(nx, ny, x - (6.0f + len * 0.6f) * s, y + (6.0f + len * 0.6f) * c, 2.6f * sc, colA(C_FLAME2, 255));
    }
    for (pass = 0; pass < 2; pass++) {
        float w = pass == 0 ? 7.0f * sc : 2.4f * sc;
        unsigned col = pass == 0 ? colA(gl, alpha * 60 / 255) : colA(core, locked ? alpha / 3 : alpha);
        for (i = 0; i < sd->nseg; i++) {
            float lx0 = sd->seg[i][0], ly0 = sd->seg[i][1], lx1 = sd->seg[i][2], ly1 = sd->seg[i][3];
            glowLine(x + lx0 * c - ly0 * s, y + lx0 * s + ly0 * c, x + lx1 * c - ly1 * s, y + lx1 * s + ly1 * c, w, col);
        }
        if (sd->orad > 0.0f) {          /* oblo */
            static float rx[11], ry[11];
            int k;
            float ox = x + sd->ox * c - sd->oy * s, oy = y + sd->ox * s + sd->oy * c;
            for (k = 0; k <= 10; k++) {
                float a = (float)k * 6.2831853f / 10.0f;
                rx[k] = ox + cosf(a) * sd->orad * sc; ry[k] = oy + sinf(a) * sd->orad * sc;
            }
            glowPoly(rx, ry, 11, pass == 0 ? 5.0f * sc : 1.8f * sc, col);
        }
    }
}
static void drawShipAt(float x, float y, float ang, float sc, float th, int alpha) {
    drawShipN(curShip, 0, x, y, ang, sc, th, alpha);
}

static void drawEnemies(void) {
    int i;
    for (i = 0; i < nEns; i++) {
        Enemy *e = &ens[i];
        float x, y, z = camZ;
        if (!e->alive) continue;
        x = WX(e->x); y = WY(e->y);
        if (x < -20.0f || x > SCR_W + 20.0f || y < -20.0f || y > SCR_H + 20.0f) continue;
        if (e->type == EN_DRONE) {
            static float dx[5], dy[5], ix[5], iy[5];
            int k;
            for (k = 0; k <= 4; k++) {
                float a = e->rot + (float)k * 1.5707963f;
                float r = (k & 1) ? 5.0f : 8.0f;
                dx[k] = x + cosf(a) * r * z; dy[k] = y + sinf(a) * r * z;
                ix[k] = x + cosf(-a * 1.7f) * 3.0f * z; iy[k] = y + sinf(-a * 1.7f) * 3.0f * z;
            }
            glowDot(x, y, 16.0f * z, colA(C_DRONE, 50));
            glowPoly(dx, dy, 5, 6.0f * z, colA(C_DRONE, 110));
            glowPoly(dx, dy, 5, 2.2f * z, colA(colMix(C_DRONE, C_WHITE, 0.3f), 255));
            glowPoly(ix, iy, 5, 1.6f * z, colA(C_DRONE, 200));
        } else if (e->type == EN_MINE) {
            int k;
            float pul = e->armed ? (((tick / 5) & 1) ? 1.0f : 0.5f) : 0.7f + 0.3f * sinf((float)tick * 0.08f + e->phase);
            glowDot(x, y, (e->armed ? 20.0f : 14.0f) * z, colA(C_MINE, (int)(70 * pul)));
            glowRing(x, y, 4.5f * z, 10, 2.2f * z, colA(C_MINE, (int)(255 * pul)));
            for (k = 0; k < 8; k++) {
                float a = e->rot * 0.5f + (float)k * 0.785398f;
                glowLine(x + cosf(a) * 5.0f * z, y + sinf(a) * 5.0f * z, x + cosf(a) * 8.5f * z, y + sinf(a) * 8.5f * z,
                         1.8f * z, colA(C_MINE, (int)(230 * pul)));
            }
            glowDot(x, y, 3.0f * z, colA(C_WHITE, (int)(200 * pul)));
        } else if (e->type == EN_TURRET) {
            static float bx[6], by[6], ax[9], ay[9];
            float gy0 = WY(e->hy) + 1.0f, ca = cosf(e->rot), sa = sinf(e->rot);
            float charge = (e->timer < 30) ? (1.0f - (float)e->timer / 30.0f) : 0.0f;
            int k;
            /* basamento trapezoidale */
            bx[0] = x - 9.0f * z; by[0] = gy0;
            bx[1] = x - 6.0f * z; by[1] = y + 1.0f * z;
            bx[2] = x + 6.0f * z; by[2] = y + 1.0f * z;
            bx[3] = x + 9.0f * z; by[3] = gy0;
            /* cupola */
            for (k = 0; k <= 8; k++) {
                float a = 3.14159265f + (float)k * 3.14159265f / 8.0f;
                ax[k] = x + cosf(a) * 6.0f * z; ay[k] = y + 1.0f * z + sinf(a) * 6.0f * z;
            }
            glowDot(x, y, 18.0f * z, colA(C_TURR, 40 + (int)(90 * charge)));
            glowLine(x + ca * 3.0f * z, y + sa * 3.0f * z, x + ca * 12.0f * z, y + sa * 12.0f * z, 3.0f * z, colA(C_TURR, 255));
            glowPoly(bx, by, 4, 2.0f * z, colA(C_TURR, 230));
            glowPoly(ax, ay, 9, 5.0f * z, colA(C_TURR, 100));
            glowPoly(ax, ay, 9, 2.0f * z, colA(colMix(C_TURR, C_WHITE, 0.3f), 255));
            glowDot(x + ca * 12.0f * z, y + sa * 12.0f * z, (2.0f + 4.0f * charge) * z, colA(C_WHITE, 200));
        } else {
            float a = atan2f(shY - e->y, shX - e->x);
            float ca = cosf(a), sa = sinf(a);
            float charge = (e->timer < 30) ? (1.0f - (float)e->timer / 30.0f) : 0.0f;
            float px[4], py[4];
            px[0] = x + ca * 9.0f * z;               py[0] = y + sa * 9.0f * z;
            px[1] = x + (-ca * 6.0f - sa * 7.0f) * z; py[1] = y + (-sa * 6.0f + ca * 7.0f) * z;
            px[2] = x + (-ca * 6.0f + sa * 7.0f) * z; py[2] = y + (-sa * 6.0f - ca * 7.0f) * z;
            px[3] = px[0]; py[3] = py[0];
            glowDot(x, y, 18.0f * z, colA(C_HUNT, 50 + (int)(90 * charge)));
            glowPoly(px, py, 4, 6.0f * z, colA(C_HUNT, 110));
            glowPoly(px, py, 4, 2.2f * z, colA(colMix(C_HUNT, C_WHITE, 0.3f), 255));
            glowDot(x + ca * 2.0f * z, y + sa * 2.0f * z, (3.0f + 5.0f * charge) * z, colA(C_WHITE, 200));
        }
    }
    for (i = 0; i < MAXSHOT; i++) {
        Shot *s = &shots[i];
        if (s->life <= 0) continue;
        glowDot(WX(s->x), WY(s->y), 9.0f * camZ, colA(C_SHOT, 170));
        glowDot(WX(s->x), WY(s->y), 3.5f * camZ, colA(C_WHITE, 255));
    }
}

static void drawFx(void) {
    int i;
    for (i = 0; i < MAXP; i++) {
        Part *p = &parts[i];
        float k;
        if (p->life <= 0) continue;
        k = (float)p->life / (float)p->maxLife;
        glowDot(WX(p->x), WY(p->y), p->size * (0.5f + 0.5f * k) * camZ * 1.6f,
                colA(p->c, (int)((float)((p->c >> 24) & 255u) * k)));
    }
    for (i = 0; i < nDebs; i++) {
        Debris *d = &debs[i];
        float c, s, hx, hy, k;
        if (d->life <= 0) continue;
        k = d->life > 40 ? 1.0f : (float)d->life / 40.0f;
        c = cosf(d->a); s = sinf(d->a);
        hx = d->hx * c - d->hy * s; hy = d->hx * s + d->hy * c;
        glowLine(WX(d->cx - hx), WY(d->cy - hy), WX(d->cx + hx), WY(d->cy + hy), 6.0f * camZ, colA(C_SHIPG, (int)(70 * k)));
        glowLine(WX(d->cx - hx), WY(d->cy - hy), WX(d->cx + hx), WY(d->cy + hy), 2.2f * camZ, colA(C_WHITE, (int)(255 * k)));
    }
    for (i = 0; i < MAXRING; i++) {
        Ring *r = &rings[i];
        float k;
        if (r->life <= 0) continue;
        k = (float)r->life / (float)r->maxLife;
        glowRing(WX(r->x), WY(r->y), r->r * camZ, 32, 4.0f * k + 1.0f, colA(r->c, (int)(220 * k)));
    }
    if (bombT > 0) {
        float k = (float)bombT / (float)BOMB_FR, R = bombR * camZ;
        glowRing(WX(bombX), WY(bombY), R, 48, 14.0f * k + 4.0f, colA(C_BOMB, (int)(120 * k)));
        glowRing(WX(bombX), WY(bombY), R, 48, 3.0f, colA(C_WHITE, (int)(255 * k)));
        glowRing(WX(bombX), WY(bombY), R * 0.8f, 40, 2.0f, colA(C_BOMB, (int)(160 * k)));
    }
}

static void drawVignette(void) {
    rectG(0, 0, SCR_W, 26, RGBA(0, 0, 0, 120), RGBA(0, 0, 0, 0), BL_ALPHA);
    rectG(0, SCR_H - 30, SCR_W, 30, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 140), BL_ALPHA);
}

/* base di partenza: quella appena conquistata, ora spenta e neutra */
static void drawStartPad(void) {
    float x0 = WX(startPad.x0), x1 = WX(startPad.x1), y = WY(startPad.y);
    unsigned pc = startPad.mult ? colMix(padColor(startPad.mult), RGBA(170, 200, 230, 255), 0.6f) : RGBA(150, 200, 235, 255);
    if (x1 < -40.0f || x0 > SCR_W + 40.0f) return;
    glowLine(x0, y, x1, y, 8.0f * camZ, colA(pc, 70));
    glowLine(x0, y, x1, y, 3.0f * camZ, colA(pc, 200));
    glowLine(x0, y, x0, y - 5.0f * camZ, 2.2f, colA(pc, 170));
    glowLine(x1, y, x1, y - 5.0f * camZ, 2.2f, colA(pc, 170));
    glowDot(x0, y - 6.0f * camZ, 3.5f, colA(pc, 150));
    glowDot(x1, y - 6.0f * camZ, 3.5f, colA(pc, 150));
}

static unsigned hueCol(float h, int a) {
    float r, g, b, f;
    int i;
    h = fmodf(h, 1.0f); if (h < 0.0f) h += 1.0f;
    h *= 6.0f; i = (int)h; f = h - (float)i;
    switch (i) {
    case 0: r = 1; g = f; b = 0; break;
    case 1: r = 1 - f; g = 1; b = 0; break;
    case 2: r = 0; g = 1; b = f; break;
    case 3: r = 0; g = 1 - f; b = 1; break;
    case 4: r = f; g = 0; b = 1; break;
    default: r = 1; g = 0; b = 1 - f; break;
    }
    /* colori pastello luminosi */
    return RGBA((int)(40 + 215 * r), (int)(40 + 215 * g), (int)(40 + 215 * b), a);
}

static void drawBonuses(void) {
    int i, k;
    float t = (float)tick;
    static float xs[12], ys[12];
    for (i = 0; i < nBons; i++) {
        Bonus *b = &bons[i];
        float x, y, z = camZ;
        if (!b->alive) continue;
        x = WX(b->x); y = WY(b->y);
        if (x < -30.0f || x > SCR_W + 30.0f) continue;
        if (b->type == BN_LIFE) {
            /* stellina arcobaleno che ruota e pulsa */
            float rot = t * 0.05f, pul = 1.0f + 0.15f * sinf(t * 0.2f);
            unsigned c = hueCol(t * 0.008f, 255);
            setState(TX_GLOW, BL_ADD);
            glowDot(x, y, 34.0f * z * pul, colA(c, 60));
            for (k = 0; k <= 10; k++) {
                float a = rot + (float)k * 3.14159265f / 5.0f, r = ((k & 1) ? 4.0f : 10.0f) * z * pul;
                xs[k] = x + sinf(a) * r; ys[k] = y - cosf(a) * r;
            }
            glowPoly(xs, ys, 11, 4.5f, colA(c, 170));
            glowPoly(xs, ys, 11, 1.8f, colA(colMix(c, C_WHITE, 0.25f), 255));
            glowDot(x, y, 5.0f * z, colA(colMix(c, C_WHITE, 0.5f), 170));
        } else if (b->type == BN_FUEL) {
            unsigned c = RGBA(170, 255, 90, 255);
            float pul = 0.7f + 0.3f * sinf(t * 0.12f + b->phase);
            setState(TX_GLOW, BL_ADD);
            glowDot(x, y, 22.0f * z, colA(c, (int)(50 * pul)));
            glowRing(x, y, 7.5f * z, 6, 2.0f, colA(c, 230));
            text(x - 2.0f, y - 3.0f, "F", 1, C_WHITE);
        } else if (b->type == BN_GUN) {
            /* cannoncino dentro un esagono che ruota */
            float pul = 0.7f + 0.3f * sinf(t * 0.12f + b->phase), aa = -1.5707963f + 0.6f * sinf(t * 0.05f);
            setState(TX_GLOW, BL_ADD);
            glowDot(x, y, 26.0f * z, colA(C_GUN, (int)(55 * pul)));
            for (k = 0; k <= 6; k++) {
                float a = t * 0.02f + (float)k * 1.0471976f;
                xs[k] = x + cosf(a) * 10.0f * z; ys[k] = y + sinf(a) * 10.0f * z;
            }
            glowPoly(xs, ys, 7, 1.6f, colA(C_GUN, 200));
            for (k = 0; k <= 6; k++) {
                float a = 3.14159265f + (float)k * 3.14159265f / 6.0f;
                xs[k] = x + cosf(a) * 4.0f * z; ys[k] = y + 3.0f * z + sinf(a) * 4.0f * z;
            }
            glowLine(x - 5.0f * z, y + 3.0f * z, x + 5.0f * z, y + 3.0f * z, 1.6f, colA(C_WHITE, 230));
            glowPoly(xs, ys, 7, 1.6f, colA(C_WHITE, 240));
            glowLine(x, y + 1.0f * z, x + cosf(aa) * 8.0f * z, y + 1.0f * z + sinf(aa) * 8.0f * z, 2.0f, colA(C_GUN, 255));
        } else if (b->type == BN_ORBIT) {
            /* nucleo con due sfere che gli girano intorno */
            float pul = 0.7f + 0.3f * sinf(t * 0.12f + b->phase), a = t * 0.09f;
            setState(TX_GLOW, BL_ADD);
            glowDot(x, y, 26.0f * z, colA(C_ORB, (int)(55 * pul)));
            glowRing(x, y, 9.0f * z, 20, 1.2f, colA(C_ORB, 120));
            glowDot(x, y, 5.0f * z, colA(C_WHITE, 220));
            glowDot(x + cosf(a) * 9.0f * z, y + sinf(a) * 9.0f * z, 7.0f * z, colA(C_ORB, 255));
            glowDot(x - cosf(a) * 9.0f * z, y - sinf(a) * 9.0f * z, 7.0f * z, colA(C_ORB, 255));
        } else if (b->type == BN_BOMB) {
            float pul = 0.7f + 0.3f * sinf(t * 0.15f + b->phase);
            setState(TX_GLOW, BL_ADD);
            glowDot(x, y, 24.0f * z, colA(C_BOMB, (int)(55 * pul)));
            glowDot(x, y + 2.0f * z, 14.0f * z, colA(C_BOMB, 140));                     /* corpo pieno */
            glowRing(x, y + 2.0f * z, 6.0f * z, 16, 2.2f, colA(C_BOMB, 255));
            glowLine(x, y - 4.0f * z, x, y - 6.5f * z, 3.2f * z, colA(C_BOMB, 255));         /* tappo */
            glowLine(x, y - 6.5f * z, x + 3.0f * z, y - 9.5f * z, 1.4f, colA(C_TXT, 220));     /* miccia */
            glowDot(x + 3.5f * z, y - 10.0f * z, (3.5f + 3.0f * pul) * z, colA(C_FLAME2, 255));
        } else if (b->type == BN_SHOCK) {
            float pul = 0.7f + 0.3f * sinf(t * 0.12f + b->phase);
            setState(TX_GLOW, BL_ADD);
            glowDot(x, y, 22.0f * z, colA(C_SHOCK, (int)(55 * pul)));
            glowRing(x, y, 8.0f * z, 18, 2.0f, colA(C_SHOCK, 230));
            for (k = 0; k < 6; k++) {            /* molla */
                xs[k] = x + ((k & 1) ? 3.5f : -3.5f) * z;
                ys[k] = y + (-5.0f + 2.0f * (float)k) * z;
            }
            glowPoly(xs, ys, 6, 1.5f, colA(colMix(C_SHOCK, C_WHITE, 0.4f), 255));
        } else {
            unsigned c = RGBA(100, 175, 255, 255);
            float pul = 0.7f + 0.3f * sinf(t * 0.1f + b->phase);
            setState(TX_GLOW, BL_ADD);
            glowDot(x, y, 24.0f * z, colA(c, (int)(55 * pul)));
            glowRing(x, y, 8.0f * z, 18, 2.0f, colA(c, 230));
            glowRing(x, y, (5.0f + 6.0f * pul) * z, 18, 1.2f, colA(c, 110));
            text(x - 2.0f, y - 3.0f, "S", 1, C_WHITE);
        }
    }
    if (popT > 0) {
        int a = popT > 30 ? 255 : popT * 8;
        float px = WX(popX), py = WY(popY);
        textB(px - (float)textW(popTxt, 1) * 0.5f + 1.0f, py + 1.0f, popTxt, 1, RGBA(0, 0, 0, a / 2), BL_ALPHA);
        textB(px - (float)textW(popTxt, 1) * 0.5f, py, popTxt, 1, colA(popC, a), BL_ALPHA);
    }
}

#ifdef NL_PROF
static float prSec[8];
static unsigned prSt;
#define PSEC(i) do { unsigned _t = sceKernelGetSystemTimeLow(); prSec[i] = prSec[i] * 0.9f + (float)(_t - prSt) * 0.1f; prSt = _t; } while (0)
#else
#define PSEC(i) do { } while (0)
#endif
static void drawWorld(int withShip) {
#ifdef NL_PROF
    prSt = sceKernelGetSystemTimeLow();
#endif
    drawSky();                      PSEC(0);
    drawTerrain();                  PSEC(1);
    drawStartPad();
    drawPads();
    drawBonuses();                  PSEC(2);
    drawEnemies();                  PSEC(3);
    drawFx();                       PSEC(4);
    if (withShip) {
        int al = (invuln > 0 && (tick / 4) % 2) ? 90 : 255;
        drawShipAt(WX(shX), WY(shY), shA, camZ, thrustNow, al);
        drawWeapons();
        if (shield) {
            float pul = 0.75f + 0.25f * sinf((float)tick * 0.15f);
            setState(TX_GLOW, BL_ADD);
            glowRing(WX(shX), WY(shY), 15.0f * camZ, 24, 2.0f, RGBA(100, 175, 255, (int)(170 * pul)));
            glowDot(WX(shX), WY(shY), 30.0f * camZ, RGBA(100, 175, 255, (int)(30 * pul)));
        }
    }
    PSEC(5);
    if (flash > 0.0f) rectG(0, 0, SCR_W, SCR_H, RGBA(255, 230, 200, (int)(flash * 110)), RGBA(255, 230, 200, (int)(flash * 110)), BL_ADD);
}

/* ---------- HUD ---------- */
static void fmt1(char *b, int n, float v) {           /* numero con 1 decimale */
    int iv = (int)(fabsf(v) * 10.0f + 0.5f);
    snprintf(b, n, "%d.%d", iv / 10, iv % 10);
}

static void drawMiniMap(void) {
    float mx = 334.0f, my = 236.0f, mw = 138.0f, mh = 28.0f, sx = mw / worldW, sy = mh / WORLD_H;
    static float xs[80], ys[80];
    int i, n = 0;
    rect(mx - 2, my - 2, mw + 4, mh + 4, RGBA(0, 0, 0, 120));
    for (i = 0; i <= 69; i++) {
        float wx = worldW * (float)i / 69.0f;
        xs[n] = mx + wx * sx; ys[n] = my + groundAt(wx) * sy; n++;
    }
    glowPoly(xs, ys, n, 1.6f, colA(pal->glow, 220));
    /* vista della camera */
    {
        float hz = 240.0f / camZ, vx0 = mx + (camX - hz) * sx, vx1 = mx + (camX + hz) * sx;
        rect(vx0, my - 2, vx1 - vx0, 1, colA(C_DIM, 160));
        rect(vx0, my + mh + 1, vx1 - vx0, 1, colA(C_DIM, 160));
    }
    for (i = 0; i < nPads; i++) rect(mx + pads[i].x0 * sx - 1, my + pads[i].y * sy - 1, (pads[i].x1 - pads[i].x0) * sx + 2, 2, padColor(pads[i].mult));
    for (i = 0; i < nEns; i++) if (ens[i].alive) glowDot(mx + ens[i].x * sx, my + ens[i].y * sy, 3.0f,
        ens[i].type == EN_DRONE ? C_DRONE : (ens[i].type == EN_MINE ? C_MINE : C_HUNT));
    rect(mx + startPad.x0 * sx - 1, my + startPad.y * sy - 1, (startPad.x1 - startPad.x0) * sx + 2, 2, RGBA(150, 200, 235, 200));
    for (i = 0; i < nBons; i++) if (bons[i].alive) glowDot(mx + bons[i].x * sx, my + bons[i].y * sy, 3.4f,
        bons[i].type == BN_LIFE ? hueCol((float)tick * 0.01f, 255) : (bons[i].type == BN_FUEL ? RGBA(170, 255, 90, 255) :
        (bons[i].type == BN_SHOCK ? C_SHOCK : (bons[i].type == BN_BOMB ? C_BOMB :
        (bons[i].type == BN_GUN ? C_GUN : (bons[i].type == BN_ORBIT ? C_ORB : RGBA(100, 175, 255, 255)))))));
    glowDot(mx + shX * sx, my + shY * sy, 4.5f, C_WHITE);
}

static const char *levelHint(int L);
static unsigned hueCol(float h, int a);
static int dbgOverview;
/* debug: profilo dell'intero livello, compresso solo in orizzontale */
static void drawOverview(void) {
    static float xs[GMAX], ys[GMAX];
    int i, n = 0;
    float sx = 480.0f / worldW;
    rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 200));
    for (i = 0; i < gN; i++) { xs[n] = (float)(i * GSTEP) * sx; ys[n] = gy[i]; n++; }
    glowPoly(xs, ys, n, 1.6f, colA(pal->glow, 255));
    for (i = 0; i < gN; i++) if (gc[i] > 0.0f) rect((float)(i * GSTEP) * sx, 0, 1, gc[i], RGBA(255, 120, 60, 150));
    for (i = 0; i < nPads; i++) rect(pads[i].x0 * sx, pads[i].y - 2, (pads[i].x1 - pads[i].x0) * sx, 3, padColor(pads[i].mult));
    rect(startPad.x0 * sx, startPad.y - 2, (startPad.x1 - startPad.x0) * sx, 3, C_WHITE);
    for (i = 0; i < nEns; i++) if (ens[i].alive) glowDot(ens[i].x * sx, ens[i].y, ens[i].type == EN_TURRET ? 5.0f : 3.0f, enColor(ens[i].type));
    for (i = 0; i < nBons; i++) if (bons[i].alive) glowDot(bons[i].x * sx, bons[i].y, 3.5f, RGBA(255, 255, 255, 255));
    {
        static const char TL[] = "VFSABTO";      /* vita fuel scudo ammort. bomba torretta orbitale */
        char b[40];
        int n = 0;
        n += snprintf(b, sizeof(b), "BONUS %d:", nBons);
        for (i = 0; i < nBons && n < 36; i++) { b[n++] = ' '; b[n++] = TL[bons[i].type]; b[n] = 0; }
        text(10, 150, b, 1, C_WHITE);
    }
}

static void drawHUD(void) {
    char b[64], v[16];
    int i, segs;
    float alt = groundAt(shX) - (shY + 9.0f);
    unsigned fc = fuel > 40.0f ? C_TXT : (fuel > 20.0f ? C_WARNC : C_BAD);

    drawVignette();
    /* carburante */
    text(10, 7, T(S_HUD_FUEL), 1, C_DIM);
    segs = (int)(fuel / 5.0f + 0.999f);
    for (i = 0; i < 20; i++) {
        unsigned c = i < segs ? fc : RGBA(40, 50, 64, 200);
        rect(10 + i * 6, 17, 5, 7, c);
    }
    if (fuel > 0.0f && fuel <= 20.0f && (tick / 15) % 2 == 0) {
        setState(TX_GLOW, BL_ADD);
        glowDot(70, 20, 60, colA(C_BAD, 60));
    }
    snprintf(b, sizeof(b), "%d%%", (int)(fuel + 0.5f));
    text(134, 17, b, 1, fc);
    /* armi: livello e punti mancanti al prossimo */
    if (hasGun || hasOrbit) {
        float k = 1.0f;
        snprintf(b, sizeof(b), T(S_HUD_WEAPONS), wpnLv);
        text(10, 29, b, 1, C_GUN);
        if (wpnLv < WPN_MAXLV) {
            int a0 = WPN_PTS[wpnLv - 1], a1 = WPN_PTS[wpnLv];
            k = clampf((float)(score - a0) / (float)(a1 - a0), 0.0f, 1.0f);
            snprintf(b, sizeof(b), "%d", a1);
            text(134, 29, b, 1, C_DIM);
        }
        rect(64, 31, 64, 3, RGBA(40, 50, 64, 200));
        rect(64, 31, 64.0f * k, 3, C_GUN);
    }

    /* punteggio */
    snprintf(b, sizeof(b), "%d", score);
    text((SCR_W - textW(b, 2)) / 2, 6, b, 2, C_WHITE);
    snprintf(b, sizeof(b), T(S_HUD_BEST), recScore > score ? recScore : score);
    textC(24, b, 1, C_DIM);

    /* livello e vite */
    snprintf(b, sizeof(b), T(S_HUD_LEVEL), level);
    textR(470, 7, b, 1, C_TXT);
    if (hardcore) text(470 - textW(b, 1) - 6 - textW("HC", 1), 7, "HC", 1, RGBA(255, 90, 70, 255));
    for (i = 0; i < lives && i < 6; i++) drawShipAt(462.0f - (float)i * 15.0f, 24.0f, 0.0f, 0.5f, 0.0f, 220);
    {
        float ix = 462.0f - (float)(lives < 6 ? lives : 6) * 15.0f;
        setState(TX_GLOW, BL_ADD);
        if (shield) { glowRing(ix, 24.0f, 5.0f, 14, 1.6f, RGBA(100, 175, 255, 230)); ix -= 14.0f; }
        if (shocks) {
            static float zx[6], zy[6];
            for (i = 0; i < 6; i++) { zx[i] = ix + ((i & 1) ? 3.0f : -3.0f); zy[i] = 19.0f + 2.0f * (float)i; }
            glowPoly(zx, zy, 6, 1.4f, colA(C_SHOCK, 240));
            ix -= 12.0f;
        }
        for (i = 0; i < bombs; i++) {
            glowDot(ix, 26.0f, 9.0f, colA(C_BOMB, 150));                 /* corpo pieno */
            glowRing(ix, 26.0f, 3.6f, 12, 1.5f, colA(C_BOMB, 255));
            glowLine(ix, 22.0f, ix, 19.5f, 2.2f, colA(C_BOMB, 255));      /* tappo */
            glowLine(ix, 19.5f, ix + 2.5f, 17.5f, 1.2f, colA(C_TXT, 200));  /* miccia */
            glowDot(ix + 3.0f, 17.0f, 3.5f + 1.5f * (float)((tick >> 2) & 1), colA(C_FLAME2, 255));
            ix -= 12.0f;
        }
    }

    /* telemetria di atterraggio */
    rect(4, 214, 150, 54, RGBA(0, 0, 0, 90));
    {
        float vy = shVY, vx = shVX, ang = fabsf(angNorm(shA)) * 57.2958f;
        int okV = vy <= landVY, okH = fabsf(vx) <= landVX, okA = fabsf(angNorm(shA)) <= angleLim;
        char lim[16];
        text(9, 218, T(S_HUD_VVERT), 1, C_DIM);
        fmt1(v, sizeof(v), vy); if (vy < 0.0f) { snprintf(b, sizeof(b), "-%s", v); } else snprintf(b, sizeof(b), "%s", v);
        text(54, 218, b, 1, okV ? C_GOOD : C_BAD);
        fmt1(lim, sizeof(lim), landVY); snprintf(b, sizeof(b), "MAX %s", lim); text(96, 218, b, 1, C_DIM);

        text(9, 230, T(S_HUD_VHOR), 1, C_DIM);
        fmt1(v, sizeof(v), vx);
        text(54, 230, v, 1, okH ? C_GOOD : C_BAD);
        fmt1(lim, sizeof(lim), landVX); snprintf(b, sizeof(b), "MAX %s", lim); text(96, 230, b, 1, C_DIM);

        text(9, 242, T(S_HUD_ANGLE), 1, C_DIM);
        snprintf(b, sizeof(b), "%d%c", (int)(ang + 0.5f), 128);
        text(54, 242, b, 1, okA ? C_GOOD : C_BAD);
        snprintf(b, sizeof(b), "MAX %d%c", (int)(angleLim * 57.2958f + 0.5f), 128); text(96, 242, b, 1, C_DIM);

        text(9, 254, T(S_HUD_ALT), 1, C_DIM);
        snprintf(b, sizeof(b), "%d", (int)(alt < 0.0f ? 0.0f : alt));
        text(54, 254, b, 1, C_TXT);
        if (okV && okH && okA && alt < 60.0f && (tick / 10) % 2 == 0) text(96, 254, "OK", 1, C_GOOD);
    }

    drawMiniMap();

    /* frecce verso le basi fuori schermo */
    for (i = 0; i < nPads; i++) {
        float pc = (pads[i].x0 + pads[i].x1) * 0.5f, sx = WX(pc), sy = clampf(WY(pads[i].y), 46.0f, 200.0f);
        unsigned c = padColor(pads[i].mult);
        snprintf(b, sizeof(b), "x%d", pads[i].mult);
        if (sx < -6.0f) {
            tri(6, sy, 15, sy - 6, 15, sy + 6, c, BL_ALPHA);
            text(19, sy - 3, b, 1, c);
        } else if (sx > SCR_W + 6.0f) {
            tri(SCR_W - 6, sy, SCR_W - 15, sy - 6, SCR_W - 15, sy + 6, c, BL_ALPHA);
            text(SCR_W - 19 - textW(b, 1), sy - 3, b, 1, c);
        }
    }

    if (bannerT > 0 && state == ST_PLAY) {
        int a = bannerT > 200 ? (240 - bannerT) * 6 : (bannerT <= 20 ? bannerT * 12 : 255);
        char g[16];
        a = clampi(a, 0, 255);
        rect(0, 74, SCR_W, 58, RGBA(0, 0, 0, a * 100 / 255));
        snprintf(b, sizeof(b), T(S_HUD_LEVEL), level);
        textGlowC(80, b, 3, colA(RGBA(230, 250, 255, 255), a), colA(pal->glow, a));
        textC(106, levelHint(level), 1, colA(C_MSG, a));
        fmt1(g, sizeof(g), gravity / 0.034f);
        snprintf(b, sizeof(b), sitting ? T(S_BANNER_SIT) : T(S_BANNER_FLY), g, 129, 129);
        textC(119, b, 1, colA(C_DIM, a));
    }
    if (fuel <= 0.0f && state == ST_PLAY) {
        if ((tick / 12) % 2 == 0) textC(64, T(S_FUEL_EMPTY), 2, C_BAD);
    } else if (fuel <= 20.0f && state == ST_PLAY && (tick / 20) % 2 == 0) {
        textC(64, T(S_FUEL_LOW), 1, C_BAD);
    }
}

static void dimScreen(int a) { rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, a)); }

static void texRect(int tx, int bl, float x, float y, float w, float h, float tw, float th, unsigned c) {
    setState(tx, bl);
    quad4(x, y, 0, 0, c, x + w, y, tw, 0, c, x + w, y + h, tw, th, c, x, y + h, 0, th, c);
}

/* logo della locandina: alone ciano che pulsa lento come un tubo al neon,
 * con qualche rara incertezza di accensione */
static void drawLogo(float top) {
    static int flick;
    float t = (float)tick, pul = 0.78f + 0.22f * sinf(t * 0.035f), k = 1.0f;
    if (flick > 0) {
        flick--;
        if (flick == 13 || flick == 12 || flick == 8 || flick == 4) k = 0.3f;
    } else if (fxf(0.0f, 1.0f) < 0.0025f) flick = 15;
    texRect(TX_TTG, BL_ADD, 240.0f - 256.0f, top - 26.0f, 512.0f, 128.0f, 512.0f, 128.0f,
            RGBA(62, 230, 255, (int)(215.0f * pul * k)));
    texRect(TX_TT, BL_ALPHA, 240.0f - 256.0f, top - 26.0f, 512.0f, 128.0f, 512.0f, 128.0f,
            RGBA(234, 252, 255, (int)(255.0f * (0.55f + 0.45f * k) * (0.9f + 0.1f * pul))));
}
static void drawSubtitle(float top) {
    texRect(TX_TSG, BL_ADD, 240.0f - 256.0f, top - 6.0f, 512.0f, 32.0f, 512.0f, 32.0f, RGBA(255, 210, 60, 110));
    texRect(TX_TS, BL_ALPHA, 240.0f - 256.0f, top - 6.0f, 512.0f, 32.0f, 512.0f, 32.0f, RGBA(255, 210, 60, 255));
}

/* sfondo del titolo: il pianeta che scorre lentamente */
static void drawTitleBg(void) {
    float t = (float)tick;
    camX = 240.0f + (0.5f - 0.5f * cosf(t * 0.0025f)) * (worldW - 480.0f);
    drawWorld(0);
    rectG(0, 0, SCR_W, 130, RGBA(0, 0, 0, 160), RGBA(0, 0, 0, 40), BL_ALPHA);
    rectG(0, 130, SCR_W, 142, RGBA(0, 0, 0, 40), RGBA(0, 0, 0, 190), BL_ALPHA);
}

static void drawTitle(void) {
    char b[64];
    float t = (float)tick;
    int i, lk = !shipUnlocked(selShip);
    drawTitleBg();
    text(SCR_W - 6 - textW(T(S_SET_HINT), 1), 6, T(S_SET_HINT), 1, C_DIM);
    drawLogo(14.0f);
    drawSubtitle(102.0f);

    /* navicella scelta */
    drawShipN(selShip, lk, 240.0f, 139.0f + sinf(t * 0.05f) * 2.0f, sinf(t * 0.02f) * 0.15f, 1.4f,
              lk ? 0.0f : 0.5f + 0.3f * sinf(t * 0.3f), 255);
    if (lk) snprintf(b, sizeof(b), T(S_SHIP_LOCKED_LINE), shipName(selShip), 129, SHIPS[selShip].unlock);
    else snprintf(b, sizeof(b), "<  %s  >", shipName(selShip));
    textC(167, b, 1, lk ? C_DIM : colMix(shipGlowOf(selShip), C_WHITE, 0.4f));
    if ((tick / 30) % 2 == 0) textC(183, lk ? T(S_SHIP_LOCKED) : T(S_PRESS_START), 2, lk ? C_BAD : C_MSG);

    /* punteggi */
    {
        const char *LB[4] = { T(S_ST_RECORD), T(S_ST_MAXLEVEL), T(S_ST_STREAK), T(S_ST_TOTAL) };
        int val[4];
        unsigned vc[4];
        val[0] = recScore; val[1] = recLevel; val[2] = recStreak; val[3] = totalPts;
        vc[0] = C_WARNC; vc[1] = C_WHITE; vc[2] = C_WHITE; vc[3] = C_GOOD;
        for (i = 0; i < 4; i++) {
            float cx = 60.0f + 120.0f * (float)i;
            text(cx - (float)textW(LB[i], 1) * 0.5f, 212, LB[i], 1, C_DIM);
            snprintf(b, sizeof(b), "%d", val[i]);
            text(cx - (float)textW(b, 2) * 0.5f, 223, b, 2, vc[i]);
        }
    }
    /* modalita' e livello di partenza */
    {
        char m[40];
        float x;
        int w1, w2;
        snprintf(m, sizeof(m), T(S_MODE_LINE), hardcore ? T(S_MODE_HARD) : T(S_MODE_NORMAL));
        if (hardcore) snprintf(b, sizeof(b), T(S_MODE_HARD_INFO), 129);
        else if (maxStartLevel() > 1) snprintf(b, sizeof(b), T(S_MODE_LEVEL_SEL), 129, startLevel);
        else snprintf(b, sizeof(b), T(S_MODE_NORMAL_INFO), 129);
        w1 = textW(m, 1); w2 = textW(b, 1);
        x = (float)((SCR_W - w1 - w2) / 2);
        text(x, 252, m, 1, hardcore ? RGBA(255, 100, 80, 255) : C_GOOD);
        text(x + (float)w1, 252, b, 1, C_TXT);
    }
}

static const char *levelHint(int L) {
    switch (L) {
    case 1: return T(S_HINT_1);
    case 2: return T(S_HINT_2);
    case 3: return T(S_HINT_3);
    case 4: return T(S_HINT_4);
    case 5: return T(S_HINT_5);
    default: return T(S_HINT_N);
    }
}

static void drawLanded(void) {
    drawWorld(1);
    drawHUD();
    rect(0, 84, SCR_W, 62, RGBA(0, 0, 0, 110));
    textGlowC(90, msg1, 2, perfectLand ? C_MSG : C_WHITE, perfectLand ? C_WARNC : C_GOOD);
    textC(112, msg2, 1, C_TXT);
    textC(124, msg3, 1, C_GOOD);
}

static void drawCrash(void) {
    char b[48];
    drawWorld(0);
    drawHUD();
    if (stateT > 20) {
        rect(0, 90, SCR_W, 46, RGBA(0, 0, 0, 110));
        textGlowC(96, crashWhy, 2, RGBA(255, 210, 200, 255), C_BAD);
        snprintf(b, sizeof(b), lives > 1 ? T(S_LIVES_LEFT) : T(S_LAST_SHIP), lives - 1);
        textC(118, b, 1, C_DIM);
    }
    if (stateT > 100) dimScreen(clampi((stateT - 100) * 14, 0, 255));
}

static void drawGameOver(void) {
    char b[64];
    drawWorld(0);
    dimScreen(150);
    textGlowC(56, T(S_GO_TITLE), 3, RGBA(255, 220, 210, 255), C_BAD);
    textC(90, crashWhy, 1, C_DIM);
    snprintf(b, sizeof(b), T(S_GO_POINTS), score);
    textC(116, b, 2, C_WHITE);
    snprintf(b, sizeof(b), T(S_GO_LEVEL), level);
    textC(140, b, 1, C_TXT);
    snprintf(b, sizeof(b), T(S_GO_RECORD), recScore, 129, recLevel);
    textC(160, b, 1, C_WARNC);
    if (newRecord && (tick / 15) % 2 == 0) textC(178, T(S_GO_NEWREC), 2, C_MSG);
    if (unlockedNow >= 0) {
        snprintf(b, sizeof(b), T(S_GO_UNLOCK), shipName(unlockedNow));
        textC(198, b, 1, colMix(shipGlowOf(unlockedNow), C_WHITE, 0.3f));
    }
    if (stateT > 40) {
        if (hardcore) snprintf(b, sizeof(b), T(S_GO_HARD), 129);
        else snprintf(b, sizeof(b), T(S_GO_NORMAL), level);
        textC(222, b, 1, hardcore ? RGBA(255, 120, 100, 255) : C_DIM);
    }
}

/* modalita' studio: gioco fermo, la telecamera scorre la mappa */
static void drawStudy(void) {
    float k = (camX - 240.0f) / (worldW > 480.0f ? worldW - 480.0f : 1.0f);
    drawWorld(1);
    drawHUD();
    rect(0, 40, SCR_W, 26, RGBA(0, 0, 0, 120));
    textC(44, T(S_STUDY_TITLE), 1, C_MSG);
    textC(55, T(S_STUDY_HELP), 1, C_DIM);
    /* barra di posizione nel livello */
    rect(140, 69, 200, 2, RGBA(80, 100, 130, 160));
    rect(140.0f + 196.0f * clampf(k, 0.0f, 1.0f), 67, 4, 6, C_MSG);
}

static void drawPause(void) {
    drawWorld(1);
    drawHUD();
    dimScreen(150);
    textGlowC(100, T(S_PAUSE), 3, C_WHITE, pal->glow);
    textC(140, T(S_PAUSE_HELP), 1, C_TXT);
}

/* impostazioni (dal titolo con TRIANGOLO): per ora la lingua */
#define SET_N 2
static int setSel;
static void drawSettings(void) {
    int i;
    drawTitleBg();
    dimScreen(110);
    textGlowC(52, T(S_SET_TITLE), 3, C_WHITE, pal->glow);
    for (i = 0; i < SET_N; i++) {
        char b[64];
        int on = (i == setSel);
        float y = 112.0f + 34.0f * (float)i;
        unsigned c = on ? C_WHITE : C_DIM;
        if (i == 0) snprintf(b, sizeof(b), on ? "%s   < %s >" : "%s     %s  ", T(S_SET_LANG), T(S_LANG_NAME));
        else snprintf(b, sizeof(b), "%s", T(S_SET_BACK));
        if (on) { int w = textW(b, 2) + 24; rect((float)((SCR_W - w) / 2), y - 7.0f, (float)w, 28, RGBA(60, 140, 255, 40)); }
        textC(y, b, 2, on ? colMix(C_MSG, C_WHITE, 0.5f) : c);
    }
    textC(240, T(S_SET_HELP), 1, C_DIM);
}

/* ==========================================================================
 * MAIN
 * ========================================================================== */
static volatile int exitRequest = 0;

static int exitCb(int a, int b, void *c) { (void)a; (void)b; (void)c; exitRequest = 1; return 0; }
static int cbThread(SceSize args, void *argp) {
    int cbid;
    (void)args; (void)argp;
    cbid = sceKernelCreateCallback("Exit Callback", exitCb, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();      /* CB: senza questo HOME > Esci blocca la console */
    return 0;
}
static void setupCallbacks(void) {
    int th = sceKernelCreateThread("update_thread", cbThread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);
}

static void guSetup(void) {
    void *fbp0 = guGetStaticVramBuffer(BUF_W, SCR_H, GU_PSM_8888);
    void *fbp1 = guGetStaticVramBuffer(BUF_W, SCR_H, GU_PSM_8888);
    void *zbp = guGetStaticVramBuffer(BUF_W, SCR_H, GU_PSM_4444);
    sceGuInit();
    sceGuStart(GU_DIRECT, gList);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_W);
    sceGuDispBuffer(SCR_W, SCR_H, fbp1, BUF_W);
    sceGuDepthBuffer(zbp, BUF_W);
    uploadTextures();
    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

static void setMatrices(void) {
#ifndef NL_THROUGH
    /* ortografica: x 0..480 -> -1..1, y 0..272 -> 1..-1 (y verso il basso) */
    static ScePspFMatrix4 proj, ident;
    memset(&proj, 0, sizeof(proj)); memset(&ident, 0, sizeof(ident));
    ident.x.x = ident.y.y = ident.z.z = ident.w.w = 1.0f;
    proj.x.x = 2.0f / (float)SCR_W;
    proj.y.y = -2.0f / (float)SCR_H;
    proj.z.z = -1.0f;
    proj.w.x = -1.0f; proj.w.y = 1.0f; proj.w.w = 1.0f;
    sceGuSetMatrix(GU_PROJECTION, &proj);
    sceGuSetMatrix(GU_VIEW, &ident);
    sceGuSetMatrix(GU_MODEL, &ident);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuDisable(GU_LIGHTING);
#endif
}

#ifdef NL_PROF
/* misure in microsecondi (media mobile) */
static float prUpd, prBld, prGpu, prVbl, prFrame;
static unsigned prMaxF, prMaxShow, prMiss, prMissShow, prWin;
static unsigned prThF, prThM, prIdF, prIdM;   /* fotogrammi e ritardi: motore acceso / spento */
float profThrust;
static int prParts, prVerts, prBatch;
static unsigned prT0, prT1;
static void profLine(void) {
    char b[96];
    int i, np = 0;
    for (i = 0; i < MAXP; i++) if (parts[i].life > 0) np++;
    prParts = np;
    snprintf(b, sizeof(b), "UPD%4.1f BLD%4.1f GPU%4.1f VBL%4.1f FR%4.1f", prUpd / 1000.0f, prBld / 1000.0f,
             prGpu / 1000.0f, prVbl / 1000.0f, prFrame / 1000.0f);
    rect(0, 34, 300, 22, RGBA(0, 0, 0, 200));
    text(4, 36, b, 1, RGBA(255, 255, 0, 255));
    snprintf(b, sizeof(b), "P%3d V%5d B%3d AU%4.1f MAX%5.1f MISS%2u", prParts, prVerts, prBatch,
             (float)audioProfUs / 1000.0f, (float)prMaxShow / 1000.0f, prMissShow);
    text(4, 46, b, 1, RGBA(255, 255, 0, 255));
    snprintf(b, sizeof(b), "SKY%3.1f TER%3.1f PAD%3.1f EN%3.1f FX%3.1f SH%3.1f HUD%3.1f",
             prSec[0] / 1000.0f, prSec[1] / 1000.0f, prSec[2] / 1000.0f, prSec[3] / 1000.0f,
             prSec[4] / 1000.0f, prSec[5] / 1000.0f, prSec[6] / 1000.0f);
    rect(0, 56, 300, 22, RGBA(0, 0, 0, 200));
    text(4, 57, b, 1, RGBA(120, 255, 255, 255));
    snprintf(b, sizeof(b), "MOTORE %5u/%3u  SPENTO %5u/%3u", prThF, prThM, prIdF, prIdM);
    text(4, 67, b, 1, RGBA(255, 160, 255, 255));
}
#define PRAVG(v, x) ((v) = (v) * 0.9f + (float)(x) * 0.1f)
#endif

static void renderFrame(void) {
#ifdef NL_PROF
    unsigned tb0 = sceKernelGetSystemTimeLow(), tb1, tg, tv;
    PRAVG(prUpd, tb0 - prT1);
    profBatches = 0;
#endif
    sceGuStart(GU_DIRECT, gList);
    vpUsed = 0; vbStart = 0; curTx = -1; curBl = -1;
    setMatrices();
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, vClut);
    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    switch (state) {
    case ST_TITLE:    drawTitle(); break;
    case ST_PLAY:     drawWorld(1); drawHUD(); PSEC(6); if (dbgOverview) drawOverview(); break;
    case ST_PAUSE:    drawPause(); break;
    case ST_STUDY:    drawStudy(); break;
    case ST_SETTINGS: drawSettings(); break;
    case ST_LANDED:   drawLanded(); break;
    case ST_CRASH:    drawCrash(); break;
    case ST_GAMEOVER: drawGameOver(); break;
    }
#ifdef NL_PROF
    profLine();
#endif
    flushBatch();
    sceKernelDcacheWritebackAll();   /* la GPU legge dalla RAM: svuota la cache CPU */
#ifdef NL_PROF
    tb1 = sceKernelGetSystemTimeLow();
    PRAVG(prBld, tb1 - tb0);
    prVerts = vpUsed; prBatch = profBatches;
#endif
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
#ifdef NL_PROF
    tg = sceKernelGetSystemTimeLow();
    PRAVG(prGpu, tg - tb1);
#endif
    sceDisplayWaitVblankStart();
#ifdef NL_PROF
    tv = sceKernelGetSystemTimeLow();
    PRAVG(prVbl, tv - tg);
    PRAVG(prFrame, tv - prT0);
    if (tv - prT0 > prMaxF) prMaxF = tv - prT0;
    if (tv - prT0 > 20000) prMiss++;
    if (state == ST_PLAY) {
        if (profThrust > 0.0f) { prThF++; if (tv - prT0 > 20000) prThM++; }
        else { prIdF++; if (tv - prT0 > 20000) prIdM++; }
    }
    if (++prWin >= 60) { prWin = 0; prMaxShow = prMaxF; prMaxF = 0; prMissShow = prMiss; prMiss = 0; }
    prT0 = tv; prT1 = tv;
#endif
    sceGuSwapBuffers();
}

int main(int argc, char **argv) {
    SceCtrlData pad;
    unsigned prev = 0;

    setupCallbacks();
    scePowerSetClockFrequency(333, 333, 166);
    audioInit();
    initSavePath(argc, argv);
    loadRecord();
    initTextures();
    initBackground();
    sceKernelDcacheWritebackAll();

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    guSetup();
    enterTitle();
    memset(&pad, 0, sizeof(pad));

    while (!exitRequest) {
        unsigned btn, press;
        sceCtrlPeekBufferPositive(&pad, 1);
        btn = pad.Buttons;
        press = btn & ~prev;
        prev = btn;
        tick++; stateT++;

        switch (state) {
        case ST_TITLE:
            updateEnemies(0); updateFx();
            {
                int maxSel = maxStartLevel();
                if (press & (PSP_CTRL_UP | PSP_CTRL_DOWN)) {
                    hardcore = !hardcore;
                    audioSfx(SFX_UI, 0.0f);
                    saveRecord();
                }
                if (!hardcore) {
                    if (press & PSP_CTRL_RTRIGGER) startLevel++;
                    if (press & PSP_CTRL_LTRIGGER) startLevel--;
                }
                startLevel = clampi(startLevel, 1, maxSel);
                if (press & (PSP_CTRL_RTRIGGER | PSP_CTRL_LTRIGGER)) audioSfx(SFX_UI, 0.0f);
            }
            if (press & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) {
                selShip = (selShip + ((press & PSP_CTRL_RIGHT) ? 1 : NSHIPS - 1)) % NSHIPS;
                audioSfx(SFX_UI, 0.0f);
            }
            if (press & PSP_CTRL_TRIANGLE) {
                state = ST_SETTINGS; stateT = 0; setSel = 0;
                audioSfx(SFX_UI, 0.0f);
                break;
            }
            if (press & (PSP_CTRL_START | PSP_CTRL_CROSS)) {
                if (shipUnlocked(selShip)) {
                    if (curShip != selShip) { curShip = selShip; saveRecord(); }
                    startGame();
                } else audioSfx(SFX_SHIELD_HIT, 0.0f);
            }
            break;
        case ST_PLAY:
            if (press & PSP_CTRL_START) {
                state = ST_PAUSE; stateT = 0; thrustNow = 0.0f;
                audioEngine(0.0f); audioDuck(0.4f); audioSfx(SFX_UI, 0.0f);
                break;
            }
            /* il banner resta finche' si e' fermi sulla base; sparisce al decollo */
            if (bannerT > 0 && !(sitting && bannerT > 20 && bannerT <= 200)) bannerT--;
#ifdef NL_DEBUG
            if (press & PSP_CTRL_SELECT) dbgOverview = !dbgOverview;
            if (sitting && (btn & PSP_CTRL_RIGHT)) camX = clampf(camX + 30.0f, 240.0f, worldW - 240.0f);
            if (sitting && (btn & PSP_CTRL_LEFT)) camX = clampf(camX - 8.0f, 240.0f, worldW - 240.0f);
            if ((btn & PSP_CTRL_LTRIGGER) && (press & PSP_CTRL_TRIANGLE)) { shX = (pads[0].x0 + pads[0].x1) * 0.5f; doLand(0); break; }
#endif
            if ((press & PSP_CTRL_TRIANGLE) && !(btn & PSP_CTRL_LTRIGGER)) {   /* studio mappa */
                state = ST_STUDY; stateT = 0; thrustNow = 0.0f;
                camZ = 1.0f;
                audioEngine(0.0f); audioDuck(0.6f); audioSfx(SFX_UI, 0.0f);
                break;
            }
            if ((press & PSP_CTRL_CIRCLE) && bombs > 0) fireBomb();
            updateShipPhysics(btn, pad.Lx);
            updateBomb();
            if (state == ST_PLAY) { updateEnemies(1); }
            else updateEnemies(0);
            updateWeapons(state == ST_PLAY);
            updateBonuses(state == ST_PLAY);
            if (state == ST_PLAY && sitting && fuel <= 0.0f) {
                if (++stuckT > 100) doCrash(T(S_CRASH_NOFUEL));
            }
            if (state == ST_PLAY && fuel > 0.0f && fuel < 15.0f && !sitting) {
                if (--alarmT <= 0) { audioSfx(SFX_ALARM, 0.0f); alarmT = 75; }
            } else alarmT = 0;
            updateFx();
#ifdef NL_DEBUG
            if (sitting && (btn & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) break;
            if ((btn & PSP_CTRL_LTRIGGER) && nBons > 0) {       /* inquadra i bonus */
                Bonus *bb = &bons[(stateT / 40) % nBons];
                camZ = 1.0f; camX = clampf(bb->x, 240.0f, worldW - 240.0f);
                break;
            }
            if (btn & PSP_CTRL_RTRIGGER) {                       /* inquadra le torrette */
                int k, nt = 0, want;
                for (k = 0; k < nEns; k++) if (ens[k].type == EN_TURRET) nt++;
                if (nt > 0) {
                    want = (stateT / 60) % nt;
                    for (k = 0; k < nEns; k++) if (ens[k].type == EN_TURRET && want-- == 0) break;
                    camZ = 1.0f; camX = clampf(ens[k].x, 240.0f, worldW - 240.0f);
                    break;
                }
            }
#endif
            updateCamera(1);
            break;
        case ST_SETTINGS:
            updateEnemies(0); updateFx();
            if (press & PSP_CTRL_UP) { setSel = (setSel + SET_N - 1) % SET_N; audioSfx(SFX_UI, 0.0f); }
            if (press & PSP_CTRL_DOWN) { setSel = (setSel + 1) % SET_N; audioSfx(SFX_UI, 0.0f); }
            if (setSel == 0 && (press & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT | PSP_CTRL_CROSS))) {
                lang = (lang + ((press & PSP_CTRL_LEFT) ? NLANG - 1 : 1)) % NLANG;
                langSaved = 1;
                saveRecord();
                audioSfx(SFX_UI, 0.0f);
            }
            if ((press & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE | PSP_CTRL_START)) ||
                (setSel == SET_N - 1 && (press & PSP_CTRL_CROSS))) {
                state = ST_TITLE; stateT = 0;
                audioSfx(SFX_UI, 0.0f);
            }
            break;
        case ST_STUDY: {
            float sp = 0.0f;
            if (btn & PSP_CTRL_LEFT) sp = -6.0f;
            if (btn & PSP_CTRL_RIGHT) sp = 6.0f;
            if (pad.Lx < 64 || pad.Lx > 192) sp = ((float)pad.Lx - 128.0f) / 128.0f * 9.0f;
            camZ += (1.0f - camZ) * 0.2f;
            camX = clampf(camX + sp, 240.0f, worldW > 480.0f ? worldW - 240.0f : 240.0f);
            camY = 136.0f;
            if (press & (PSP_CTRL_TRIANGLE | PSP_CTRL_START)) {
                state = ST_PLAY; stateT = 0;
                audioDuck(1.0f); audioSfx(SFX_UI, 0.0f);
            }
            break;
        }
        case ST_PAUSE:
            if (press & PSP_CTRL_START) { state = ST_PLAY; stateT = 0; audioDuck(1.0f); audioSfx(SFX_UI, 0.0f); }
            else if (press & PSP_CTRL_SELECT) {       /* abbandono: i punti contano per il totale */
                if (!hardcore) startLevel = level;
                if (level > recLevel) recLevel = level;
                addTotal(score);
                if (score > recScore) recScore = score;
                saveRecord();
                enterTitle();
            }
            break;
        case ST_LANDED:
            updateEnemies(0); updateWeapons(0); updateBonuses(0); updateFx(); updateCamera(1);
            if (stateT > 170 || (stateT > 70 && (press & (PSP_CTRL_START | PSP_CTRL_CIRCLE)))) { level++; beginLevel(landedPad); }
            break;
        case ST_CRASH:
            thrustNow = 0.0f;
            updateEnemies(0); updateWeapons(0); updateBonuses(0); updateFx();
            if (stateT > 118) {
                lives--;
                if (lives > 0) retryLevel();
                else {
                    newRecord = 0;
                    if (!hardcore) startLevel = level;      /* normale: si riparte da qui */
                    addTotal(score);
                    if (score > recScore) { recScore = score; newRecord = 1; }
                    if (level > recLevel) recLevel = level;
                    saveRecord();
                    audioMusic(MUS_OFF);
                    audioDuck(1.0f);
                    audioSfx(SFX_GAMEOVER, 0.0f);
                    if (unlockedNow >= 0) audioSfx(SFX_UPGRADE, 0.0f);
                    state = ST_GAMEOVER; stateT = 0;
                }
            }
            break;
        case ST_GAMEOVER:
            updateFx();
            if (stateT > 40 && (press & PSP_CTRL_START)) startGame();
            else if (stateT > 40 && (press & PSP_CTRL_SELECT)) enterTitle();
            break;
        }
        renderFrame();
    }
    audioShutdown();
    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
