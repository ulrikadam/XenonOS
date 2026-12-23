# PS1.XOA : la PlayStation pour XenonOS (en cours)

Un émulateur PlayStation écrit de zéro en C pour XenonOS, sous GPL-2.0, commencé le 16 décembre
2026. Programme : `PS1.XOA`, empreinte `e5542194` (119 216 octets ; `a84e6b0e` essayé le 19 décembre,
seule la touche de l'interprète a changé le 23 décembre : X et BACK).

> **Aucun BIOS ni aucun jeu n'est fourni.** Le BIOS de la PlayStation est un fichier de Sony : il
> faut le vôtre, tiré de votre console. Les essais sur PC qui en ont besoin ne sont pas publiés ici.

## Ce qu'il fait

- **La machine entière** :
  - le processeur (MIPS R3000A), **traduit en code de la console** (`src/rec.c`), ou interprété ;
  - le moteur de géométrie (GTE), toutes ses commandes ;
  - la puce de l'image : triangles, quadrilatères, lignes, rectangles, textures 4, 8 et 15 bits,
    mélanges, masque, trame ;
  - les transferts, les minuteries, les interruptions et la manette numérique ;
  - le lecteur de disque et ses commandes ;
  - **le son** : les 24 voix, leur enveloppe, l'écho, et le son qui vient du disque (XA).
- **Le processeur traduit** (`src/rec.c`) : chaque suite d'instructions du jeu (jusqu'à un saut et
  l'instruction qui le suit, 48 au plus) est traduite une fois en instructions PowerPC de la
  console, gardée, puis lancée directement. Elle fait exactement ce que fait l'interprète, cycle
  pour cycle : treize registres de la PlayStation restent dans ceux de la console, la mémoire
  principale et le bloc-notes sont lus directement, le reste passe par `bus.c` ; ce qui lèverait
  une exception, le coprocesseur 0 et les appels du BIOS sont laissés à l'interprète ; un jeu qui
  réécrit son propre code (ou un transfert qui l'écrase) fait jeter la traduction de cette page.
  **X et BACK tenus au lancement** : l'interprète seul (X seul avant le 23 décembre 2026, mais X
  est aussi « Nouvelle partie » sur la fiche du jeu : une nouvelle partie tournait à 58 %).
- **Le son étiré** (`port/PS1/stretch.c`) : quand la console fait tourner le jeu moins vite qu'une
  vraie PlayStation, son son est coupé en morceaux de 80 ms posés bout à bout au rythme de la
  console, chacun là où il prolonge le mieux le précédent : plus de trous, les notes à la même
  hauteur, seulement plus lentes, comme le jeu. À pleine vitesse, le son passe tel quel.
- **L'image** est dessinée par les deux fils d'aide de l'autre cœur pendant que le processeur
  calcule l'image suivante (montrée une image plus tard), chacun une bande ; elle est la même
  point pour point qu'avec un seul fil (essais sur PC). La puce graphique de la Xbox 360 la montre
  ensuite au balayage suivant de l'écran, sans que l'émulateur l'attende (XenonOS V1.83.1 ou plus
  récent ; avec V1.82.7, écrite tout de suite, une ligne où deux images se rencontrent pouvait se voir ;
  avec V1.82.8 et V1.83.0, le son de l'émulateur attendait le balayage). **Y tenu au lancement** : dessinée à la fin de
  chaque image par quatre fils, comme avant. **LB tenu au lancement** : montrée au balayage.
- **Les attentes sautées** (`src/cpu.c`, `ps1_spin_loop`) : une boucle du jeu qui ne fait
  qu'attendre (relire un mot de la mémoire jusqu'à ce qu'une interruption le change) n'est plus
  tournée jusqu'au prochain événement : les cycles passent d'un coup, le jeu ne voit pas la
  différence. Sur un trajet d'essai sur PC, 24 % des cycles ; sur la console, presque rien en course,
  13 à 57 % dans les menus et les chargements. **RB tenu au lancement** : tournées comme avant.
- **Le jeu** : celui que l'onglet Jeux de XenonOS lui donne, en image de disque `.bin` (secteurs
  entiers de 2 352 octets), `.img` ou `.iso` (2 048 octets). Depuis XenonOS V1.82.0, il prend aussi
  **un CD PlayStation** mis dans le lecteur de la console : un CD gravé se lit et se joue (essayé le
  18 décembre 2026) ; un original noir n'est pas détecté par le lecteur de la console (« pas de
  disque »).
