# Installer XenonOS

*English version: [INSTALL.md](../INSTALL.md).*

Ce guide installe les fichiers tout prêts d'une version publiée
(`XenonOS-vX.Y.Z-USB.zip`, sur la
[page des versions](https://github.com/ulrikadam/XenonOS/releases)). Rien
n'est à compiler. Pour fabriquer les fichiers soi-même, voir
[Compiler](../README.fr.md#compiler).

> XenonOS est un projet de loisir. Il n'écrit rien dans la mémoire flash
> de la console (NAND), ses fusibles ou son micrologiciel, et il ne fait pas
> tourner les jeux Xbox 360. Vous l'utilisez à vos risques.

## Ce qu'il faut

- **Une Xbox 360 qui sait déjà lancer XeLL**, par exemple par une chaîne
  logicielle comme ABadAvatar / BadUpdate → FreeMyXe → XeLL sur le tableau
  de bord 17559, ou une console modifiée. **XenonOS ne contient aucune
  faille** : faire démarrer XeLL n'est pas l'affaire de ce projet.
- Essayé sur des Xbox 360 S (cartes « Trinity » et « Corona »). Les autres
  modèles n'ont pas été essayés ; le pilote Wi-Fi est celui du module
  interne de la Slim.
- Une **clé USB en FAT32** (celle de la chaîne de démarrage convient).
- Une **manette sans fil Xbox 360** (les manettes filaires, un clavier ou
  une souris USB marchent aussi).

## Le plus simple : l'outil pour Windows

Depuis la V1.84.0, chaque version a aussi `XenonOS-Cle-vX.Y.Z.exe`, un
petit programme pour Windows qui contient tous les fichiers de la version.
Branchez la clé, lancez le programme, choisissez la clé et appuyez sur
**Préparer la clé**. Il :

- copie le noyau (façon 1 ci-dessous, ou façon 2 avec le petit chargeur),
  le dossier `APP` et, si vous le voulez, les fichiers d'exemple ;
- ajoute les fichiers `.SAV` vides **seulement là où vous n'en avez pas** :
  vos réglages, vos réseaux et vos parties ne sont jamais remplacés ;
- crée des dossiers vides `Games\Emulator\<marque>\<console>`, `Audio`,
  `Video` et `Pictures` si vous cochez la case ;
- garde un `xenon.elf` qui n'est pas celui de XenonOS sous le nom
  `xenon-ancien.elf` au lieu de l'écraser ;
- relit chaque fichier écrit et le vérifie par son empreinte SHA-256 ;
- **met à jour** une clé qui a déjà un ancien XenonOS : seuls les fichiers
  qui ont changé sont réécrits, et il choisit tout seul le petit chargeur
  quand la clé a un `NOYAU.ELF` ;
- finit par la liste de ce qu'il ne peut pas apporter et qui manque encore :
  la chaîne de démarrage, le BIOS de la PlayStation, vos jeux.

Sans la case ci-dessous, il **n'efface jamais** rien : il ne touche ni à
`BadUpdatePayload`, ni à `FreeMyXe.ini`, ni à `Content`, ni à vos jeux.

**Le formatage.** XenonOS ne lit que le FAT32. Pour une clé qui n'est pas
en FAT32, la case **Formater la clé d'abord** est cochée toute seule (vous
pouvez aussi la cocher vous-même, pour une clé neuve). Formater **efface
tout ce qui est sur la clé**, chaîne de démarrage comprise : l'outil le dit
et demande un oui, une seconde fois si la clé contient déjà XenonOS, des
fichiers `.SAV` ou une chaîne de démarrage. Windows demande ensuite
l'autorisation d'administrateur, pour cette étape seulement. L'outil fait
une seule partition FAT32 nommée XENONOS, de n'importe quelle taille
jusqu'à 2 To (Windows lui-même s'arrête à 32 Go), puis copie XenonOS. Il
refuse un disque qui n'est pas une clé USB amovible, le disque de Windows
et une clé à plusieurs partitions. Il **n'apporte aucune faille** : la chaîne de démarrage (par exemple ABadAvatar / BadUpdate /
FreeMyXe) reste à ajouter par vous, et l'outil dit s'il en a trouvé une sur
la clé. La façon 3 (sans l'écran bleu de XeLL) reste à faire à la main,
comme expliqué plus bas.

Le programme n'est pas signé : la première fois, Windows SmartScreen peut
prévenir (« Windows a protégé votre ordinateur » → « Informations
complémentaires » → « Exécuter quand même »). Comparez son empreinte
SHA-256 à celle des notes de la version avant de le lancer. Ses sources sont
dans `scripts/cle_usb/` ; `python scripts/cle_usb/construire.py <le zip
USB>` le refait avec Zig.

## Ce que contient le zip

| Fichier | Ce que c'est | Où le mettre |
| --- | --- | --- |
| `xenon.elf` | XenonOS lui-même (le noyau) | racine de la clé (façon 1), ou renommé `NOYAU.ELF` (façons 2 et 3) |
| `xenon-loader.elf` | Le petit chargeur de XenonOS : il lit `NOYAU.ELF` sur la clé et le lance | renommé `xenon.elf` (façons 2 et 3) |
| Le dossier `APP` | Depuis V1.22.0, tous les programmes, avec les fichiers que chacun lit à côté de lui ; l'onglet **Programmes** les trouve tout seul, avec leur icône | copiez le dossier entier à la racine de la clé |
| `APP/PULSAR.XOA` | **Pulsar**, le lecteur de sons (MP3, AAC/M4A, FLAC, Ogg Vorbis, AIFF, WAV) ; `LECTEUR.XOA` avant V1.22.0 | dans `APP` |
| `APP/CINEMA.XOA` | **Cinéma**, le lecteur vidéo (MP4, MKV, WebM, AVI, MOV, MPG, TS) ; `VIDEO.XOA` avant V1.22.0 | dans `APP` |
| Le dossier `APP/Emulator` | Depuis V1.82.1, les six émulateurs, chacun dans le dossier où le noyau le cherche : `NES/XNES.XOA`, `SNES/XSNES.XOA`, `Mastersystem/SMS.XOA`, `Megadrive/MD.XOA`, `gb/GB.XOA`, `gbc/GB.XOA`, `PS1/PS1.XOA` ; depuis V1.84.0, les premiers pas de ceux de la GameCube et de la Xbox, `Gamecube/GC.XOA` et `XBOX Original/XBOX.XOA` (ils ne font encore tourner aucun jeu) ; de petites démos originales à côté de la plupart, et `LISEZMOI.txt` ; leurs sources sont dans le dossier `emulateurs/` du dépôt | dans `APP` (il y est déjà) |
| Les dossiers `APP/Langues` et `APP/Themes` | Les 21 langues de l'interface (un fichier chacune) et les quatorze thèmes (un dossier chacun) | dans `APP` (ils y sont déjà) |
| `APP/BOUSSOLE.XOA` | **Boussole**, le navigateur léger (texte, images PNG et JPEG, formulaires, sans scripts) ; `NAVIGUE.XOA` avant V1.22.0 ; pour les sites https il veut `CACERT.PEM` à côté de lui (docs/NAVIGATEUR.md) | dans `APP` |
| `APP/CACERT.PEM` | Les autorités de certification que le navigateur croit : la liste de Mozilla publiée par curl (3 décembre 2026, 113 autorités, MPL 2.0) | dans `APP`, à côté de `BOUSSOLE.XOA` |
| `APP/BONJOUR.XOA`, `COMETE.XOA`, `CUBE3D.XOA`, `GARDE.XOA`, `TACHES.XOA`, `CHRONO.XOA` | Programmes d'exemple (`COMETE` est un petit jeu, `CUBE3D` fait tourner un cube en 3D), avec ce qu'ils lisent : `LISEZMOI.TXT` (Bonjour), `ETOILE.BMP` et `TETE.BMP` (Comète), `LIVRE.TXT` (Chrono) | dans `APP` |
| `DEMO.MP4` | Un court film d'exemple (une mire et une note, faits avec FFmpeg) | n'importe où sur la clé |
| `GAMME.*`, `MIRE.*`, `LIVRE.TXT` | Sons, images et texte d'exemple | n'importe où sur la clé |
| `COMETE.SAV`, `REGLAGES.SAV`, `WIFI.SAV`, `CINEMA.SAV`, `NAS.SAV` | Fichiers de sauvegarde vides (512 octets à zéro) : le record du jeu, les réglages de l'interface, les réseaux Wi-Fi retenus, l'endroit où chaque film a été quitté, le lecteur réseau (V1.36.0) | racine de la clé, **seulement si elle n'en a pas déjà** |
| `CLES.SAV`, `NAND.SAV` | Fichiers vides pour la sauvegarde facultative des clés et de la NAND de la console | racine de la clé, seulement si vous voulez cette sauvegarde |
| `xenon-crashtest.elf` | Une version qui fait une faute exprès, pour essayer l'écran d'erreur | **pas** pour l'usage normal |
| `INSTALL.txt`, `INSTALLATION.txt`, `GUIDE.txt`, `THIRD_PARTY.txt`, `LICENSE.txt`, `SHA256SUMS.txt` | Ce guide, les notes d'essai, les licences, les empreintes des fichiers | inutiles sur la clé |

Depuis la V1.31.0, XenonOS sait écrire sur la clé : copier, déplacer,
renommer, effacer, et garder les parties des jeux. Mais il ne crée pas ses
fichiers de réglages : il ne fait que réécrire un fichier `.SAV` qui existe
déjà. C'est pour cela que les fichiers vides sont fournis. **N'écrasez
jamais un `.SAV` que vous avez déjà** (votre record, vos réglages, vos
réseaux retenus).

Depuis V1.22.0, un programme du dossier `APP` cherche sa sauvegarde à côté
de lui, puis à la racine de la clé : laissez vos `.SAV` à la racine, où
ils étaient. Les anciens `LECTEUR.XOA`, `VIDEO.XOA` et `NAVIGUE.XOA` ne
servent plus : vous pouvez les effacer de la racine. L'ancien `VIDEO.SAV`
non plus : Cinéma garde ses films dans `CINEMA.SAV`.

## Trois façons de le lancer

### Façon 1 : XeLL lance XenonOS (la plus simple)

1. Copiez `xenon.elf` à la **racine** de la clé. Gardez une copie d'un
   `xenon.elf` qui y serait déjà.
2. Copiez le dossier `APP` (les programmes) et les fichiers d'exemple voulus.
3. Lancez votre chaîne jusqu'à XeLL. XeLL montre son écran bleu, trouve
   `xenon.elf` et lance XenonOS.

L'écran bleu de XeLL montre les clés et les numéros de série de la
console : ne le photographiez jamais pour d'autres, ne le publiez jamais.

### Façon 2 : le petit chargeur de XenonOS (même écran bleu)

1. Renommez le `xenon.elf` du kit en **`NOYAU.ELF`** et copiez-le à la
   racine.
2. Renommez `xenon-loader.elf` en **`xenon.elf`** et copiez-le à la racine.
3. Lancez votre chaîne. XeLL lance le chargeur, qui montre le logo de
   XenonOS et « CHARGEMENT », lit `NOYAU.ELF` et le lance. XeLL ne connaît
   pas le nom `NOYAU.ELF` : si le menu de XenonOS apparaît, le chargeur a
   fait son travail.

Cette façon ne sert qu'à préparer la façon 3.

### Façon 3 : sans l'écran bleu de XeLL (FreeMyXe 1.2.1 seulement)

FreeMyXe lance une image de 256 Kio, `BadUpdatePayload/xell-2f.bin` : la
première partie de XeLL, puis son écran bleu. XenonOS sait en faire une
copie où l'écran bleu est remplacé par son petit chargeur ; les 16 premiers
Kio de votre original sont gardés octet pour octet.

1. Prenez le code source de la même version (le zip « Source code » de la
   page de la version) et Python 3.11 ou plus récent sur un PC Windows.
2. Mettez le `xenon-loader.elf` du kit dans un dossier `build/` du code
   source, ou fabriquez-le avec `python scripts/build.py`.
3. Copiez **votre propre** `xell-2f.bin` de la clé vers le PC et **gardez
   cet original en lieu sûr** : c'est votre chemin de retour.
4. Lancez `python scripts/xell_image.py chemin\vers\xell-2f.bin`. Il
   vérifie l'original (ce doit être celui de FreeMyXe 1.2.1) et écrit
   `build/xell-xenonos.bin` ; rien n'est écrit si une vérification échoue.
5. Mettez `build/xell-xenonos.bin` sur la clé à la place de
   `BadUpdatePayload/xell-2f.bin`, avec `NOYAU.ELF` et `xenon.elf` comme
   dans la façon 2. Ne changez rien d'autre dans `BadUpdatePayload`.
6. Lancez votre chaîne : l'image du tableau de bord se fige un instant,
   noir, puis le logo de XenonOS et son menu. Plus d'écran bleu.

Pour revenir à XeLL : recopiez votre `xell-2f.bin` original.

## Avant chaque démarrage

- **Débranchez le câble réseau et coupez le Wi-Fi de la console avant de
  lancer la faille**, comme ses auteurs le conseillent (elle tourne sur le
  tableau de bord). Rebranchez le câble une fois XenonOS à l'écran :
  XenonOS ne parle jamais au Xbox Live.
- Aucune image de flash (`updflash.bin`, `updxell.bin`) ni dossier
  `$SystemUpdate` ne doit se trouver sur un support que XeLL voit.

## Premiers pas

| Bouton | Dans le menu |
| --- | --- |
| LB / RB | section précédente / suivante (Accueil, Programmes, Jeux, Multimédia, Fichiers, Réglages, Système) |
| Croix ou stick gauche | carte précédente / suivante |
| A | ouvrir |
| B | revenir (un appui ramène à la section) |
| Guide | son panneau : reprendre, revenir à l'accueil, volume, éteindre l'écran, quitter le programme, éteindre la console |

Pour commencer :

- **Programmes** : les programmes `.XOA` du dossier `APP` de la clé (puis ceux
  de sa racine), chacun avec son icône et son nom.
- **Jeux** : rangez vos jeux dans `Games\Emulator\<marque>\<console>\`, le
  dossier de la console nommé `NES`, `SNES`, `MASTERSYSTEM`, `MEGADRIVE`, `GB`,
  `GBC`, `PS1`, `GAMECUBE` ou `XBOX ORIGINAL` ; A sur un jeu le lance dans son
  émulateur. Pour la
  PlayStation, posez le BIOS de votre console à côté de
  `APP\Emulator\PS1\PS1.XOA` (par exemple `SCPH5502.BIN`) : il n'est pas
  fourni ([JEUX.md](JEUX.md), [EMULATEURS.md](EMULATEURS.md)).
- **Fichiers › Clé USB** : vos fichiers ; **A** sur une image la montre,
  sur un son ouvre le lecteur, sur un texte le lit.
- **Réglages › Réseau › Réseaux Wi-Fi** (ou la carte Wi-Fi de l'Accueil) : rejoindre votre réseau WPA2 avec le clavier
  de l'écran (**Y** le retient pour le prochain démarrage, dans
  `WIFI.SAV`).
- **Réglages** : la langue, le fuseau et le lieu de la météo, le thème, le
  son, les émulateurs, la résolution (720p ou 1080p, gardée pour le
  prochain démarrage ; secours : **LB + RB + B** tenus trois secondes).
- **Système › Éteindre**, ou le panneau du bouton Guide : éteindre la
  console.

Plus de détails : [README.fr.md](../README.fr.md) et les autres documents
de ce dossier.

## Bon à savoir

- `NAS.SAV` (V1.36.0) garde l'adresse des lecteurs réseau (quatre depuis
  V1.38.0), leur partage, leur utilisateur et une empreinte qui vaut le mot
  de passe (NTOWFv2, pas le mot de passe lui-même) **sans chiffrement** :
  qui lit la clé peut ouvrir ces partages avec ces comptes. Préférez un compte du NAS en lecture seule.
- `WIFI.SAV` garde les clés dérivées de vos réseaux **sans chiffrement** :
  qui lit la clé USB peut les rejoindre. Réglages › Réseau › « Oublier les réseaux Wi-Fi » l'efface.
- Après la sauvegarde facultative (Réglages › Avancé › Sauvegarde),
  `CLES.SAV` et `NAND.SAV` contiennent les secrets de votre console : **ne
  les partagez et ne les publiez jamais**.
- Après une écriture sur le disque dur interne, attendez 30 secondes avant
  d'éteindre la console.
- Retirer XenonOS : effacez `xenon.elf`, `NOYAU.ELF` et le dossier `APP`
  (et remettez votre `xell-2f.bin` original si vous avez suivi la
  façon 3).
