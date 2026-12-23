# Le lecteur de sons, Pulsar : PULSAR.XOA (V1.15.0 à V1.17.1, jalons M146 à M149 ; V1.22.0, M154)

> Depuis V1.22.0 (le 7 décembre 2026), il s'appelle **Pulsar**, le nom choisi
> par l'utilisateur : `PULSAR.XOA`, dans le dossier `APP` de la clé (il marche
> aussi à sa racine). Avant, c'était `LECTEUR.XOA`, à la racine : le texte
> ci-dessous garde ce nom là où il raconte ces versions. La souris lui sert
> aussi : bouton gauche pause et reprise, bouton droit retour, bouton du
> milieu le morceau suivant, molette le volume.

Demandé par l'utilisateur le 6 décembre 2026 : « je veux que tu écrives un
lecteur multimédia multi format », puis ses choix : **tous les formats
audio d'abord**, **un programme LECTEUR.XOA**, et **le téléchargement de
décodeurs libres** (minimp3, dr_flac, stb_vorbis). Après l'essai de V1.15.0
sur la console (« le programme fonctionne ») : « j'ai un fichier .m4a, il
ne fonctionne pas », « il faut refaire l'interface au complet », « des
petites barres de visualisation du son », puis « Oui, avec l'AAC » (faad2
et minimp4) : c'est V1.16.0. Puis : « laisser le lecteur au second plan
tout en gardant la lecture active », « changer de musique du même dossier
sans devoir quitter », « quelques commandes du lecteur au bouton GUIDE », et
« les fichiers .wav doivent s'ouvrir aussi avec lecteur.xoa » : c'est
V1.17.0.

![Le lecteur en 720p (simulation sur PC)](images/lecteur.png)

*Image produite par le vrai code du lecteur, compilé pour un PC
(`tests/test_v1160.py`) : ce n'est **pas** une photo de la console. Elle
existe aussi en 1080p : [images/lecteur-1080.png](images/lecteur-1080.png).*

## S'en servir

1. Copier `PULSAR.XOA` dans le dossier **`APP`** de la clé USB (il est dans
   le kit, avec des sons d'exemple : `GAMME.MP3`, `GAMME.M4A`, `GAMME.FLAC`,
   `GAMME.OGG`).
2. Dans Fichiers (la clé, un disque ou le disque dur), choisir un son et
   appuyer sur A. Le noyau ouvre `LECTEUR.XOA` et lui donne ce fichier.
   Depuis V1.17.0 les WAV aussi ; sans `LECTEUR.XOA` sur la clé, un WAV est
   joué par le lecteur du noyau, comme avant.

| Bouton | Effet |
| --- | --- |
| A | pause, reprise ; à la fin, réécouter depuis le début |
| gauche, droite (V1.17.0) | le morceau précédent, le suivant, du même dossier ; « précédent » après trois secondes reprend le morceau au début |
| LB, RB | dix secondes en arrière, en avant |
| LT, RT (V1.17.0) | une minute en arrière, en avant (gâchette enfoncée aux deux tiers) |
| haut, bas | le volume, en dix crans |
| B | retour aux fichiers, sur la même ligne ; **depuis V1.88.0, la musique continue derrière le menu** (une fois le morceau terminé, ou sur un noyau plus ancien, B ferme le lecteur comme avant) |
| GUIDE | le panneau du noyau, avec les commandes du lecteur (ci-dessous) |
| souris (V1.22.0) | gauche : pause, reprise ; droit : retour ; milieu : le morceau suivant ; molette : le volume |

### B garde la musique (V1.88.0)

Sur la demande de l'utilisateur (« il faut absolument garder la lecture active
avec un appui sur B, et c'est le bouton guide qui prend le relais »), B renvoie
aux fichiers et **la musique continue** (le service `program_behind` de la
version 23). Dans le menu, le bouton guide ouvre le panneau : revenir au
lecteur, pause ou reprise, morceau suivant, morceau précédent, **avancer de
10 s, reculer de 10 s**, arrêter le lecteur. Ouvrir la radio ou un autre son
arrête d'abord ce qui joue : un seul son à la fois. Essayé sur la console le
23 décembre 2026 : « ça fonctionne ».

