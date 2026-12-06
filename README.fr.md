# XenonOS

**Un système d'exploitation indépendant pour la Xbox 360, écrit à partir de
zéro en C et en assembleur PowerPC, sans rien en dessous.** Sa propre
interface en 720p ou 1080p, un lecteur de sons (MP3, AAC, FLAC, Ogg Vorbis,
WAV) qui continue de jouer derrière le menu, le disque dur interne, le
lecteur de disques, les clés USB, les manettes, claviers et souris,
l'Ethernet et un pilote qui marche pour le module Wi-Fi interne de la
console, six fils du processeur, la protection de la mémoire pour les
programmes, et la 3D de la puce graphique.

Pas de Linux, pas de code de Microsoft, pas de kit de développement, pas de
libxenon lié. XenonOS est lancé par
[XeLL](https://github.com/Free60Project/xell-reloaded), ou, sur une console
avec FreeMyXe, par son propre petit chargeur à la place de l'écran bleu de
XeLL, puis tourne seul sur la machine.

*English version: [README.md](README.md). La documentation détaillée est
dans [`docs/`](docs).*

> **État : projet de loisir, défi technique. Version V1.18.0 (jalon M150,
> 6 décembre 2026).** Il tourne sur deux consoles (cartes de Xbox 360 S
> « Trinity » et « Corona »). Il ne remplace ni Linux ni le système
> d'origine, et ne fait pas tourner les jeux Xbox 360.
>
> **Fichiers tout prêts :** [page des versions](https://github.com/ulrikadam/XenonOS/releases) :
> à copier sur une clé USB, rien à compiler. Voir
> [docs/INSTALLATION.md](docs/INSTALLATION.md).

![Le menu principal de V1.18.0 (simulation sur PC)](docs/images/interface-accueil.png)

*Toutes les images de cette page sont produites par le vrai code du noyau
compilé pour un PC et dessinées dans un écran simulé. Ce ne sont **pas**
des photos d'une console ; les noms, tailles et températures y sont
inventés.*

## Sommaire

- [Captures](#captures)
- [En bref](#en-bref)
- [Ce qu'il fait](#ce-quil-fait)
- [Le lecteur de sons](#le-lecteur-de-sons)
- [Le pilote Wi-Fi](#le-pilote-wi-fi)
- [L'écriture sur le disque dur interne](#lécriture-sur-le-disque-dur-interne)
- [Installer et lancer](#installer-et-lancer)
- [S'en servir](#sen-servir)
- [Suivre et piloter depuis un PC](#suivre-et-piloter-depuis-un-pc)
- [Écrire vos programmes](#écrire-vos-programmes)
- [Compiler](#compiler)
- [Sûreté et vie privée](#sûreté-et-vie-privée)
- [Comment c'est essayé](#comment-cest-essayé)
- [Organisation du code](#organisation-du-code)
- [Limites connues](#limites-connues)
- [La suite](#la-suite)
- [Remerciements et sources](#remerciements-et-sources)
- [Licence](#licence)

## Captures

| Multimédia | Les fichiers du disque dur | Le lecteur de sons |
| --- | --- | --- |
| ![Multimédia](docs/images/interface-multimedia.png) | ![Disque dur](docs/images/interface-fichiers-disque.png) | ![Lecteur de sons](docs/images/lecteur.png) |

| Le bouton guide sur le lecteur | Un programme en attente derrière le menu | Les réseaux Wi-Fi entendus |
| --- | --- | --- |
| ![Panneau guide](docs/images/panneau-guide.png) | ![Programme en attente](docs/images/panneau-attente.png) | ![Wi-Fi](docs/images/interface-wifi.png) |

| Réglages | Système | Matériel et températures |
| --- | --- | --- |
| ![Réglages](docs/images/interface-reglages.png) | ![Système](docs/images/interface-systeme.png) | ![Matériel](docs/images/interface-materiel.png) |

| Clavier de l'écran | Lire un texte | Lancer un programme |
| --- | --- | --- |
| ![Clavier](docs/images/interface-clavier.png) | ![Texte](docs/images/interface-texte.png) | ![Lancer](docs/images/interface-lancer.png) |

| Éteindre | La couleur verte | La veille |
| --- | --- | --- |
| ![Éteindre](docs/images/interface-eteindre.png) | ![Vert](docs/images/interface-vert.png) | ![Veille](docs/images/interface-veille.png) |

| À propos | L'Atelier (les essais passés) | `COMETE.XOA`, un jeu d'exemple |
| --- | --- | --- |
| ![À propos](docs/images/interface-a-propos.png) | ![Atelier](docs/images/interface-atelier.png) | ![Comète](docs/images/jeu-comete.png) |

## En bref

| | |
| --- | --- |
| Version | V1.18.0, 150 jalons (M1 à M150), chacun annoncé, essayé sur PC, puis essayé sur la console |
| Essais sur PC | 1 633, contre du matériel simulé, plus des centaines de règles retirées exprès qui doivent chacune être remarquées |
| Consoles | Xbox 360 S « Trinity » et « Corona », tableau de bord 17559 |
| Noyau | un fichier d'environ 1,6 Mo ; dans sa fenêtre de 3 Mo, 878 Ko restent une réserve surveillée |
| Programmes d'exemple | `LECTEUR` (le lecteur de sons), `COMETE` (un jeu), `CUBE3D` (3D), `BONJOUR`, `GARDE`, `TACHES`, `CHRONO` |
| Langue | L'interface et la documentation sont en français ; le code et ses commentaires en anglais |

## Ce qu'il fait

Tout ce qui suit a été **vu marcher sur une console**, sauf mention *PC
seulement*. Jalon par jalon, avec ce qui a été vraiment observé :
[docs/JALONS.md](docs/JALONS.md) et [docs/VALIDATION.md](docs/VALIDATION.md).

### Le démarrage

| Domaine | Ce qui marche |
| --- | --- |
| Démarrage | Lancé par XeLL comme `xenon.elf`, prend le processeur Xenon ; un écran d'erreur avec les registres ([BOOT.md](docs/BOOT.md), [EXCEPTIONS.md](docs/EXCEPTIONS.md)) |
| Son propre chargeur | Un petit chargeur (`xenon-loader.elf`) lit `NOYAU.ELF` sur la clé, le vérifie avant d'écrire le premier octet et le lance comme XeLL le ferait. Mis dans une copie de l'image XeLL de FreeMyXe à la place de l'écran bleu, **XenonOS démarre sans l'écran bleu de XeLL** (qui montre les clés de la console), et plus vite ([DEMARRAGE-SANS-XELL.md](docs/DEMARRAGE-SANS-XELL.md)) |
| Tout préparé par lui-même | L'écran (le `xenos_init` de libxenon, son texte inchangé), le son HDMI, les contrôleurs du disque dur et du lecteur, les réglages du contrôleur d'alimentation, dans l'ordre de XeLL, à chaque démarrage |
| Logo | Le logo de XenonOS et une barre, du chargeur jusqu'au menu ([LOGO.md](docs/LOGO.md)) |
| 1080p | Réglages › Résolution : 1080p (les réglages du tableau de bord relevés sur cette console, l'image agrandie par la puce) ou 720p, gardé pour le prochain démarrage ; secours : LB + RB + B tenus 3 s |

### L'interface

| Domaine | Ce qui marche |
| --- | --- |
| Menu | Sept sections (Accueil, Programmes, Multimédia, Fichiers, Réseau, Réglages, Système) avec LB / RB, des cartes aux pictogrammes dessinés, un fond animé (vagues, lumières, aurore), des lettres lissées (Aileron), une barre d'état avec l'heure, le Wi-Fi, la température, la charge du processeur et la mémoire ([INTERFACE.md](docs/INTERFACE.md)) |
| Pages | Chaque page dans sa fenêtre et en français écrit : listes, textes, questions, les boutons dessinés dans leurs couleurs ; un seul B ramène à la section |
| Dessin | Dessiné par six fils en bandes, puis posé par la puce graphique elle-même, calé sur les retours d'image de l'écran (quelques pour cent du processeur au repos) |
| Réglages | Fond animé, animations, couleur (violet, bleu, vert, orange, rose), veille (l'écran s'assombrit, l'heure seule), résolution, manettes, clavier ; gardés sur la clé dans `REGLAGES.SAV` |
| Bouton guide | Sur un programme, ou depuis le menu quand un programme attend derrière : un panneau dans le style de l'interface (ce qui est ouvert, une ligne par choix avec son pictogramme) ([LANCEUR.md](docs/LANCEUR.md)) *V1.18.0 : PC seulement pour l'instant* |
| Souris | Une flèche ; un clic gauche va où elle montre, le clic droit est B ([INTERFACE.md](docs/INTERFACE.md)) |
| Atelier | Réglages › Atelier garde tous les essais passés (écran, puce, mémoire, interruptions, son, 3D...) |

### Le processeur, la mémoire et la protection

| Domaine | Ce qui marche |
| --- | --- |
| Six fils | Les six fils matériels dans le noyau ; un répartiteur confie le travail aux fils 1 à 5 ; calcul à virgule et vectoriel sur les six ; l'unité vectorielle pour les copies et remplissages là où elle va plus vite ; les fils oisifs se reposent ([COEURS.md](docs/COEURS.md)) |
| Interruptions | La minuterie du processeur dès le démarrage ; le lecteur de disques, les quatre contrôleurs USB, le réseau câblé, le contrôleur d'alimentation et le disque dur servis par interruption, chacun avec un garde-fou qui le lâche s'il s'emballe (le retour d'image de l'écran n'arrive pas au processeur : il reste lu) ([EXCEPTIONS.md](docs/EXCEPTIONS.md)) |
| Mémoire | Une carte de chaque zone, vérifiée au démarrage ; un distributeur de 450 Mo ; un essai de la mémoire ; les copies 64 bits et vectorielles vérifiées à chaque démarrage ([MEMOIRE.md](docs/MEMOIRE.md)) |
| Traduction d'adresses | Allumée à chaque démarrage, avec les lignes de libxenon, après un essai ([PROTECTION.md](docs/PROTECTION.md)) |
| Programmes protégés | Les programmes sans droits tournent en état sans privilèges sur un autre cœur, ne voient que leur mémoire et demandent chaque service au noyau par appel système ; chaque adresse qu'ils donnent est vérifiée ; une faute n'arrête que ce programme |
| Deux programmes à la fois | Le bouton guide garde un programme ouvert derrière le menu et en lance un second ; celui de derrière garde son heure, ses fichiers, sa sauvegarde et sa mémoire (le lecteur de sons, aussi sa musique) |
| Tâches | Un programme sans droits peut lancer jusqu'à trois tâches sur d'autres fils (`TACHES.XOA`) |

### La puce graphique et la 3D

| Domaine | Ce qui marche |
| --- | --- |
| Affichage | L'image dessinée cachée, puis montrée au retour d'image ; la puce montre l'image du noyau ; 59,9 images par seconde mesurées ([PUCE-GRAPHIQUE.md](docs/PUCE-GRAPHIQUE.md), [VIDEO.md](docs/VIDEO.md)) |
| 3D | Le code 3D de libxenon repris tel quel par des scripts : processeur de commandes, mémoire interne, triangles, le cube qui tourne de son exemple ; les programmes dessinent leurs triangles par cinq services (`CUBE3D.XOA`) ([3D.md](docs/3D.md)) |
| L'écran | L'EDID du téléviseur lu et vérifié (ce qu'il préfère : 1080p à 60 Hz sur la console essayée) |

### Le stockage et les fichiers

| Domaine | Ce qui marche |
| --- | --- |
| Clés USB | FAT32, seize secteurs par demande ; **haute vitesse (EHCI), 13 Mo/s mesurés**, avec repli tout seul ; un hub ([USB.md](docs/USB.md)) |
| Explorateur | La clé, le disque dur et les disques : dossiers, tailles, un lecteur de texte page par page, images (BMP, PNG, JPEG), sons, programmes ([FICHIERS.md](docs/FICHIERS.md), [IMAGES.md](docs/IMAGES.md)) |
| Lecteur de disques | Lecture seule : disques de données en ISO 9660 / Joliet, UDF (*PC seulement*) et HFS / HFS Plus d'un Mac ; CD audio joués (pause, sauts, volume) et **copiés sur le disque dur en WAV**. Pas de disques de jeu ([DISQUE.md](docs/DISQUE.md)) |
| Disque dur interne | La partition FATX parcourue et lue ; **écrite seulement dans un dossier, `XENONOS`** (plus bas) ([DISQUE-DUR.md](docs/DISQUE-DUR.md)) |
| Sauvegardes | La sauvegarde d'un programme, les réglages, les réseaux retenus : chacun réécrit en place dans un fichier `.SAV` de 512 octets qui existe déjà, rien d'autre sur la clé ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |
| Sauvegarde de la console | Réglages › Avancé › Sauvegarde : les clés de la console et toute sa NAND **lues** (jamais écrites) et copiées dans `CLES.SAV` et `NAND.SAV` sur la clé, après un avertissement ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |

### Le son

| Domaine | Ce qui marche |
| --- | --- |
| Sortie | Le contrôleur audio de la console, analogique et HDMI (préparé par XenonOS), 48 kHz ([SON.md](docs/SON.md)) |
| Sons | Notes, fichiers WAV, CD audio (44,1 kHz convertis en 48 kHz) |
| Le lecteur de sons | `LECTEUR.XOA` : MP3, MP2, MP1, AAC / M4A, FLAC, Ogg Vorbis, AIFF, WAV, avec pochette, barres du son et les morceaux du dossier à la suite ; il continue de jouer derrière le menu (plus bas) |

### Les manettes et le système

| Domaine | Ce qui marche |
| --- | --- |
| Manettes | Manettes sans fil Xbox 360 par le récepteur interne, jusqu'à quatre (joueurs 2 à 4 avec leurs voyants), manettes filaires |
| Clavier | Claviers USB en sept dispositions, accents en deux touches, répétition |
| Souris | Une souris USB « boot », directe ou derrière un hub, branchée aussi après le démarrage (depuis V1.17.0) |
| Contrôleur d'alimentation | Lecture seule : températures, horloge, câble vidéo, bouton d'alimentation, télécommande (elle pilote le menu comme la manette) et tiroir ; les voyants de la façade sur demande (*PC seulement*) ([ALIMENTATION.md](docs/ALIMENTATION.md)) |
| Matériel | Processeur, carte, puce graphique, câble, disques et appareils internes identifiés ([MATERIEL.md](docs/MATERIEL.md)) |
| Programmes | Programmes `.XOA` de la clé, par une interface fixe (`include/xo_app.h`, version 12) : texte, dessin, manettes, son, images, sauvegardes, mémoire, 3D, tâches, un document donné par l'explorateur ([PROGRAMMES.md](docs/PROGRAMMES.md)) |

### Le réseau

| Domaine | Ce qui marche |
| --- | --- |
| Ethernet | Une adresse donnée par la box (DHCP), ou une adresse locale fixe ; le journal du noyau et ses commandes en UDP ([RESEAU.md](docs/RESEAU.md)) |
| **Wi-Fi** | **Le module interne Marvell 88W8786U : démarrage de son micrologiciel, écoute passive, WPA2-PSK (CCMP), DHCP, réseaux retenus rejoints au démarrage** ; la clé de groupe renouvelée et une liaison perdue rejointe toute seule (*PC seulement*) ([WIFI.md](docs/WIFI.md)) |
| Internet | Un interrupteur, fermé à chaque démarrage et ouvert seulement à la manette : alors un nom cherché et une page lue sur un seul site (gnudb, pour les titres des CD : pas encore utilisé). Rien d'autre ne sort de la maison |
| Commandes à distance | Fermées à chaque démarrage, ouvertes à la manette seulement ; alors un PC peut lire l'écran et appuyer sur des boutons ([ESSAIS-A-DISTANCE.md](docs/ESSAIS-A-DISTANCE.md)) |

## Le lecteur de sons

![Le lecteur de sons en 1080p (simulation sur PC)](docs/images/lecteur-1080.png)

`LECTEUR.XOA` ([LECTEUR.md](docs/LECTEUR.md)) s'ouvre quand on choisit un
son dans l'explorateur, sur la clé, le disque dur ou un disque :

- **Formats** : MP3, MP2, MP1 (minimp3), AAC en `.M4A` et `.AAC` (faad2,
  minimp4), FLAC (dr_flac), Ogg Vorbis (stb_vorbis), AIFF et WAV.
- **Son écran** : la pochette quand le fichier en a une, le titre,
  l'artiste et l'album, 36 barres de ce qu'on entend, le temps, le volume.
- **Le dossier** : à la fin d'un morceau le suivant commence sans silence ;
  gauche et droite pour le précédent et le suivant ; « 3 / 12 » en haut.
- **Boutons** : A pause, LB / RB dix secondes, LT / RT une minute, haut /
  bas le volume, B retour aux fichiers.
- **Derrière le menu** : le bouton guide, « Garder ouvert », et la musique
  continue pendant qu'on parcourt les menus, les fichiers ou les images ;
  le bouton guide depuis le menu offre alors pause, suivant, précédent et
  arrêt.

*V1.15.0 essayée sur la console ; V1.16.0 à V1.18.0 (l'AAC, le nouvel écran,
le dossier, la lecture derrière le menu) en partie : la lecture derrière le
menu a été vue marcher.*

## Le pilote Wi-Fi

À la connaissance de l'auteur (sans vérification exhaustive), il n'existait
pas de pilote hors Linux pour le module Wi-Fi interne de la Xbox 360 S (USB
`045E:0765`). XenonOS en a un, écrit à partir :

- du correctif Linux publié
  [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi),
  qui a montré que le module démarre un micrologiciel rangé dans sa propre
  flash ;
- des formats de messages du pilote Linux `mwifiex` (aucun code copié).

Ce qu'il fait, chaque étape observée sur le vrai matériel :

1. lit les descripteurs USB du module (trois paires de points bulk) ;
2. demande son état à la ROM de démarrage, puis démarre le micrologiciel
   (message `MRVL`) ;
3. écoute passive des canaux 1 à 13 (le module ne fait qu'écouter) ;
4. association, puis la poignée de main WPA2 en quatre temps faite par le
   noyau (`kernel/wpa.c`, avec ses propres SHA-1 / HMAC / PBKDF2 / AES /
   enveloppe de clé dans `kernel/crypto.c`), les clés confiées au
   micrologiciel ;
5. DHCP, ARP et ping ; des trames entières par transfert USB.

Sur PC seulement pour l'instant : la clé de groupe renouvelée quand la box
la change, et une liaison perdue rejointe toute seule, de plus en plus
espacé.

## L'écriture sur le disque dur interne

L'écriture a été ajoutée pas à pas, à la demande de l'auteur, chaque pas
annoncé, essayé sur PC, puis sur la console
([DISQUE-DUR.md](docs/DISQUE-DUR.md)) :

- le pilote ne connaît que trois commandes : identifier, lire et écrire ;
  jamais une commande qui formate, verrouille ou règle le disque ;
  l'écriture a une porte, fermée au démarrage et ouverte seulement autour
  d'une opération confirmée, et chaque secteur doit être dans la partition
  des données ;
- l'écrivain (`kernel/fatx_write.c`) ne travaille que dans le dossier
  `XENONOS`, jamais sur `XENONOS` lui-même, jamais ailleurs (`Content`, les
  profils, les sauvegardes et les jeux ne sont jamais touchés) ; chaque
  secteur qu'il écrit passe par une clôture octet par octet et est relu ;
- ce qu'il fait : créer `XENONOS` et ses dossiers `IMAGES`, `MUSIQUE`,
  `VIDEOS`, `TEXTES` ; copier des fichiers de la clé ou d'un disque
  (plusieurs d'un coup, ou tout un CD audio en fichiers WAV), dans le
  dossier de leur sorte ou celui qu'on choisit ; créer un dossier,
  renommer, déplacer, effacer un fichier ou tout un dossier ; chaque
  opération est confirmée à l'écran d'abord, B arrête une copie et rend
  tout ;
- il écrit dans un ordre qui survit à une coupure de courant ; les essais
  sur PC coupent le courant à chaque écriture et retirent exprès chaque
  règle : chacune doit être remarquée.

## Installer et lancer

**Le plus simple** : téléchargez `XenonOS-v1.18.0-USB.zip` sur la
[page des versions](https://github.com/ulrikadam/XenonOS/releases) et
suivez [docs/INSTALLATION.md](docs/INSTALLATION.md). En bref :

1. Il faut une Xbox 360 qui **sait déjà lancer XeLL** (par exemple
   ABadAvatar / BadUpdate → FreeMyXe → XeLL sur le tableau de bord 17559,
   ou une console modifiée). **XenonOS ne contient aucune faille**.
2. Copiez `xenon.elf`, `LECTEUR.XOA` et les programmes à la racine d'une clé
   USB en FAT32, avec les fichiers `.SAV` vides que la clé n'a pas encore.
3. Débranchez le câble réseau et coupez le Wi-Fi avant de lancer la faille,
   comme ses auteurs le conseillent ; rebranchez le câble une fois XenonOS
   à l'écran.
4. Lancez votre chaîne jusqu'à XeLL : il lance XenonOS.

[docs/INSTALLATION.md](docs/INSTALLATION.md) explique aussi le petit
chargeur de XenonOS et comment démarrer **sans l'écran bleu de XeLL** sur
une console avec FreeMyXe.

## S'en servir

| Bouton | Ce qu'il fait |
| --- | --- |
| LB / RB | section précédente / suivante |
| Croix, stick gauche | carte précédente / suivante, haut et bas dans les listes |
| A | ouvrir, confirmer |
| B | revenir, annuler |
| X, Y, START | ce que dit la barre du bas de la page (copier, nouveau dossier, effacer...) |
| Guide | pendant un programme, ou quand un programme attend derrière le menu : son panneau |

- **Rejoindre le Wi-Fi** : Réseau › Réseaux Wi-Fi, A : le module démarre et
  écoute ; A sur votre réseau ouvre le clavier (Y passe des minuscules aux
  majuscules et aux signes, START valide). Y sur le résultat retient le
  réseau. Seulement les réseaux WPA2-Personnel (AES/CCMP) au nom visible.
- **Le disque dur** : Fichiers › Disque dur : Y à la racine crée `XENONOS`,
  X dedans ses quatre dossiers ; Y sur un fichier de la clé l'y copie.
- **La musique** : choisissez un son dans Fichiers (ou Multimédia ›
  Musique pour `XENONOS/MUSIQUE`) ; le bouton guide garde le lecteur
  derrière le menu.
- **Éteindre** : Système › Éteindre, ou le bouton d'alimentation. Après une
  écriture sur le disque dur, attendez 30 secondes avant d'éteindre.

Les notes d'essai pas à pas de chaque jalon :
[docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

## Suivre et piloter depuis un PC

Le noyau envoie son journal en datagrammes UDP (port 3600) et accepte
quelques commandes (port 3601). Les commandes sont **fermées à chaque
démarrage** (seul PING répond) : BACK sur la page « Réseau », à la manette,
les ouvre ; BACK de nouveau ou l'extinction les ferme.

```powershell
python scripts/netlog.py              # écouter le journal
python scripts/netlog.py INFO         # version, état, compteurs
python scripts/netlog.py TEXTE        # le texte de la page affichée
python scripts/netlog.py "MANETTE 1000"   # appuyer sur A
python scripts/essai.py scripts/essais/sante.json   # jouer un essai écrit
```

Par un câble Ethernet sans box, la console prend l'adresse fixe
`169.254.36.60` ; sinon celle que donne la box. Voir
[docs/RESEAU.md](docs/RESEAU.md) et
[docs/ESSAIS-A-DISTANCE.md](docs/ESSAIS-A-DISTANCE.md).

## Écrire vos programmes

Un programme `.XOA` est du C ordinaire qui reçoit du noyau une table de
services : texte, dessin, manettes et souris, heure, fichiers, notes et son
échantillonné, images BMP, une sauvegarde, de la mémoire à la demande, la
3D par la puce graphique, jusqu'à trois fils. Il tourne sans droits, et le
noyau vérifie tout ce qu'il demande.

Le **kit des développeurs**, `XenonOS-SDK-v1.18.0.zip` dans la version
publiée (ou [`sdk/`](sdk/) ici), en construit un **sans compiler XenonOS**,
sous Windows, Linux ou macOS. Il faut Python 3.8 ou plus récent ; le
compilateur (Zig 0.14.1) est récupéré par le kit lui-même, son SHA-256
vérifié, et gardé dans le dossier du kit.

```
python xoa.py zig                 # une fois : le compilateur
python xoa.py nouveau monjeu      # un dossier avec main.c, à partir du modèle
python xoa.py compiler monjeu     # build/MONJEU.XOA, à copier à la racine de la clé
```

Le modèle est un petit jeu qui montre l'écran texte, la manette, le dessin,
une note et une sauvegarde. Le kit contient aussi six programmes d'exemple
avec leurs sources, et `xoa.py adresse` nomme la fonction à l'adresse que
donne un écran de faute. Il construit exactement les octets que construit
`scripts/build.py` (`tests/test_sdk.py` le vérifie pour chaque programme
d'`apps/`, depuis les sources et depuis le zip). Le guide, pas à pas et
service par service : [sdk/LISEZMOI.md](sdk/LISEZMOI.md) (français),
[sdk/README.md](sdk/README.md) (anglais).

## Compiler

Il faut Windows x64 et Python 3.11 ou plus récent. La compilation
télécharge son propre compilateur (Zig 0.14.1, dont Clang et LLD servent)
et vérifie son SHA-256 ; rien n'est installé dans le système. Pillow et
NumPy ne servent qu'à refaire les lettres, les pictogrammes et les images.

```powershell
python scripts/bootstrap.py           # une fois : télécharge Zig 0.14.1, vérifie son SHA-256
python scripts/build.py               # le noyau, le chargeur, les programmes et les fichiers d'exemple, dans build/
python scripts/tests_paralleles.py    # les 1 633 essais sur PC, sur plusieurs processus (ou : python -m unittest discover -s tests)
```

Ce que la compilation produit :

| Fichier | Ce que c'est |
| --- | --- |
| `build/xenon.elf` | le noyau |
| `build/xenon-loader.elf` | le petit chargeur (lit `NOYAU.ELF`) |
| `build/*.XOA` | les sept programmes d'exemple |
| images, sons et fichiers `.SAV` vides d'exemple | pour la clé |
| `build/xenon-crashtest.elf` | une version qui fait une faute exprès, pour essayer l'écran d'erreur ; pas le noyau normal |

`python scripts/xell_image.py ORIGINAL` fait ensuite l'image pour FreeMyXe à
partir de votre propre `xell-2f.bin` (voir
[docs/INSTALLATION.md](docs/INSTALLATION.md)), et
`python scripts/make_sdk.py` le kit des développeurs,
`build/XenonOS-SDK-v1.18.0.zip`.

## Sûreté et vie privée

- **Aucune écriture dans la NAND, les fusibles ou le micrologiciel.** Le
  noyau n'a pas de code pour cela. La sauvegarde facultative ne fait que
  **lire** la NAND et les clés.
- **Le disque dur interne n'est écrit que dans `XENONOS`**, après une
  confirmation à l'écran, par une porte et une clôture. Rien d'autre sur le
  disque ne peut changer.
- **Le lecteur de disques est en lecture seule** : aucun paquet qui écrit,
  change un réglage ou porte une clé du lecteur ; pas de disques de jeu.
- **Une seule sorte d'écriture sur la clé USB** : le contenu d'un fichier
  `.SAV` qui existe déjà (et les fichiers de sauvegarde `CLES.SAV` et
  `NAND.SAV`, réécrits en place). Aucun fichier n'y est jamais créé, effacé
  ou agrandi.
- **On ne pose au contrôleur d'alimentation que des questions en lecture**
  (et l'extinction, et les voyants sur demande) : aucun réglage de
  ventilateur, de tension ou d'horloge n'est jamais envoyé.
- **Registres du processeur et des appareils** : seulement ce que libxenon
  ou XeLL lisent ou écrivent eux-mêmes, avec les mêmes valeurs ; les
  quelques exceptions, chacune décidée par l'auteur, sont dans
  [AGENTS.md](AGENTS.md).
- **L'écoute Wi-Fi est passive.** Le module n'émet que pour rejoindre un
  réseau choisi, ou un réseau retenu. Le mot de passe se tape sur la console
  et n'est jamais gardé ; les écrans qui le montrent, ou les noms des
  réseaux des voisins, ne partent jamais sur le réseau.
- **Les réseaux retenus** sont gardés dans `WIFI.SAV` (nom + clé dérivée),
  **sans chiffrement** : qui lit la clé peut les rejoindre. « Oublier » les
  efface.
- **Après une sauvegarde, `CLES.SAV` et `NAND.SAV` contiennent les secrets
  de votre console** : ne les partagez jamais.
- **Internet est fermé** sauf si vous l'ouvrez à la manette, et alors
  seulement un nom et une page d'un seul site peuvent être demandés. Le
  journal ne nomme jamais vos fichiers.
- **Les commandes à distance sont fermées à chaque démarrage** et ouvertes
  à la manette seulement ; une fois ouvertes, elles n'ont pas de mot de
  passe.
- Le code de chiffrement n'est **pas** protégé contre les attaques par
  mesure du temps. Il sert à rejoindre votre réseau, pas à être repris
  comme bibliothèque.

## Comment c'est essayé

Les mêmes fichiers C sont compilés pour Windows x64 et exécutés contre des
simulateurs écrits en Python : les contrôleurs USB OHCI et EHCI (avec des
clés, des manettes, un hub, une souris et le module Wi-Fi), les contrôleurs
audio et Ethernet, un point d'accès WPA2 écrit indépendamment du noyau, un
lecteur de disques avec ses images ISO 9660 / UDF / HFS, un disque dur avec
sa partition FATX, de vrais fils pour le code multi-fils, et le code 3D et
d'écran d'origine de libxenon exécuté sur PC pour une comparaison mot pour
mot. Le lecteur de sons est compilé pour le PC et son son comparé à
l'échantillon près. **1 633 essais.** Beaucoup de règles sont ensuite
retirées une à une (`--faults`, listes `FAULTS`) : chacune doit être
remarquée, et le code d'écriture est aussi exécuté avec une coupure de
courant à chaque écriture.

Cela prouve la logique, pas le matériel : un essai sur PC ne prouve pas
l'exécution PowerPC, et un appareil simulé ne se comporte que comme on l'a
supposé. [docs/VALIDATION.md](docs/VALIDATION.md) garde donc, pour chaque
jalon, deux comptes séparés : ce que couvrent les essais sur PC, et ce qui a
été observé sur la console.

## Organisation du code

| Chemin | Contenu |
| --- | --- |
| `arch/powerpc/` | Code d'entrée, vecteurs d'exception, accès aux appareils, traduction d'adresses, aides 64 bits et vectorielles, scripts de liaison |
| `kernel/` | Le noyau : interface (`shell.c`, `paint.c`, `menu.c`), USB et EHCI, FAT / ISO / UDF / HFS / FATX, disque dur et son écrivain, lecteur de disques, programmes et protection, mémoire, interruptions, son, écran, puce graphique et 3D, réseau, Wi-Fi, chiffrement |
| `loader/` | Le petit chargeur qui lit `NOYAU.ELF` |
| `include/` | En-têtes ; `xo_app.h` est l'interface offerte aux programmes |
| `apps/` | Programmes d'exemple : `lecteur` (le lecteur de sons, ses décodeurs dans `third_party/`), `comete`, `cube3d`, `bonjour`, `garde`, `taches`, `chrono` |
| `sdk/` | Le kit des développeurs : `xoa.py`, le modèle `modele/`, le guide en français et en anglais |
| `scripts/` | Compilation, fichiers générés, outils du journal et des essais côté PC, les scripts qui reprennent le code de libxenon, l'image pour FreeMyXe |
| `tests/` | Essais et simulateurs du matériel |
| `docs/` | Documentation |

## Limites connues

- **Pas encore de vidéo** : le dossier Vidéos s'ouvre, mais aucun format
  vidéo n'est lu.
- **Pas de web** : le réseau n'a pas de connexions chiffrées (HTTPS), donc
  presque aucun site n'est joignable ; l'interrupteur Internet ne sert
  qu'une page d'essai.
- **La clé USB est en lecture seule** sauf les fichiers `.SAV` : rien ne
  peut être copié vers la clé.
- **L'horloge de la console** est lue, jamais réglée : après que la console
  a été débranchée, elle peut montrer une date de 2001.
- Le disque dur n'est écrit que dans `XENONOS`.
- Deux programmes au plus à la fois ; un programme avec tous les droits
  tourne seul.
- L'Opus et le WMA ne sont pas lus ; les disques UDF pas encore essayés sur
  une console.
- La musique derrière le menu s'arrête pendant la copie ou la mesure d'un
  disque, et pendant que le noyau joue lui-même un son (un CD, un WAV sans
  le lecteur).
- Wi-Fi : WPA2-Personnel en AES seulement, réseaux visibles seulement.
- Les ventilateurs et les tensions ne sont ni lus ni réglés : le
  contrôleur de la console continue de gérer les ventilateurs.

## La suite

La liste de l'auteur, avec ce que chaque point demande :
[docs/A-FAIRE.md](docs/A-FAIRE.md). Les prochaines étapes envisagées :
l'heure prise sur le réseau, lire les fichiers d'un PC par le réseau, la
vidéo en définition standard.

## Remerciements et sources

- [libxenon](https://github.com/Free60Project/libxenon) et
  [XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60) :
  adresses du matériel et suites de registres vérifiées dans libxenon, ou
  reprises de libxenon ; son code 3D, la préparation de l'écran et les
  lignes de la traduction d'adresses sont repris tels quels par des
  scripts, sous leurs licences.
- [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi) :
  le démarrage du module Wi-Fi ; le pilote Linux `mwifiex` : les formats des
  messages du micrologiciel.
- Les décodeurs du lecteur de sons, copiés sans changement :
  [minimp3](https://github.com/lieff/minimp3) (CC0),
  [dr_flac](https://github.com/mackron/dr_libs) (domaine public / MIT-0),
  [stb_vorbis](https://github.com/nothings/stb) (domaine public / MIT),
  [faad2](https://github.com/knik0/faad2) (GPL-2.0 ou ultérieure ; « Code
  from FAAD2 is copyright (c) Nero AG, www.nero.com »),
  [minimp4](https://github.com/lieff/minimp4) (CC0).
- Les lettres de l'interface : Aileron de Sora Sagano (CC0).
- Spécifications publiques : OpenHCI 1.0a, EHCI 1.0, stockage de masse USB
  bulk-only, USB HID et hub, FAT, ISO 9660, UDF (ECMA-167), HFS / HFS Plus
  (Apple TN1150), ATA, IEEE 802.11, FIPS 180/197, RFC 2104, 2131, 3394,
  8018, MPEG-4 (format de fichier ISO).

Tous les détails et les textes des licences :
[THIRD_PARTY.md](THIRD_PARTY.md).

Ce projet a été développé avec l'aide d'un assistant de programmation par
IA, sous la direction de son auteur, qui a décidé chaque étape et fait
chaque essai sur la console.

## Licence

GPL-2.0 — voir [LICENSE](LICENSE). Mentions des tiers :
[THIRD_PARTY.md](THIRD_PARTY.md).

Xbox et Xbox 360 sont des marques de Microsoft. Ce projet n'est ni affilié
à Microsoft ni approuvé par Microsoft.
