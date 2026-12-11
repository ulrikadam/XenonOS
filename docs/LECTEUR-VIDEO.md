# Le lecteur vidéo, Cinéma : CINEMA.XOA (V1.19.0, jalon M151 ; V1.22.0, M154 ; V1.23.0, M155 ; V1.23.1 ; V1.23.2 ; V1.23.3)

> Depuis V1.22.0 (le 7 décembre 2026), il s'appelle **Cinéma**, le nom choisi
> par l'utilisateur : `CINEMA.XOA`, dans le dossier `APP` de la clé (il marche
> aussi à sa racine). Avant, c'était `VIDEO.XOA` : le texte ci-dessous garde ce
> nom là où il raconte ces versions. Sa reprise est maintenant dans
> `CINEMA.SAV` (à la racine de la clé, ou à côté de lui).

## La demande

Le 6 décembre 2026 au soir : « crée un lecteur vidéo avec la plupart des
formats communs, prendre l'accélération CPU et GPU pour le décodage, une
interface simple mais belle et adaptée, et si on quitte un film au milieu,
quand on relance le film, demander de reprendre la lecture ». Les
décisions, sur les questions posées : télécharger **FFmpeg 9.1**
(`ffmpeg-9.1.tar.xz`, ffmpeg.org, 12 557 532 octets, LGPL 2.1 ou plus) et
n'en garder que les formats utiles ; permettre le calcul vectoriel (VMX)
aux programmes (étape suivante, V1.20.0).

## Ce qu'il lit

| | |
| --- | --- |
| Fichiers | MP4, M4V, MOV, 3GP ; MKV, WEBM ; AVI ; MPG, MPEG, VOB (MPEG-PS) ; TS, M2TS (MPEG-TS) ; les DVD vidéo non protégés (V1.40.0) |
| Images | H.264 (8 et 10 bits), MPEG-4 partie 2 (Xvid, DivX 4 et 5), MPEG-1, MPEG-2, VP8, Motion JPEG, H.263 |
| Sons | AAC, MP3, MP2, MP1, AC-3 (5.1 ramené en stéréo), Vorbis, PCM, le PCM des DVD (V1.40.0), ADPCM |
| Refusés, avec un message | VP9, HEVC (H.265), AV1, WMV, le vieux DivX 3 (MS-MPEG-4) ; plus de 1920 × 1080 |

Un fichier vidéo choisi dans l'explorateur (clé, disque dur, disque)
s'ouvre avec `VIDEO.XOA`, à la racine de la clé, comme un son s'ouvre avec
`LECTEUR.XOA` : le noyau le lui donne comme son **document**
(`kernel/main.c`, `open_video`), en lecture seule, à lui seul.

## À l'écran

- **Ouverture** : le titre (le nom du fichier sans son extension) et
  « Ouverture de la vidéo... ».
- **Reprise** : si le film avait été quitté au milieu, une carte demande
  « Reprendre la lecture ? », dit où (« Vous vous étiez arrêté à 42:13 sur
  1:45:00. », avec une barre), et attend A (reprendre) ou B (depuis le
  début).
- **Pendant la lecture** : l'image remplit l'écran en gardant ses
  proportions (bandes noires sinon ; les images « anamorphiques » des DVD
  sont mises à leur vraie largeur). L'interface apparaît quatre secondes au
  début et à chaque bouton : en haut le titre et ce qu'est le film
  (« H.264 · 1280 x 720 · AAC ») ; en bas la barre de progression, le temps
  passé et la durée, et les boutons. En pause, un grand signe de pause au
  milieu.
- **Y** : une carte d'informations (image, images par seconde, son, sorte de
  fichier, images montrées et laissées, mémoire).
- **À la fin** : « Lecture terminée », A revoit le film, B quitte.

Les lettres sont celles de l'interface (Aileron, générées par
`scripts/make_video_assets.py` : trois tailles, en 720p seulement, faute de
place ; en 1080p les mêmes lettres sont utilisées).

## Les boutons