- **Le BIOS** : posez le vôtre **à côté de `PS1.XOA`**, sous l'un de ces noms : `SCPH5502.BIN`
  (Europe), `SCPH5501.BIN` ou `SCPH1001.BIN` (Amérique), `SCPH5500.BIN` (Japon) ou `BIOS.BIN`.
  Celui de la région du disque est pris d'abord.
- **Le journal** : toutes les 5 s, la vitesse, les images montrées, le son envoyé et, s'il est
  étiré, la vitesse à laquelle (« SON 220500 ETIRE A 59 % »).

## Les commandes

| Manette Xbox 360 | PlayStation |
| --- | --- |
| croix ou stick gauche | croix |
| A, B, X, Y | croix, rond, carré, triangle |
| LB, RB | L1, R1 |
| gâchettes gauche et droite | L2, R2 |
| clic des sticks | L3, R3 |
| START, BACK | Start, Select |
| bouton Guide | le panneau de XenonOS (quitter : la partie est gardée) |
| Back + LB + RB ensemble | « Quitter le jeu ? » : A quitte en gardant la partie, B revient au jeu |
| X et BACK tenus au lancement | le processeur interprété (plus lent), au lieu de traduit |
| Y tenu au lancement | l'image dessinée à la fin de chaque image, comme avant (par défaut : pendant le calcul de la suivante) |
| LB tenu au lancement | l'image montrée au balayage de l'écran, comme avant (sans ligne de déchirure, plus lent) |
| RB tenu au lancement | les attentes du jeu tournées comme avant (pour comparer) |

## État

- **Sur PC** : les essais du processeur, du moteur de géométrie et de la puce de l'image passent
  tous. Le BIOS démarre jusqu'à son menu. Deux jeux de la collection de l'auteur jouent, menus et
  course compris, avec leur son et leur musique.
- **Sur la console** (17 décembre 2026) : un jeu va jusqu'à la course et se joue, à **44 % de la
  vitesse** d'une vraie PlayStation. Le calcul d'une image prend environ 38 ms pour 20 ms
  disponibles. C'est le processeur interprété qui est trop lent : environ 300 cycles de la console
  pour chaque instruction de la PlayStation.
- **Le son** (`b4003625`), essayé sur la console le 17 décembre 2026 : il sort, mais **haché** (le
  jeu à 56–60 %, environ 26 000 trames de son par seconde pour 44 100). D'où **le son étiré**
  (`9a89257d`) : sur PC, à 59 % et à 44 %, les trous disparaissent (à 44 % : 171 s de silence en
  4 786 trous avant, plus que les silences du jeu lui-même après) et une note de 440 Hz reste à
  440 Hz. Essayé sur la console le 17 décembre 2026 : continu, mais l'auteur le trouve « bof » tant
  que le jeu reste lent.
- **Le processeur traduit** (`1e60d481`), sur PC : les 79 instructions PowerPC qu'il écrit ont le même
  codage que celui de l'assembleur LLVM ; ses blocs, lancés par un modèle du processeur de la
  console (`src/ppc_sim.c`), donnent exactement la même machine que l'interprète : les essais du
  processeur, 5 000 programmes tirés au hasard (exceptions, interruptions, code réécrit en marche,
  moteur de géométrie), et un jeu de l'auteur comparé image par image sur 6 000 images jusqu'en
  course (image, mémoire, cycles). Environ 3,1 millions d'instructions PowerPC par image de jeu ;
  essayé sur la console le 17 décembre 2026 à 22 h 42 : les menus à 98–103 % de la vitesse
  (6,5 à 9 ms de calcul par image au lieu de 25 à 28), la course à 66–79 % (20 à 23 ms, dont 4 à
  6 ms à attendre le dessin de fin d'image), aucune erreur (« c'est mieux »).
