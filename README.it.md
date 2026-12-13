<p align="center">
  <img src="docs/locandina.jpg" alt="Locandina di Neon Lander" width="420">
</p>

# Neon Lander

[English](README.md) · **Italiano** · [⬇ Download](https://github.com/poty87/neon-lander-psp/releases/latest) · [☕ Offrimi un caffè](https://buymeacoffee.com/poty87) · [PayPal](https://paypal.me/poty87)

**Un gioco arcade di atterraggio per PSP, tutto luci al neon.**

Sei ai comandi di un piccolo modulo spaziale e hai un solo obiettivo: posarti
sulla base, piano e dritto, prima che finisca il carburante. Sembra facile.
Poi arrivano le montagne a picco, le gole strette, le grotte, i droni di pattuglia,
le mine che ti inseguono e le torrette che ti prendono di mira.

Ogni atterraggio è il punto di partenza del livello successivo: il viaggio non si
interrompe mai, e ogni partita è un pianeta nuovo da scoprire.

<p align="center">
  <img src="docs/screenshots/01_titolo.png" width="48%">
  <img src="docs/screenshots/02_inizio_livello.png" width="48%">
  <img src="docs/screenshots/03_scudo_orbitale.png" width="48%">
  <img src="docs/screenshots/04_torretta.png" width="48%">
  <img src="docs/screenshots/05_bomba.png" width="48%">
  <img src="docs/screenshots/06_atterraggio.png" width="48%">
</p>

## Il gioco

- **Un viaggio senza fine.** I livelli sono sempre diversi e sempre più duri:
  vette altissime, canyon, altopiani e basi nascoste in caverna.
- **Scegli il rischio.** In ogni livello ci sono tre basi: la verde è facile, la gialla
  vale il doppio, la rossa il triplo, con più punti e più carburante. Se sei in
  difficoltà puoi posarti piano su qualsiasi terreno e riprendere fiato.
- **Cieli sempre più ostili.** Droni, mine magnetiche, cacciatori che sparano e
  torrette di terra: a ogni livello ce ne sono di più.
- **Bonus lungo la rotta.** Insegui la stella arcobaleno per una vita in più,
  raccogli carburante, scudi, ammortizzatori per gli atterraggi bruschi e bombe che
  spazzano via i nemici con un'onda d'urto.
- **Armi tutte tue.** Trova la torretta di bordo, che mira da sola, e lo scudo
  orbitale, che respinge i colpi. Più punti fai, più diventano potenti.
- **Sei navicelle da sbloccare**, ognuna con la sua forma e il suo colore.
- **Normale o Hardcore**: nella prima riparti dal livello in cui hai perso, nella
  seconda ogni game over ti riporta al livello 1. Batti il record, il livello massimo
  e la serie più lunga.
- **Studia la mappa** prima di partire per scegliere la rotta migliore.
- **Colonna sonora space-techno** ed effetti sonori creati in tempo reale, con
  musica, icona e sfondo anche nel menu della PSP.

Il gioco è in italiano e in inglese: segue la lingua della PSP e la puoi cambiare dal
menu Impostazioni (Triangolo nella schermata del titolo).

## Comandi

| Tasto | Azione |
|---|---|
| Sinistra / Destra o analogico | Ruota |
| X | Propulsore |
| Quadrato | Spinta fine |
| O | Bomba |
| Triangolo | Studio della mappa (frecce per scorrere) |
| Start | Pausa |

Nel menu: Sinistra/Destra sceglie la navicella, Su/Giù la modalità, L/R il livello di partenza,
Triangolo apre le impostazioni (lingua).

## Installazione

Serve una PSP con custom firmware (provato su 6.xx).

1. Scarica l'ultima versione dalla pagina [Releases](https://github.com/poty87/neon-lander-psp/releases).
2. Estrai lo zip nella radice della Memory Stick: il gioco finisce in `PSP/GAME/NEON/EBOOT.PBP`.
3. Avvialo dal menu Gioco della PSP.

Funziona anche sull'emulatore PPSSPP: basta aprire `EBOOT.PBP`.

## Per sviluppatori

### Compilazione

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

### Struttura

| File | Contenuto |
|---|---|
| `main.c` | gioco, generazione dei livelli, rendering con sceGu |
| `audio.c` / `audio.h` | sintetizzatore: musica ed effetti in tempo reale |
| `title_tex.h` | logo e sottotitolo come texture (generati da `tools/title`) |
| `lang.h` | testi del gioco in tutte le lingue (generato da `tools/lang` da `it.json` / `en.json`) |
| `ICON0.PNG`, `PIC1.PNG`, `SND0.AT3` | icona, sfondo e musica del menu XMB |
| `tools/` | test audio su PC, render della musica del menu, generatori del logo e dei testi |

## Crediti

Logo e locandina usano i font [Orbitron](https://fonts.google.com/specimen/Orbitron) e
[Silkscreen](https://fonts.google.com/specimen/Silkscreen) (SIL Open Font License).
La musica del menu è stata convertita in ATRAC3 con
[atracdenc](https://github.com/dcherednik/atracdenc).

## Sostieni il progetto

Neon Lander è gratuito e lo resterà: niente pubblicità, niente acquisti nel gioco. Se ti diverte e vuoi aiutarmi a dedicarci
più tempo, puoi [offrirmi un caffè](https://buymeacoffee.com/poty87) o fare una donazione con [PayPal](https://paypal.me/poty87). Grazie! ☕

## Licenza

[MIT](LICENSE)
