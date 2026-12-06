# Images (M11)

## Ce que fait M11

- **Visionneuse.** Dans l'explorateur, A sur un fichier `.BMP` l'affiche en
  plein écran ; B revient à la liste (même pendant l'affichage).
- **Service pour les programmes.** `image_load` (version 4 de
  `include/xo_app.h`) lit une image du dossier du programme dans sa mémoire,
  prête pour `gfx_blit`.
- **Dessins dans le jeu.** `COMETE` dessine son étoile et sa comète à partir
  de `ETOILE.BMP` et `TETE.BMP` (32 × 32 pixels) quand ils sont à côté du
  programme, et garde ses carrés de couleur sinon.

Trois images d'exemple sont produites par `scripts/make_assets.py`, par
calcul et sans rien reprendre d'ailleurs : `MIRE.BMP` (mire de 320 × 180),
`ETOILE.BMP` et `TETE.BMP`.

## Formats lus (`kernel/image.c`)

Fichiers BMP **non compressés** en 8 bits avec palette, 24 bits ou 32 bits,
rangés de bas en haut ou de haut en bas, jusqu'à 4096 pixels de côté. Les
BMP 32 bits « à masques » sont acceptés dans l'ordre habituel bleu-vert-rouge.
Sont refusés avec un message : les BMP compressés (RLE), 1, 4 ou 16 bits,
l'ancien en-tête OS/2, et tout autre format (JPEG, PNG…).

Pour convertir une photo sur le PC : l'ouvrir dans Paint, « Enregistrer
sous », type « Bitmap 24 bits ». Un nom court sans accent est préférable.

Le fichier est une donnée non fiable : dimensions, position des pixels,
taille de la palette et longueur du fichier sont recoupées avant toute
lecture, et un indice de palette hors limites donne du noir.

## Affichage

L'image est centrée. Plus petite que l'écran, elle est agrandie d'un facteur
entier (jusqu'à 4) tant qu'elle tient ; plus grande, elle est réduite d'un
facteur entier en ne gardant qu'un pixel sur 2, 3… Il n'y a ni lissage ni
respect d'un rapport particulier au-delà de ces facteurs : la mire de
320 × 180 remplit exactement un écran de 1280 × 720.

Le fichier est lu dans l'ordre où il est rangé : pour un BMP ordinaire,
l'image apparaît donc du bas vers le haut. La clé fonctionne à vitesse
réduite (environ 100 à 150 Ko par seconde) :

| Image | Taille du fichier | Durée approximative |
| --- | --- | --- |
| Dessin 32 × 32 | 3 Ko | immédiat |
| Mire 320 × 180 | 173 Ko | 1 à 2 secondes |
| Photo 1280 × 720, 24 bits | 2,7 Mo | 20 à 30 secondes |

Ces durées sont des estimations, pas des mesures.

## Limites

- Rapporté fonctionnel sur la console le 29 novembre 2026 pour la mire (voir
  VALIDATION.md) ; les durées ci-dessus restent des estimations.
- Les BMP sont lus ligne par ligne ; les PNG et JPEG autrement, voir
  ci-dessous.
- Une seule image en mémoire du noyau à la fois ; pas de zoom ni de
  déplacement dans une image réduite.

## PNG et JPEG (M38)

Depuis M38 l'explorateur ouvre aussi les fichiers `.PNG`, `.JPG`, `.JPEG`
et `.JPE`, sur la clé, un disque ou le disque dur. C'est le contenu du
fichier qui décide du décodeur, pas son nom.

Un BMP se lit ligne par ligne. Un PNG ou un JPEG, non : il faut le
fichier entier, puis de la place pour l'image décompressée. Trois zones
de mémoire leur servent ; depuis M126 (V1.1.0) elles sont **empruntées au
distributeur** ([MEMOIRE.md](MEMOIRE.md)) le temps d'une image, puis
rendues, quelle que soit la façon dont l'image se termine (montrée,
arrêtée par B, illisible). Jusqu'à M125 c'étaient des zones fixes, à
`0x02000000`, `0x04000000` et `0x08000000`, qui ne servaient à rien
entre deux images.

| Zone | Taille | Contenu |
| --- | --- | --- |
| Fichier | 32 Mo | le fichier tel qu'il est sur le support |
| Travail | 64 Mo | données du PNG avant le dernier calcul |
| Image | 128 Mo | l'image, quatre octets par point |

Si le distributeur ne les a plus (des programmes en tiennent beaucoup),
l'image n'est pas lue et la page le dit : « PAS ASSEZ DE MEMOIRE LIBRE
POUR CETTE IMAGE ».

Déroulement (`view_picture` dans `kernel/main.c`) :

1. le fichier est lu par morceaux de 32 Ko, avec un pourcentage à
   l'écran ; B arrête ;
2. le décodage est confié à **un autre fil du processeur** quand il y en a
   un de libre (`xo_smp_run`) : la manette, le réseau et l'horloge
   continuent pendant ce temps ;
3. l'image est dessinée, centrée, agrandie d'un facteur entier (jusqu'à
   4) ou réduite d'un facteur entier ; réduite, chaque point de l'écran
   est la **moyenne** du carré de points qu'il remplace ;
4. B revient à la liste.

Le journal donne le temps de lecture et le temps de décodage, en
millisecondes.

### Ce qui est lu

- **PNG** (`kernel/png.c`, avec sa propre décompression « deflate ») :
  gris, gris avec transparence, couleur, couleur avec transparence,
  palette ; 1, 2, 4, 8 ou 16 bits (de 16 bits, seule la moitié forte est
  gardée). La transparence est posée sur du noir.
- **JPEG** (`kernel/jpeg.c`) : le JPEG ordinaire, dit « de base », en gris
  ou en couleur, avec les réductions de couleur habituelles (4:4:4,
  4:2:2, 4:2:0) et les marqueurs de reprise. C'est ce que produisent les
  appareils photo.

### Ce qui n'est pas lu

- JPEG **progressif** (fréquent sur le web), JPEG à quatre couleurs
  d'imprimerie, PNG **entrelacé** : refusés avec un message. Les
  réenregistrer en JPEG ou PNG ordinaire.
- Plus de 32 Mo de fichier, plus de 8192 points de côté, ou plus de
  32 millions de points : refusé. Un PNG en couleur avec transparence
  est limité à 16 millions de points environ par la zone de travail.
- L'orientation notée par les appareils photo n'est pas suivie : une
  photo prise téléphone debout s'affiche couchée.
- Dans un JPEG à couleur réduite, la couleur est répétée d'un point à
  l'autre au lieu d'être adoucie : les bords très colorés sont un peu
  moins fins qu'avec un logiciel de PC (sur la mire d'exemple, 1,5 % des
  points diffèrent visiblement de la référence).
- GIF, WebP, TIFF : non.

### Sûreté

Un fichier image est une donnée qui ne mérite aucune confiance. Les deux
décodeurs vérifient chaque longueur et chaque indice avant de s'en
servir, refusent d'écrire au-delà de la place qu'on leur donne, et
s'arrêtent sur un fichier incohérent. Les tests leur donnent des milliers
de fichiers abîmés au hasard et vérifient qu'aucun octet n'est écrit hors
des zones prévues.
