# XenonOS

Un petit système d'exploitation pour la Xbox 360, démarré par XeLL, écrit en
C et en assembleur PowerPC. Il a sa propre interface (720p ou 1080p), lit les
clés USB, le disque dur interne et les disques, joue la musique et les
vidéos, se connecte au Wi-Fi et lance ses propres programmes `.XOA`. Ni Linux,
ni code ou kit de Microsoft, ni libxenon lié.

*English version: [README.md](README.md). L'interface et la documentation
détaillée de [`docs/`](docs) sont en français.*

> **État : projet de loisir, V1.37.0 (9 décembre 2026).** Il tourne sur les
> deux Xbox 360 S de l'auteur (cartes « Trinity » et « Corona ») ; les autres
> modèles ne sont pas essayés. Il ne remplace pas le système de la console,
> il ne lance pas les jeux Xbox 360 et ne contient aucune faille : la console
> doit déjà savoir démarrer XeLL. Les fichiers tout prêts sont sur la
> [page des versions](https://github.com/ulrikadam/XenonOS/releases) ; voir
> [docs/INSTALLATION.md](docs/INSTALLATION.md).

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

## Ce qu'il fait

Sauf mention *PC seulement*, chaque ligne a été vue marcher sur la console.
Ce qui a été observé, version par version :
[docs/VALIDATION.md](docs/VALIDATION.md).

| Domaine | Ce qui marche |
| --- | --- |
| Démarrage | Démarré par XeLL sous le nom `xenon.elf`, ou par son propre petit chargeur à la place de l'écran bleu de XeLL sur une console FreeMyXe ([DEMARRAGE-SANS-XELL.md](docs/DEMARRAGE-SANS-XELL.md)) ; un logo et une barre de progression ; l'écran, le son HDMI et les contrôleurs de disques préparés comme XeLL le fait |
| Interface | Sept sections (Accueil, Programmes, Jeux, Multimédia, Fichiers, Réglages, Système), en 720p ou 1080p, dessinées par six fils et montrées par la puce graphique ; manette, clavier USB (sept dispositions) et souris ; réglages gardés sur la clé ([INTERFACE.md](docs/INTERFACE.md)) |
| Fichiers | Clés USB (FAT32, haute vitesse, environ 13 Mo/s en lecture), disque dur interne (FATX), disques de données (ISO 9660, Joliet, HFS ; UDF *PC seulement*), CD audio ; images (BMP, PNG, JPEG), textes ; sur la clé et dans un dossier du disque dur : copier, déplacer, renommer, effacer, nouveau dossier ([FICHIERS.md](docs/FICHIERS.md)) |
| Lecteur réseau | *Nouveau en V1.36.0, pas encore essayé avec un vrai NAS* : un dossier partagé d'un NAS ou d'un PC en SMB 2.0.2 / 2.1, en lecture seule, dans le navigateur de fichiers et pour les lecteurs ([LECTEUR-RESEAU.md](docs/LECTEUR-RESEAU.md)) |
| Son | Analogique et HDMI à 48 kHz ; **Pulsar** joue MP3, AAC, FLAC, Ogg Vorbis, AIFF et WAV, avec la pochette et les morceaux du dossier à la suite, et continue derrière le menu ([LECTEUR.md](docs/LECTEUR.md)) |
| Vidéo | **Cinéma** lit MP4, MKV, WebM, AVI, MOV, MPG et TS grâce à FFmpeg ; 720p H.264 mesuré à 23 à 25 images par seconde une fois le film lancé, avec un décodage allégé ; il propose de reprendre un film là où on l'a laissé ([LECTEUR-VIDEO.md](docs/LECTEUR-VIDEO.md)) |
| Web | **Boussole** montre le texte, les liens, les images et les formulaires des pages web en http et https (BearSSL, certificats vérifiés) ; ni feuilles de style ni scripts ; *PC seulement* pour l'instant ([NAVIGATEUR.md](docs/NAVIGATEUR.md)) |
| Jeux | La section Jeux montre ce que vous mettez dans le dossier `Games` de votre clé et donne un jeu au programme émulateur que vous y mettez aussi. **XenonOS ne contient ni jeu, ni ROM, ni émulateur** ([JEUX.md](docs/JEUX.md)) |
| Réseau | Le câble et le module Wi-Fi interne de la console (WPA2-Personnel, réseaux retenus rejoints au démarrage) ; l'heure prise sur Internet ; un journal et des commandes à distance pour un PC du même réseau ([RESEAU.md](docs/RESEAU.md), [WIFI.md](docs/WIFI.md)) |
| Processeur et mémoire | Six fils matériels avec un répartiteur de tâches, interruptions, traduction d'adresses ; les programmes tournent sans droits sur un autre fil, ne voient que leur mémoire et chaque demande est vérifiée ([COEURS.md](docs/COEURS.md), [PROTECTION.md](docs/PROTECTION.md)) |
| Puce graphique | Montre l'interface et les films ; dessine en 3D par le code même de libxenon, repris sans changement ([3D.md](docs/3D.md)) |
| Système | Températures, bouton d'alimentation, télécommande et tiroir lus par le contrôleur système ; une sauvegarde facultative qui **lit** les clés et la NAND de la console vers la clé ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |

À propos du pilote Wi-Fi : à la connaissance de l'auteur, il n'existait pas de
pilote sans système d'exploitation pour le module interne de la Xbox 360 S
(USB `045E:0765`). Celui-ci a été écrit d'après le correctif Linux publié
([Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi))
et les formats de messages du pilote Linux `mwifiex`, avec sa propre poignée
de main WPA2.

## Installer

1. Il faut une Xbox 360 qui sait déjà démarrer XeLL (par exemple
   ABadAvatar / BadUpdate → FreeMyXe → XeLL sur le tableau de bord 17559, ou
   une console modifiée par le matériel).
2. Du fichier `XenonOS-v1.37.0-USB.zip` de la page des versions, copiez
   `xenon.elf` et le dossier `APP` à la racine d'une clé USB en FAT32, avec
   les fichiers `.SAV` vides que votre clé n'a pas encore. N'écrasez jamais
   un `.SAV` que vous avez déjà.
3. Débranchez le câble réseau et coupez le Wi-Fi avant de lancer la chaîne de
   la faille, comme ses auteurs le conseillent.
4. Démarrez XeLL : il démarre XenonOS.

Le détail, le petit chargeur et le démarrage sans l'écran bleu de XeLL :
[docs/INSTALLATION.md](docs/INSTALLATION.md).

## S'en servir

LB / RB changent de section, la croix ou le stick déplacent, A ouvre, B
revient ; X, Y et START font ce que dit la barre du bas de chaque page. Le
bouton guide, sur un programme, ouvre son panneau (le garder ouvert derrière
le menu, mettre la musique en pause, le fermer). Les notes d'essai pas à pas
de chaque version : [docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

## Écrire vos programmes

Un programme `.XOA` est du C ordinaire qui reçoit du noyau une table de
services : texte, dessin, manettes et souris, heure, fichiers, son, images,
une sauvegarde, de la mémoire, la 3D, des fils, des connexions TCP. Le kit
de développement (`XenonOS-SDK-v1.37.0.zip` sur la page des versions, ou
[`sdk/`](sdk/)) en construit un sans construire XenonOS, sous Windows, Linux
ou macOS, avec Python 3.8 ou plus récent ; il va chercher son compilateur
(Zig 0.14.1) et vérifie son SHA-256. Depuis V1.37.0, il a aussi une petite
bibliothèque (libxo : dessin, texte, manette, son, images, sauvegarde), des
modèles (un jeu, un outil, la 3D, le son, le réseau), un simulateur qui fait
tourner un programme sur le PC dans une fenêtre, des outils pour les images,
les pictogrammes et les sons, et la ligne du code où un programme a planté.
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
  au chargeur, à `FreeMyXe.ini`, à `BadUpdatePayload`, à `Content` ni à un
  fichier `.SAV` ; les sauvegardes sont réécrites en place.
- **Le lecteur réseau** n'est jamais ouvert qu'avec le droit de lire, et
  seulement à une adresse du réseau de la maison.
- **Internet** s'ouvre au démarrage, sauf si Réglages › Réseau › Internet au
  démarrage dit non. Le noyau lui-même ne demande que deux noms (le serveur
  d'heure et gnudb) ; un programme lancé depuis la clé peut alors joindre
  des adresses publiques : ne lancez que des programmes de confiance. Rien
  n'attend de connexion venue de l'extérieur.
- **Des secrets sur la clé** : `WIFI.SAV` et `NAS.SAV` gardent, sans
  chiffrement, de quoi rejoindre vos réseaux ou ouvrir votre partage ; après
  une sauvegarde, `CLES.SAV` et `NAND.SAV` gardent les clés de votre
  console. Ne les partagez jamais.
- **Les commandes à distance** sont fermées à chaque démarrage et ne
  s'ouvrent que depuis la manette. Le journal ne nomme jamais vos fichiers.
- La cryptographie n'est pas protégée contre les attaques par mesure du temps.

## Comment c'est essayé

Les mêmes fichiers C sont compilés pour un PC et confrontés à des simulateurs
écrits en Python (contrôleurs USB, clés, manettes, module Wi-Fi et point
d'accès WPA2, contrôleurs du son et du réseau, images de disques et du disque
dur, un NAS) et au code même de libxenon, comparé mot pour mot : 1 928
essais. Des règles sont aussi retirées une à une exprès, et chacune doit être
remarquée. Cela vérifie la logique, pas le matériel : chaque version est
ensuite essayée sur la console, et [docs/VALIDATION.md](docs/VALIDATION.md)
garde les deux comptes rendus séparés.

## Limites connues

- Pas de jeux Xbox 360, pas de Xbox Live, pas de disques de jeu.
- L'interface et la documentation sont en français seulement.
- Vidéo : les premières secondes d'un film peuvent perdre des images ; VP9,
  HEVC, AV1 et WMV sont refusés. Le son Opus et WMA n'est pas joué.
- Le navigateur web n'a ni feuilles de style ni scripts.
- Le lecteur réseau demande son adresse et son partage tapés à la main, ne
  parle que SMB 2 et lit les fichiers jusqu'à 4 Go.
- L'écriture sur la clé USB est lente.
- Wi-Fi : réseaux WPA2-Personnel (AES) au nom visible ; la connexion au
  démarrage retarde le menu de quelques secondes.
- L'horloge de la console n'est jamais réglée ; les ventilateurs et les
  tensions restent au contrôleur de la console.

La suite est dans [docs/A-FAIRE.md](docs/A-FAIRE.md).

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
- [FFmpeg](https://ffmpeg.org) 9.1 (LGPL-2.1), [BearSSL](https://bearssl.org)
  0.6 (MIT), [minimp3](https://github.com/lieff/minimp3) et
  [minimp4](https://github.com/lieff/minimp4) (CC0),
  [dr_flac](https://github.com/mackron/dr_libs),
  [stb_vorbis](https://github.com/nothings/stb),
  [faad2](https://github.com/knik0/faad2) (GPL-2.0 ou plus récente ; « Code
  from FAAD2 is copyright (c) Nero AG, www.nero.com »), la liste de
  certificats de Mozilla (MPL 2.0), la police Aileron de Sora Sagano (CC0).
- Des spécifications publiques, dont l'USB (OHCI, EHCI, stockage de masse,
  HID), FAT, ISO 9660, UDF, HFS Plus, ATA, IEEE 802.11, et `MS-SMB2` et
  `MS-NLMP` publiées par Microsoft pour le lecteur réseau.

Licences et détails : [THIRD_PARTY.md](THIRD_PARTY.md).

## Licence

GPL-2.0, voir [LICENSE](LICENSE).

Xbox et Xbox 360 sont des marques de Microsoft. Les autres noms et logos qui
apparaissent appartiennent à leurs propriétaires. Ce projet n'est ni affilié
à Microsoft ni à aucun d'eux, ni approuvé par eux.
