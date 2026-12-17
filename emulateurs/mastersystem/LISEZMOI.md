# SMS.XOA : la Master System pour XenonOS

Un portage de SMS Plus GX (version libretro) en programme XenonOS. Il joue la Master System, et aussi
la Game Gear et la SG-1000 quand le nom du fichier finit par `.gg` ou `.sg`, ou que l'en-tête du jeu
le dit. Programme : `SMS.XOA`, empreinte `189caaae` (229 980 octets) ; démo `DEMO.SMS`, empreinte
`b9ab7949`.

## Ce qu'il fait

- **Le jeu** : celui que l'onglet Jeux de XenonOS lui donne (`.sms`, aussi dans un `.zip`). Lancé seul
  depuis Fichiers, il joue `GAME.SMS`, sinon `DEMO.SMS`, posés à côté de lui.
- **L'image** : par la puce (`film_show`, sans lissage), agrandie du plus grand nombre entier qui tient
  (×3 en 720p), deux images chacune à son tour. Après trois refus de la puce, elle passe par le
  processeur (`gfx_blit`).
- **Le son** : 48 000 trames par seconde, en stéréo, avec le PSG et le FM (utilisé par les jeux
  japonais qui le savent).
- **La vitesse** : 50 images par seconde pour un nom de fichier européen (`(E)`, `(Europe)`,
  `(F)`…), 60 sinon. Une image en retard est calculée sans être dessinée (trois de suite au plus).
- **Les parties** : en quittant, l'état de la machine (95 Ko) et la mémoire de cartouche (32 Ko) sont
  gardés, puis repris.
- **Le journal** : `SMS 5S : EMULEES n MONTREES n SAUTEES n, CALCUL x DESSIN y /100 MS, 60 HZ`.

## Les commandes

| Manette Xbox 360 | Master System |
| --- | --- |
| croix ou stick gauche | croix |
| A ou X | bouton 1 |
| B ou Y | bouton 2 |
| START | Pause (Start sur Game Gear) |
| LB + RB | « Quitter le jeu ? » |

Manette 1 = joueur 1, manette 2 = joueur 2.

## État

- **Sur PC**, sur 273 jeux de la collection de l'auteur : 256 jouent, 12 restent figés, 5 noirs,
  aucun plantage. Une partie gardée est reprise au même endroit.
- **Sur la console** (10 décembre 2026) : 300 images sur 300 à 60 Hz, 1,1 ms de calcul et 0,5 ms
  de dessin par image. Le 11 décembre, l'auteur le juge très bon.

## Licences

| Partie | Licence |
| --- | --- |
| Cœur de SMS Plus GX (`sms`, `vdp`, `render`, `memz80`, `pio`, `tms`, `loadrom`, `system`, `sound`), Charles MacDonald, Eke-Eke | GPL-2.0 ou ultérieure |
| Z80 (`cpu_cores/z80`, de MAME) | BSD-3-Clause |
| YM2413, le son FM (de MAME) | GPL-2.0 ou ultérieure |
| SN76489, le PSG (`crabemu_sn76489`, CrabEmu de Lawrence Sebald) | GPL-2.0 |
| Nos fichiers (`port/*.c`, `port/libc`, `port/shim`, `*.py`) | GPL-2.0 |

Le texte de la GPL-2.0 de SMS Plus GX est dans `port/third_party/smsplus-gx/LICENSE-GPL-2.0.txt`.

**Jamais repris** :
- `maxim_sn76489` (sans licence) ;
- `mame_sn76489`, qu'aucun Makefile du projet ne construit plus ;
- l'interface de fichiers, `unzip`, `ntsc`, les agrandisseurs, les ports vers d'autres machines ;
- le SMS Plus d'origine (licence non commerciale).

## Construire

Depuis ce dossier (Windows x64, Python 3.11 ou plus récent, après `python scripts\bootstrap.py` à la racine du dépôt) :

```powershell
python construire.py          # -> port\build\SMS.XOA, empreinte 189caaae
```

## D'où vient `port/`

`port/third_party/smsplus-gx` contient les fichiers gardés de l'archive
`https://codeload.github.com/libretro/smsplus-gx/zip/refs/heads/master`, prise le 10 décembre 2026,
SHA-256 `0ce8c5509a27d8882f3a3156ea21a33d44cd2fc3547d9377bc66278e03d3e690`. Les trois corrections
marquées `XenonOS:` dans le code sont appliquées par `patch_coeur.py`, déjà passé (il refuse de
passer deux fois). Les autres fichiers de `port/` sont écrits pour XenonOS :
- `main.c` : le programme ;
- `region.c` : la région d'après le nom ;
- `libc.c`, `libm.c`, `rt.c` et `libc/` : une petite bibliothèque C ;
- `shim/` : ce que le cœur attend de son système.

La démo se refait avec `python demo/make_demo.py`.
