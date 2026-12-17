# Les émulateurs de XenonOS

État au 17 décembre 2026 (noyau V1.82.1).

XenonOS **ne contient ni jeu, ni ROM, ni BIOS**. Le noyau range les jeux que
vous mettez sur votre clé USB et les donne à un programme émulateur. Chaque
émulateur est un programme XenonOS ordinaire (`.XOA`), sans droits, qui ne
demande au noyau que ses services publics (`include/xo_app.h`). Depuis la
V1.82.1, leurs sources sont dans ce dépôt, dossier
[`emulateurs/`](../emulateurs/LISEZMOI.md) (elles refont les programmes octet
pour octet), et les programmes prêts sont dans l'archive USB de chaque
version, rangés dans `APP\Emulator`. Avant, ils étaient publiés dans un
dépôt à part, XenonOS-Emulateurs. La Nintendo 64 n'est pas publiée (voir
plus bas).

Ce document dit, pour chacun : d'où il vient, sa licence, ce qui a été changé
pour XenonOS, ce qui a été essayé sur PC et sur la console, ses commandes et
ses limites. Les nombres de jeux viennent de la collection de l'auteur ; les
noms des jeux ne sont jamais écrits.

## Comment un jeu est lancé

1. Les jeux vont dans `Games\Emulator\<marque>\<console>\` sur la clé, par
   exemple `Games\Emulator\Sega\Megadrive\`. Un jeu peut être un fichier ou
   une archive `.zip` qui le contient (le noyau lit les `.zip`).
2. L'onglet **Jeux** montre les plateformes, puis les consoles, puis les
   jeux, par pages (LB, RB), avec une recherche (X), des favoris (Y), et le
   `logo.png` ou les images que la clé fournit ([JEUX.md](JEUX.md)).
3. A sur un jeu : le noyau cherche l'émulateur de cette console, à côté des
   jeux, puis dans `APP\Emulator\<dossier de la console>\`, puis dans
   `APP\Emulator\`, puis dans `APP\`, puis à la racine de la clé. Il le lance
   et lui donne le jeu comme document (`doc_name`, `doc_read`).
4. En quittant, l'émulateur donne au noyau l'état de la machine et la mémoire
   de cartouche (`game_store`) ; le noyau les garde dans `Saves\` à côté des
   jeux. Au lancement suivant, la fiche du jeu propose **A reprendre** ou
   **X nouvelle partie** (`game_fetch`).
5. Le bouton Guide ouvre le panneau du programme : le garder derrière le
   menu, ou l'arrêter (l'émulateur garde alors la partie).

Tous les émulateurs ci-dessous montrent l'image par la puce graphique, sans
lissage, agrandie du plus grand nombre entier qui tient dans l'écran (×3 en
720p) ; jouent le son à 48 000 trames par seconde (`sound_pcm`) ; lisent les
manettes 1 à 4 ; tiennent la vitesse de la console émulée ; et écrivent une
ligne de mesure toutes les 5 s dans le journal (`… 5S : …`). Un jeu européen
tourne à 50 images par seconde quand son en-tête ou son nom de fichier le dit
(`(E)`, `(Europe)`, `(F)`, `(G)`…).

## La table des consoles du noyau

`kernel/games.c` (tableau `kinds[]`) dit, pour chaque dossier de console,
son nom, les extensions de ses jeux et son émulateur. Une console sans
émulateur est montrée avec « Pas encore d'émulateur ».

| Dossier | Console | Extensions | Émulateur | Depuis |
| --- | --- | --- | --- | --- |
| `NES` | NES | `.nes` | `XNES.XOA` | V1.32.0 |
| `SNES` | Super Nintendo | `.sfc`, `.smc` | `XSNES.XOA` | V1.32.0 |
| `N64` | Nintendo 64 | `.n64`, `.z64`, `.v64` | `N64.XOA` | V1.48.0 |
| `MASTERSYSTEM` | Master System | `.sms` | `SMS.XOA` | V1.49.1 |
| `MEGADRIVE` | Mega Drive | `.md`, `.gen`, `.smd`, `.bin` | `MD.XOA` | V1.49.2 |
| `GB` | Game Boy | `.gb` | `GB.XOA` | V1.49.3 |
| `GBC` | Game Boy Color | `.gbc`, `.gb` | `GB.XOA` | V1.49.3 |
| `GAMECUBE`, `WII`, `WIIU` | GameCube, Wii, Wii U | `.iso`, `.gcm`, `.rvz`, `.wbfs`, `.wud`, `.wux`, `.rpx` | aucun | — |
| `SATURN`, `DREAMCAST` | Saturn, Dreamcast | `.cue`, `.chd`, `.iso`, `.gdi`, `.cdi` | aucun | — |
| `PS1` | PlayStation | `.bin`, `.img`, `.iso` | `PS1.XOA` | V1.73.0 |
| `PS2` | PlayStation 2 | `.iso`, `.chd` | aucun | — |
| `XBOX ORIGINAL`, `XBOX360` | Xbox, Xbox 360 | `.iso`, `.xiso`, `.xex` | aucun | — |

Les noms de dossiers sont comparés sans tenir compte des majuscules. Une ligne
de cette table est un changement du noyau, fait seulement quand l'émulateur
existe et a été essayé. La PlayStation fait exception (V1.73.0, à la demande
de l'utilisateur) : son émulateur est encore lent et sans son.

## Vue d'ensemble

| Console | Programme | Cœur | Licence | Jeux qui jouent sur PC | Sur la console |
| --- | --- | --- | --- | --- | --- |
| NES | XNES 1.3 | écrit en C, fourni par l'auteur du projet, amélioré | GPL-2.0 | 326 sur 365 | marche très bien, 250 images sur 250 à 50 Hz |
| Super Nintendo | XSNES 0.11 | écrit en C, fourni par l'auteur du projet, amélioré | GPL-2.0 | 462 sur 569 | la 0.10 marche, à améliorer un peu ; la 0.11 pas encore essayée |
| Nintendo 64 | N64.XOA | mupen64-360 (Mupen64Plus, recompilateur PowerPC de Wii64, Rice Video) | GPL-2.0 ou ultérieure | essai partiel | pleine vitesse et image, mais formes en morceaux ; mis de côté |
| Master System, Game Gear, SG-1000 | SMS.XOA | SMS Plus GX (libretro) | GPL-2.0 ou ultérieure, BSD-3 | 256 sur 273 | marche très bien, 300 images sur 300 à 60 Hz |
| Mega Drive | MD.XOA | module Mega Drive de Mednafen 1.32.1, ymfm, CrabEmu | GPL-2.0 ou ultérieure, BSD-3 | 455 sur 561 | marche très bien, 249 images sur 249 à 50 Hz |
| Game Boy, Game Boy Color | GB.XOA | Gambatte (version libretro) | GPL-2.0 | 846 sur 963 | marche très bien, toutes les images montrées |
| PlayStation | PS1.XOA | écrit pour XenonOS | GPL-2.0 | 2 sur 2 essayés | en cours : un jeu se joue, à 44 % de la vitesse |
| Game Boy Advance | à venir | VBA Next (proposé) | GPL-2.0 | — | — |
| Game & Watch | à venir | gw-libretro (proposé) | zlib | — | — |

Le 11 décembre 2026, l'auteur a essayé chaque émulateur sur sa console : la
NES, la Master System, la Mega Drive, la Game Boy et la Game Boy Color
marchent très bien ; la Super Nintendo marche, mais reste à améliorer un peu.

« Jouent » veut dire : le jeu démarre et son image change pendant l'essai
automatique (40 s environ, START pressé de temps en temps). Les autres
restent sur une image fixe (souvent une pause ou un menu qui attend), un
écran d'une seule couleur, ou sont refusés (puce de cartouche non gérée). Les
essais sur PC utilisent le simulateur du kit (`sdk/`) ou un faux noyau ; ce
qui a été vu sur la console est noté à part.

## NES : XNES

- **Programme** : `APP\Emulator\NES\XNES.XOA`, version 1.3.
- **Origine** : un émulateur NES en C sous GPL-2.0, fourni par l'auteur du
  projet (version 0.1 puis 1.0 bêta ; son auteur d'origine n'est pas dit
  dans ses sources). Toutes les versions suivantes ont été faites pour
  XenonOS.
- **Ce qui a été fait** :
  - les deux manettes séparées ;
  - un dessin par tuiles et une palette par ligne, plus rapides ;
  - le son complet : durées, enveloppes, balayages, triangle, `$4015` ;
  - huit types de cartouches (mappers) ;
  - l'interruption de l'image au bon moment ;
  - les en-têtes douteux devinés ;
  - les jeux européens à 50 Hz d'après le nom de fichier ;
  - l'image montrée par la puce sans lissage ;
  - la partie gardée et la mémoire de cartouche par jeu ;
  - la question avant de quitter, et des textes en français.
- **Essais sur PC** (365 jeux de la clé) : 326 jouent, 3 restent noirs, 6
  sont refusés (5 sans en-tête, 1 MMC5).
- **Sur la console** (9 décembre 2026) : 50 images par seconde, 250 montrées
  sur 250, 9,5 ms de calcul par image.
- **Commandes** :
  - la croix ;
  - A = A, B ou X = B, START = Start, BACK = Select ;
  - LB + RB demandent « Quitter le jeu ? ».
- **Limites** : la cartouche MMC5 et les autres puces rares ne sont pas
  gérées.

## Super Nintendo : XSNES

- **Programme** : `APP\Emulator\SNES\XSNES.XOA`, version 0.11 (sources :
  [`emulateurs/snes`](../emulateurs/snes/LISEZMOI.md)).
- **Origine** : un émulateur Super Nintendo en C sous GPL-2.0, fourni par
  l'auteur du projet (version 0.5), amélioré pour XenonOS de la 0.6 à la
  0.10.
- **Ce qui a été fait** :
  - le processeur du son (SPC700) : le transfert de démarrage et le retour
    par son vecteur. C'était la cause de la plupart des écrans noirs ;
  - les interruptions de l'image (ligne 225, drapeaux de `$4200` et `$4210`) ;
  - un dessin par tuiles de 8 points, avec des tables à la place des
    décalages variables, lents sur le processeur de la Xbox 360 ;
  - des images sautées quand le jeu est en retard (3 au plus de suite) ;
  - l'image montrée au tour suivant, pour ne plus attendre l'écran ;
  - la partie gardée ;
  - **0.11** (16 décembre 2026) : le dessin des lignes d'une image partagé
    entre trois fils, la même image point pour point (12 000 états comparés
    sur PC). Copiée sur la clé de l'auteur, pas encore essayée sur la
    console.
- **Essais sur PC** (569 jeux) : 462 jouent (97 avant ces corrections), 13
  noirs, 67 figés, 27 refusés (jeux à puce spéciale : Super FX, SA-1, DSP…).
- **Sur la console** (9 décembre 2026, version 0.10) : vitesse juste à
  50 Hz, environ 130 images montrées sur 250. Il faut environ 14,6 ms de
  calcul et 21 ms de dessin par image montrée, donc une image sur deux est
  encore sautée.
- **Sur la console** (10 décembre 2026, la même version, image par la puce) :
  245 images montrées sur 250 à 50 Hz, 14,8 ms de calcul en moyenne par image
  et jusqu'à 17 ms, pour 20 ms disponibles. Le 11 décembre, l'auteur la juge
  bonne, mais à améliorer un peu.
- **Commandes** :
  - la croix ;
  - A/B/X/Y de la manette Xbox = A/X/B/Y de la Super Nintendo (même place
    sur la manette) ;
  - BACK = Select, START = Start, LB/RB = L/R ;
  - LB + RB ensemble demandent « Quitter le jeu ? ».
- **Limites** : les puces de cartouche ne sont pas gérées ; le calcul d'une
  image laisse peu de marge (jusqu'à 17 ms sur 20).

## Nintendo 64 : N64.XOA

- **Programme** : `APP\Emulator\N64\N64.XOA` (version de travail
  `f6838f42` sur la clé de l'auteur).
- **Origine** : mupen64-360, le portage pour la Xbox 360 sous libxenon du
  cœur Mupen64Plus. Il apporte le recompilateur PowerPC de Wii64 et le
  dessin Rice Video pour la puce Xenos. Licence GPL-2.0 ou ultérieure.
- **Ce qui a été fait pour XenonOS** :
  - **Mémoire** : les grandes tables du cœur (mémoire de la N64, tables de la
    mémoire virtuelle, blocs du recompilateur, 85 à 105 Mo en tout) sont
    prises à la mémoire du programme. Sans mémoire virtuelle ni capture de
    fautes, le recompilateur passe par ses fonctions mémoire, avec un
    raccourci rapide pour la mémoire de la N64.
  - **Appels lointains** : des appels passent par des relais pour atteindre
    le code du programme au-delà de la portée d'un saut.
  - **Dessin** : Rice Video dessine par le service puce des programmes
    (version 18 des services, [PUCE-PROGRAMMES.md](PUCE-PROGRAMMES.md)), par
    une couche qui traduit les appels de libxenon en listes d'ordres, et un
    petit assembleur de programmes de dessin écrit pour XenonOS. Les deux
    programmes compilés de mupen64-360 et ceux de l'assembleur passent la
    vérification du noyau.
  - **Démarrage** : les objets C++ du greffon sont construits au démarrage du
    programme. Le noyau ne lance pas les constructeurs ; sans eux, le cache
    de textures n'avait pas de table et remplissait la mémoire en deux
    secondes.
  - **Cache de textures** : limité, il efface les plus anciennes textures. La
    sauvegarde de l'image dans des textures vides de 2 Mo est retirée.
  - **Rythme** : la vitesse réelle est tenue (attente en avance, images
    sautées en retard, jamais trois de suite), et une ligne `N64 5S` mesure
    la puce, le dessin et l'attente.
- **Essais sur PC** : un faux noyau fait tourner les mêmes sources en 32 bits,
  avec le cœur en interpréteur. Il vérifie chaque liste avec le code du noyau
  et dessine les images comme la puce. Sur six jeux, trois dessinent sans
  aucune liste refusée (les images de l'un d'eux, regardées, sont justes), et
  trois restent bloqués tôt dans l'interpréteur du cœur, qui ne sert que sur
  PC.
- **Sur la console** (10 et 11 décembre 2026) :
  - un jeu de 16 Mo tourne à la vitesse réelle, 250 images sur 250 à 50 Hz,
    avec le son et l'image du jeu ;
  - mais les formes sont en morceaux. Cause probable : en 1080p, la mémoire
    d'image interne de la puce (10 Mo, 2 048 tuiles) ne tient pas à la fois
    l'image (1 632 tuiles) et la profondeur (1 632 tuiles) ; en 720p, elles
    tiennent ;
  - un essai en 720p s'est arrêté au bout de 37 s sur un défaut du cache de
    textures, corrigé depuis (version `8e76645d`, pas encore copiée).
  
  **L'émulateur est mis de côté** depuis le 11 décembre 2026. **Il n'est pas
  publié** : le dessin pour la puce Xenos (`xenos_backend.cpp` et `.h`, et
  deux en-têtes) vient de mupen64-360, dont le dépôt n'écrit nulle part leur
  licence.
- **Commandes** :
  - le stick gauche ;
  - A = A, B ou X = B, gâchette gauche = Z, START = Start ;
  - LB = L, RB ou gâchette droite = R ;
  - le stick droit ou Y = boutons C ;
  - BACK + START quittent.
  - Au démarrage : X tenu donne l'interpréteur, Y tenu le recompilateur sans
    raccourci, LB tenu l'écran de mesure sans dessin.
- **Limites** : le défaut des formes en 1080p ; la vitesse des jeux qui
  tournent par la mémoire virtuelle de la N64 (TLB) ; pas de parties gardées.

## Master System, Game Gear, SG-1000 : SMS.XOA

- **Programme** : `APP\Emulator\Mastersystem\SMS.XOA`, avec `DEMO.SMS`, une
  petite démo écrite pour XenonOS.
- **Origine** : SMS Plus GX (version libretro).
  - Cœur : GPL-2.0 ou ultérieure.
  - Z80 de MAME : BSD-3.
  - YM2413 : GPL-2.0 ou ultérieure.
  - PSG : celui de CrabEmu, GPL-2.0.
  
  Le SMS Plus d'origine (licence non commerciale) n'est pas repris.
- **Ce qui a été fait** :
  - trois corrections du cœur, marquées dans le code, dont les registres FM
    écrits hors de leur table et la mémoire de démarrage non préparée ;
  - le programme XenonOS lui-même : image, son, manettes, parties, 50 ou
    60 Hz.
- **Essais sur PC** (273 jeux) : 256 jouent, 12 figés, 5 noirs, aucun
  plantage. Une partie gardée de 95 Ko est reprise au même endroit.
- **Sur la console** (10 décembre 2026) : 300 images sur 300 à 60 Hz,
  1,1 ms de calcul et 0,5 ms de dessin par image. Le 11 décembre, l'auteur la
  juge très bonne.
- **Commandes** :
  - la croix ;
  - A ou X = bouton 1, B ou Y = bouton 2, START = Pause (Start sur Game
    Gear) ;
  - manettes 1 et 2 ;
  - LB + RB demandent « Quitter le jeu ? ».

## Mega Drive : MD.XOA

- **Programme** : `APP\Emulator\Megadrive\MD.XOA`, avec `DEMO.MD`, une
  petite démo écrite pour XenonOS (la croix déplace un carré, A/B/C et
  START jouent des notes).
- **Origine** : le module Mega Drive de Mednafen 1.32.1, qui vient de
  Genesis Plus de Charles MacDonald, dans sa version d'avant la licence non
  commerciale.
  - Module, 68000 de Mednafen, Z80 de Fuse : GPL-2.0 ou ultérieure.
  - Son FM : ymfm d'Aaron Giles (BSD-3).
  - PSG : celui de CrabEmu (GPL-2.0).
  - Les parties du son de Mednafen sous LGPL-2.1 ne sont pas reprises.
- **Corrections du module** :
  - la région de la cartouche est lue en entier. Mednafen ne lisait que la
    première lettre : un jeu « JUE » tournait comme un jeu japonais, et un
    jeu européen jamais à 50 Hz ;
  - les banques des cartouches de plus de 4 Mo sont gérées ;
  - il tourne sans exceptions C++.
- **Vitesse** :
  - l'image sautée ne dessine pas ses lignes ;
  - le temps est pris à la base de temps du processeur ;
  - la cartouche est lue en direct ;
  - le son FM est calculé sur un deuxième fil du processeur.
- **Essais sur PC** (561 jeux) : 455 jouent ; 100 restent sur une image fixe
  (les 28 regardés sont des pauses ou des menus) ; 6 restent d'une seule
  couleur ; aucun plantage. 16 parties gardées puis reprises redonnent
  exactement la même image. Le son est identique au bit près d'une version à
  l'autre.
- **Sur la console** (11 décembre 2026) : le premier essai marche, mais
  manque de fluidité.
  - **Version `3e77022a`** : vitesse juste, mais seulement 40 % environ des
    images montrées. Il faut 16 ms de calcul et 4 ms de services du noyau
    pour 20 ms disponibles par image.
  - **Version `bf0c859f`** (cartouche lue en direct, son FM sur un autre
    fil, 25 % plus rapide sur PC) : toutes les images montrées, 249 sur 249 à
    50 Hz, avec 6,9 ms de calcul en moyenne par image (13 au plus). L'auteur la
    juge très bonne.
- **Commandes** :
  - la croix ou le stick gauche ;
  - X = A, A = B, B = C, START = Start (les trois boutons de la Mega Drive,
    dans le même ordre sur la manette) ;
  - pour un jeu à 6 boutons : Y = Y, LB ou gâchette gauche = X, RB ou
    gâchette droite = Z, BACK = Mode ;
  - manettes 1 à 4 ;
  - LB + RB demandent « Quitter le jeu ? ».
- **Limites** : la puce SVP (un jeu), le 32X et le Mega-CD ne sont pas
  gérés.

## Game Boy, Game Boy Color : GB.XOA

- **Programme** : un seul pour les deux consoles, `GB.XOA`, posé dans
  `APP\Emulator\gb\` (avec `DEMO.GB`, une petite démo écrite pour XenonOS :
  la croix déplace un carré, le A de la Game Boy joue une note) et dans
  `APP\Emulator\gbc\`.
- **Origine** : Gambatte de Sindre Aamås, dans sa version libretro.
  - Cœur : GPL-2.0 (la version 2 seule, écrite dans chaque fichier).
  - Les couleurs que la Game Boy Color donne aux jeux Game Boy : la liste de
    Gambatte, GPL-2.0.
  - Le rééchantillonneur de la version libretro (GPLv3) n'est pas repris : le
    son est ramené à 48 000 trames par seconde par GB.XOA lui-même.
  - Aucun programme de démarrage de Nintendo : Gambatte met la machine dans
    l'état où il la laisse.
- **Corrections du cœur** :
  - les couleurs en 32 bits sortaient sur 5 bits (une image presque noire :
    la version libretro n'utilise que 16 bits) ;
  - chaque couleur corrigée est gardée (la correction des couleurs de l'écran
    de la Game Boy Color est coûteuse et un jeu peut changer ses couleurs à
    chaque ligne) ;
  - un jeu fait sans la licence de Nintendo, dont le type de cartouche
    n'existe pas chez elle, est chargé comme une cartouche MBC1.
- **Comme une Game Boy Color** : un jeu Game Boy Color tourne en couleurs,
  corrigées comme son écran les montrait ; un jeu Game Boy reçoit les couleurs
  que la Game Boy Color lui donne d'après son titre (sinon son « vert foncé »).
  L'image est agrandie ×5 en 720p. L'horloge des cartouches qui en ont une
  vient de l'horloge de la console.
- **Essais sur PC** (963 jeux) :
  - Game Boy : 392 sur 477 jouent ;
  - Game Boy Color : 454 sur 486 jouent (12 des 13 jeux au type de cartouche
    inconnu jouent comme une MBC1) ;
  - aucun plantage ; 106 restent sur une image fixe (les 27 regardés sont des
    menus et des pauses), 11 sur une ou deux couleurs (surtout des écrans de
    texte qui attendent) ;
  - les 963 parties gardées puis reprises redonnent exactement la même image ;
  - mêmes résultats avec chaque accès aux tableaux vérifié, et avec le cœur
    construit avec les bibliothèques C et C++ de la console.
- **Vitesse** : une image demande 0,11 ms sur le PC pour un jeu ordinaire,
  0,8 ms pour le plus lourd ; 1,7 ms en moyenne sur la console (2,7 au plus).
- **Sur la console** (11 décembre 2026, noyau V1.49.3) : un jeu Game Boy et
  un jeu Game Boy Color, lancés depuis l'onglet Jeux : 299 images sur 299 à
  59,7 Hz. L'auteur juge l'émulateur très bon.
- **Commandes** :
  - la croix ou le stick gauche ;
  - A ou X = B de la Game Boy, B ou Y = son A (les deux boutons à leur place :
    B à gauche, A à droite) ;
  - BACK = Select, START = Start ;
  - LB + RB demandent « Quitter le jeu ? ».
- **Limites** : les cartouches MBC6, MBC7, MMM01, la caméra et la TAMA5 ne
  sont pas gérées par Gambatte (aucune sur la clé) ; pas de câble entre deux
  consoles.

## PlayStation : PS1.XOA (en cours)

Écrit de zéro pour XenonOS (GPL-2.0) à partir du 16 décembre 2026 ; sources :
[`emulateurs/playstation`](../emulateurs/playstation/LISEZMOI.md). **Aucun BIOS ni aucun jeu n'est fourni** : le BIOS est le
fichier de l'utilisateur, posé à côté de `PS1.XOA` (`SCPH5502.BIN` pour
l'Europe, `SCPH5501.BIN` ou `SCPH1001.BIN` pour l'Amérique, `SCPH5500.BIN`
pour le Japon, ou `BIOS.BIN`) ; celui de la région du disque est pris d'abord.

| | |
| --- | --- |
| Jeux | l'image d'un disque : `.bin` ou `.img` (secteurs entiers de 2 352 octets), `.iso` (leurs 2 048 octets de données) |
| Pas encore lus | `.cue` (il nomme d'autres fichiers, qu'un programme ne peut pas ouvrir), `.chd`, `.pbp`, les disques à plusieurs fichiers |
| Écrit | processeur, moteur de géométrie, puce de l'image (dessinée par quatre fils), minuteries, transferts, lecteur de disque, manette numérique, le son (24 voix, enveloppes, écho, son XA du disque) |
| Manque | la vitesse (un recompilateur MIPS vers PowerPC), les films, les cartes mémoire, les pistes audio du disque, les manettes analogiques |
| Vrai disque | depuis V1.82.0, un CD PlayStation mis dans le lecteur de la console lui est donné (A dans la fenêtre du disque) ; pas encore essayé sur la console |
| Manette | croix ou stick gauche ; A = croix, B = rond, X = carré, Y = triangle ; LB, RB = L1, R1 ; gâchettes = L2, R2 ; Back = Select |

**Sur le PC** : les BIOS de l'utilisateur démarrent (logo, menu), et un disque
d'essai fabriqué sur place est lu, chargé et lancé par trois BIOS sur quatre.
**Sur la console** (16 décembre 2026, BIOS seul, sans disque) : il tourne, à
75 % de la vitesse réelle sur le logo et 45 à 50 % dans le menu du BIOS. La
boucle du processeur a été réécrite depuis ; pas encore mesurée de nouveau.
**Sur la console** (17 décembre 2026) : un jeu de l'auteur va jusqu'à la
course et se joue, à 44 % de la vitesse réelle (38 ms de calcul par image
pour 20). Le son (PS1.XOA `b4003625`) est copié, pas encore essayé sur la
console.

## À venir

Ces consoles ont été ajoutées sur la clé de l'auteur le 11 décembre 2026.
Leur ligne dans la table du noyau sera ajoutée avec leur émulateur.

| Console | Jeux sur la clé | Émulateur proposé | Licence | État |
| --- | --- | --- | --- | --- |
| Game Boy Advance | 960 | VBA Next, une version de VisualBoyAdvance-M retravaillée pour les processeurs de la PS3 et de la Xbox 360 | GPL-2.0 | proposé |
| Game & Watch | 35 au format `.mgw` (et des simulateurs Windows, injouables) | gw-libretro (avec Lua, MIT, et bzip2) | zlib | proposé |

## Les licences

Seules sont reprises les licences GPL-2.0, GPL-2.0 ou ultérieure, MIT, BSD
et ISC, compatibles avec la GPL-2.0 de XenonOS. Chaque fichier gardé est relu
avant d'être repris, et tout téléchargement est décidé par l'auteur du
projet. Ont été écartés :

| Écarté | Pourquoi |
| --- | --- |
| Genesis Plus GX, PicoDrive, SMS Plus d'origine | licence non commerciale |
| gwenesis, ClownMDEmu | AGPL-3.0 (et des processeurs sous licence non commerciale) |
| jgenesis, Gearsystem, Gearboy, BlastEm | GPL-3.0 |
| Le rééchantillonneur de Gambatte libretro (`cc_resampler`) | GPL-3.0, remplacé |
| Ym2612_Emu, Sms_Apu, Blip_Buffer de Mednafen | LGPL-2.1 ou ultérieure, remplacés |
| mGBA | MPL-2.0, hors de la liste |
| ares | licence acceptable (ISC), mais trop lent pour le processeur de la Xbox 360 |

## Écrire un émulateur pour XenonOS

Ce qui a servi pour ces cinq programmes, en plus du guide du kit
([../sdk/LISEZMOI.md](../sdk/LISEZMOI.md)) :

**Services à utiliser**
- **Le jeu** : `doc_name` et `doc_read` (le noyau ouvre les `.zip`). Lancé
  seul depuis Fichiers, l'émulateur peut jouer un `GAME.*` ou un `DEMO.*`
  posé à côté de lui.
- **L'image** : `film_show` avec `XO_FILM_SHARP` (sans lissage), deux images
  chacune à son tour, ou les services `chip_*` pour dessiner en 3D.
- **Le son** : `sound_pcm` à 48 000 trames par seconde. `sound_waiting` dit
  ce qui reste à entendre.
- **Les manettes** : `pad`, et `player_pad` pour les joueurs 2 à 4.
- **Les parties** : `game_store` et `game_fetch`. Un ordre `XO_ORDER_QUIT`
  laisse 15 s pour garder la partie.

**Pièges et méthodes**
- **Constructeurs C++** : le noyau ne lance pas ceux d'un programme ; il faut
  parcourir `__init_array_start` … `__init_array_end` une fois le tas en
  place.
- **Montrer l'image coûte une attente** du retour de balayage de l'écran.
  Montrer l'image d'avant au tour suivant, et sauter le dessin d'une image en
  retard, garde la vitesse.
- **Le journal** coupe une ligne à environ 100 caractères. De deux lignes
  écrites au même instant, la première peut se perdre : espacer les lignes
  de mesure.
- **Les décalages d'un nombre variable de bits** sont lents sur le processeur
  de la Xbox 360 : les remplacer par des tables.
- **Les programmes qui dessinent en 3D avec la profondeur** ne la gardent
  juste qu'en 720p (voir N64.XOA).
- **Essayer sur PC avant la console** : avec le simulateur du kit, ou un faux
  noyau qui vérifie les listes de la puce avec le code du noyau. Puis passer
  tous les jeux de la clé dans un bilan automatique, avant toute copie.

## Les réglages de chaque console (V1.72.0)

Réglages › Émulateurs donne, pour chaque console qui a un émulateur :

- **ses touches** : pour chaque bouton de la console, la touche de la manette ;
- **la taille de son image** : comme l'émulateur, en points entiers, en écran
  4:3, plein écran ;
- **le lissage de son image** : comme l'émulateur, non, oui.

Le noyau fait tout lui-même : il change l'état de la manette avant de le
donner à l'émulateur, et la taille demandée par l'émulateur avant de montrer
son image. Aucun émulateur n'a à le savoir.

**Pour qui écrit un émulateur.** La façon dont chaque émulateur lit la manette
est écrite dans `kernel/games.c` (table `emus`) : pour chaque bouton de la
console, la touche de la manette que l'émulateur lit (`native`), les autres
touches qu'il lit pour le même bouton (`also`), et celle que XenonOS demande au
départ (`usual`). **Un émulateur qui change sa façon de lire la manette doit
changer ses lignes dans cette table**, sinon les touches choisies ne tombent
plus sur les bons boutons. Les touches choisies ne valent que pendant que
l'image du jeu est montrée (`film_show`, ou une liste donnée à la puce) depuis
moins de 0,4 s : un émulateur qui pose une question en texte y retrouve la
manette telle quelle.

| Console | Boutons réglables | Au départ |
|---|---|---|
| NES | A, B, Select, Start | comme XNES |
| Super Nintendo | B, A, Y, X, L, R, Select, Start | comme sa propre manette (B en bas, A à droite, Y à gauche, X en haut) |
| Nintendo 64 | A, B, Z, L, R, Start, C haut | comme N64.XOA |
| Game Boy, Game Boy Color | A, B, Select, Start | comme GB.XOA |
| Master System | Bouton 1, Bouton 2, Pause | comme SMS.XOA |
| Mega Drive | A, B, C, X, Y, Z, Start, Mode | comme MD.XOA |