| Bouton | Effet |
| --- | --- |
| A ou START | pause, reprise |
| Croix gauche / droite | 10 s en arrière / en avant |
| LB / RB | une minute en arrière / en avant |
| LT / RT | cinq minutes en arrière / en avant |
| Y | les informations |
| Croix haut / bas | V1.23.0 : le volume, dix crans (retenu dans `CINEMA.SAV`) |
| X, avec les informations | V1.20.0 : coupe ou remet le calcul vectoriel (le film est rouvert où il était) |
| B | quitter (l'endroit est retenu) |
| Souris (V1.22.0) | gauche : pause, reprise ; droit : quitter ; milieu : les informations ; molette : le volume (V1.23.0 ; 10 s par cran avant) |

Plusieurs appuis s'additionnent : la barre montre où l'on va, et le saut se
fait 0,4 s après le dernier appui. Le bouton guide ouvre le panneau du
noyau : « Pause ou reprise », « Vidéo suivante », « Vidéo précédente » (les
autres films du même dossier, dans l'ordre de l'explorateur, `doc_next`),
« Arrêter le lecteur ». Derrière le menu, le film se met en pause.

## La reprise : CINEMA.SAV (VIDEO.SAV avant V1.22.0)

`reprise.c` garde dans la sauvegarde du programme (`CINEMA.SAV`, 512 octets
vierges à copier une fois à la racine de la clé, ou à côté de `CINEMA.XOA`)
les 30 derniers films
quittés : pour chacun une somme de son nom et sa taille (jamais le nom
lui-même), l'endroit et la durée. Un film quitté dans sa première ou sa
dernière demi-minute est oublié. Sans `CINEMA.SAV`, tout marche, rien n'est
retenu.

## Comment il est fait

| Fichier | Rôle |
| --- | --- |
| `main.c` | le programme : écrans, boutons, horloge, le noyau |
| `media.c` | FFmpeg : lecture du document par un `AVIOContext` à nous (`doc_read`), deux files de paquets (image et son), une file de trois images décodées |
| `image.c` | les couleurs YUV → RVB et la taille de l'écran en une passe (luminance bilinéaire, couleur au plus proche, tables d'entiers), en bandes faites **en même temps par les trois tâches du programme et par lui-même** |
| `couleur.c` | V1.23.1 : les images 4:2:0 de 8 bits (presque tous les films) en points de l'écran par l'unité vectorielle, trente-deux points à la fois, sans multiplication ; les mêmes sommes en entiers ordinaires, pour comparer |
| `son.c` | le son en stéréo 16 bits dans un anneau de cinq secondes ; 5.1 ramené en stéréo (centre et côtés à -3 dB, sans le caisson de basses) ; c'est l'horloge que suivent les images ; V1.23.0 : le volume, appliqué quand le son part vers le noyau |
| `fils.c` | V1.23.0 : les fils de FFmpeg (`pthread_create`, verrous, conditions) sur les tâches du programme, chacun sur une pile de 1 Mio |
| `ecran.c`, `toile.c`, `police.c` | l'interface |
| `reprise.c` | VIDEO.SAV |
| `libc.c`, `libm.c`, `rt.c`, `libc/` | la petite bibliothèque C qu'il faut à FFmpeg : mémoire (blocs à étiquettes de frontière, listes par taille, alignements ; sous un verrou depuis V1.23.0), textes, `snprintf`, `sscanf`, `strtod`, mathématiques, divisions 64 bits du compilateur |
| `ffstubs.c` | deux listes vides de transformées (double précision, entiers 32 bits) : leurs tables prendraient 768 Kio |
| `third_party/ffmpeg` | **758 fichiers de FFmpeg 9.1, inchangés** (755 avant V1.23.0 ; `third_party/FFMPEG-9.1-SHA256.txt`) |
| `ffppc.c` | V1.20.0 : les huit fonctions de mise en place PowerPC de FFmpeg que le Xenon ne peut pas faire, vides |
| `ffconfig` | les réglages écrits par le `configure` de FFmpeg pour la console (PowerPC, gros-boutiste ; avec les fils de `fils.c` depuis V1.23.0), puis pour les essais sur PC |

**L'horloge.** Les images suivent le son entendu : la fin de l'anneau, moins
ce que l'anneau et le noyau (`sound_waiting`) tiennent encore. Sans son, ou
avant lui, l'horloge de la console. Une image en retard de plus de 120 ms
est laissée (au plus une sur deux, pour que l'image bouge toujours) ; si
plus d'une image sur quatre est laissée pendant deux secondes, le décodage
s'allège (le filtre de boucle des images que rien ne référence, puis de
toutes, et ces images-là sautées), et revient quand il suit.

