# MD.XOA : la Mega Drive pour XenonOS

Un portage du module Mega Drive de Mednafen 1.32.1 en programme XenonOS. Ce module vient de Genesis
Plus de Charles MacDonald, dans sa version d'avant la licence non commerciale. Le son est refait avec
ymfm et le PSG de CrabEmu. Programme : `MD.XOA`, empreinte `bf0c859f` (683 140 octets) ; démo
`DEMO.MD`, empreinte `c6248e6a`.

## Ce qu'il fait

- **Le jeu** : celui que l'onglet Jeux de XenonOS lui donne (`.md`, `.gen`, `.smd`, `.bin`, aussi dans
  un `.zip`). Lancé seul depuis Fichiers, il joue `DEMO.MD`, une démo écrite pour lui (la croix déplace
  un carré, A, B, C et START jouent des notes).
- **L'image** : par la puce (`film_show`, sans lissage), ×3 en 720p.
- **Le son** : le FM YM2612 par ymfm, calculé sur un deuxième fil du processeur pendant l'image
  suivante, et le PSG par CrabEmu, à 48 000 trames par seconde.
- **Les manettes** : 1 à 4, et la manette à 6 boutons pour les jeux qui la connaissent.
- **La vitesse** : 59,92 images par seconde, ou 49,70 pour un jeu européen. La région vient de
  l'en-tête, et du nom du fichier quand l'en-tête permet l'Europe. Une image en retard est calculée
  sans que le VDP dessine ses lignes (trois de suite au plus). La cartouche est lue en direct.
- **Les parties** : l'état de la machine (141 à 158 Ko) et la mémoire de cartouche sont gardés en
  quittant, puis repris.
- **Le journal** : `MD 5S : … MONTREES … CALCUL … DESSIN … HORS … /100 MS` toutes les 5 s, et 2,5 s
  plus tard `MD PARTS` (les parts du 68000, du Z80, du VDP, du FM et du PSG dans une image).

## Les commandes

| Manette Xbox 360 | Mega Drive |
| --- | --- |
| croix ou stick gauche | croix |
| X, A, B | A, B, C (dans le même ordre sur la manette) |
| START | Start |
| Y, LB ou gâchette gauche, RB ou gâchette droite, BACK | Y, X, Z, Mode (manette à 6 boutons) |
| LB + RB ensemble | « Quitter le jeu ? » |

## État

- **Sur PC**, sur 561 jeux de la collection de l'auteur :
  - 455 jouent, 100 restent sur une image fixe (les 28 regardés sont des pauses ou des menus), 6 sur
    une seule couleur ;
  - aucun plantage, aussi avec la vérification de chaque accès aux tableaux ;
  - 16 parties gardées puis reprises redonnent exactement la même image ;
  - le son est identique au bit près d'une version à l'autre.
- **Sur la console** (11 décembre 2026) : la première version marche, mais manque de fluidité. Une
  deuxième version montrait environ 40 % des images : 16 ms de calcul et 4 ms de services du noyau,
  pour 20 ms disponibles. Celle-ci (`bf0c859f`, 25 % plus rapide sur PC) montre toutes les
  images : 249 sur 249 à 50 Hz, avec 6,9 ms de calcul en moyenne par image (13 au plus). L'auteur
  la juge très bonne.
- **Limites** : la puce SVP (un seul jeu), le 32X et le Mega-CD ne sont pas gérés.

## Licences

| Partie | Origine | Licence |
| --- | --- | --- |
| Module Mega Drive (`md/` : système, VDP, mémoires, cartouches, manettes) | Genesis Plus de Charles MacDonald, Mednafen Team | GPL-2.0 ou ultérieure (fichiers sans en-tête : le `COPYING` du projet, GPL-2.0) |
| 68000 (`hw_cpu/m68k`) | Mednafen Team | GPL-2.0 ou ultérieure |
| Z80 (`hw_cpu/z80-fuse`) | Fuse (Philip Kendall) | GPL-2.0 ou ultérieure |
| YM2612, le FM | ymfm (Aaron Giles) | BSD-3-Clause |
| SN76489, le PSG | CrabEmu (Lawrence Sebald) | GPL-2.0 |
| Nos fichiers (`port/*.c`, `*.cpp`, `*.h`, `port/shim`, `port/cxx`, `port/libc`, `*.py`) | écrits pour XenonOS | GPL-2.0 |

Les textes : `port/third_party/mednafen/COPYING` et `port/third_party/ymfm/LICENSE`.

**Jamais repris** :
- le YM2612, le PSG et les tampons de son de Mednafen (`Ym2612_Emu`, `Sms_Apu`, `Blip_Buffer`, sous
  LGPL-2.1 ou ultérieure), remplacés par `port/md_sound.cpp` ;
- le Mega-CD, le débogueur, le processeur de la puce SVP ;
- Genesis Plus GX et PicoDrive (licences non commerciales).

## Construire

Depuis ce dossier (Windows x64, Python 3.11 ou plus récent, après `python scripts\bootstrap.py` à la racine du dépôt) :

```powershell
python construire.py          # -> port\build\MD.XOA, empreinte bf0c859f
```

Le 68000 seul prend environ une minute à compiler.

## D'où vient `port/`

`preparer.py` a fait `port/third_party` à partir de deux archives, à déposer dans `sources/` pour le
refaire :
- `https://mednafen.github.io/releases/files/mednafen-1.32.1.tar.xz` (3 571 236 octets), SHA-256
  `de7eb94ab66212ae7758376524368a8ab208234b33796625ca630547dbc83832`, la même que celle d'Arch Linux,
  décompressée dans `sources/mednafen` ;
- ymfm, branche main, `https://github.com/aaronsgiles/ymfm` (180 545 octets), SHA-256
  `4c4013a0206c295973432d1b98f82a5c1b36eb27eeed1dba2d650a72aed8f44a`, dans `sources/ymfm-main`.

Il ne garde que les fichiers utiles, et marque chaque correction `XenonOS:` :
- **sans exceptions C++** ;
- **la région lue en entier** : Mednafen ne lisait que la première lettre, si bien qu'un jeu « JUE »
  tournait comme un jeu japonais et qu'un jeu européen ne tournait jamais à 50 Hz ;
- **les banques des cartouches de plus de 4 Mo** ;
- **une image qui se fait pas à pas** ;
- **les échantillons du YM2612 comptés sans être faits**, pour le second YM2612 du son.

Les autres fichiers de `port/` sont écrits pour XenonOS :
- `main.c` : le programme ;
- `md_glue.cpp` et `md_core.h` : ce que le module trouve autour de lui dans Mednafen ;
- `md_sound.cpp` : le son ;
- `region.c` ;
- `libc.c`, `libm.c`, `rt.c` et `libc/` : une petite bibliothèque C ;
- `cxx/` et `cxx_rt.cpp` : une petite bibliothèque C++ ;
- `shim/` : une imitation du reste de Mednafen.

La démo se refait avec `python demo/make_demo.py` (un mini-assembleur 68000).
