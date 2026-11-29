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
- Pas de JPEG ni de PNG : leur décodage est bien plus lourd.
- Une seule image en mémoire du noyau à la fois ; pas de zoom ni de
  déplacement dans une image réduite.