**La place.** Un programme tient dans 4 Mio, pile comprise : FFmpeg réduit
aux formats utiles, compilé avec une section par fonction et lié avec
`--gc-sections` (les lignes `inclure` et `lien` de `sources.txt`, nouvelles,
`scripts/build.py` et `sdk/xoa.py`), trois fichiers de code H.264 et MPEG-4
très déroulé compilés en `-Os` : `VIDEO.XOA` fait 2,7 Mo et occupe 3 750 Kio
sur 4 032. La mémoire de FFmpeg et des images est empruntée au noyau au
lancement (`memory_take`, de 160 Mo en descendant jusqu'à 32), plus l'image
de l'écran.

**Prudence sur la console.** Deux réglages de FFmpeg sont coupés, faute de
les avoir vus marcher sur le Xenon : les lectures de mots non alignés
(`HAVE_FAST_UNALIGNED 0`) et l'instruction `dcbzl` (`HAVE_DCBZL 0`).

## Le calcul vectoriel (V1.20.0, jalon M152)

Le lecteur demande la version 13 des services : l'unité vectorielle du
processeur (AltiVec) lui est ouverte (`docs/PROTECTION.md`). FFmpeg est
configuré avec AltiVec (`HAVE_ALTIVEC 1`), mais **le Xenon n'a pas toutes
les instructions d'AltiVec** : son unité (VMX128) n'a ni les
multiplications entières ni les sommes en travers. Chaque fichier
PowerPC de FFmpeg a été compilé pour la console et ses instructions
lues une à une :

| Compilés avec AltiVec | Laissés en C (instructions absentes du Xenon) |
| --- | --- |
| copies et moyennes de demi-pixels (`hpeldsp`, MPEG-1, MPEG-2, MPEG-4, et les copies du H.264), blocs vidés (`blockdsp`), préchargement (`videodsp`), son MP1/MP2/MP3 (`mpegaudiodsp`), Vorbis, calcul à virgule (`float_dsp` : AAC, AC-3, Vorbis) | H.264 : filtres des quarts de pixel, chrominance, pondération (`h264qpel`, `h264chroma`, `h264dsp`) ; IDCT (`idctdsp`) ; MPEG-4 GMC ; quantification inverse (`mpegvideo`) ; VP8 ; comparaisons (`me_cmp`) |

`scripts/build.py` refuse un programme vectoriel qui contient une de ces
instructions : VIDEO.XOA n'en contient aucune (`tests/test_v1200.py`).
**Le H.264 n'y gagne donc presque rien** : ses fonctions les plus
lourdes sont parmi celles que le Xenon ne peut pas faire. Les écrire
autrement (par le calcul à virgule, sans multiplication entière) serait
possible, mais rien sur ce PC ne peut faire tourner du code AltiVec pour
le vérifier : ce n'est pas fait.

**L'interrupteur.** Y montre les informations, dont « Calcul vectoriel :
AltiVec (X : couper) » ; X coupe alors les fonctions AltiVec de FFmpeg et
rouvre le film à l'endroit où il était (« coupé (X : remettre) »). Tenir X
en choisissant le film dans l'explorateur le coupe aussi, dès le départ :
c'est le recours si le calcul vectoriel faisait une faute sur la console.
Le choix est gardé dans `VIDEO.SAV` (octet 488, après les endroits).

**La puce graphique** n'a pas de décodeur vidéo. Dans cette version elle
n'intervient pas : l'image est mise à la taille de l'écran par le
processeur. (L'agrandir par la 3D des programmes est possible plus tard.)

## Le noyau

- `kernel/files.c` : `xo_files_watchable` (les sortes « VIDEO » ; WMV
  devient « VIDEO WMV », montrée mais pas jouée) ; A sur un film rend 19 ;
  deux messages : « CETTE VIDEO SE LIT AVEC VIDEO.XOA, A COPIER A LA RACINE
  DE LA CLE USB. » et « UN AUTRE LECTEUR ATTEND DERRIERE LE MENU : ARRETEZ-LE
  D'ABORD (BOUTON GUIDE). ».
- `kernel/menu.c` : 19 → `XO_ACTION_VIDEO`.
- `kernel/main.c` : `open_video` (comme `open_media`, `VIDEO.XOA` à la racine
  de la clé seulement, le nom du film jamais dans le journal) ;
  `document.video` ; un seul document à la fois : chaque lecteur refuse le
  document de l'autre pendant que l'autre attend derrière le menu ;
  `api_doc_next` passe d'un film à l'autre du dossier ; le panneau dit
  « Vidéo suivante » et « Vidéo précédente » (`media_next`,
  `media_previous`).
- Rien d'autre : les services des programmes restent à la version 12.

## Les essais sur PC (`tests/test_v1190.py`)

Le programme entier (ses fichiers, sa bibliothèque C et les fichiers de
FFmpeg) compilé pour le PC, avec les réglages « PC » de `ffconfig`, joue
contre le faux noyau des essais du lecteur de sons :

- chaque échantillon de `tests/videos` (`scripts/make_video_samples.py` : la
  mire animée et des sons de FFmpeg) joué jusqu'au bout, au bon rythme,
  toutes ses images montrées, la durée exacte du son ;
- les images comparées à celles d'un FFmpeg ordinaire (écart moyen de moins
  de 9 sur 255) ; la place à l'écran (4:3 entre bandes noires, anamorphique
  en 16:9) ;