### Les morceaux du dossier (V1.17.0)

Le lecteur connaît le dossier du son ouvert : les sons qu'il sait lire,
**dans l'ordre de l'explorateur** (les WAV compris, les dossiers et les
autres fichiers sautés). En haut de l'écran, « Lecteur · 3 / 12 » dit la
place du morceau. **À la fin d'un morceau, le suivant commence aussitôt**,
sans silence entre les deux ; après le dernier, « Terminé ». Un son qui ne
peut pas être lu (un Opus, un WAV compressé, un fichier abîmé) est sauté ;
si plus rien de lisible ne suit, le lecteur revient au morceau entendu, là
où il en était.

### Au second plan, et le bouton GUIDE (V1.17.0)

- **Garder la musique** : GUIDE, puis « Garder ouvert, revenir au menu ».
  Le lecteur reste ouvert derrière le menu et **continue de jouer** : il ne
  dessine plus et ne lit plus la manette, il décode et donne son son. On
  peut parcourir les menus, les fichiers, regarder des images.
- **GUIDE depuis le menu**, pendant qu'il joue derrière : « En lecture :
  nom du morceau », puis « Revenir au lecteur », « Pause ou reprise »,
  « Morceau suivant », « Morceau précédent », « Arrêter le lecteur ». Les
  trois commandes du milieu laissent le lecteur derrière.
- **GUIDE dans le lecteur** : le panneau habituel, plus « Pause ou
  reprise », « Morceau suivant » et « Morceau précédent ». La musique
  continue pendant que le panneau est ouvert. Depuis V1.18.0 le panneau a
  le style de l'interface et dit « En lecture · 3 / 12 » au-dessus du titre
  ([LANCEUR.md](LANCEUR.md)).
- **Un autre son choisi dans Fichiers** pendant qu'il joue derrière : le
  lecteur le prend à la place et revient devant.
- **Où que l'explorateur aille** (V1.17.1) : le morceau continue quand on
  passe de la clé au disque dur ou à un disque, ou qu'on y revient. Un
  morceau d'un CD ou d'un DVD fait exception : il s'arrête si l'explorateur
  quitte ce disque (le disque peut être changé).
- **Une image** s'ouvre sans couper la musique (V1.17.1) : le noyau sert
  aussi le lecteur pendant qu'il lit l'image puis la prépare.
