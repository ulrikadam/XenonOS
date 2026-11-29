# Son (M10)

## Ce que fait M10

Le noyau produit du son : des notes en onde carrée, jouées l'une après
l'autre. Trois usages :

- l'entrée de menu « ESSAI DU SON » joue quatre notes montantes ;
- les programmes disposent des services `sound_note` et `sound_stop`
  (version 3 de `include/xo_app.h`) ;
- le jeu `COMETE` a des bruitages (début de partie, étoile, choc).

Le son sort par la même liaison que l'image : en HDMI, il faut un écran ou
un appareil qui restitue le son HDMI (haut-parleurs intégrés ou sortie
casque) ; avec un câble audio-vidéo analogique, par ses sorties audio.

## Matériel, d'après libxenon `1334a0ff…`

`drivers/xenon_sound/sound.c` : contrôleur audio à `0xea001600`, 48 kHz,
16 bits stéréo petit-boutiste. Le pilote lui donne une table de 32
descripteurs désignant chacun 2048 octets d'un anneau de 64 Kio, remplit des
descripteurs et indique lequel est le dernier valide ; le registre `+4` rend
la position de lecture.

**Ce que le noyau ne fait pas.** La mise en service de la chaîne audio
(remise à zéro du convertisseur par GPIO, activation de l'audio HDMI par I2C,
message au contrôleur d'alimentation) est faite par XeLL avant le lancement
du noyau : `source/lv2/main.c` de XeLL `b1bb00b` appelle `xenon_sound_init()`.
XenonOS s'appuie sur cet état et ne reprend que le tampon d'échantillons
(cinq écritures de registres, identiques à celles de libxenon). Si aucun son
ne sort alors que le contrôleur lit les données, c'est cette initialisation
qu'il faudra refaire dans le noyau.

## Fonctionnement (`kernel/sound.c`)

- `xo_sound_note(fréquence, durée, volume)` ajoute une note à une file de 16 :
  20 à 12000 Hz (0 = silence), 5 s au plus, volume 0 à 100 (100 = amplitude
  12000 sur 32767, comme le bip de libxenon). Les valeurs hors limites sont
  ramenées dans les limites ; une file pleine refuse la note.
- `xo_sound_pump`, appelé à chaque tour de la boucle du noyau, garde environ
  30 ms d'avance : il calcule un descripteur de 512 échantillons, le publie,
  le déclare valide. Chaque note a un court fondu d'entrée et de sortie pour
  éviter les claquements. Sans note en attente, le pilote ne touche à rien.
- Rien n'est piloté par interruption : pendant une opération longue du noyau
  (identification d'un appareil USB, lecture de la clé), le son peut
  s'interrompre brièvement.

## Diagnostic de l'essai du son

Sous le menu, deux lignes grises :

```text
SON : QUATRE NOTES ENVOYEES
SON : POSITION xxxxxxxx PUIS yyyyyyyy (LE CONTROLEUR LIT)
```

La seconde apparaît une seconde et demie plus tard. Si la position a changé,
le contrôleur consomme bien les échantillons : un silence vient alors de la
chaîne audio (écran sans haut-parleur, audio HDMI non activé). Si elle est
« INCHANGEE », le contrôleur n'a pas démarré.

## Limites

- Rapporté audible sur la console le 29 novembre 2026 (voir VALIDATION.md),
  sans précision sur la qualité. Les tests PC utilisent un contrôleur simulé
  d'après ce que suppose le pilote de libxenon.
- L'écriture qui lance la lecture reprend telle quelle une ligne de libxenon
  dont la logique n'est pas évidente (elle relit le registre de la table) :
  elle est conservée parce que c'est le code de référence qui fonctionne.
- Une seule voix, onde carrée uniquement ; pas de lecture de fichiers audio.