- le 5.1 écouté : chaque côté a ses canaux, pas le caisson, rien d'écrêté ;
- la pause, les sauts, la reprise (VIDEO.SAV écrite, relue, la question,
  A et B), les ordres du bouton guide (film suivant, derrière le menu) ;
- les refus (VP9, HEVC, un texte, pas de document, pas de mémoire), une clé
  retirée pendant la lecture, des films abîmés et coupés : jamais de faute,
  jamais d'écriture hors de l'image ;
- en 1080p, et avec les trois tâches (la même image qu'avec une seule) ;
- la bibliothèque C seule, contre Python : mise en forme des nombres,
  lecture des nombres, mathématiques (à 1e-12 près), 6 000 réservations et
  libérations mêlées.
- Les fichiers de FFmpeg sont comparés à leur liste d'empreintes.

## Les mesures dans le journal (V1.21.1)

Après le premier essai sur la console (7 décembre 2026 : « pour une petite
vidéo ça passe, pour un mkv de 20 min un peu saccadé, pour un avi de 47
min très légèrement saccadé ») et la réponse « Oui, mesure d'abord », le
lecteur écrit dans le journal du noyau (par son texte, que le noyau y
envoie) **où passe son temps**, sans jamais nommer le film :

- au début du film : `VIDEO : H.264 1280X720 23,97 IPS` puis le
  conteneur, le son et le nombre de tâches ;
- toutes les 5 s de lecture :
  - `VIDEO 5S : DECODEES n MONTREES n LAISSEES n ALLEGE n` ;
  - `VIDEO MS/IMAGE : DECODE a+b SON s LECTURE l` : les millisecondes par
    image décodée, pour donner les paquets au décodeur (a), en recevoir
    les images (b), le son, la lecture et le démontage du fichier ;
  - `VIDEO MS/IMAGE : CONVERSION c ECRAN e, MS/5S : SON DONNE d` : par
    image montrée, la mise à la taille de l'écran (le programme et ses
    tâches) et l'envoi au noyau ; le temps de donner le son ;
  - `VIDEO : OCCUPE o %, RETARD r MS, LU k KO/S, t TOURS` : la part du
    temps passée à travailler, le plus grand retard d'une image montrée,
    le débit lu sur le support ;
  - V1.23.1 : `VIDEO : FILS n, VECTEURS OUI, COPIE k MS/IMAGE` : les fils
    qui décodent, les couleurs par l'unité vectorielle ou non, et la part
    de `ECRAN` qui est la copie vers l'image du noyau (le reste : l'attente
    du retour d'image et la copie vers l'écran). `ALLEGE` va de 0 à 3.

L'horloge est celle du processeur (49 875 000 coups par seconde), lue par
le programme lui-même (`mftb`, relue si son mot bas vaut 0, comme le fait
Linux sur les processeurs du Cell et du Xenon) : la mesure ne demande rien
au noyau. Essai sur PC : `tests/test_v1190.py` (`MeasureTests`).