- **La musique s'arrête** (le lecteur attend, sans rien perdre) tant qu'un
  autre programme est devant, ou que le noyau joue lui-même un son (un CD,
  un WAV sans `LECTEUR.XOA`, l'essai du son), ou pendant une longue
  opération (une copie, une mesure du disque).

## L'écran (V1.16.0)

Le lecteur dessine sa propre image, dans sa mémoire, puis la donne au
noyau par morceaux (`gfx_blit`) : seules les parties qui bougent sont
redonnées (les barres trente fois par seconde, le temps quatre fois, le
reste quand il change).

- **Les lettres sont celles de l'interface** (Aileron, CC0), lissées sur
  16 niveaux, à trois tailles pour le 720p et trois pour le 1080p
  (`apps/lecteur/police.c`, fait par `scripts/make_lecteur_assets.py`, avec
  les accents dessinés comme ceux du menu) ; les pictogrammes (lecture,
  pause, avancer, reculer, volume, la note, les flèches) dans le même trait.
- **En haut** : « Lecteur », la place du morceau dans son dossier
  (« · 3 / 12 », V1.17.0), et le format dans une pastille (« AAC · 44,1
  kHz · stéréo · 160 kbit/s »).
- **À gauche, la pochette de l'album** quand le fichier en contient une
  (ID3 `APIC` des MP3, bloc `PICTURE` des FLAC, `METADATA_BLOCK_PICTURE`
  des Ogg, boîte `covr` des M4A ; JPEG ou PNG), décodée par les décodeurs du
  noyau lui-même (`kernel/jpeg.c`, `kernel/png.c`, compilés avec le
  programme), réduite au carré du milieu, coins arrondis. Sans pochette, un
  carré violet avec une note.
- **À droite** : « En lecture », « En pause » ou « Terminé · A pour
  réécouter », le titre en grand (plus petit s'il est long, puis coupé de
  « ... »), l'artiste, l'album.
- **Les barres du son** : 36 bandes de 40 Hz à 16 kHz, espacées comme
  l'oreille les entend (en proportion), qui montent aussitôt et retombent
  doucement, avec un trait qui reste un instant au plus haut. Elles
  montrent **ce qu'on entend** : les 1024 dernières images avant celle qui
  sort du haut-parleur (celles que la file du noyau garde encore sont
  décomptées), passées par une fenêtre de Hann et une transformée de
  Fourier (`apps/lecteur/spectre.c`), avant le volume.
- **La barre du temps**, arrondie, son curseur, le temps écoulé et la durée ;
  les boutons de lecture au centre, le volume à droite ; en bas, les
  boutons de la manette (A vert, B rouge, les flèches gauche et droite pour
  le morceau, LB RB, LT RT, haut et bas pour le volume).
- Pour un AAC, la phrase « Code from FAAD2 is copyright (c) Nero AG,
  www.nero.com », demandée par la licence de faad2 (section 2c de la GPL).

## Ce qui est lu

| Format | Extensions | Décodeur | Saut de dix secondes |
| --- | --- | --- | --- |
| MPEG couche III, II, I | `.MP3`, `.MP2`, `.MP1` | minimp3 | estimé (la table de Xing quand il y en a une, sinon au prorata des octets) |
| AAC dans une boîte MP4 (V1.16.0) | `.M4A` | faad2, minimp4 | exact (la trame de la boîte, puis décodé jusqu'à la bonne image) |
| AAC en trames ADTS (V1.16.0) | `.AAC` | faad2 | estimé (au prorata des octets) |
| FLAC | `.FLAC` | dr_flac | exact |
| Ogg Vorbis | `.OGG`, `.OGA` | stb_vorbis | exact (deux secondes avant, puis décodé jusqu'à la bonne image) |
| AIFF, AIFF-C | `.AIF`, `.AIFF`, `.AIFC` | le lecteur | exact |
| WAV (V1.17.0) | `.WAV` | le lecteur | exact |

- **AAC** : AAC-LC, et HE-AAC et HE-AAC v2 que faad2 sait aussi lire (leur
  fréquence vraie n'est connue qu'à la première trame : le temps compté
  suit). Cinq canaux et plus sont mélangés en deux par faad2. Un `.M4A` en
  « Apple Lossless » n'est pas lu : le décodeur d'Apple n'est pas
  compatible avec la licence de XenonOS (le lecteur le dit).
- **Fréquences** : de 4 000 à 192 000 images par seconde ; le noyau les met
  à 48 000, comme pour les WAV (la même conversion, `kernel/wav.c`).
- **Canaux** : un ou deux ; au-delà (FLAC 5.1, Vorbis 5.1), la gauche et la
  droite avant, plus la moitié du centre de chaque côté.
- **Étiquettes** : ID3v2 (2.2, 2.3, 2.4) et ID3v1 pour le MPEG, les
  commentaires Vorbis pour le FLAC et l'Ogg, `NAME` et `AUTH` pour l'AIFF,
  `©nam`, `©ART` et `©alb` pour le M4A ; le texte (Latin-1, UTF-8, UTF-16)
  est écrit avec les lettres de l'écran, `?` pour ce qu'elles n'ont pas.
- **Les WAV** (entiers de 8 à 32 bits, flottants de 32 bits) : depuis
  V1.17.0 l'explorateur les donne à `LECTEUR.XOA`, pour qu'ils prennent
  place dans le dossier comme les autres. Sans `LECTEUR.XOA` sur la clé, le
  lecteur du noyau (M38) les joue comme avant.
- **Pas encore lus** : l'Opus, le WMA, et la vidéo. Chacun demandera son
  propre accord. Un Opus, un FLAC dans un Ogg ou un Speex est nommé à
  l'écran (« Son Opus : pas encore lu »).

## Comment il marche

- **Le document** (version 11 des services, [PROGRAMMES.md](PROGRAMMES.md)) :
  `open_media` (`kernel/main.c`) note le fichier choisi (son volume, sa
  clé ou son montage, son premier amas, sa taille, son nom), cherche
  `LECTEUR.XOA` à la racine de la clé seulement, et le lance. Le programme
  lit ce fichier-là, et rien d'autre, par `doc_read` : en lecture seule,
  jamais pour un autre programme. Le document est oublié quand le programme
  se termine. Le journal ne nomme pas le fichier. **Où il est lu** (V1.17.1,
  vu sur la console avec V1.17.0 : la musique s'arrêtait dès que
  l'explorateur allait sur le disque dur) : sur la clé, par la clé
  elle-même, quoi que montre l'explorateur, tant qu'elle n'a pas été
  rebranchée ; sur le disque dur, par un montage à lui (le noyau n'écrit
  jamais sur le disque dur pendant qu'un programme est ouvert : le fichier
  ne peut pas changer) ; sur un disque, seulement tant que l'explorateur
  montre le montage où il a été ouvert.
- **Le dossier et les ordres** (version 12, V1.17.0) : `doc_next` fait du
  document le son suivant ou précédent de son dossier (relu comme
  l'explorateur le lit, 16 entrées à la fois, deux passages au plus) et dit
  sa place et leur nombre ; `orders` dit si le lecteur attend derrière le
  menu, et le dernier ordre du bouton GUIDE (pause, suivant, précédent, un
  autre son ouvert), chacun donné une fois. À chaque morceau, la mémoire
  des décodeurs du précédent est reprise d'un coup (une marque posée après
  l'image et son fond).
- **Derrière le menu** : le noyau répond au lecteur pour son son, son
  document et ses ordres, jusqu'à huit demandes par tour de sa boucle ; sa
  manette ne dit rien et son dessin est laissé de côté (il ne dessine de
  toute façon pas), son son est refusé tant qu'un autre programme est
  devant ([PROTECTION.md](PROTECTION.md)). Les autres programmes gardés
  derrière restent servis comme avant (le temps, l'attente, leurs fichiers,
  leur sauvegarde, leur mémoire).
- **Le son** : le programme décode, puis donne ses échantillons de 16 bits
  au noyau par `sound_pcm` (4 096 images au plus à la fois) ; le noyau les
  met à 48 000 images par seconde et les ajoute à la file du contrôleur
  (environ un tiers de seconde). `sound_waiting` dit ce qui reste à
  entendre : le temps affiché et les barres sont ceux qu'on entend.
- **La lecture** : par morceaux de 64 Ko au plus (un MP3, un AAC en ADTS et
  un Ogg glissent dans un tampon de 256 Ko ; le FLAC et le M4A passent par
  une fenêtre de 64 Ko), pour ne jamais retenir le noyau longtemps.
- **La mémoire** : 64 Mo empruntés au noyau (`memory_take`), sinon un peu
  moins, jusqu'à 24 Mo ; l'image et son fond y prennent deux fois la taille
  de l'écran (16 Mo en 1080p), stb_vorbis 4 Mo, le reste aux décodeurs et à
  la pochette le temps de la décoder.
- **Le programme** est sans droits, comme tous ceux du kit
  ([PROTECTION.md](PROTECTION.md)), et fait 1,2 Mo (dont 0,6 Mo de lettres).
  Ses fichiers (`apps/lecteur/`) : `main.c` (le fichier, les formats faits
  à la main, l'écran, la boucle), `dessin.c` (l'image : fond, formes
  arrondies, lettres, pictogrammes, pochette réduite, envoi au noyau),
  `spectre.c` (les barres), `police.c` (les lettres), `libc.c` et `libc/`
  (sa petite bibliothèque C : octets, mémoire, tri, les fonctions de calcul
  et les divisions de 64 bits que le processeur 32 bits demande), `mp3.c`,
  `flac.c`, `ogg.c`, `aac.c` (un décodeur chacun, à part parce que leurs
  noms se rencontreraient). Son `sources.txt` nomme ce qui est compilé avec
  lui en plus : `kernel/png.c`, `kernel/jpeg.c` et les 38 fichiers de
  faad2 (`scripts/build.py`, `app_sources`).
- **Les décodeurs** sont copiés sans aucun changement dans
  `apps/lecteur/third_party/` ([THIRD_PARTY.md](../THIRD_PARTY.md)) ; leurs
  avertissements de compilation sont tus pour eux seuls.

## Vérifié sur PC (`tests/test_v1150.py`, `tests/test_v1160.py`, `tests/test_v1170.py`, `tests/test_v1171.py`)

Le lecteur compilé pour le PC, contre un faux noyau qui garde ce qu'on lui
donne (le son, et chaque point de l'image) et le « joue » au rythme des
attentes :

- les sons faits par `scripts/make_sounds.py` (ffmpeg, à partir de sons de
  synthèse : 440 Hz à gauche, 660 Hz à droite) : le FLAC et les WAV et AIFF
  rendus **à l'échantillon près** ; le MP3 (débit constant et variable), le
  MP2, l'Ogg, le M4A et l'AAC en ADTS à plus de 18 dB du son de départ,
  chaque fréquence du bon côté ; un FLAC à six canaux mélangé comme prévu ;
- les étiquettes (titre accentué, artiste, album), la ligne du format, la
  durée, la phrase de faad2 pour les AAC seulement ;
- **la pochette** d'un MP3 (JPEG), d'un FLAC (PNG) et d'un M4A (JPEG) :
  ses quatre carrés de couleur retrouvés à leur place sur l'écran, en 720p
  et en 1080p ; le carré violet sans pochette ;
- **les barres** : un son de 1 kHz donne la plus haute dans sa bande
  (la 19e de 36), presque rien à 50 Hz ; en pause, elles retombent à zéro ;
- les sauts : dix secondes plus loin dans un FLAC, un Ogg et un M4A de douze
  secondes à la seconde près, dans un MP3 à une seconde près ; une minute
  au-delà de la fin ; la pause (rien n'est donné pendant), le volume (les
  échantillons exacts au cran 5), réécouter ;
- ce qu'il dit quand il ne peut pas : pas de document, pas de mémoire, un
  texte nommé `.MP3`, un Opus, un WAV compressé, un fichier trop court ; un
  fichier qui cesse de se lire à mi-chemin ;
- **144 fichiers abîmés** des formats de V1.15.0 et **219 M4A et AAC
  abîmés** (coupés, jusqu'à 40 octets changés au hasard, ou les tailles des
  premières boîtes faussées) : il se termine chaque fois, sans écrire hors
  de l'image ;
- l'écran entier, en 720p et en 1080p (`build/apercu-lecteur.png`,
  `build/apercu-lecteur-1080.png`, copiés dans `docs/images/`) ;
- V1.17.0 : **trois morceaux d'un dossier joués l'un après l'autre**, chaque
  échantillon une fois, sans rien entre eux, « 1 / 3 » puis « 3 / 3 » ; un
  son illisible au milieu sauté ; droite, gauche (le précédent), gauche
  après quatre secondes (le même depuis son début) ; gauche sur le premier
  et droite sur le dernier ; que des sons illisibles après (retour là où il
  en était) ; la gâchette gauche (une minute en arrière) ;
- V1.17.0, **derrière le menu** : il continue de donner son son, sans
  regarder la manette ni rien dessiner ; la pause et la reprise par le
  bouton GUIDE (rien n'est donné pendant), le morceau suivant, puis tout
  l'écran redessiné en revenant devant ; un autre son ouvert pendant ce
  temps, aussi pendant qu'il montre une erreur.

Côté noyau (V1.15.0) : les quatre requêtes vérifiées par `kernel/user.c`
avec de mauvaises adresses ; la conversion de `sound_pcm` (le code de
`main.c` compilé tel quel) **identique à celle du lecteur WAV** ; le
document lu seulement par son programme et sur son volume ; l'explorateur
qui donne au lecteur les MP3, MP2, AAC, M4A, FLAC, OGG, OGA, AIF et AIFF
(et les WAV depuis V1.17.0), et laisse le WMA non lu.

Côté noyau (V1.17.0) : les deux requêtes de la version 12 vérifiées par
`kernel/user.c` (le pas, la taille, les adresses, l'alignement) ;
`api_doc_next` et `api_orders` (le code de `main.c` compilé tel quel) sur
un dossier de 44 entrées lu par morceaux de 16 : l'ordre, les bouts, le nom
coupé, rien pour un autre programme, une clé rebranchée, un volume parti,
un dossier illisible ou un son qui n'y est plus ; deux passages au plus ;
les ordres donnés une fois, et « derrière » quand il attend.

Côté noyau (V1.17.1) : la règle du document (le code de `main.c` tel
quel) : un morceau de la clé lu par la clé quel que soit le support montré,
et plus du tout une fois la clé rebranchée ou retirée ; un morceau d'un
disque seulement sur son montage ; un morceau du disque dur par son
montage à lui. Ce montage, dans le vrai `kernel/disk.c` contre le disque
dur simulé : fait une fois, gardé quand l'explorateur change de support ou
remonte le disque dur, refait pour un nouveau document, rien d'écrit. Le
lecteur servi pendant qu'une image se lit et se prépare, et lui seul (un
programme ordinaire derrière garde sa réponse par tour) ; les deux règles
ôtées une à une sont vues.

**Console** : V1.15.0 essayée le 6 décembre 2026 (« ok le programme
fonctionne », six ouvertures, aucune faute au journal). **V1.16.0 (l'AAC,
le nouvel écran, les barres, les pochettes) et V1.17.0 (le dossier, le
second plan, le bouton GUIDE, les WAV) : essayée le 6 décembre 2026 :
la musique continue derrière le menu, mais s'arrêtait en allant chercher
une image sur le disque dur (corrigé en V1.17.1, pas encore essayée).** Le
décodage et le dessin y tournent sur un fil du processeur, sans droits :
leur vitesse n'est connue que par l'essai, comme celle du noyau qui sert
le lecteur derrière le menu pendant qu'il dessine l'interface.

## Les pistes d'un CD audio (V1.79.0)

Une piste d'un CD audio choisie dans la page du disque est donnée à Pulsar
comme un fichier : le noyau la lui présente comme le fichier WAV que sa
copie sur le disque dur donnerait (« Piste 03.wav » : 44 octets d'en-tête,
puis le son du disque, lu à mesure). « Morceau suivant » et « précédent »
passent d'une piste de son à l'autre ; les pistes de données sont sautées.
Pulsar n'a pas eu à changer. Sans Pulsar sur la clé, le lecteur du noyau
joue la piste, comme avant.

Limites : la musique s'arrête si la page des fichiers quitte le disque ou si
le disque change ; rien d'un disque n'est gardé dans « Reprendre ».

Sur la console : pas encore essayé.

## Les titres d'un CD audio (V1.80.0)

Quand MusicBrainz connaît le disque ([RESEAU.md](RESEAU.md)), le noyau range
le titre de la piste, l'artiste et l'album dans l'en-tête du fichier WAV que
la piste devient (un morceau « LIST INFO » : INAM, IART, IPRD). Pulsar les
lisait déjà dans les fichiers WAV : il les montre comme pour un fichier de
musique. Sans titres, l'en-tête est celui d'un WAV simple, comme avant. La
copie d'une piste sur le disque dur ne change pas.

Sur la console : pas encore essayé.
