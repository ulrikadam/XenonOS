# XenonOS

Un petit système d'exploitation pour la Xbox 360, démarré par XeLL, écrit en
C et en assembleur PowerPC. Il a sa propre interface en 720p ou 1080p, en
français ou dans 21 autres langues. Il lit
les clés USB, le disque dur interne, les disques et les dossiers partagés
d'un NAS. Il joue la musique, les vidéos et les DVD vidéo, se connecte au
Wi-Fi, range vos jeux par console et les donne à des émulateurs, et lance ses
propres programmes `.XOA`. Ni Linux, ni code ou kit de Microsoft, ni libxenon
lié.

*English version: [README.md](README.md). L'interface et la documentation
détaillée de [`docs/`](docs) sont en français.*

> **État : projet de loisir, V1.51.1 (11 décembre 2026).** Il tourne sur les
> deux Xbox 360 S de l'auteur (cartes « Trinity » et « Corona ») ; les autres
> modèles ne sont pas essayés. Il ne remplace pas le système de la console,
> il ne lance pas les jeux Xbox 360 et ne contient aucune faille : la console
> doit déjà savoir démarrer XeLL. Les fichiers tout prêts sont sur la
> [page des versions](https://github.com/ulrikadam/XenonOS/releases) ; voir
> [docs/INSTALLATION.md](docs/INSTALLATION.md).

## Sommaire

- [Sur une vraie console](#sur-une-vraie-console)
- [En bref](#en-bref)
- [Ce qu'il fait](#ce-quil-fait)
- [Jeux et émulateurs](#jeux-et-émulateurs)
- [Les programmes livrés](#les-programmes-livrés)
- [Installer](#installer)
- [Ranger sa clé USB](#ranger-sa-clé-usb)
- [S'en servir](#sen-servir)
- [Écrire vos programmes](#écrire-vos-programmes)
- [Compiler](#compiler)
- [Sûreté et vie privée](#sûreté-et-vie-privée)
- [Comment c'est essayé](#comment-cest-essayé)
- [Limites connues](#limites-connues)
- [La documentation](#la-documentation)
- [Historique](#historique)
- [Comment il est fait](#comment-il-est-fait)
- [Remerciements](#remerciements)
- [Licence](#licence)

## Sur une vraie console

Photos de la console de l'auteur avec la V1.36.0 (une adresse à l'écran est
masquée) :

| Démarrage | Accueil | Programmes |
| --- | --- | --- |
| ![Écran de démarrage, 1080p](docs/images/photos/photo-console-demarrage-1080p.jpg) | ![Accueil](docs/images/photos/photo-console-accueil.jpg) | ![Programmes](docs/images/photos/photo-console-programmes.jpg) |
| **Multimédia** | **Jeux** | **Démarrage, connexion au Wi-Fi** |
| ![Multimédia](docs/images/photos/photo-console-multimedia.jpg) | ![Jeux](docs/images/photos/photo-console-jeux.jpg) | ![Connexion au Wi-Fi](docs/images/photos/photo-console-demarrage-wifi.jpg) |

D'autres pages, dessinées sur un PC par le code même du noyau (ce ne sont pas
des photos ; les noms et valeurs y sont inventés) :

| Lecteur de sons | Réglage du lecteur réseau | Disque dur |
| --- | --- | --- |
| ![Lecteur de sons](docs/images/lecteur-1080.png) | ![Lecteur réseau](docs/images/interface-lecteur-reseau.png) | ![Disque dur](docs/images/interface-fichiers-disque.png) |
| **Clavier à l'écran** | **Matériel** | **Réglages** |
| ![Clavier](docs/images/interface-clavier.png) | ![Matériel](docs/images/interface-materiel.png) | ![Réglages](docs/images/interface-reglages.png) |

## En bref

- **Démarrage** : un noyau nu lancé par XeLL, ou par son propre petit
  chargeur à la place de l'écran bleu de XeLL. Menu en une vingtaine de
  secondes, Wi-Fi compris.
- **Interface** : sept sections, en 720p ou 1080p, en français ou dans 21
  autres langues de l'alphabet latin. Elle se pilote à la manette, au
  clavier USB ou à la souris, et ses réglages sont gardés sur la clé.
- **Fichiers** : clé USB, disque dur interne, disques de données, CD audio et
  partages d'un NAS (SMB 2, en lecture seule). On peut copier, déplacer,
  renommer et effacer sur la clé et dans un dossier du disque dur.
- **Musique** (**Pulsar**), **vidéo et DVD vidéo** (**Cinéma**, avec
  FFmpeg), **web** (**Boussole**, http et https).
- **Jeux** : un onglet qui range les jeux de la clé par plateforme, console
  et pages. Il gère les favoris et les parties gardées, et lance l'émulateur
  posé sur la clé : NES, Super Nintendo, Nintendo 64, Master System, Mega
  Drive, Game Boy et Game Boy Color aujourd'hui. La fiche d'un jeu dit de
  quelle console il vient.
- **Réseau** : câble et module Wi-Fi interne (WPA2-Personnel, à la haute
  vitesse de l'USB). TCP avec accusés sélectifs, heure prise sur Internet,
  journal et commandes à distance pour un PC du même réseau.
- **Programmes** : six fils matériels, des programmes sans droits isolés dans
  leur mémoire, et 18 versions de services. La 3D passe par la puce
  graphique, et un programme peut lui envoyer ses propres programmes de
  dessin, vérifiés avant d'y arriver.
- **Kit de développement** : construire un programme `.XOA` sans construire
  XenonOS, avec une bibliothèque, des modèles et un simulateur sur PC.
- **Sûreté** : la NAND, les eFuses et les micrologiciels ne sont jamais
  écrits. Les fichiers sensibles de la clé sont protégés. Des milliers
  d'essais sur PC, et chaque version est ensuite essayée sur la console.

## Ce qu'il fait

Sauf mention *PC seulement* ou *pas encore essayé*, chaque ligne a été vue
marcher sur la console. Ce qui a été observé, version par version :
[docs/VALIDATION.md](docs/VALIDATION.md).

| Domaine | Ce qui marche |
| --- | --- |
| Démarrage | Démarré par XeLL sous le nom `xenon.elf`, ou par son propre petit chargeur (`NOYAU.ELF` lu sur la clé), même à la place de l'écran bleu de XeLL sur une console FreeMyXe ([DEMARRAGE-SANS-XELL.md](docs/DEMARRAGE-SANS-XELL.md)). Un logo et une barre de progression ; rien ne bloque sous le menu. L'écran, le son HDMI et les contrôleurs de disques sont préparés comme XeLL le fait ; le 1080p au démarrage, avec un retour au 720p par LB + RB + B tenus 3 s |
| Interface | Sept sections (Accueil, Programmes, Jeux, Multimédia, Fichiers, Réglages, Système), en 720p ou 1080p, dessinées par six fils et montrées par la puce graphique ; fonds animés, couleur, veille. Manette, clavier USB (sept dispositions, accents, répétition) et souris. Clavier à l'écran, recherche par X et pages par LB/RB dans les listes longues. Réglages en sous-menus (Réseau et lecteur réseau, Affichage, Personnalisation, Langue et région, Manette, clavier et souris), gardés sur la clé ([INTERFACE.md](docs/INTERFACE.md)). Depuis la V1.51.0, le français et 21 autres langues de l'alphabet latin (anglais, espagnol, allemand, italien, portugais, néerlandais, langues nordiques…), chacune un fichier de `APP\Langues` sur la clé, choisie dans Réglages ; l'écran de secours et le journal restent en français (*pas encore essayé sur la console*, [LANGUES.md](docs/LANGUES.md)) |
| Fichiers | Clés USB (FAT32, haute vitesse, environ 13 Mo/s en lecture), disque dur interne (FATX), disques de données (ISO 9660, Joliet, HFS ; UDF *PC seulement*), CD audio ; images (BMP, PNG, JPEG), textes. Sur la clé et dans le dossier `XENONOS` du disque dur : copier, déplacer, renommer, effacer (un dossier entier aussi), nouveau dossier. Les grappes d'un gros fichier effacé sont rendues par paquets ; l'extinction par le menu attend la fin des écritures du disque dur ([FICHIERS.md](docs/FICHIERS.md)) |
| Lecteur réseau | Les dossiers partagés d'un NAS ou d'un PC, en SMB 2.0.2 / 2.1, en lecture seule (NTLMv2, messages signés), dans le navigateur de fichiers et pour les lecteurs. Jusqu'à quatre serveurs ; la liste des partages d'un serveur quand aucun n'est donné ; des pages (LB/RB) et une recherche (X) dans chaque dossier ; la lecture d'avance. Un film MP4 a été lu 25 minutes depuis le NAS de l'auteur par le Wi-Fi, fluide depuis la V1.44.0 ([LECTEUR-RESEAU.md](docs/LECTEUR-RESEAU.md)) |
| Son | Analogique et HDMI à 48 kHz. **Pulsar** joue MP3, AAC, FLAC, Ogg Vorbis, AIFF et WAV, avec la pochette et les morceaux du dossier à la suite, et continue derrière le menu ([LECTEUR.md](docs/LECTEUR.md)) |
| Vidéo | **Cinéma** lit MP4, MKV, WebM, AVI, MOV, MPG et TS grâce à FFmpeg, avec le décodage réparti sur plusieurs fils et l'image montrée par la puce. Il lit aussi les DVD vidéo non protégés, sur un disque ou copiés dans un dossier : le film principal est choisi, ses morceaux lus à la suite (*pas encore essayé sur la console*). Un DVD protégé (CSS) est reconnu et refusé, vu sur la console. 720p H.264 à 23 à 25 images par seconde une fois le film lancé ; il propose de reprendre un film là où on l'a laissé ([LECTEUR-VIDEO.md](docs/LECTEUR-VIDEO.md)) |
| Web | **Boussole** montre le texte, les liens, les images et les formulaires des pages web en http et https (BearSSL, certificats vérifiés) ; ni feuilles de style ni scripts ; *PC seulement* pour l'instant ([NAVIGATEUR.md](docs/NAVIGATEUR.md)) |
| Jeux | La section Jeux range ce que vous mettez dans le dossier `Games` de votre clé : plateformes, consoles, puis jeux par pages, avec une recherche, des favoris, les images et logos de la clé. Elle lance l'émulateur de la console posé sur la clé, lui donne le jeu (aussi dans un `.zip`) et garde la partie en quittant. La carte HomeBrew montre les jeux XenonOS. Depuis la V1.50.0, la fiche d'un jeu montre sa console (son logo et son nom), ses renseignements en tableau et son résumé, et chaque favori dit sa console (*pas encore essayé sur la console*). **XenonOS ne contient ni jeu, ni ROM, ni émulateur** ([JEUX.md](docs/JEUX.md), [EMULATEURS.md](docs/EMULATEURS.md)) |
| Réseau | Le câble et le module Wi-Fi interne de la console (WPA2-Personnel, réseaux retenus rejoints au démarrage). Le module tourne à la haute vitesse de l'USB, à côté d'une clé rapide. TCP avec accusés sélectifs (RFC 2018), pour se remettre vite d'un paquet perdu. L'heure prise sur Internet ; un journal et des commandes à distance pour un PC du même réseau ([RESEAU.md](docs/RESEAU.md), [WIFI.md](docs/WIFI.md)) |
| Robustesse | Un chien de garde du fil principal, qui écrit au journal où il s'est arrêté. Les fautes des fils d'aide et les erreurs de l'USB rapide sont écrites. La console se relève seule d'un appareil mal reconnu, d'une clé qui ne répond plus, d'un contrôleur USB arrêté, d'un câble ou d'un Wi-Fi perdu, sans commande nouvelle aux appareils (sur la console, rien de cassé en marche normale, mais ces reprises n'ont pas encore eu à servir) |
| Processeur et mémoire | Six fils matériels avec un répartiteur de tâches, interruptions, traduction d'adresses. Les programmes tournent sans droits sur un autre fil, ne voient que leur mémoire, et chaque demande est vérifiée ([COEURS.md](docs/COEURS.md), [PROTECTION.md](docs/PROTECTION.md)) |
| Puce graphique | Montre l'interface et les films ; dessine en 3D par le code même de libxenon, repris sans changement. Depuis la V1.49.0, un programme lui envoie ses propres programmes de dessin, vérifiés instruction par instruction, et une liste d'ordres par image. Le programme d'exemple PUCE dessine son cube 60 fois par seconde, et N64.XOA y fait dessiner Rice Video ([3D.md](docs/3D.md), [PUCE-PROGRAMMES.md](docs/PUCE-PROGRAMMES.md)) |
| Système | Températures, bouton d'alimentation, télécommande et tiroir lus par le contrôleur système. Une sauvegarde facultative **lit** les clés et la NAND de la console vers la clé ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |

À propos du pilote Wi-Fi : à la connaissance de l'auteur, il n'existait pas de
pilote sans système d'exploitation pour le module interne de la Xbox 360 S
(USB `045E:0765`). Celui-ci a été écrit d'après le correctif Linux publié
([Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi))
et les formats de messages du pilote Linux `mwifiex`, avec sa propre poignée
de main WPA2.

## Jeux et émulateurs

XenonOS range les jeux et lance les émulateurs, mais n'en contient aucun. Les
émulateurs sont des programmes XenonOS ordinaires (`.XOA`), écrits ou portés
à part et rangés sur la clé dans `APP\Emulator\<console>\`. Tous :
- montrent l'image par la puce, sans lissage ;
- jouent le son à 48 kHz et lisent jusqu'à quatre manettes ;
- tiennent la vitesse de la console (50 Hz pour un jeu européen) ;
- gardent la partie en quittant.

| Console | Programme | Cœur et licence | Jeux de la collection de l'auteur qui jouent sur PC | Sur la console |
| --- | --- | --- | --- | --- |
| NES | XNES 1.3 | C, GPL-2.0, amélioré pour XenonOS | 326 sur 365 | pleine vitesse |
| Super Nintendo | XSNES 0.10 | C, GPL-2.0, amélioré pour XenonOS | 462 sur 569 | marche ; à améliorer un peu (calcul de 15 à 17 ms sur 20) |
| Nintendo 64 | N64.XOA | mupen64-360 (Mupen64Plus, recompilateur PowerPC, Rice Video), GPL-2.0 ou ultérieure | essai partiel | pleine vitesse et image ; formes en morceaux en 1080p ; mis de côté |
| Master System, Game Gear, SG-1000 | SMS.XOA | SMS Plus GX, GPL-2.0 ou ultérieure et BSD-3 | 256 sur 273 | marche très bien, 300 images sur 300 à 60 Hz |
| Mega Drive | MD.XOA | module Mega Drive de Mednafen 1.32.1, ymfm, CrabEmu ; GPL-2.0 ou ultérieure et BSD-3 | 455 sur 561, aucun plantage | marche très bien, toutes les images montrées à 50 Hz |
| Game Boy, Game Boy Color | GB.XOA | Gambatte, GPL-2.0 | 846 sur 963 (392 sur 477 et 454 sur 486), aucun plantage | marche très bien, toutes les images montrées |
| Game Boy Advance | à venir | VBA Next, GPL-2.0 | — | — |
| Game & Watch | à venir | gw-libretro, zlib | — | — |

Le détail de chacun : origine, ce qui a été changé, commandes, limites,
licences écartées et pièges pour écrire un émulateur. Tout est dans
[docs/EMULATEURS.md](docs/EMULATEURS.md).

**Les émulateurs prêts, leurs sources et une archive à copier sur la clé**
sont publiés à part, dans le dépôt
[XenonOS-Emulateurs](https://github.com/ulrikadam/XenonOS-Emulateurs) : NES, Super Nintendo, Master System, Mega Drive,
Game Boy et Game Boy Color.

## Les programmes livrés

Le dossier `APP` du fichier de la page des versions contient dix programmes,
tous écrits pour XenonOS :

| Programme | Ce qu'il fait |
| --- | --- |
| **Pulsar** (`PULSAR.XOA`) | Lecteur de sons : MP3, AAC, FLAC, Ogg Vorbis, AIFF, WAV ; pochette, dossier à la suite, continue derrière le menu |
| **Cinéma** (`CINEMA.XOA`) | Lecteur vidéo et DVD vidéo (FFmpeg), reprise là où on s'est arrêté |
| **Boussole** (`BOUSSOLE.XOA`) | Navigateur web en http et https, texte, liens, images et formulaires (*PC seulement*) |
| Comète (`COMETE.XOA`) | Un petit jeu original et une mesure de la vitesse de dessin ; garde le meilleur score |
| Cube 3D (`CUBE3D.XOA`) | Un cube dessiné par la puce graphique (services 3D), tourné au stick |
| Puce (`PUCE.XOA`) | Le même cube, mais par ses propres programmes de dessin (services `chip_*`) |
| Bonjour (`BONJOUR.XOA`) | Le premier programme : texte, manette, temps, un fichier lu |
| Tâches (`TACHES.XOA`) | Un calcul réparti sur 1 à 4 fils, et ce que les tâches n'ont pas le droit de faire |
| Chrono (`CHRONO.XOA`) | Un programme qui continue de travailler derrière le menu |
| Garde (`GARDE.XOA`) | Essaie ce qu'un programme sans droits ne doit pas pouvoir faire, et montre que le noyau le refuse |

Des fichiers d'exemple les accompagnent : une mire en BMP, PNG et JPEG, des
gammes en WAV, MP3, AAC, FLAC et Ogg, un texte et un petit film.

## Installer

1. Il faut une Xbox 360 qui sait déjà démarrer XeLL (par exemple
   ABadAvatar / BadUpdate → FreeMyXe → XeLL sur le tableau de bord 17559, ou
   une console modifiée par le matériel).
2. Du fichier `XenonOS-v1.51.1-USB.zip` de la page des versions, copiez
   `xenon.elf` et le dossier `APP` à la racine d'une clé USB en FAT32, avec
   les fichiers `.SAV` vides que votre clé n'a pas encore. N'écrasez jamais
   un `.SAV` que vous avez déjà.
3. Débranchez le câble réseau et coupez le Wi-Fi avant de lancer la chaîne de
   la faille, comme ses auteurs le conseillent.
4. Démarrez XeLL : il démarre XenonOS.

Trois façons de le lancer sont décrites dans
[docs/INSTALLATION.md](docs/INSTALLATION.md) : XeLL lance `xenon.elf` ; le
petit chargeur (`xenon.elf`) lance le noyau `NOYAU.ELF` ; ou le démarrage
sans l'écran bleu de XeLL.

## Ranger sa clé USB

```
xenon.elf, NOYAU.ELF         le chargeur et le noyau (voir Installer)
*.SAV                        réglages, réseaux retenus, partages, sauvegardes : à vous, à ne jamais partager
APP\                         les programmes (.XOA), montrés dans la section Programmes
APP\Langues\                les langues de l'interface, un fichier chacune (EN.TXT, ES.TXT, DE.TXT…)
APP\Emulator\<console>\      les émulateurs : NES\XNES.XOA, SNES\XSNES.XOA, N64\N64.XOA,
                             Mastersystem\SMS.XOA, Megadrive\MD.XOA, gb\GB.XOA, gbc\GB.XOA
Games\Emulator\<marque>\<console>\   vos jeux (fichiers ou .zip), avec logo.png et images si vous en avez
Games\Emulator\…\Saves\      les parties gardées, écrites par XenonOS
Games\HomeBrew\              les jeux écrits pour XenonOS (.XOA)
Games\FAVORIS.TXT            vos favoris, écrit par XenonOS
Audio\, Video\, Pictures\    musique, films et images, trouvés par Multimédia (aussi sur le disque dur)
```

Le noyau lit aussi le disque dur interne (dans son dossier `XENONOS` pour
écrire) et les partages d'un NAS. Le détail : [docs/JEUX.md](docs/JEUX.md),
[docs/FICHIERS.md](docs/FICHIERS.md).

## S'en servir

- **Partout** : LB / RB changent de section, la croix ou le stick déplacent,
  A ouvre, B revient ; X, Y et START font ce que dit la barre du bas de
  chaque page.
- **Listes longues** : LB / RB changent de page, X cherche.
- **Jeux** : Y met un jeu en favori ; la fiche d'un jeu propose de reprendre
  la partie (A) ou d'en commencer une (X).
- **Bouton guide**, sur un programme : ouvre son panneau (le garder derrière
  le menu, mettre la musique en pause, l'arrêter).
- **Clavier et souris USB** : ils marchent partout, et un clavier à l'écran
  s'ouvre quand il faut taper.

Les notes d'essai pas à pas de chaque version :
[docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

## Écrire vos programmes

Un programme `.XOA` est du C ordinaire qui reçoit du noyau une table de
services. Les services ont 18 versions :

| Versions | Services |
| --- | --- |
| 1 à 6 | texte, dessin, son, images, sauvegarde, mémoire |
| 7 | 3D |
| 9 | tâches sur d'autres fils |
| 10 | autres manettes, souris |
| 11 et 12 | document ouvert, son du programme, ordres du bouton guide |
| 13 | unité vectorielle |
| 14 | Internet (TCP) |
| 15 | image de film montrée par la puce |
| 16 | parties de jeux gardées |
| 17 | documents de plus de 4 Go |
| 18 | puce graphique pour les programmes, `chip_*` |

Le détail est dans [docs/PROGRAMMES.md](docs/PROGRAMMES.md) et
[`include/xo_app.h`](include/xo_app.h).

Le kit de développement (`XenonOS-SDK-v1.51.1.zip` sur la page des versions,
ou [`sdk/`](sdk/)) construit un programme sans construire XenonOS :
- sous Windows, Linux ou macOS, avec Python 3.8 ou plus récent ;
- il va chercher son compilateur (Zig 0.14.1) et vérifie son SHA-256 ;
- il contient une petite bibliothèque, libxo (dessin, texte, manette, son,
  images, sauvegarde) ;
- des modèles : un jeu, un outil, la 3D, le son, le réseau ;
- un simulateur qui fait tourner un programme sur le PC dans une fenêtre ;
- des outils pour les images, les pictogrammes et les sons ;
- et la ligne du code où un programme a planté.

Le guide : [sdk/LISEZMOI.md](sdk/LISEZMOI.md).

## Compiler

Windows x64 et Python 3.11 ou plus récent. La construction va chercher
Zig 0.14.1 et le vérifie ; rien n'est installé dans le système.

```powershell
python scripts/bootstrap.py           # une fois : Zig 0.14.1
python scripts/build.py               # noyau, chargeur, programmes, fichiers d'exemple, dans build/
python scripts/tests_paralleles.py    # les essais sur PC
```

## Sûreté et vie privée

- **Jamais écrits** : la NAND, les eFuses, aucun micrologiciel. Le lecteur de
  disque est en lecture seule. Le disque dur n'est écrit que dans son dossier
  `XENONOS`, après une confirmation à l'écran.
- **Sur la clé USB**, les commandes de fichiers ne touchent jamais au noyau,
  au chargeur, à `FreeMyXe.ini`, à `BadUpdatePayload`, à `Content`, à
  `System Volume Information` ni à un fichier `.SAV`. Les sauvegardes sont
  réécrites en place.
- **Le lecteur réseau** n'est jamais ouvert qu'avec le droit de lire, et
  seulement à une adresse du réseau de la maison.
- **Internet** s'ouvre au démarrage, sauf si Réglages › Réseau › Internet au
  démarrage dit non. Le noyau lui-même ne demande que deux noms (le serveur
  d'heure et gnudb). Un programme lancé depuis la clé peut alors joindre des
  adresses publiques : ne lancez que des programmes de confiance. Rien
  n'attend de connexion venue de l'extérieur.
- **Des secrets sur la clé** : `WIFI.SAV` et `NAS.SAV` gardent, sans
  chiffrement, de quoi rejoindre vos réseaux ou ouvrir votre partage. Après
  une sauvegarde, `CLES.SAV` et `NAND.SAV` gardent les clés de votre
  console. Ne les partagez jamais.
- **Les programmes** n'ont pas de droits : ils ne voient que leur mémoire,
  et chaque demande au noyau est vérifiée. Les programmes de dessin qu'ils
  envoient à la puce sont lus instruction par instruction avant d'y
  arriver : rien qui écrive dans la mémoire, rien qui lise hors de ce que le
  noyau leur donne.
- **Les commandes à distance** sont fermées à chaque démarrage et ne
  s'ouvrent que depuis la manette. Le journal ne nomme jamais vos fichiers ni
  vos jeux.
- La cryptographie n'est pas protégée contre les attaques par mesure du temps.

## Comment c'est essayé

Les mêmes fichiers C sont compilés pour un PC et confrontés à des simulateurs
écrits en Python : contrôleurs USB, clés, manettes, module Wi-Fi et point
d'accès WPA2, contrôleurs du son et du réseau, images de disques et du disque
dur, un NAS. Ils sont aussi comparés mot pour mot au code même de libxenon :
2 246 essais. Des règles sont retirées une à une exprès, et chacune doit être
remarquée.

Cela vérifie la logique, pas le matériel : chaque version est ensuite essayée
sur la console, et [docs/VALIDATION.md](docs/VALIDATION.md) garde les deux
comptes rendus séparés.

Les émulateurs sont essayés de la même façon, avant toute copie sur la clé :
- dans le simulateur du kit, ou avec un faux noyau qui vérifie chaque liste
  envoyée à la puce par le code du noyau et dessine les images comme elle ;
- puis sur tous les jeux de la collection de l'auteur, sans jamais écrire
  leurs noms.

## Limites connues

- Pas de jeux Xbox 360, pas de Xbox Live, pas de disques de jeu.
- **Langues** : la documentation est en français. Les 21 autres langues de
  l'interface ont été écrites par un assistant d'IA et pas encore relues par
  des personnes qui les parlent ; les programmes et les émulateurs restent
  en français ; une phrase qui contient un nom au milieu reste en partie en
  français. Les langues hors de l'alphabet latin d'Europe de l'Ouest
  (polonais, russe, grec, japonais…) demandent d'autres polices.
- **Vidéo** : les premières secondes d'un film peuvent perdre des images ; les
  passages très chargés d'un film en haute définition laissent des images.
  VP9, HEVC, AV1 et WMV sont refusés ; le son Opus et WMA n'est pas joué. Les
  DVD protégés (CSS) sont refusés, exprès.
- **Web** : le navigateur n'a ni feuilles de style ni scripts, et n'a pas
  encore été essayé sur la console.
- **Lecteur réseau** : l'adresse et le partage se tapent à la main ; il ne
  parle que SMB 2 et lit les fichiers jusqu'à 4 Go.
- **Fichiers** : l'écriture sur la clé USB est lente.
- **Wi-Fi** : réseaux WPA2-Personnel (AES) au nom visible ; la connexion au
  démarrage retarde le menu de quelques secondes.
- **Programmes en 3D** : un programme qui dessine en 3D avec la profondeur ne
  la garde juste qu'en 720p. En 1080p, la mémoire d'image interne de la puce
  ne tient pas à la fois l'image et la profondeur (cause probable des formes
  en morceaux de N64.XOA).
- **Émulateurs** : la Super Nintendo laisse peu de marge (15 à 17 ms de
  calcul pour 20 ms par image) et reste à améliorer un peu ; la Nintendo 64
  est mise de côté ([docs/EMULATEURS.md](docs/EMULATEURS.md)).
- **Matériel** : l'horloge de la console n'est jamais réglée ; les
  ventilateurs et les tensions restent au contrôleur de la console.

La suite est dans [docs/A-FAIRE.md](docs/A-FAIRE.md) et
[docs/SUITE.md](docs/SUITE.md).

## La documentation

Tout est dans [`docs/`](docs), en français :

| Sujet | Documents |
| --- | --- |
| Installer et démarrer | [INSTALLATION](docs/INSTALLATION.md), [DEMARRAGE](docs/DEMARRAGE.md), [DEMARRAGE-SANS-XELL](docs/DEMARRAGE-SANS-XELL.md), [BOOT](docs/BOOT.md), [LANCEUR](docs/LANCEUR.md), [LOGO](docs/LOGO.md) |
| Interface | [INTERFACE](docs/INTERFACE.md), [MENU](docs/MENU.md), [LANGUES](docs/LANGUES.md), [IMAGES](docs/IMAGES.md), [ESSAI-ECRAN](docs/ESSAI-ECRAN.md) |
| Fichiers et disques | [FICHIERS](docs/FICHIERS.md), [DISQUE](docs/DISQUE.md), [DISQUE-DUR](docs/DISQUE-DUR.md), [USB](docs/USB.md) |
| Multimédia | [LECTEUR](docs/LECTEUR.md), [LECTEUR-VIDEO](docs/LECTEUR-VIDEO.md), [VIDEO](docs/VIDEO.md), [SON](docs/SON.md), [LECTEUR-RESEAU](docs/LECTEUR-RESEAU.md), [NAVIGATEUR](docs/NAVIGATEUR.md) |
| Jeux | [JEUX](docs/JEUX.md), [EMULATEURS](docs/EMULATEURS.md) |
| Réseau | [RESEAU](docs/RESEAU.md), [WIFI](docs/WIFI.md), [ESSAIS-A-DISTANCE](docs/ESSAIS-A-DISTANCE.md) |
| Processeur, mémoire, programmes | [COEURS](docs/COEURS.md), [MEMOIRE](docs/MEMOIRE.md), [PROTECTION](docs/PROTECTION.md), [EXCEPTIONS](docs/EXCEPTIONS.md), [PROGRAMMES](docs/PROGRAMMES.md) |
| Puce graphique | [PUCE-GRAPHIQUE](docs/PUCE-GRAPHIQUE.md), [3D](docs/3D.md), [PUCE-PROGRAMMES](docs/PUCE-PROGRAMMES.md) |
| Matériel et système | [MATERIEL](docs/MATERIEL.md), [FEUILLE-DE-ROUTE-MATERIEL](docs/FEUILLE-DE-ROUTE-MATERIEL.md), [ALIMENTATION](docs/ALIMENTATION.md), [SAUVEGARDE](docs/SAUVEGARDE.md) |
| Suivi | [VALIDATION](docs/VALIDATION.md), [JALONS](docs/JALONS.md), [A-FAIRE](docs/A-FAIRE.md), [SUITE](docs/SUITE.md), [SOURCES](docs/SOURCES.md) |
| Kit de développement | [sdk/LISEZMOI](sdk/LISEZMOI.md) (en français), [sdk/README](sdk/README.md) (en anglais) |

## Historique

Le détail, jalon par jalon : [docs/JALONS.md](docs/JALONS.md).

| Versions | Ce qui est arrivé |
| --- | --- |
| Avant la V1.0.0 (M1 à M124) | Le noyau nu, l'écran, l'USB, les clés, les manettes, le disque dur, les disques, le son, le réseau par câble puis le Wi-Fi interne, les six fils, la protection des programmes, la 3D par la puce, la sauvegarde de la NAND |
| V1.0.0 à V1.18.0 | L'interface en sections, le petit chargeur, le 1080p, le lecteur de sons, la musique derrière le menu, le kit de développement |
| V1.19.0 à V1.36.0 | La vidéo par FFmpeg et la puce, le navigateur web, le dossier APP et les noms Pulsar, Cinéma, Boussole, l'écriture sur la clé, Internet et l'heure au démarrage, les réglages en sous-menus, l'onglet Jeux (plateformes, favoris, parties gardées, pages, recherche), le lecteur réseau SMB |
| V1.37.0 | Le kit de développement agrandi : libxo, modèles, simulateur, outils |
| V1.38.0 à V1.40.1 | Le lecteur réseau amélioré (quatre serveurs, liste des partages, pages et recherche, lecture d'avance), les DVD vidéo, le relevé TCP |
| V1.41.0 à V1.41.3 | Le module Wi-Fi à la haute vitesse de l'USB |
| V1.42.0 à V1.47.0 | La consolidation après un tour complet du noyau : TCP (fenêtre, anneau doublé, accusés sélectifs), réception Wi-Fi, USB rapide durci, chien de garde, reprises automatiques, clé et disque dur |
| V1.48.0 et V1.48.1 | Les jeux N64 donnés à N64.XOA |
| V1.49.0 | La puce graphique pour les programmes (services `chip_*`, version 18) |
| V1.49.1 à V1.49.3 | Les jeux Master System donnés à SMS.XOA, puis les jeux Mega Drive à MD.XOA, puis les jeux Game Boy et Game Boy Color à GB.XOA |
| V1.50.0 | Les fiches des jeux et les favoris disent de quelle console vient chaque jeu (son logo, son nom), la fiche en tableau |
| V1.51.0 | L'interface dans 21 autres langues de l'alphabet latin (anglais, espagnol, allemand, italien, portugais…) : un fichier par langue sur la clé ([docs/LANGUES.md](docs/LANGUES.md)) |
| V1.51.1 | Les langues nommées en toutes lettres dans Réglages ; l'onglet Jeux fluide (la clé n'est plus relue à chaque passage) ; la croix dans les 4 directions sur les cartes |

## Comment il est fait

XenonOS est développé avec un assistant de programmation par IA. L'auteur
décide de ce qui est fait et dans quel ordre, essaie chaque version sur la
console et en lit le journal ; l'assistant écrit l'essentiel du code, des
essais et de la documentation. Rien n'est présenté comme marchant sur la
console sans y avoir été vu.

## Remerciements

- [libxenon](https://github.com/Free60Project/libxenon) et
  [XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60) :
  adresses et séquences du matériel ; le code de la 3D, de la mise en route
  de l'écran et de la traduction d'adresses, repris sans changement.
- [linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi)
  et le pilote Linux `mwifiex` : le démarrage et les messages du module Wi-Fi.
- [Xenia](https://github.com/xenia-project/xenia) : la disposition des
  instructions de la puce graphique, d'après laquelle les programmes de
  dessin sont vérifiés.
- [FFmpeg](https://ffmpeg.org) 9.1 (LGPL-2.1), [BearSSL](https://bearssl.org)
  0.6 (MIT), [minimp3](https://github.com/lieff/minimp3) et
  [minimp4](https://github.com/lieff/minimp4) (CC0),
  [dr_flac](https://github.com/mackron/dr_libs),
  [stb_vorbis](https://github.com/nothings/stb),
  [faad2](https://github.com/knik0/faad2) (GPL-2.0 ou plus récente ; « Code
  from FAAD2 is copyright (c) Nero AG, www.nero.com »), la liste de
  certificats de Mozilla (MPL 2.0), la police Aileron de Sora Sagano (CC0).
- Les émulateurs, publiés à part dans
  [XenonOS-Emulateurs](https://github.com/ulrikadam/XenonOS-Emulateurs), reprennent :
  - [mupen64-360](https://github.com/gligli/mupen64-360) (Mupen64Plus,
    Wii64, Rice Video) ;
  - [SMS Plus GX](https://github.com/libretro/smsplus-gx) ;
  - le module Mega Drive de [Mednafen](https://mednafen.github.io) (d'après
    Genesis Plus de Charles MacDonald), son 68000 et le Z80 de Fuse ;
  - [ymfm](https://github.com/aaronsgiles/ymfm) d'Aaron Giles ;
  - le PSG de CrabEmu de Lawrence Sebald ;
  - [Gambatte](https://github.com/libretro/gambatte-libretro) de Sindre Aamås
    (version libretro).

  Leurs licences : [docs/EMULATEURS.md](docs/EMULATEURS.md).
- Des spécifications publiques, dont l'USB (OHCI, EHCI, stockage de masse,
  HID), FAT, ISO 9660, UDF, HFS Plus, ATA, IEEE 802.11, TCP (dont la
  RFC 2018), et `MS-SMB2` et `MS-NLMP` publiées par Microsoft pour le lecteur
  réseau.

Licences et détails : [THIRD_PARTY.md](THIRD_PARTY.md).

## Licence

GPL-2.0, voir [LICENSE](LICENSE).

Xbox et Xbox 360 sont des marques de Microsoft. Nintendo, NES, Super
Nintendo, Nintendo 64, Game Boy, Sega, Master System, Mega Drive et les autres
noms et logos qui apparaissent appartiennent à leurs propriétaires. Ce projet
n'est ni affilié à Microsoft ni à aucun d'eux, ni approuvé par eux.