- **Le dessin pendant l'image suivante** (`1b6ac2cd`) : sur PC, deux jeux de l'auteur, 6 000 et 2 000
  images, la mémoire et les cycles pareils après chaque image, la mémoire de l'image pareille une
  fois tout dessiné ; essayé sur la console le 18 décembre 2026 à 12 h 28 : les fils n'attendent plus
(« FILS 3 ATTENTE 0 »), mais le calcul ralentit : 15 ms par image dans les menus au lieu de 6,5 à 9,
26 à 31 ms en course au lieu de 20 à 23 (62–73 %). Cause probable : un fil d'aide qui partage le
cœur du processeur imité. D'où `fce6fddb` : le dessin de fin d'image par défaut
  (Y pour l'autre), et une ligne du journal toutes les 5 s, « PS1 PARTS /100 MS », qui dit où
  va le calcul d'une image (code traduit, interprète, traduction, puces, son, géométrie, envoi du
  son). Essayé sur la console le 18 décembre 2026 : CD gravé 93–100 %, course 59–71 %.
- **L'image montrée sans attendre l'écran** (`3ce95593`, avec XenonOS V1.82.7) : essayé sur la
  console le 18 décembre 2026 à 19 h 22 : **la course à 99–100 %** de la vitesse, mais l'image
  abîmée (montrée en plein balayage). XenonOS V1.82.8 la montre au balayage suivant ; essayé avec
  V1.83.0 : la course retombée à 60 % (le noyau faisait attendre le son du jeu
  pendant ce temps). Corrigé dans XenonOS V1.83.1 (le noyau guette le balayage entre deux
  demandes du programme, sans le faire attendre) ; essayé sur la console avec V1.84.0 le
  19 décembre 2026 : **la course à 99–100 %**, le son envoyé en 0,2 ms.

## Les films (19 décembre 2026)

Le décodeur des films de la PlayStation (MDEC, `src/mdec.c`), écrit d'après la description
publique de la puce (psx-spx) :

- ses deux ports (commandes et paramètres, mots décodés ; état, remise à zéro) ; les commandes
  décoder (4, 8, 15 ou 24 bits, signé ou non), tables de quantification, table d'échelle ; le
  remplissage FE00h, l'échelle 0 ; la couleur (Cr, Cb, puis Y1 à Y4) et le noir et blanc ;
- les transferts 0 (vers le décodeur) et 1 (depuis le décodeur), dans les deux ordres, par
  blocs, avec leurs drapeaux et leur interruption ; une adresse ou un compte réécrit pendant un
  transfert par blocs est repris ; un compte de 0 vaut 10000h ;
- deux choix, mesurés : la première passe de la transformée garde 3 bits de plus que ne le dit
  la description (0,60 d'écart au plus avec le calcul exact, au lieu de 1,37) ; avec la table
  d'échelle habituelle, les mêmes sommes sont faites en 22 multiplications au lieu de 64
  (résultat identique au point près) ;
- l'état du décodeur est gardé avec la partie : **une partie gardée par une version d'avant
  est refusée** (le jeu repart de zéro, la carte mémoire reste).

Sur PC : un jeu de la collection de l'auteur montre ses quatre films (1 895 images décodées en
10 000, 2 351 952 blocs), couleurs et blocs justes ; l'autre n'a aucun film sur son disque.
0,24 µs par bloc sur le PC, soit environ 4 µs estimées sur la console (environ 9 % du temps
pour un film 256 x 240 à 15 images par seconde). PS1.XOA `a84e6b0e`. **Sur la console** (19 décembre
2026) : les films du jeu passent à pleine vitesse, 4,1 à 5,3 µs par bloc (ligne « PS1 FILM 5S » du
journal).

## La carte mémoire et la partie gardée (V1.83.0)

- **La carte mémoire** : une carte de 128 Kio dans la première prise, formatée quand
  elle est neuve. XenonOS la garde pour chaque jeu, comme la mémoire d'une cartouche :
  `<le jeu>.srm` dans le dossier `Saves` à côté du jeu (la même forme que la carte des
  autres émulateurs : on peut y poser la sienne). Elle est rangée 2 s après la dernière
  écriture du jeu (sa sauvegarde finie : le jeu n'est pas retenu pendant qu'il écrit),
  et quand on quitte.
