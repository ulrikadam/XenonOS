# PS1.XOA : la PlayStation pour XenonOS (en cours)

Un émulateur PlayStation écrit de zéro en C pour XenonOS, sous GPL-2.0, commencé le 16 décembre
2026. Programme : `PS1.XOA`, empreinte `b4003625` (70 056 octets).

> **Aucun BIOS ni aucun jeu n'est fourni.** Le BIOS de la PlayStation est un fichier de Sony : il
> faut le vôtre, tiré de votre console. Les essais sur PC qui en ont besoin ne sont pas publiés ici.

## Ce qu'il fait

- **La machine entière** :
  - le processeur (MIPS R3000A), interprété ;
  - le moteur de géométrie (GTE), toutes ses commandes ;
  - la puce de l'image : triangles, quadrilatères, lignes, rectangles, textures 4, 8 et 15 bits,
    mélanges, masque, trame ;
  - les transferts, les minuteries, les interruptions et la manette numérique ;
  - le lecteur de disque et ses commandes ;
  - **le son** : les 24 voix, leur enveloppe, l'écho, et le son qui vient du disque (XA).
- **L'image** est dessinée à la fin de chaque image par quatre fils du processeur, chacun une
  bande. Elle est la même point pour point qu'avec un seul fil (essais sur PC). La puce graphique
  de la Xbox 360 la montre ensuite.
- **Le jeu** : celui que l'onglet Jeux de XenonOS lui donne, en image de disque `.bin` (secteurs
  entiers de 2 352 octets), `.img` ou `.iso` (2 048 octets). Depuis XenonOS V1.82.1, il prend aussi
  **un vrai CD PlayStation** mis dans le lecteur de la console (pas encore essayé sur la console).
- **Le BIOS** : posez le vôtre **à côté de `PS1.XOA`**, sous l'un de ces noms : `SCPH5502.BIN`
  (Europe), `SCPH5501.BIN` ou `SCPH1001.BIN` (Amérique), `SCPH5500.BIN` (Japon) ou `BIOS.BIN`.
  Celui de la région du disque est pris d'abord.
- **Le journal** : toutes les 5 s, la vitesse, les images montrées et le son envoyé.

## Les commandes

| Manette Xbox 360 | PlayStation |
| --- | --- |
| croix ou stick gauche | croix |
| A, B, X, Y | croix, rond, carré, triangle |
| LB, RB | L1, R1 |
| gâchettes gauche et droite | L2, R2 |
| clic des sticks | L3, R3 |
| START, BACK | Start, Select |
| bouton Guide | le panneau de XenonOS (quitter) |

## État

- **Sur PC** : les essais du processeur, du moteur de géométrie et de la puce de l'image passent
  tous. Le BIOS démarre jusqu'à son menu. Deux jeux de la collection de l'auteur jouent, menus et
  course compris, avec leur son et leur musique.
- **Sur la console** (17 décembre 2026) : un jeu va jusqu'à la course et se joue, à **44 % de la
  vitesse** d'une vraie PlayStation. Le calcul d'une image prend environ 38 ms pour 20 ms
  disponibles. C'est le processeur interprété qui est trop lent.
- **Le son** (cette version) est **pas encore essayé sur la console**. Tant que la vitesse n'est pas
  là, il aura des trous.

## Ce qui reste

- **La vitesse** : traduire le code MIPS du jeu en code PowerPC (un recompilateur), au lieu de
  l'interpréter instruction par instruction.
- **Les films** du jeu (le décodeur MDEC et les films en flux).
- **Les cartes mémoire** pour garder les parties.
- Les pistes audio d'un disque (CD-DA), le bruit et la modulation du son.
- Les images en `.cue` à plusieurs pistes.

## Construire et essayer

Depuis le dossier `port` (Windows x64, Python 3.11 ou plus récent, après
`python scripts\bootstrap.py` à la racine du dépôt) :

```powershell
python ..\..\..\sdk\xoa.py build PS1       # -> build\PS1.XOA, empreinte b4003625
```

Les essais sur PC, qui n'ont besoin ni d'un BIOS ni d'un jeu, sont dans `essais/` :

```powershell
python essais\essai_cpu.py     # le processeur, sur des programmes MIPS écrits pour l'essai (essais\mips)
python essais\essai_gte.py     # le moteur de géométrie
python essais\essai_gpu.py     # la puce de l'image
```

Chacun finit par `TOUT EST BON`. `banc.py` construit la machine pour le PC, et `desassemble.py`
écrit en clair le code MIPS d'un endroit.

`outils/desecm.c` remet en `.bin` une image de disque rangée en `.ecm` :

```powershell
zig cc -O2 outils\desecm.c -o desecm.exe
desecm.exe jeu.ecm jeu.bin
```

## Les fichiers

| Chemin | Contenu |
| --- | --- |
| `src/` | la machine : `cpu.c`, `gte.c`, `gpu.c`, `spu.c` (le son), `cdrom.c`, `dma.c`, `machine.c`, `sio.c`, `bus.c`, `ps1.h` |
| `port/PS1/` | le programme XenonOS : `main.c` (image, son, manette, disque, fils) et `sources.txt` |
| `essais/` | les essais sur PC sans BIOS ni jeu, et leurs programmes MIPS |
| `outils/desecm.c` | `.ecm` vers `.bin` |

Licence : GPL-2.0, voir `LICENSE` à la racine du dépôt. Tout le code de ce dossier est écrit pour
XenonOS : aucun fichier n'est repris d'un autre émulateur.