## Le volume et le décodage sur plusieurs fils (V1.23.0, jalon M155)

Après les mesures sur la console (un MKV 720p en H.264 : 48 à 82 ms de
décodage par image, donc 7 à 10 images par seconde), la demande : « oui
pour les deux corrections vidéo » et « pas de contrôle du volume sur le
lecteur vidéo ».

**Le volume.** La croix haut et bas, ou la molette : dix crans, de 0 (muet)
à 10 (le son tel qu'il est). Chaque cran compte au carré (5 donne un quart
de l'amplitude), pour que l'oreille les entende égaux. Le volume s'applique
au son **quand il part vers le noyau** : s'il s'appliquait au décodage, le
changement s'entendrait après les 1,7 s de son déjà prêtes. La ligne du bas
de l'écran montre « Volume 7 » et dix barres. Il est retenu dans
`CINEMA.SAV` (les bits 8 à 11 du mot des réglages) ; une sauvegarde
d'avant V1.23.0 donne le volume entier.

**Plusieurs fils.** Pour un film d'au moins trois quarts de 1280×720
points, FFmpeg décode plusieurs images à la fois (`FF_THREAD_FRAME`) :
sur toutes les tâches du programme sauf une (deux sur trois sur la console) ;
la dernière tâche et le programme lui-même mettent l'image à la taille de
l'écran. Un film plus petit est décodé sur un seul fil et garde ses trois
tâches pour cette mise à la taille (c'est l'écran qui le limite).

- `fils.c` donne à FFmpeg ce qu'il demande de POSIX : un fil est une tâche
  du programme, sur une pile de 1 Mio prise dans sa mémoire (celle d'une
  tâche, 64 Kio, ne suffit pas à FFmpeg) ; un verrou est un mot pris à tour
  de rôle (un échange atomique), une condition un nombre que chaque signal
  avance. Celui qui attend baisse la priorité de son fil (l'indication du
  processeur), pour que l'autre fil de son cœur aille à pleine vitesse.
- La mémoire du programme (`malloc`, `free`, `realloc`) est prise sous un
  verrou, puisque plusieurs fils la demandent.
- Trois fichiers de FFmpeg de plus, inchangés : `libavcodec/pthread.c`,
  `pthread_frame.c`, `pthread_slice.c`.

**Le noyau.** Pendant que les tâches tournent, le programme continue de
jouer : le noyau lui sert maintenant ce qui ne prend que des données (le
son, l'image, les octets du film, les ordres du panneau, le texte de ses
mesures), jamais un nom ([PROTECTION.md](PROTECTION.md)).

**V1.24.0 : la première étape de la vidéo par la puce est un essai de
l'Atelier** (« La puce pour la vidéo (essai) », [VALIDATION.md](VALIDATION.md)).
La puce agrandit et lisse déjà le fond de l'interface à chaque image
(V1.8.0) : l'essai lui donne une image de film de sa propre taille, la
vérifie et la chronomètre. **Réussi sur la console le 8 décembre 2026** :
aucun écart, 1,06 ms par image, 60 images par seconde ; une image montrée
à sa taille doit être donnée sans lissage. Cinéma écrira donc ses images
droit dans une telle image (étape 2) : plus de recopie par le processeur
(9 à 10 ms par image aujourd'hui), plus d'agrandissement par lui.

**V1.25.0 : l'étape 2, réussie sur la console le 8 décembre 2026** (un film 720p : toutes ses images montrées, toutes par la puce, le processeur à 41-47 % au lieu de 86-100 %). V1.25.1 : l'interface ne reste qu'une seconde au départ et s'en va dès que le film repart.
Cinéma convertit l'image du film à sa propre taille, droit dans une image
que la puce lit (`film_show`, version 15 des services), et la puce la met à
la taille de l'écran : plus d'agrandissement ni de recopie par le
processeur. Sans l'interface par-dessus seulement (avec elle, le chemin du
processeur) ; refusée trois fois, la puce n'est plus demandée. Le journal
dit « VIDEO : PAR LA PUCE n SUR m ».
Depuis V1.26.1, un programme peut demander l'agrandissement **sans
lissage** en ajoutant `XO_FILM_SHARP` à la largeur montrée (toujours la
version 15) : les gros points restent nets, comme pour l'émulateur XNES
0.3. Cinéma, lui, garde le lissage.

**Ce qui suit date d'avant V1.24.0** (gardé pour l'histoire) : l'image mise à la taille de l'écran par la puce
graphique.** Elle déchargerait les processeurs de la conversion, mais le PC
ne dessine pas la 3D (les essais n'y voient que les commandes), le noyau ne
lit encore ses textures qu'au point le plus proche, et les conventions de
libxenon pour ces textures ne se vérifient que sur la console. Le noyau y
est prêt (la règle des tâches ; la 3D lâchée par un programme envoyé
derrière le menu) : elle viendra après un essai sur la console.

**Essais sur PC** (`tests/test_v1190.py`) : les crans, le moment où le
changement s'entend (dans la demi-seconde), la sauvegarde ; un film 720p
décodé sur un, deux et trois fils donne les mêmes images au point près,
avec jusqu'à trois tâches en même temps.

## L'image jusqu'à l'écran, plus vite (V1.23.1)

Avec V1.23.0 la console décodait enfin le 720p H.264 à 25 images par
seconde, mais n'en montrait que 7 à 11 : par image montrée, 15 ms de
couleurs et 27 ms d'écran, sur le fil du programme, qui attendait déjà les
décodeurs 20 ms par image. « Les vidéos doivent être très fluides. »

**Les couleurs (`couleur.c`).** Les tables de `image.c` coûtaient environ
110 cycles par point sur le Xenon (des lectures en mémoire à chaque point).
Le calcul passe par l'unité vectorielle : seize valeurs à la fois, deux
rangées de l'image avec la rangée de couleur qu'elles partagent.

- **Pas de multiplication** : l'unité vectorielle du Xenon n'en a pas pour
  les entiers. Chaque facteur (1,596 ; 0,392 ; …) est écrit en binaire sur
  neuf chiffres, de 2 à 1/128, et la valeur est ajoutée une fois par
  chiffre à 1, décalée d'autant. Les valeurs portent six ou sept bits de
  plus pour que les décalages ne perdent presque rien : 2 niveaux d'écart
  au plus avec les vraies couleurs (BT.601 et BT.709, étendue limitée ou
  pleine).
- **Les vecteurs du compilateur**, pas les instructions d'un processeur :
  les mêmes lignes donnent de l'AltiVec sur la console et du SSE sur le
  PC. Les essais du PC les comparent, point pour point, aux mêmes sommes en
  entiers ordinaires (`couleur_reference`). `scripts/build.py` refuse le
  programme s'il contenait une instruction que le Xenon n'a pas.
- **Vérifié sur la console à chaque démarrage** (`couleur_prepare`) : 64
  points de toutes les valeurs, les quatre sortes, les cinq mélanges, par
  les vecteurs puis par les entiers. Un seul écart et `image.c` garde ses
  tables ; le journal dit `VECTEURS NON`. X (avec les informations) coupe
  les vecteurs comme avant.
- **Une autre taille que celle du film** : chaque rangée du film est mise
  une fois à la largeur montrée, deux rangées sont mélangées par quarts
  pour une rangée montrée, la couleur prise au plus proche pour chaque paire
  de points ; puis le même calcul.
- Les images de 10 bits, 4:2:2, 4:4:4 ou grises gardent les tables.

**La copie du noyau (`kernel/gfx.c`).** L'image de l'écran est faite de
tuiles de 32 × 32 points rangés dans un ordre à elles ; dans une tuile,
quatre points à partir d'un multiple de quatre sont quatre mots de suite.
`xo_gfx_blit` écrit donc quatre points à la fois (un mot retourné par
instruction), après l'avoir vérifié sur sa table.

**Les fils, le départ, les retards.**

- Un film lourd (dès 960 × 540) est décodé sur les trois tâches ; le fil du
  programme fait les couleurs, quelques millisecondes.
- Le son attend les images au départ et après chaque saut : aucun n'est
  donné tant que la file d'images (quatre) n'est pas pleine, trois
  secondes au plus.
- Une image en retard de plus de 120 ms n'est laissée que si une plus
  récente attend déjà (ou, à plus de 400 ms, pour garder quatre images par
  seconde) : la montrer ne coûte plus rien aux décodeurs.
- L'allègement : 1, le filtre de boucle des images que rien ne référence ;
  2, de toutes ; 3, ces images-là sautées. Un H.264 lourd commence à 2 ; un
  niveau est rendu après 8 s sans retard, et n'est plus rendu pour ce film
  s'il a fallu le reprendre dans les vingt secondes.
- Le son est donné au noyau toutes les 8 ms au plus, et le temps de travail
  se lit sur l'horloge du processeur : moins de demandes au noyau par tour.

**Essais sur PC** : `tests/test_v1231.py`, `tests/test_gfx.py`.

**Pas encore mesuré sur la console.** Ce qui peut encore limiter : le
décodage du H.264 lui-même, en C ordinaire sur le Xenon (les fonctions
vectorielles de FFmpeg multiplient) ; l'attente du retour d'image et la
copie vers l'écran, environ 16 ms par image pendant lesquelles le programme
attend le noyau.

## L'image suivante préparée pendant que l'écran montre (V1.23.2)

Avec V1.23.1 la console montre le 720p à 20 à 25 images par seconde, mais
le fil du programme est occupé à 100 % : 6 ms de couleurs, 9 ms de copie
vers l'image du noyau, puis 16 ms pendant lesquelles il attend que le noyau
ait attendu le retour d'image et copié l'image vers l'écran.

- **Le noyau répond à `gfx_present` avant de le faire.** Le programme
  repart tout de suite ; s'il demande autre chose avant que l'image soit
  montrée, cette demande attend, comme avant.
- **Cinéma fait alors les points de l'image suivante** dans sa toile
  (`prepare_la_suivante`), sans rien demander au noyau entre les deux. À son
  heure, l'image n'a plus qu'à être copiée et montrée. Si l'interface doit
  être redessinée entre-temps, l'image à l'écran est refaite, et la suivante
  préparée de nouveau.
- Pas de repos dans un tour qui a montré une image : le noyau est encore en
  train de la montrer, le repos ne commencerait qu'après.
- V1.23.3 : l'allègement se décide sur la part de son temps que le fil du
  programme passe dans le décodeur, mesurée toutes les deux secondes : plus
  d'un tiers avec des images en retard, un niveau de plus ; moins d'un
  sixième pendant huit secondes, un niveau rendu. (V1.23.2 regardait si une
  autre image attendait derrière celle en retard : sur la console, le 720p
  y a perdu son allègement et la moitié de ses images.)
- Dans le journal, `ECRAN` ne compte plus que la copie (`COPIE`) : le reste
  se fait sans que le programme attende.

Sur la console (V1.23.2, le 7 décembre 2026) : les AVI sont montrés à 125
images sur 125, 8 à 33 ms de retard au plus. Le 720p attend V1.23.3.

## Les MP4 lus par morceaux de 64 Ko (V1.39.0)

Sur la console, le 9 décembre 2026, un film MP4 lu sur le NAS est resté figé
une minute. Rejoué sur le PC (Cinéma compilé pour le PC, le fichier lu sur
le NAS sans être copié), la cause s'est montrée : pour un fichier qu'il ne
sait pas nommer (Cinéma lui donne ses octets lui-même), le lecteur MP4 de
FFmpeg (`ff_configure_buffers_for_index`, dans `seek.c`) agrandit sa mémoire
de lecture au double du plus grand écart entre deux pistes dans le fichier,
jusqu'à 16 Mo, et règle son « saut court » à la moitié ; puis il remplit
cette mémoire d'un coup à chaque saut. Dans ce film, deux pistes de
sous-titres étaient rangées quatre à cinq minutes plus loin que leur
moment : 16 Mo lus d'un coup, une seconde sur la clé, une demi-minute sur
le NAS. Même un MP4 bien rangé y perdait : deux secondes de film lues d'un
coup.

Depuis la V1.39.0, juste après l'ouverture, Cinéma remet cette mémoire à
lire 64 Ko à la fois et le saut court à 32 Ko, la valeur de FFmpeg
(`media_ouvre`, avec les champs de `avio_internal.h` : les fichiers de
FFmpeg ne changent pas), et ne lit plus les pistes qu'il ne joue pas (les
autres sons, les sous-titres : `AVDISCARD_ALL`). Sur ce film, 78 Mo lus au
lieu de 210 pour les quatre premières minutes, et plus jamais plus de 64 Ko
d'un coup. Seuls MP4 et MOV étaient concernés : AVI, MKV, MPG et TS lisent
comme avant.