- **La partie gardée** : en quittant (bouton Guide › Quitter, ou Back + LB + RB
  ensemble puis A), toute la machine est gardée (`<le jeu>.sta`, 1 à 2 Mio) ; au
  lancement suivant, « Jouer » la reprend là où elle était, « Nouvelle partie »
  repart de zéro (la carte reste comme elle est). Il faut XenonOS V1.83.0 ou plus
  récent (des parties jusqu'à 8 Mio).
- **Le CD dans le lecteur** : sa carte et sa partie sont rangées dans le dossier
  `Saves` du dossier PlayStation de la clé, au nom du numéro du disque
  (`SLES-12345.srm`, `.sta`) ; quand une partie est gardée, XenonOS demande d'abord
  « Reprendre » ou « Nouvelle partie ». Il faut un dossier PlayStation sur la clé.
  *Pas encore essayé sur la console.*
- Une partie gardée abîmée, d'une autre version de PS1.XOA ou d'un autre disque est
  refusée : le jeu repart de zéro, la carte intacte.

## Ce qui reste

- **La vitesse** : un jeu de course à 99–100 % sur la console (19 décembre 2026) ; d'autres jeux,
  plus lourds, pourraient demander de relier les blocs traduits entre eux.
- **La seconde carte mémoire** (la première est là : ci-dessus).
- Les pistes audio d'un disque (CD-DA), le bruit et la modulation du son.
- Les images en `.cue` à plusieurs pistes.

## Construire et essayer

Depuis le dossier `port` (Windows x64, Python 3.11 ou plus récent, après
`python scripts\bootstrap.py` à la racine du dépôt) :

```powershell
python ..\..\..\sdk\xoa.py build PS1       # -> build\PS1.XOA, empreinte e5542194
```

Les essais sur PC, qui n'ont besoin ni d'un BIOS ni d'un jeu, sont dans `essais/` :

```powershell
python essais\essai_cpu.py     # le processeur, sur des programmes MIPS écrits pour l'essai (essais\mips)
python essais\essai_gte.py     # le moteur de géométrie
python essais\essai_gpu.py     # la puce de l'image
python essais\essai_etirement.py   # le son étiré, sur une note pure
python essais\essai_codage.py      # le codage des instructions PowerPC du traducteur, contre l'assembleur LLVM
python essais\essai_rec.py         # le traducteur contre l'interprète : essais du processeur, 2 000 programmes
python essais\essai_carte.py       # la carte mémoire et le pliage des parties gardées
python essais\essai_mdec.py        # le décodeur des films : contre un modèle de la puce et le calcul exact
```

Chacun finit par `TOUT EST BON` ou `RÉUSSI`. `banc.py` construit la machine pour le PC, et `desassemble.py`
écrit en clair le code MIPS d'un endroit.

L'outil qui remettait en `.bin` une image de disque rangée en `.ecm` (`outils/desecm.c`, publié
avec la V1.82.1) est retiré de ce dépôt depuis la V1.84.0, le temps de vérifier son origine.

## Les fichiers

| Chemin | Contenu |
| --- | --- |
| `src/` | la machine : `cpu.c`, `gte.c`, `gpu.c`, `spu.c` (le son), `mdec.c` (les films), `cdrom.c`, `dma.c`, `machine.c`, `sio.c` (manettes et carte), `state.c` (la partie gardée), `rec.c` (le traducteur), `ppc_sim.c` (son modèle pour les essais), `bus.c`, `ps1.h` |
| `port/PS1/` | le programme XenonOS : `main.c` (image, son, manette, disque, fils) et `sources.txt` |
| `essais/` | les essais sur PC sans BIOS ni jeu, et leurs programmes MIPS |
| `outils/desecm.c` | `.ecm` vers `.bin` |

Licence : GPL-2.0, voir `LICENSE` à la racine du dépôt. Tout le code de ce dossier est écrit pour
XenonOS : aucun fichier n'est repris d'un autre émulateur.
