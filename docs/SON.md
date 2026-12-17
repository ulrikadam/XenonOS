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
  La valeur écrite contient donc l'adresse de la table. Les onze noyaux
  essayés sur la console de la V1.49.0 à la V1.61.0 rangeaient la table à
  onze adresses (0x270600 à 0x282600) et le son a toujours marché : ces
  bits-là ne comptent pas. Depuis V1.62.0, un essai (`tests/test_v1620.py`)
  échoue si un noyau la range ailleurs : il faut alors écouter le son sur
  la console avant d'élargir la règle.
- Une seule voix, onde carrée uniquement, pour les notes (`sound_note`).
  Depuis V1.15.0, un programme donne aussi son propre son (`sound_pcm`) :
  [LECTEUR.XOA](LECTEUR.md) lit ainsi les MP3, FLAC, Ogg Vorbis et AIFF, et
  depuis V1.16.0 l'AAC (`.M4A`, `.AAC`).

## Fichiers son WAV (M38)

Depuis M38 l'explorateur joue les fichiers `.WAV` de la clé, d'un disque
ou du disque dur. La page est celle du lecteur de CD : A met en pause,
haut et bas règlent le volume, LB et RB sautent de dix secondes, B
arrête. **Depuis V1.17.0**, un WAV s'ouvre avec [LECTEUR.XOA](LECTEUR.md)
quand il est à la racine de la clé (les morceaux du dossier, le second
plan) ; ce lecteur-ci ne sert plus que sans lui.

- **Ce qui est lu** (`kernel/wav.c`) : le son non compressé (« PCM ») en
  8, 16, 24 ou 32 bits, de 4 000 à 192 000 images par seconde, à un ou
  plusieurs canaux (les deux premiers sont joués ; un seul canal va des
  deux côtés).
- **Changement de vitesse** : la console joue 48 000 images par seconde.
  Chaque image jouée est placée sur la droite qui joint les deux images
  voisines du fichier, comme pour les CD.
- **Lecture au fil de l'eau** : le fichier n'est jamais chargé en entier,
  seulement 8 Ko à la fois. Sa taille ne compte donc pas.
- **Ce qui n'est pas lu** : les WAV compressés (ADPCM, MP3 dans un WAV) et
  ceux en nombres à virgule. Le message le dit. Depuis V1.15.0, les MP3,
  MP2, MP1, FLAC, Ogg Vorbis et AIFF sont lus par le programme
  [LECTEUR.XOA](LECTEUR.md), et depuis V1.16.0 l'AAC et le M4A ; l'Opus et
  le WMA ne le sont pas encore.

Limite à connaître : un son de la qualité d'un CD demande 172 Ko par
seconde. La clé USB est lue à vitesse réduite (docs/USB.md) ; si elle ne
suit pas, le son hache. Le journal compte ces retards (« SON : RETARDS »).
Deux sons d'exemple sont fournis pour le savoir : `GAMME.WAV` (léger,
43 Ko par seconde) et `GAMME44.WAV` (qualité CD).

## Les sons de l'interface (V1.78.0)

Le menu a ses propres sons, fabriqués par le noyau (`kernel/chime.c`) : rien
n'est enregistré, rien n'est repris d'une console. Chaque son est une courte
liste de notes ; une note est une sinusoïde et son octave, qui monte en
3 ms et descend lentement. Cinq sons : la croix (une note brève), LB et RB
(deux notes qui montent), A, B, et l'accord du démarrage (trois secondes,
joué une fois quand le menu prend l'écran).

Le noyau demande le son bloc par bloc (512 échantillons, 48 kHz, les deux
voies pareilles) et donne chaque bloc au pilote quand il a de la place :
jamais d'attente. Un nouveau son prend la place du précédent. Aucun son du
menu pendant qu'un programme est ouvert : le son est alors le sien.

Réglages › **Son** : « Sons du menu » (Non, Doux, Forts) et « Son du
démarrage » (Oui, Non), gardés avec les autres réglages.

Sur la console : pas encore entendus.
