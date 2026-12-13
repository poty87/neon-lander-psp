<p align="center">
  <img src="docs/locandina.jpg" alt="Locandina di Neon Lander" width="420">
</p>

# Neon Lander PSP

Un lander vettoriale al neon per **PlayStation Portable**, scritto in C con il PSPSDK
e disegnato interamente dalla GPU della PSP. Atterra piano e dritto, sopravvivi, e
riparti da lì: il mondo è procedurale e continuo, ogni livello comincia dalla base
su cui sei appena atterrato.

<p align="center">
  <img src="docs/screenshots/01_titolo.png" width="48%">
  <img src="docs/screenshots/02_inizio_livello.png" width="48%">
  <img src="docs/screenshots/03_scudo_orbitale.png" width="48%">
  <img src="docs/screenshots/04_torretta.png" width="48%">
  <img src="docs/screenshots/05_bomba.png" width="48%">
  <img src="docs/screenshots/06_atterraggio.png" width="48%">
</p>

## Caratteristiche

- **Mondo procedurale senza fine**: montagne, guglie, altopiani, canyon e basi in
  caverna; la difficoltà cresce livello dopo livello.
- **Tre basi per livello** (x1, x2, x3): più è difficile la base, più punti e
  carburante ricevi. Puoi anche posarti piano su qualsiasi terreno per riprendere fiato.
- **Nemici**: droni di pattuglia, mine magnetiche, cacciatori che sparano e torrette di terra.
- **Bonus**: stella arcobaleno (+1 vita), celle di carburante, scudo, ammortizzatori e
  bomba a onda d'urto.
- **Armi di bordo permanenti**: torretta a mira automatica e scudo orbitale, che si
  potenziano con i punti della partita.
- **Sei navicelle** sbloccabili con i punti totali.
- **Modalità Normale e Hardcore**, record, livello massimo, serie più lunga.
- **Studio della mappa** per pianificare la rotta.
- **Colonna sonora space-techno ed effetti** sintetizzati in tempo reale; icona,
  sfondo e musica nel menu XMB.

## Comandi

| Tasto | Azione |
|---|---|
| Sinistra / Destra o analogico | Ruota |
| X | Propulsore |
| Quadrato | Spinta fine |
| O | Bomba |
| Triangolo | Studio della mappa (frecce per scorrere) |
| Start | Pausa |

Nel menu: Sinistra/Destra sceglie la navicella, Su/Giù la modalità, L/R il livello di partenza.

## Installazione

Serve una PSP con custom firmware (testato su 6.xx). Compila il gioco (vedi sotto) e
copia `EBOOT.PBP` in `ms0:/PSP/GAME/NEON/EBOOT.PBP` sulla Memory Stick.
Funziona anche su PPSSPP.

## Compilazione

Richiede il [PSPSDK / pspdev](https://github.com/pspdev/pspdev) e `bash`.

```sh
bash build.sh                              # EBOOT.PBP
EXTRA_CFLAGS=-DNL_DEBUG bash build.sh      # build di debug (scelta livelli 1-20, tasti di test)
bash build_prx.sh neonlander.prx           # PRX da avviare con PSPLink
```

`PSPDEV` indica dove si trova pspdev (predefinito `C:/pspdev`).

Opzioni utili: `-DNL_PROF` mostra a schermo i tempi di CPU e GPU di ogni fotogramma,
`-DNL_SOFTTEST` toglie i limiti di velocità di atterraggio, `-DNL_GOD` rende la
navicella indistruttibile (usata per gli screenshot).

## Struttura

| File | Contenuto |
|---|---|
| `main.c` | gioco, generazione dei livelli, rendering con sceGu |
| `audio.c` / `audio.h` | sintetizzatore: musica ed effetti in tempo reale |
| `title_tex.h` | logo e sottotitolo come texture (generati da `tools/title`) |
| `ICON0.PNG`, `PIC1.PNG`, `SND0.AT3` | icona, sfondo e musica del menu XMB |
| `tools/` | test audio su PC, render della musica del menu, generatore del logo |

## Crediti

Logo e locandina usano i font [Orbitron](https://fonts.google.com/specimen/Orbitron) e
[Silkscreen](https://fonts.google.com/specimen/Silkscreen) (SIL Open Font License).
La musica del menu è stata convertita in ATRAC3 con
[atracdenc](https://github.com/dcherednik/atracdenc).

## Licenza

[MIT](LICENSE)
