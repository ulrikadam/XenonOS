# XenonOS

Un système d'exploitation pour la Xbox 360, écrit de zéro en C et en
assembleur PowerPC, démarré par XeLL. Il a sa propre interface, **Arc**, en
720p ou 1080p, en français ou dans 21 autres langues. Il lit les clés USB, le
disque dur interne, les CD, les DVD et les dossiers partagés d'un NAS. Il joue
la musique, les films, les CD audio et les DVD vidéo, se connecte au Wi-Fi,
donne la météo, et range vos jeux par console pour les lancer dans ses
**six émulateurs** (NES, Super Nintendo, Master System, Mega Drive, Game Boy
et Game Boy Color, PlayStation), plus les premiers pas de la GameCube et de
la Xbox. Ni Linux, ni code ou kit de Microsoft, ni libxenon lié.

*English version: [README.md](README.md). L'interface et la documentation
détaillée de [`docs/`](docs) sont en français.*

> **État : projet de loisir, V1.84.0 (19 décembre 2026).** Il tourne sur les
> Xbox 360 S de l'auteur (cartes « Trinity » et « Corona ») ; les autres
> modèles ne sont pas essayés. Il ne remplace pas le système de la console,
> il ne lance pas les jeux Xbox 360 et ne contient aucune faille : la console
> doit déjà savoir démarrer XeLL. Les fichiers tout prêts sont sur la
> [page des versions](https://github.com/ulrikadam/XenonOS/releases) ; voir
> [docs/INSTALLATION.md](docs/INSTALLATION.md).

## Sommaire

- [L'interface](#linterface)
- [En bref](#en-bref)
- [Ce qui marche](#ce-qui-marche)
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

## L'interface

**Arc**, l'interface depuis la V1.74.0 : les sections tournent sur un arc de
lumière, et la puce graphique dessine la lumière et les disques de l'arc. Ces
images sont dessinées sur un PC par le code même du noyau. Ce ne sont pas des
photos, et les noms de jeux, de films et de musiques y sont inventés.

![Six sections de l'interface Arc](docs/images/arc/arc-sections.png)

| Jeux, par console | Le panneau du bouton Guide | Réglages en sous-menus |
| --- | --- | --- |
| ![Jeux](docs/images/arc/arc-jeux.png) | ![Panneau du bouton Guide](docs/images/arc/arc-guide.png) | ![Réglages](docs/images/arc/arc-reglages.png) |

Photos de la console de l'auteur avec la V1.84.0, prises le 22 décembre 2026 :

| Le chargeur | Le démarrage | Accueil |
| --- | --- | --- |
| ![Le chargeur](docs/images/photos/v1840/photo-chargeur.jpg) | ![L'écran de démarrage](docs/images/photos/v1840/photo-demarrage.jpg) | ![Accueil](docs/images/photos/v1840/photo-accueil.jpg) |
| **Programmes** | **Jeux** | **Multimédia** |
| ![Programmes](docs/images/photos/v1840/photo-programmes.jpg) | ![Jeux](docs/images/photos/v1840/photo-jeux.jpg) | ![Multimédia](docs/images/photos/v1840/photo-multimedia.jpg) |
| **Fichiers** | **Réglages** | **Système** |
| ![Fichiers](docs/images/photos/v1840/photo-fichiers.jpg) | ![Réglages](docs/images/photos/v1840/photo-reglages.jpg) | ![Système](docs/images/photos/v1840/photo-systeme.jpg) |

## En bref

- **Démarrage** : sans l'écran bleu de XeLL (son petit chargeur prend sa
  place), avec une animation. **Le menu arrive en 6 secondes environ** ; le
  Wi-Fi se connecte derrière lui. L'extinction est animée, et elle attend la
  fin des écritures.
- **Interface Arc** : sept sections (Accueil, Programmes, Jeux, Multimédia,
  Fichiers, Réglages, Système), « Reprendre » pour les derniers jeux, films et
  musiques, un panneau au bouton Guide, des sons. Quatorze thèmes, 21 langues
  en plus du français, la météo et l'heure. Elle se pilote à la manette, au
  clavier USB ou à la souris.
- **Multimédia** : **Pulsar** pour la musique, **Cinéma** pour les films
  (720p à pleine vitesse) et les DVD vidéo non protégés. Les CD audio ont leurs
  titres (MusicBrainz) et se copient en WAV sur le disque dur.
- **Fichiers** : clé USB, disque dur interne, CD et DVD de données, partages
  d'un NAS par le Wi-Fi. On peut copier, déplacer, renommer et effacer sur la
  clé et dans un dossier du disque dur.
- **Jeux** : un onglet qui range les jeux de la clé par console, avec les
  favoris, les parties gardées et les images des jeux. **Six émulateurs sont
  livrés**, dont la PlayStation à pleine vitesse, et les premiers pas de la
  GameCube et de la Xbox ; un CD PlayStation gravé se lance aussi.
- **Réseau** : câble et Wi-Fi interne (WPA2), TCP avec accusés sélectifs,
  https, un navigateur léger (**Boussole**).
- **Programmes** : six fils matériels, des programmes sans droits isolés dans
  leur mémoire, et la puce graphique pour eux. Un **kit de développement** les
  construit sans construire XenonOS.
- **Sûreté** : la NAND, les eFuses et les micrologiciels ne sont jamais
  écrits. 2 812 essais sur PC, puis chaque version essayée sur la console.

## Ce qui marche

Sauf mention *PC seulement* ou *pas encore essayé*, chaque ligne a été vue
marcher sur la console. Ce qui a été observé, version par version :
[docs/VALIDATION.md](docs/VALIDATION.md).

| Domaine | Ce qui marche |
| --- | --- |
| Démarrage | Démarré par XeLL sous le nom `xenon.elf`, ou par son propre petit chargeur (`NOYAU.ELF` lu sur la clé), même à la place de l'écran bleu de XeLL sur une console FreeMyXe ([DEMARRAGE-SANS-XELL.md](docs/DEMARRAGE-SANS-XELL.md)). Le chargeur et le noyau montrent une animation pendant le démarrage ; **menu à 5,7 s, Wi-Fi retrouvé à 7,9 s**, derrière le menu (journal du 17 décembre 2026). L'écran, le son HDMI et les contrôleurs de disques sont préparés comme XeLL le fait. 1080p au démarrage, avec un retour au 720p par LB + RB + B tenus 3 s. Extinction animée, qui attend la fin des écritures du disque dur ([DEMARRAGE-ANIME.md](docs/DEMARRAGE-ANIME.md)) |
| Interface | **Arc** : sept sections sur un arc de lumière dessiné par la puce graphique, des cartes en affiches, une rangée « Reprendre » (jeux, films et musiques, avec leur barre d'avancement), des grilles à onglets, des sous-menus à onglets dans Réglages, le panneau du bouton Guide (reprendre, volume, éteindre l'écran, quitter, éteindre la console, la température et la charge), des sons du noyau. Quatorze thèmes (images dessinées, verre dépoli) dans `APP\Themes`. Manettes Xbox 360 (jusqu'à quatre ; leurs vibrations pour les programmes depuis V1.85.0) et manettes USB d'autres marques (PlayStation et autres manettes HID, *pas encore essayé sur la console*), clavier USB (sept dispositions), souris, clavier à l'écran, recherche par X et pages par LB/RB dans les listes longues ([INTERFACE.md](docs/INTERFACE.md), [THEMES.md](docs/THEMES.md)) |
| Langues | Le français et 21 autres langues de l'alphabet latin (anglais, espagnol, allemand, italien, portugais, néerlandais, langues nordiques…), chacune un fichier de `XENONOS\Langues`, choisie dans Réglages ([LANGUES.md](docs/LANGUES.md)) |
| Météo et heure | L'heure prise sur Internet au démarrage ; le fuseau dans Réglages. La météo du lieu choisi dans Réglages › Langue et région, à côté de l'heure (Open-Meteo) |
| Fichiers | Clés USB (FAT32, haute vitesse, environ 13 Mo/s en lecture), disque dur interne (FATX), disques de données (ISO 9660, Joliet, HFS ; UDF *PC seulement*). Images (BMP, PNG, JPEG) et textes. Sur la clé et dans le dossier `XENONOS` du disque dur : copier, déplacer, renommer, effacer (un dossier entier aussi), nouveau dossier ([FICHIERS.md](docs/FICHIERS.md)) |
| CD audio | Un disque mis dans le lecteur est annoncé par une fenêtre. Pulsar joue ses pistes, avec **leurs titres et l'album trouvés sur MusicBrainz** (vu sur la console le 17 décembre 2026, 14 pistes). Tout le CD se copie en WAV sur le disque dur, **dans un dossier au nom de l'album, chaque piste à son titre** (*pas encore essayé sur la console*) ([DISQUE.md](docs/DISQUE.md)) |
| Lecteur réseau | Les dossiers partagés d'un NAS ou d'un PC, en SMB 2.0.2 / 2.1, en lecture seule (NTLMv2, messages signés). Jusqu'à quatre serveurs, la liste des partages, pages et recherche, lecture d'avance. Un film MP4 lu depuis le NAS de l'auteur par le Wi-Fi est fluide depuis la V1.44.0 ([LECTEUR-RESEAU.md](docs/LECTEUR-RESEAU.md)) |
| Son | Analogique et HDMI à 48 kHz. **Pulsar** joue MP3, AAC, FLAC, Ogg Vorbis, AIFF, WAV et les CD audio, avec la pochette et les morceaux du dossier à la suite, et continue derrière le menu ([LECTEUR.md](docs/LECTEUR.md)) |
| Vidéo | **Cinéma** lit MP4, MKV, WebM, AVI, MOV, MPG et TS grâce à FFmpeg, avec le décodage réparti sur plusieurs fils et l'image montrée par la puce. **Le 720p H.264 passe à pleine vitesse.** Il reprend un film là où on l'a laissé. Les DVD vidéo non protégés se lisent, sur un disque ou copiés dans un dossier (le film principal, ses morceaux à la suite) ; un DVD protégé (CSS) est reconnu et refusé, exprès ([LECTEUR-VIDEO.md](docs/LECTEUR-VIDEO.md)) |
| Web | **Boussole** montre le texte, les liens, les images et les formulaires des pages web en http et https (BearSSL, certificats vérifiés) ; ni feuilles de style ni scripts ; *PC seulement* pour l'instant ([NAVIGATEUR.md](docs/NAVIGATEUR.md)) |
| Jeux | L'onglet Jeux range ce que vous mettez dans le dossier `Games` de la clé : consoles, puis jeux par pages, avec une recherche, des favoris, les images des jeux sur leurs tuiles et une fiche par jeu (sa console, ses renseignements, son résumé). Il lance l'émulateur de la console, lui donne le jeu (aussi dans un `.zip`) et garde la partie en quittant. Réglages › Émulateurs règle les touches, la taille et le lissage de l'image de chaque console (*pas encore essayé sur la console*). **Un CD PlayStation** mis dans le lecteur est donné à l'émulateur PlayStation : un CD gravé se lit et se joue ; un original n'est pas vu par le lecteur de la console ([JEUX.md](docs/JEUX.md), [EMULATEURS.md](docs/EMULATEURS.md)) |
| Réseau | Le câble et le module Wi-Fi interne de la console (WPA2-Personnel, réseaux retenus rejoints au démarrage, à la haute vitesse de l'USB). TCP avec accusés sélectifs (RFC 2018), pour se remettre vite d'un paquet perdu. Un journal et des commandes à distance pour un PC du même réseau ([RESEAU.md](docs/RESEAU.md), [WIFI.md](docs/WIFI.md)) |
| Robustesse | Un chien de garde du fil principal, qui écrit au journal où il s'est arrêté. Les fautes des fils d'aide et les erreurs de l'USB rapide sont écrites. La console sait se relever seule d'un appareil mal reconnu, d'une clé qui ne répond plus, d'un contrôleur USB arrêté, d'un câble ou d'un Wi-Fi perdu (sur la console, rien de cassé en marche normale, mais ces reprises n'ont pas encore eu à servir) |
| Processeur et mémoire | Six fils matériels avec un répartiteur de tâches, interruptions, traduction d'adresses. Les programmes tournent sans droits sur un autre fil, ne voient que leur mémoire, et chaque demande est vérifiée ([COEURS.md](docs/COEURS.md), [PROTECTION.md](docs/PROTECTION.md)) |
| Puce graphique | Montre l'interface, les films et l'image des émulateurs ; dessine la lumière et les disques d'Arc, les fondus, le verre dépoli ; dessine en 3D par le code même de libxenon, repris sans changement. Un programme peut lui envoyer ses propres programmes de dessin, vérifiés instruction par instruction ([3D.md](docs/3D.md), [PUCE-PROGRAMMES.md](docs/PUCE-PROGRAMMES.md)) |
| Système | Températures, bouton d'alimentation, télécommande et tiroir lus par le contrôleur système. Une sauvegarde facultative **lit** les clés et la NAND de la console vers la clé ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |

À propos du pilote Wi-Fi : à la connaissance de l'auteur, il n'existait pas de
pilote sans système d'exploitation pour le module interne de la Xbox 360 S
(USB `045E:0765`). Celui-ci a été écrit d'après le correctif Linux publié
([Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi))
et les formats de messages du pilote Linux `mwifiex`, avec sa propre poignée
de main WPA2.

## Jeux et émulateurs

**Les émulateurs sont dans ce dépôt**, dossier [`emulateurs/`](emulateurs/LISEZMOI.md),
avec leurs sources, et **dans l'archive USB** de chaque version, rangés dans
`XENONOS\Emulateurs\<console>\`. Ce sont des programmes XenonOS ordinaires (`.XOA`).
Les sources refont, octet pour octet, les programmes essayés sur la console.
Tous montrent l'image par la puce, jouent le son de la console, lisent
jusqu'à quatre manettes (une seule pour la PlayStation), tiennent la vitesse de
la console (50 Hz pour un jeu
européen) et gardent la partie en quittant. La GameCube et la Xbox n'en sont
qu'à leurs premiers pas.

| Console | Programme | Cœur et licence | Jeux de la collection de l'auteur qui jouent sur PC | Sur la console |
| --- | --- | --- | --- | --- |
| NES | XNES 1.3 | écrit pour XenonOS, GPL-2.0 | 326 sur 365 | marche très bien, pleine vitesse |
| Super Nintendo | XSNES 0.11 | écrit pour XenonOS, GPL-2.0 | 462 sur 569 | marche (0.10), à améliorer un peu ; la 0.11, dessinée sur trois fils, *pas encore essayée* |
| Master System, Game Gear, SG-1000 | SMS.XOA | SMS Plus GX, GPL-2.0 ou ultérieure et BSD-3 | 256 sur 273 | marche très bien, 300 images sur 300 à 60 Hz |
| Mega Drive | MD.XOA | module Mega Drive de Mednafen 1.32.1, ymfm, CrabEmu ; GPL-2.0 ou ultérieure et BSD-3 | 455 sur 561, aucun plantage | marche très bien, toutes les images montrées à 50 Hz |
| Game Boy, Game Boy Color | GB.XOA | Gambatte, GPL-2.0 | 846 sur 963, aucun plantage | marche très bien, toutes les images montrées |
| PlayStation | PS1.XOA | écrit pour XenonOS, GPL-2.0 | 2 sur 2 essayés, avec le son et les films | **un jeu de course à pleine vitesse**, films compris (19 décembre 2026) ; carte mémoire et partie gardée ; un CD gravé dans le lecteur se joue |
| GameCube | GC.XOA | écrit pour XenonOS, GPL-2.0 | programmes d'essai faits ici | **premiers pas** : sa démonstration tourne juste ; pas encore de jeu (ni dessin 3D, ni son) |
| Xbox | XBOX.XOA | écrit pour XenonOS, GPL-2.0 | programmes d'essai faits ici | **premiers pas** : son programme d'essai tourne juste ; pas encore de jeu (ni dessin 3D, ni son) |
| Nintendo 64 | N64.XOA | mupen64-360 | essai partiel | pleine vitesse, mais formes en morceaux ; **mis de côté et pas publié** (la licence d'une partie de son dessin n'est écrite nulle part) |
| Game Boy Advance | à venir | VBA Next, GPL-2.0 | — | — |

**Aucun jeu, aucune ROM et aucun BIOS ne sont fournis.** L'émulateur
PlayStation demande le BIOS de votre console, posé à côté de lui. Le détail de
chacun (origine, changements, commandes, limites, licences écartées, pièges
pour écrire un émulateur) : [docs/EMULATEURS.md](docs/EMULATEURS.md) et le
`LISEZMOI.md` de chaque dossier de [`emulateurs/`](emulateurs/LISEZMOI.md).

## Les programmes livrés

Le dossier `APP` de l'archive USB de la page des versions contient :

| Programme | Ce qu'il fait |
| --- | --- |
| **Pulsar** (`PULSAR.XOA`) | Lecteur de sons : MP3, AAC, FLAC, Ogg Vorbis, AIFF, WAV, CD audio ; pochette, dossier à la suite, continue derrière le menu |
| **Cinéma** (`CINEMA.XOA`) | Lecteur vidéo et DVD vidéo (FFmpeg), reprise là où on s'est arrêté |
| **Boussole** (`BOUSSOLE.XOA`) | Navigateur web en http et https, texte, liens, images et formulaires (*PC seulement*) |
| **Les émulateurs** (`XENONOS\Emulateurs\…`) | XNES, XSNES, SMS.XOA, MD.XOA, GB.XOA et PS1.XOA, ainsi que GC.XOA et XBOX.XOA, encore à leurs premiers pas ; de petites démos originales à côté de la plupart |
| Comète (`COMETE.XOA`) | Un petit jeu original et une mesure de la vitesse de dessin ; garde le meilleur score |
| Cube 3D (`CUBE3D.XOA`) | Un cube dessiné par la puce graphique (services 3D), tourné au stick |
| Puce (`PUCE.XOA`) | Le même cube, mais par ses propres programmes de dessin (services `chip_*`) |
| Bonjour (`BONJOUR.XOA`) | Le premier programme : texte, manette, temps, un fichier lu |
| Tâches (`TACHES.XOA`) | Un calcul réparti sur 1 à 4 fils, et ce que les tâches n'ont pas le droit de faire |
| Chrono (`CHRONO.XOA`) | Un programme qui continue de travailler derrière le menu |
| Garde (`GARDE.XOA`) | Essaie ce qu'un programme sans droits ne doit pas pouvoir faire, et montre que le noyau le refuse |

Avec eux : les 21 langues (`XENONOS\Langues`), les quatorze thèmes
(`XENONOS\Themes`), et des fichiers d'exemple (une mire en BMP, PNG et JPEG, des
gammes en WAV, MP3, AAC, FLAC et Ogg, un texte et un petit film).

## Installer

1. Il faut une Xbox 360 qui sait déjà démarrer XeLL (par exemple
   ABadAvatar / BadUpdate → FreeMyXe → XeLL sur le tableau de bord 17559, ou
   une console modifiée par le matériel).
2. Du fichier `XenonOS-v1.88.0-USB.zip` de la page des versions, copiez
   `xenon.elf` et le dossier `APP` à la racine d'une clé USB en FAT32, avec
   les fichiers `.SAV` vides que votre clé n'a pas encore. N'écrasez jamais
   un `.SAV` que vous avez déjà. Sous Windows, `XenonOS-Cle-v1.88.0.exe`, sur
   la même page, fait cette étape pour vous, et peut d'abord formater la clé
   en FAT32, après un avertissement
   ([docs/INSTALLATION.md](docs/INSTALLATION.md#le-plus-simple--loutil-pour-windows)).
3. Pour la PlayStation, posez le BIOS de votre console dans
   `XENONOS\BIOS` (par exemple `SCPH5502.BIN`).
4. Débranchez le câble réseau et coupez le Wi-Fi avant de lancer la chaîne de
   la faille, comme ses auteurs le conseillent.
5. Démarrez XeLL : il démarre XenonOS.

Trois façons de le lancer sont décrites dans
[docs/INSTALLATION.md](docs/INSTALLATION.md) : XeLL lance `xenon.elf` ; le
petit chargeur (`xenon.elf`) lance le noyau `NOYAU.ELF` ; ou le démarrage
sans l'écran bleu de XeLL.

## Ranger sa clé USB

```
xenon.elf, NOYAU.ELF         le chargeur et le noyau (voir Installer) ; ils restent à la racine
BadUpdatePayload\, Content\  la chaîne de démarrage (à vous) ; elle reste à la racine
XENONOS\Programmes\          les programmes (.XOA) et leurs fichiers, montrés dans la section Programmes
XENONOS\Emulateurs\<console>\  les émulateurs : NES\XNES.XOA, SNES\XSNES.XOA, Mastersystem\SMS.XOA,
                             Megadrive\MD.XOA, gb\GB.XOA, gbc\GB.XOA, PS1\PS1.XOA,
                             Gamecube\GC.XOA, XBOX Original\XBOX.XOA
XENONOS\BIOS\                le BIOS de votre PlayStation (SCPH5502.BIN…), jamais fourni
XENONOS\Themes\              les thèmes, un dossier chacun (THEME.TXT et son image)
XENONOS\Langues\             les langues de l'interface, un fichier chacune (EN.TXT, ES.TXT, DE.TXT…)
XENONOS\Systeme\             INTERFACE.DAT, la liste « Reprendre »
XENONOS\Sauvegardes\         les .SAV : réglages, réseaux retenus, partages, sauvegardes : à vous, à ne jamais partager
Games\Emulator\<marque>\<console>\   vos jeux (fichiers ou .zip), avec logo.png et images si vous en avez ;
                             le dossier de la console s'appelle NES, SNES, MASTERSYSTEM, MEGADRIVE, GB, GBC, PS1,
                             GAMECUBE ou XBOX ORIGINAL
Games\Emulator\…\Saves\      les parties gardées, écrites par XenonOS
Games\HomeBrew\              les jeux écrits pour XenonOS (.XOA)
Games\FAVORIS.TXT            vos favoris, écrit par XenonOS
Audio\, Video\, Pictures\    musique, films et images, trouvés par Multimédia (aussi sur le disque dur)
```

Depuis la V1.86.0 (« Dossier XENONOS »), tout le système est dans `XENONOS`.
Une clé d'avant (`APP`, les `.SAV` à la racine) marche toujours : le noyau
cherche d'abord à la nouvelle place, puis à l'ancienne. L'outil Windows
`XenonOS-Cle`, en mise à jour, la range tout seul (il déplace, ne lit ni
n'efface rien, et n'écrase jamais une sauvegarde). Dans l'explorateur de la
console, les fichiers du système sont cachés ; Réglages › Personnalisation ›
Fichiers système les montre.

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
- **Un disque mis dans le lecteur** : une fenêtre le dit. A joue un CD audio,
  lance un CD PlayStation, ou ouvre les autres disques dans Fichiers.
- **Bouton Guide** : son panneau (reprendre, revenir à l'accueil, volume,
  éteindre l'écran, quitter le programme, éteindre la console).
- **Clavier et souris USB** : ils marchent partout, et un clavier à l'écran
  s'ouvre quand il faut taper.

Les notes d'essai pas à pas de chaque version :
[docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

## Écrire vos programmes

Un programme `.XOA` est du C ordinaire qui reçoit du noyau une table de
services. Les services ont 20 versions :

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
| 19 | image d'un émulateur montrée sans attendre l'écran (`XO_FILM_NOW`) |
| 20 | parties gardées jusqu'à 8 Mo |
| 21 | les vibrations des manettes (`pad_rumble`) |
| 22 | le paquet de mise à jour donné au noyau, qui seul vérifie sa signature et l'installe (`update_begin`, `update_part`, `update_check`, `update_install` ; [MISE-A-JOUR.md](docs/MISE-A-JOUR.md)) |

Le détail est dans [docs/PROGRAMMES.md](docs/PROGRAMMES.md) et
[`include/xo_app.h`](include/xo_app.h).

Le kit de développement (`XenonOS-SDK-v1.88.0.zip` sur la page des versions,
ou [`sdk/`](sdk/)) construit un programme sans construire XenonOS :
- sous Windows, Linux ou macOS, avec Python 3.8 ou plus récent ;
- il va chercher son compilateur (Zig 0.14.1) et vérifie son SHA-256 ;
- il contient une petite bibliothèque, libxo (dessin, texte, manette, son,
  images, sauvegarde) ;
- des modèles : un jeu, un outil, la 3D, le son, le réseau ;
- un simulateur qui fait tourner un programme sur le PC dans une fenêtre ;
- des outils pour les images, les pictogrammes et les sons ;
- et la ligne du code où un programme a planté.

Le guide : [sdk/LISEZMOI.md](sdk/LISEZMOI.md). Les émulateurs de
[`emulateurs/`](emulateurs/LISEZMOI.md) sont de bons exemples de gros
programmes.

## Compiler

Windows x64 et Python 3.11 ou plus récent. La construction va chercher
Zig 0.14.1 et le vérifie ; rien n'est installé dans le système.

```powershell
python scripts/bootstrap.py           # une fois : Zig 0.14.1
python scripts/build.py               # noyau, chargeur, programmes, fichiers d'exemple, dans build/
python scripts/tests_paralleles.py    # les essais sur PC
```

Chaque émulateur se construit dans son dossier ; les commandes sont dans
[emulateurs/LISEZMOI.md](emulateurs/LISEZMOI.md).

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
  démarrage dit non. Le noyau lui-même ne s'adresse qu'à trois services :
  - le serveur d'heure (`pool.ntp.org`) ;
  - MusicBrainz, quand un CD audio est mis : seulement l'identifiant du
    disque et la table de ses pistes (coupé dans Réglages › Son) ;
  - Open-Meteo, si un lieu est réglé : seulement ce lieu.

  Un programme lancé depuis la clé peut joindre des adresses publiques : ne
  lancez que des programmes de confiance. Rien n'attend de connexion venue de
  l'extérieur.
- **Des secrets sur la clé** : `WIFI.SAV` et `NAS.SAV` gardent, sans
  chiffrement, de quoi rejoindre vos réseaux ou ouvrir votre partage. Après
  une sauvegarde, `CLES.SAV` et `NAND.SAV` gardent les clés de votre
  console. Ne les partagez jamais.
- **Les programmes** n'ont pas de droits : ils ne voient que leur mémoire,
  et chaque demande au noyau est vérifiée. Les programmes de dessin qu'ils
  envoient à la puce sont lus instruction par instruction avant d'y arriver.
- **Les commandes à distance** sont fermées à chaque démarrage et ne
  s'ouvrent que depuis la manette. Le journal ne nomme jamais vos fichiers,
  vos jeux, vos albums ni le lieu de la météo.
- La cryptographie n'est pas protégée contre les attaques par mesure du temps.

## Comment c'est essayé

Les mêmes fichiers C sont compilés pour un PC et confrontés à des simulateurs
écrits en Python : contrôleurs USB, clés, manettes, module Wi-Fi et point
d'accès WPA2, contrôleurs du son et du réseau, images de disques et du disque
dur, un lecteur de CD et de DVD, un NAS. Ils sont aussi comparés mot pour mot
au code même de libxenon : **2 812 essais**. Des règles sont retirées une à
une exprès, et chacune doit être remarquée.

Cela vérifie la logique, pas le matériel : chaque version est ensuite essayée
sur la console, et [docs/VALIDATION.md](docs/VALIDATION.md) garde les deux
comptes rendus séparés.

Les émulateurs sont essayés de la même façon, avant toute copie sur la clé :
- dans le simulateur du kit, ou avec un faux noyau qui vérifie chaque liste
  envoyée à la puce et dessine les images comme elle ;
- puis sur tous les jeux de la collection de l'auteur, sans jamais écrire
  leurs noms ;
- l'émulateur PlayStation a en plus ses propres essais du processeur, du
  moteur de géométrie, de la puce de l'image et du décodeur des films ;
- ceux de la GameCube et de la Xbox comparent leur processeur à son manuel
  (GameCube) ou au processeur du PC (Xbox), et démarrent des programmes et des
  disques faits pour l'essai.

## Limites connues

- **Installation** : il faut copier les fichiers à la main sur la clé, et la
  console doit déjà savoir démarrer XeLL. Il n'y a pas encore de mise à jour
  depuis la console.
- **Matériel** : seules des Xbox 360 S ont été essayées, et seulement avec la
  sortie HDMI. Les premières Xbox 360 (sans Wi-Fi interne) et la 360 E ne le
  sont pas.
- Pas de jeux Xbox 360, pas de Xbox Live.
- **Fichiers** : la clé doit être en FAT32, donc pas de fichier de plus de
  4 Go dessus (un film en haute définition peut les dépasser ; le NAS les
  lit). L'écriture sur la clé est lente.
- **Vidéo** : pas de sous-titres ni de choix de piste son ; le 1080p H.264
  est trop lourd pour être fluide ; VP9, HEVC, AV1 et WMV sont refusés ; le
  son Opus et WMA n'est pas joué. Les DVD protégés (CSS) sont refusés, exprès.
- **Web** : le navigateur n'a ni feuilles de style ni scripts, et n'a pas
  encore été essayé sur la console.
- **Émulateurs** : la PlayStation n'a été essayée qu'avec deux jeux, sans les
  pistes audio d'un CD ni la seconde carte mémoire ; la GameCube et la Xbox ne
  font encore tourner aucun jeu (ni dessin 3D, ni son, un processeur bien trop
  lent) ; la Super Nintendo laisse peu de marge ; la Nintendo 64 est mise de
  côté.
- **Langues** : les 21 autres langues de l'interface ont été écrites par un
  assistant d'IA et pas encore relues par des personnes qui les parlent ; les
  programmes et les émulateurs restent en français.
- **Wi-Fi** : réseaux WPA2-Personnel (AES) au nom visible ; ni WPA3 ni
  réseau caché.
- **Programmes en 3D** : la profondeur n'est juste qu'en 720p ; en 1080p, la
  mémoire d'image interne de la puce ne tient pas à la fois l'image et la
  profondeur.
- **Secrets** : `WIFI.SAV` et `NAS.SAV` ne sont pas chiffrés.

La suite est dans [docs/A-FAIRE.md](docs/A-FAIRE.md) et
[docs/SUITE.md](docs/SUITE.md).

## La documentation

Tout est dans [`docs/`](docs), en français :

| Sujet | Documents |
| --- | --- |
| Installer et démarrer | [INSTALLATION](docs/INSTALLATION.md), [DEMARRAGE](docs/DEMARRAGE.md), [DEMARRAGE-ANIME](docs/DEMARRAGE-ANIME.md), [DEMARRAGE-SANS-XELL](docs/DEMARRAGE-SANS-XELL.md), [BOOT](docs/BOOT.md), [LANCEUR](docs/LANCEUR.md), [LOGO](docs/LOGO.md) |
| Interface | [INTERFACE](docs/INTERFACE.md), [THEMES](docs/THEMES.md), [MENU](docs/MENU.md), [LANGUES](docs/LANGUES.md), [IMAGES](docs/IMAGES.md), [ESSAI-ECRAN](docs/ESSAI-ECRAN.md) |
| Fichiers et disques | [FICHIERS](docs/FICHIERS.md), [DISQUE](docs/DISQUE.md), [DISQUE-DUR](docs/DISQUE-DUR.md), [USB](docs/USB.md) |
| Multimédia | [LECTEUR](docs/LECTEUR.md), [LECTEUR-VIDEO](docs/LECTEUR-VIDEO.md), [VIDEO](docs/VIDEO.md), [SON](docs/SON.md), [LECTEUR-RESEAU](docs/LECTEUR-RESEAU.md), [NAVIGATEUR](docs/NAVIGATEUR.md) |
| Jeux | [JEUX](docs/JEUX.md), [EMULATEURS](docs/EMULATEURS.md), [emulateurs/](emulateurs/LISEZMOI.md) |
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
| V1.19.0 à V1.36.0 | La vidéo par FFmpeg et la puce, le navigateur web, le dossier APP et les noms Pulsar, Cinéma, Boussole, l'écriture sur la clé, Internet et l'heure au démarrage, les réglages en sous-menus, l'onglet Jeux, le lecteur réseau SMB |
| V1.37.0 à V1.41.3 | Le kit agrandi, le lecteur réseau amélioré, les DVD vidéo, le module Wi-Fi à la haute vitesse de l'USB |
| V1.42.0 à V1.47.0 | La consolidation après un tour complet du noyau : TCP (fenêtre, accusés sélectifs), réception Wi-Fi, USB rapide durci, chien de garde, reprises automatiques, clé et disque dur |
| V1.48.0 à V1.51.1 | La puce graphique pour les programmes ; les jeux N64, Master System, Mega Drive, Game Boy donnés à leurs émulateurs ; les fiches des jeux ; 21 langues |
| V1.52.0 à V1.54.1 | Les thèmes (`APP\Themes`) : images de fond, relief, Vitrine, Tuiles vivantes |
| V1.55.0 à V1.62.1 | Le démarrage : écran animé, Wi-Fi derrière le menu, écran et point d'accès retenus (menu en 6 s au lieu de 20) ; l'écran et le son consolidés |
| V1.63.0 à V1.71.0 | L'interface dessinée par la puce : glissements, fonds, fondus, cartes et lignes choisies, verre dépoli ; treize thèmes dessinés |
| V1.72.0 | Réglages › Émulateurs : touches, taille et lissage de l'image de chaque console |
| V1.73.0 | La PlayStation dans l'onglet Jeux, donnée à PS1.XOA |
| V1.74.0 à V1.78.0 | **L'interface Arc** : l'arc de lumière par la puce, les cartes en affiches, « Reprendre », les grilles et sous-menus à onglets, le panneau du bouton Guide, les sons, la météo |
| V1.79.0 et V1.80.x | Les CD audio par Pulsar, un disque annoncé par une fenêtre, les titres des CD (MusicBrainz), les images des jeux sur leurs tuiles |
| V1.81.0 | L'écran du petit chargeur et l'extinction animés |
| V1.82.0 et V1.82.1 | Tout un CD copié au nom de son album et de ses titres ; un vrai CD PlayStation lancé dans PS1.XOA ; un programme lit toujours ses fichiers sur sa clé ; **les émulateurs dans ce dépôt et dans l'archive USB** |
| V1.82.2 à V1.84.0 | Le lecteur interrogé pour les CD PlayStation (un CD gravé se joue ; un original n'est pas vu par le lecteur de la console) et le disque lu d'avance ; **l'émulateur PlayStation à pleine vitesse** (son processeur traduit en code de la console, l'image montrée sans attendre l'écran), avec sa carte mémoire, sa partie gardée et ses films ; les premiers pas de la GameCube et de la Xbox |
| V1.85.0 à V1.87.1 | De la place dans le noyau (`INTERFACE.DAT`), les vibrations des manettes et les manettes d'autres marques ; **des objets réels** sur les cartes et les tuiles de l'Arc, l'Arc thème de départ ; **la clé rangée dans un dossier `XENONOS`** (l'outil Windows range une ancienne clé) et les fichiers système cachés ; **la mise à jour par internet**, signée (Système › Mise à jour, [MISE-A-JOUR.md](docs/MISE-A-JOUR.md)) |
| V1.88.0 | **La radio par internet** (Multimédia › Radio : votre liste et l'annuaire libre radio-browser.info, MP3 et AAC, [RADIO.md](docs/RADIO.md)) ; B dans Pulsar garde la musique derrière le menu, le bouton guide met en pause, change de morceau, avance et recule de 10 s |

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
- [MusicBrainz](https://musicbrainz.org) pour les titres des CD, et
  [Open-Meteo](https://open-meteo.com) (CC BY 4.0) pour la météo.
- Les émulateurs de [`emulateurs/`](emulateurs/LISEZMOI.md) reprennent :
  - [SMS Plus GX](https://github.com/libretro/smsplus-gx) ;
  - le module Mega Drive de [Mednafen](https://mednafen.github.io) (d'après
    Genesis Plus de Charles MacDonald), son 68000 et le Z80 de Fuse ;
  - [ymfm](https://github.com/aaronsgiles/ymfm) d'Aaron Giles ;
  - le PSG de CrabEmu de Lawrence Sebald ;
  - [Gambatte](https://github.com/libretro/gambatte-libretro) de Sindre Aamås
    (version libretro).

  Leurs licences : [emulateurs/LISEZMOI.md](emulateurs/LISEZMOI.md).
- Des spécifications publiques, dont l'USB (OHCI, EHCI, stockage de masse,
  HID), FAT, ISO 9660, UDF, HFS Plus, ATA, MMC (READ CD), IEEE 802.11, TCP
  (dont la RFC 2018), et `MS-SMB2` et `MS-NLMP` publiées par Microsoft pour
  le lecteur réseau. Pour les émulateurs écrits ici : la description de la
  PlayStation [psx-spx](https://psx-spx.consoledev.net) ; pour la GameCube, le
  manuel public du PowerPC 750CL d'IBM, YAGCD et [WiiBrew](https://wiibrew.org) ;
  pour la Xbox, les manuels d'Intel et les pages de
  [xboxdevwiki](https://xboxdevwiki.net) sur son noyau, les XBE, XDVDFS et
  l'EEPROM.

Licences et détails : [THIRD_PARTY.md](THIRD_PARTY.md).

## Licence

GPL-2.0, voir [LICENSE](LICENSE). Les émulateurs aussi ; les fichiers repris
d'autres projets gardent leur licence et leurs auteurs.

Xbox et Xbox 360 sont des marques de Microsoft. Nintendo, NES, Super
Nintendo, Nintendo 64, GameCube, Game Boy, Sega, Master System, Mega Drive, Sony,
PlayStation et les autres noms et logos qui apparaissent appartiennent à
leurs propriétaires. Ce projet n'est ni affilié à Microsoft ni à aucun
d'eux, ni approuvé par eux.