## Les DVD vidéo (V1.40.0)

Demandé le 9 décembre 2026 : « tu vas implémenter la lecture de DVD
vidéo ». Ce qui se lit : les DVD **non protégés** (gravés, faits maison,
d'un caméscope ou d'un enregistreur de salon), dans le lecteur de la
console, et un DVD copié tel quel dans un dossier (sur la clé, le disque dur
ou le lecteur réseau : un dossier `VIDEO_TS`).

**Comment s'en servir** : Multimédia › CD et DVD (ou Fichiers › Disque),
puis le dossier `VIDEO_TS`, que le navigateur montre comme « DVD vidéo ».
En y entrant, le curseur est déjà sur le **film principal** : A le lance.
Les autres fichiers disent ce qu'ils sont (« Autre film du DVD » pour un
bonus, « Suite du film », « Menu du DVD », « Index du DVD »).

**Comment c'est fait** : un DVD range chaque film en morceaux d'1 Go au
plus, `VTS_nn_1.VOB`, `VTS_nn_2.VOB`... (`nn` est le numéro du « titre »,
`VTS_nn_0.VOB` son menu). `kernel/vob.c` rassemble les morceaux qui se
suivent et le noyau les donne à Cinéma comme **un seul document**, lu d'un
morceau à l'autre sans coupure ; le film principal est le titre dont les
morceaux sont les plus gros. Les fichiers d'index (IFO) ne sont pas lus :
pas de menus, pas de chapitres. Un film peut dépasser 4 Go : la version 17
des services (`doc_size_far`, `doc_read_far`) le lit au-delà, et Cinéma
compte ses positions sur 64 bits.

