# GB.XOA : le Game Boy et le Game Boy Color pour XenonOS

Un portage de Gambatte (version libretro) en programme XenonOS, un seul programme pour les deux
consoles. Programme : `GB.XOA`, empreinte `c99c6a36` (337 616 octets) ; démo `DEMO.GB`, empreinte
`790e1117`, écrite pour lui, sans le logo de Nintendo.

## Ce qu'il fait

- **Le jeu** : celui que l'onglet Jeux de XenonOS lui donne (`.gb`, `.gbc`, aussi dans un `.zip`).
  Lancé seul depuis Fichiers, il joue `GAME.GB`, sinon `GAME.GBC`, sinon `DEMO.GB`, posés à côté de
  lui. L'en-tête du jeu décide : un jeu Game Boy Color, ou fait pour les deux, tourne en Game Boy
  Color ; un jeu seulement Game Boy tourne en Game Boy, comme sur une Game Boy Color.
- **Les couleurs** : celles du Game Boy Color, corrigées comme son écran les montrait. Un jeu Game Boy
  reçoit les couleurs que le Game Boy Color lui donne d'après son titre.
- **L'image** : 160 × 144 par la puce (`film_show`, sans lissage), ×5 en 720p et ×7 en 1080p.
- **Le son** : les quatre voies, ramenées à 48 000 trames par seconde, en stéréo, avec un filtre
  passe-haut de 20 Hz. La première demi-seconde monte du silence, pour éviter un claquement.
- **La vitesse** : 59,73 images par seconde, comme la console.
- **Les parties** : la partie, la mémoire de cartouche et l'horloge des cartouches qui en ont une
  (prise au service `clock_utc` de XenonOS) sont gardées en quittant, puis reprises.
- **Le journal** : une ligne `GB 5S` toutes les 5 s.

## Les commandes

| Manette Xbox 360 | Game Boy |
| --- | --- |
| croix ou stick gauche | croix |
| A ou X | B (à gauche, à sa place) |
| B ou Y | A (à droite, à sa place) |
| START | START |
| BACK | SELECT |
| LB + RB | « Quitter le jeu ? » |

## État

- **Sur PC**, sur la collection de l'auteur (40 s par jeu) :

  | | Game Boy (477) | Game Boy Color (486) |
  | --- | ---: | ---: |
  | Jouent | 392 | 454 |
  | Image fixe | 78 | 28 |
  | Une ou deux couleurs | 7 | 4 |
  | Plantent ou sont refusés | 0 | 0 |
  | Partie reprise à l'identique | 477 | 486 |

  - Les 27 images fixes regardées, sur 106, sont des menus, des pauses ou des écrans « appuyez sur
    START ».
  - Sur les 11 écrans d'une ou deux couleurs, 9 sont des écrans de texte ou un écran-titre. Les deux
    vrais échecs sont un jeu presque blanc et une cartouche à l'en-tête brouillé.
  - Le cœur construit sur PC avec la même petite bibliothèque C et C++ que sur la console redonne,
    pour les 963 jeux, la même image finale et la même partie gardée.
- **Sur la console** (11 décembre 2026, avec le noyau V1.49.3 qui donne ces jeux à GB.XOA) : un
  jeu Game Boy et un jeu Game Boy Color, 299 images sur 299 à 59,7 Hz, 1,7 ms de calcul en
  moyenne par image (2,7 au plus). L'auteur le juge très bon.

## Licences

| Partie | Origine | Licence |
| --- | --- | --- |
| Cœur (`libgambatte/src`, `include`, `common`) | Gambatte, Sindre Aamås | GPL-2.0 (en-tête de chaque fichier) |
| Fichiers du cœur sans en-tête, ajouts de libretro sans en-tête (`bootloader.*`, `mem/cartridge_libretro.cpp`) | Gambatte, libretro | le `COPYING` du projet : GPL-2.0 |
| Couleurs des jeux Game Boy (`libretro/gbcpalettes.h`) | Sindre Aamås | GPL-2.0 |
| Nos fichiers (`port/*.c`, `*.cpp`, `*.h`, `port/shim`, `port/cxx`, `port/libc`, `*.py`) | écrits pour XenonOS | GPL-2.0 |

Aucun fichier ne dit « ou toute version ultérieure » : c'est la GPL-2.0 seule. Le texte est dans
`port/third_party/gambatte/COPYING`.

**Jamais repris** :
- `libretro/cc_resampler.*` (**GPLv3**), remplacé par notre conversion à 48 kHz ;
- l'interface de libretro (`libretro.cpp`), remplacée par `port/main.c` et `port/gb_glue.cpp` ;
- `blipper*`, `gambatte_log.c`, `net_serial*`, `libretro-common/`, les réglages et leurs
  traductions.

Aucun programme de démarrage de Nintendo : Gambatte met la machine dans l'état où ce programme la
laisse.

## Construire

Depuis ce dossier (Windows x64, Python 3.11 ou plus récent, après `python scripts\bootstrap.py` à la racine du dépôt) :

```powershell
python construire.py          # -> port\build\GB.XOA, empreinte c99c6a36
```

## D'où vient `port/`

`preparer.py` a fait `port/third_party` à partir de l'archive de la révision `b14881d3` de
gambatte-libretro (27 novembre 2026),
`https://github.com/libretro/gambatte-libretro/archive/b14881d382d251c75dcf465ccc9e0f1e1bb39ca9.zip`
(1 183 565 octets), SHA-256 `f3fd0ff4a3596193fb2dcc62160373e692111d8bba6203636e624e49b3924fc5`, à
décompresser dans `sources/` pour le refaire. Il ne garde que les fichiers utiles, et marque chaque
correction `XenonOS:`.

**Les corrections**
- `construire.py` définit `WORDS_BIGENDIAN` : sans lui, la gauche et la droite du son sont inversées
  sur PowerPC.
- Le chemin des couleurs en 32 bits, que libretro n'utilise jamais, donnait une image presque noire.
- Chaque couleur corrigée est calculée une seule fois, puis gardée.
- Les cartouches au type inconnu de Nintendo sont rechargées comme une MBC1.

**Les fichiers écrits pour XenonOS**
- `main.c` : le programme ;
- `gb_glue.cpp`, `gb_core.h` ;
- `libc.c`, `libm.c`, `rt.c`, `libc/` : une petite bibliothèque C ;
- `cxx/` et `cxx_rt.cpp` : une petite bibliothèque C++ ;
- `shim/`.

La démo se refait avec `python demo/make_demo.py`.