**Les DVD protégés** : avant de donner le film, le noyau en lit les
premiers paquets (au plus 64, 128 Ko). CSS chiffre les paquets d'image et de
son et le dit dans deux bits de leur en-tête ; un paquet ainsi marqué, ou un
début de film que le lecteur refuse de lire, et le film est refusé avec un
message. Aucune commande nouvelle n'est envoyée au lecteur pour cela : il
lit, comme avant. Lire un DVD protégé demanderait de lui envoyer les
commandes d'authentification (REPORT KEY, SEND KEY) et de casser CSS : ce
n'est pas fait, c'est une décision à prendre.

**Le son** : l'AC-3 (Dolby Digital, ramené en stéréo) et le MP2 étaient
déjà lus ; le son PCM des DVD (LPCM) l'est depuis V1.40.0 (`pcm-dvd.c` de
FFmpeg 9.1). Pas le DTS (un DVD qui en a porte toujours une piste AC-3,
choisie alors).

**Pas encore essayé sur la console.** La vitesse du lecteur sur un DVD
n'est pas connue : 460 Ko/s avaient été mesurés sur un CD de données, et un
DVD vidéo demande en moyenne 600 à 750 Ko/s. Le journal le dira.

## Limites, honnêtement

- **Sur la console** (V1.21.1 et V1.22.0, le 7 décembre 2026) : un AVI SD
  passe, très légèrement saccadé (c'est l'envoi à l'écran qui le limite) ;
  un MKV 720p en H.264 tournait à 7 à 10 images par seconde sur un fil.
  Le décodage sur plusieurs fils de V1.23.0 n'y a **pas encore été
  essayé** ; le 1080p H.264 restera sans doute trop lent (le décodage
  s'allège alors, au prix de saccades).
- Pas de sous-titres, pas de choix de piste son, pas d'Opus (il demanderait
  la bibliothèque de rééchantillonnage de FFmpeg), pas de VP9 ni de HEVC.
- Les DVD du commerce sont chiffrés (CSS) : ils ne se lisent pas, et le
  noyau le dit (V1.40.0) ; le lecteur de disques n'envoie aucune commande de
  clé. Un DVD non protégé se lit sans ses menus ni ses chapitres : son film
  principal, ou un autre de ses titres choisi dans le dossier.
- En pause, le dernier tiers de seconde de son déjà donné au noyau est
  encore entendu.
