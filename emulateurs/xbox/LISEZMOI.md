# XBOX.XOA : un émulateur de la première Xbox pour XenonOS (19 décembre 2026)

Demande : « commence l'émulateur xbox 1gen et game cube ». Ce dossier est celui
de la Xbox (2001). Écrit de zéro (GPL-2.0), comme PS1.XOA : chaque ligne est
écrite ici, d'après des descriptions publiques du matériel et des formats
(xboxdevwiki, les manuels d'Intel), jamais d'après le code d'un autre projet.

**Aucun BIOS, aucun noyau, aucune clé et aucun jeu ne sont fournis ni
téléchargés.** La Xbox démarre normalement sur son BIOS puis son noyau (le
programme de Microsoft qui gère la mémoire, les fils, les fichiers). Ici, le
noyau est **réécrit** : quand le jeu appelle une fonction du noyau, l'émulateur
fait lui-même ce qu'elle doit faire (on dit « émulation de haut niveau »).
Les clés secrètes que le vrai noyau donne aux jeux valent zéro ici. Un jeu
sera l'image de disque de l'utilisateur ; aucun nom de jeu n'est jamais écrit
(ni ici, ni au journal, ni dans un nom de fichier gardé) : des nombres et des
codes seulement.

## Où on en est (19 décembre 2026)

- Les quatre parties, écrites en même temps (le
  processeur ; la mémoire et les chargeurs ; le noyau réécrit ; le banc et le
  programme), sont **assemblées en une seule machine** qui marche : tous les
  essais passent, les anciens comme les nouveaux (résultats exacts plus bas).
- **Une relecture** a ensuite trouvé huit défauts (trois dans le processeur,
  cinq dans le noyau) : **les huit sont corrigés**, chacun avec un essai qui
  échouait avant et passe maintenant (section « La relecture du 19 décembre »).
- Sur ce PC, un programme fait ici comme un jeu (un XBE sur une image XISO)
  démarre, appelle le noyau, crée un fil, lit des fichiers du disque, dessine
  son image, et l'image est juste **point par point** (`build/xbox-image.png`).
- `XBOX.XOA` se construit avec le kit, sans aucun avertissement : **295 352
  octets**, SHA-256 `c22ab4fa…`, 557 Kio des 4 Mio. Dans le simulateur du kit,
  il démarre, dit au journal ce qu'il a reçu, fait tourner la machine et montre
  son image par la puce (`film_show`).
- **Essayé sur la console le 19 décembre 2026** (plus bas, « Sur la console ») :
  le programme d'essai y tourne juste, à l'octet près comme sur le PC. La vitesse
  y est encore une **estimation** (une première mesure : au moins 15,7 millions) :
  environ 11 à 18 millions d'instructions par seconde, soit 1,5 à
  2,5 % d'un vrai Pentium III (les mesures du PC varient d'environ 10 % d'une
  fois à l'autre). L'interpréteur sert à vérifier ; pour jouer, il faudra le
  traducteur (plus bas, « Les étapes suivantes »).

## Ce qui existe

| Fichier | Lignes | Ce qu'il fait |
|---|---|---|
| `src/xbox.h` | 1 303 | l'état de toute la machine dans une structure, et ce que les parties s'appellent ; la liste des 378 fonctions du noyau |
| `src/x86.c` | 2 173 | le processeur (Pentium III, 32 bits, mémoire plate), interprété : toutes les instructions entières et système, les fautes |
| `src/x87.c` | 1 925 | la virgule flottante x87, les registres MMX qu'elle partage, l'image FXSAVE |
| `src/sse.c` | 744 | MMX, les ajouts entiers de SSE, SSE en simple précision |
| `src/mem.c` | 932 | la mémoire de 64 Mo vue par une table des pages, les registres des puces (simulés), les ports, le gestionnaire de mémoire du noyau, l'image montrée |
| `src/xbe.c` | 228 | le chargeur des programmes (XBE) : en-têtes, clés, sections, table des appels au noyau, TLS, bibliothèques |
| `src/xiso.c` | 269 | le système de fichiers des disques (XDVDFS, « XISO ») |
| `src/kernel.c` | 3 191 | le noyau réécrit : 234 fonctions sur 337 et les 34 variables, ses objets, ses poignées, ses fichiers |
| `src/kthread.c` | 1 428 | les fils, l'ordonnanceur, les attentes, le temps, les minuteries, la boucle de la machine |
| `src/x86_interne.h`, `src/mem_interne.h`, `src/noyau_interne.h` | 63, 32, 209 | les en-têtes privés de trois parties |
| `port/XBOX/main.c` | 812 | le programme pour la console (`XBOX.XOA`) |

En tout 12 497 lignes pour la machine (`src/`), 812 pour le programme, et les
essais (`essais/`, une quarantaine de fichiers).

## Assembler les quatre parties : ce qui a été corrigé (19 décembre 2026)

Toute la machine se construit ensemble (`essais/banc.py`, Zig, `-std=c11
-Wall -Wextra -Wshadow -Werror`) sans un avertissement, pour le PC comme pour la
console. Ce que l'assemblage a montré, et ce qui a été changé :

1. **Un XBE pouvait importer les pièges internes du noyau** (les numéros
   0x200 à 0x3FF, par exemple la fin d'un fil) : `kernel_export_address` ne
   donne plus que les 378 fonctions du noyau ; un XBE qui importe un autre
   numéro est refusé au chargement, comme aucun vrai noyau ne pourrait le
   charger (essayé : 379, 0x200, 0x3FF refusés ; les 378 acceptés).
2. **`MmIsAddressValid` disait « invalide » pour les registres des puces**
   (la NV2A à 0xFD000000) : il lit maintenant la table des pages, comme sur la
   vraie console (essayé : NV2A 1, image 1, adresse 0 : 0).
3. **Une faute qui n'aurait touché que la console** : `FISTP` d'un entier de
   64 bits valant −2^63 passait par une conversion d'un nombre à virgule hors
   des entiers de 32 bits, ce que le C laisse indéfini. Le PC donnait par
   hasard la bonne réponse ; le PowerPC de la console, qui sature ces
   conversions, aurait écrit 0x8000000100000000 au lieu de 0x8000000000000000. Trouvé en refaisant tous
   les essais avec le détecteur de comportements indéfinis de Clang
   (un outil de l'assemblage, gardé sur le PC de l'auteur), corrigé dans `src/x87.c`.
4. Deux codes d'erreur que le noyau gardait pour lui
   (`DEVICE_DATA_ERROR`, `TOO_MANY_OPENED_FILES`) sont passés dans
   `src/xbox.h`.
5. `src/xbox.h` dit maintenant exactement ce que les parties ont choisi là où
   il ne disait rien : l'ordre des noms sur le disque (lettres mises en
   capitales, puis octet par octet), ce que rendent `mem_set_protect`,
   `mem_protect_of` (0 pour une page engagée PAGE_NOACCESS), `mem_fill` (l'octet
   bas), `mem_virtual_query` (seulement l'espace du programme, sinon
   INVALID_PARAMETER, comme NT) et `mem_virtual_free` ; le compteur
   d'instructions d'une case de fil, qui continue d'un occupant au suivant ; les
   valeurs de faute spéciales de l'essai différentiel (`X86_CASE_FAULT_*`).
6. L'essai du processeur attendait la valeur 0x101 pour « une exception d'une
   autre sorte » ; l'aide native écrit 0x100. Les valeurs sont maintenant
   nommées et partagées.

Choix des parties gardés tels quels (à revoir avec un vrai jeu) : POPF et
IRET gardent RF à 0 (masque 0x00247FD5, alors que la consigne écrivait
0x00257FD5) ; EMMS ne vide pas les marques MMX (c'est ce que fait le
processeur du PC) ; `ExfInterlockedInsertTailList` rend l'ancien **dernier**
élément, comme la documentation de Microsoft.

## La relecture du 19 décembre : huit constats, huit corrections

Une relecture du code a relevé huit défauts. Chacun a d'abord été vérifié (sur
le processeur du PC pour les trois du processeur, par un programme d'essai ou
un appel direct pour les cinq du noyau), puis corrigé. Chaque correction a son
essai, qui échoue sur l'ancien code (essayé sur une copie où la correction
était retirée : 16 lignes FAUX dans le programme d'essai, 11 vérifications
fausses par appels directs, 432 cas faux pour le C1 lu plus tard) et passe
maintenant.

1. **x87 : C1 (arrondi vers le haut) et PE (précision).** Avant : C1 ne disait
   jamais un arrondi vers le haut, et ni FADD, FSUB, FMUL, FDIV ni FSQRT ne
   levaient PE ; FST m32, FIST et FRNDINT levaient PE mais laissaient C1 à 0.
   Vérifié sur le PC : FADD 1 + 1,5·2^-53 donne le mot d'état 3220 sur le PC,
   3000 ici ; FSQRT 2 : 3A20 contre 3800. Maintenant l'erreur de chaque arrondi
   est calculée exactement (TwoSum pour + et −, produit de Dekker pour ×, reste
   de la division et de la racine), en 53 et en 24 bits : PE quand l'arrondi
   n'est pas exact, C1 à 1 quand le résultat est plus grand que la valeur exacte
   (en valeur absolue). De même pour FST m32, FIST, FISTP, FBSTP et FRNDINT ;
   FST m64, FSTP m80, FST ST(i) et les échanges mettent C1 à 0, comme le PC
   (une conversion impossible aussi). FST m32 lève en plus UE (résultat
   minuscule après l'arrondi, comme le PC) et OE quand le résultat arrondi
   atteint 2^128 (l'arrondi vers zéro compris). Une instruction qui fait une
   faute de page laisse le mot d'état comme avant elle. **Le coût** : calculée à
   chaque opération, l'erreur coûtait 22 % sur une boucle x87 ; maintenant, dès
   que PE est déjà levé (presque toujours dans un jeu), le C1 de la dernière
   opération n'est calculé que si le mot d'état est lu (FNSTSW, FNSTENV,
   FNSAVE, FXSAVE) : la boucle x87 perd environ 7 % (91 → 85 millions
   d'instructions par seconde sur ce PC, dans les mêmes conditions). Le code de
   la console n'a aucune multiplication-addition fusionnée (vérifié dans son
   code PowerPC) : les mêmes calculs y sont exacts.
2. **x87 : les encodages de 80 bits non pris en charge** (non normalisés,
   pseudo-infinis, pseudo-NaN). Avant : FLD m80, FRSTOR et FXRSTOR les
   changeaient en indéfini, FLD m80 levait IE dès le chargement, et FSTP m80
   réécrivait FFFF C000000000000000. Vérifié sur le PC : FLD m80 d'un nombre
   non normalisé donne 3800 sur le PC, 3801 ici. Maintenant un registre garde
   l'image entière de 80 bits (comme il le faisait déjà pour MMX), sans
   exception au chargement ; FLD ST(i), FXCH, FST ST(i), FCMOVcc, FSTP m80,
   FNSAVE et FXSAVE la recopient telle quelle ; FCHS et FABS changent son bit de
   signe ; FXAM la classe « non prise en charge » ; une opération qui la lit
   lève IE et prend l'indéfini (même face à un NaN, comme le PC). FLD m80 ne
   lève plus DE pour un nombre dénormalisé (le PC non plus).
3. **ARPL, VERR, VERW, LAR, LSL** levaient #UD. Maintenant : ARPL comme le
   Pentium III (registre ou mémoire, ZF) ; VERR, VERW, LAR et LSL répondent
   d'après les sélecteurs que la machine donne à ses fils, vus du niveau 0 :
   0x08 le code (exécution et lecture), 0x10 les données, 0x20 le KPCR du fil
   (FS, une page) ; tout autre sélecteur (nul, de la LDT, RPL au-dessus de 0,
   autre) : ZF 0, sans faute. L'essai unitaire qui attendait #UD pour ARPL,
   LAR et VERR l'attend maintenant pour 0F 00 /6 et /7.
4. **Une attente par poignée tient son objet** (NtWaitForSingleObject(Ex),
   NtWaitForMultipleObjectsEx, NtSignalAndWaitForSingleObjectEx) : une
   référence par objet pendant l'attente, rendue quand elle finit. Avant :
   fermer la dernière poignée pendant l'attente rendait le bloc au pool,
   l'événement suivant le reprenait et le fil se réveillait sur lui.
5. **Un fil qui finit abandonne ses mutants**, comme NT : chaque mutant pris est
   mis sur la liste de son propriétaire (KTHREAD.MutantListHead), retiré quand
   il est rendu ou détruit ; à la fin du fil, chacun redevient libre avec son
   drapeau Abandoned, et le suivant qui le prend reçoit STATUS_ABANDONED (0x80,
   ou 0x80 + son rang dans un WaitAny). Avant : le mutant restait au fil mort et
   ceux qui l'attendaient attendaient pour toujours. La liste est dans la
   mémoire du jeu : chaque maillon est vérifié avant d'être suivi (4 096 au plus).
6. **Une fonction du noyau pas encore écrite** qui rend un NTSTATUS rend
   STATUS_NOT_IMPLEMENTED (0xC0000002) sans rien écrire ; avant : 0, c'est-à-dire
   STATUS_SUCCESS avec des sorties jamais écrites. Les autres (VOID, BOOLEAN,
   un pointeur, un nombre) rendent toujours 0. La liste de celles qui rendent un
   NTSTATUS est dans `src/kernel.c` (`returns_status`).
7. **Les minuteries** : la table passe de 64 à 128 ; pleine, l'armement est
   refusé et compté, NtSetTimerEx rend STATUS_INSUFFICIENT_RESOURCES (avant :
   STATUS_SUCCESS sans rien armer), et le journal le dit (« XBOX : MINUTERIES
   PLEINES (128 ARMEES AU PLUS) : n ARMEMENTS REFUSES », au plus toutes les
   5 s, et à la fin). De même pour la file des DPC (« XBOX : FILE DES DPC PLEINE
   (64 AU PLUS) : n DPC REFUSES »).
8. **RtlSprintf, RtlSnprintf, RtlVsprintf, RtlVsnprintf** écrivent directement
   dans le tampon du jeu : plus de coupe à 1 023 signes, ni à 512 pour un %s ;
   la vraie longueur rendue ; −1 pour les deux « n » dès que le texte dépasse la
   place, sans 0 final (comme _snprintf). Une garde : 1 Mio au plus par appel
   pour les deux sans limite. DbgPrint garde sa coupe à 512 signes par appel.

## Les essais et leurs résultats exacts (19 décembre 2026)

Tous se lancent depuis `emulateurs/xbox` :
`python essais/essai_….py`.
Les quatre nouveaux finissent par **RÉUSSI** ou par la liste de ce qui est
faux ; ceux des parties par « TOUT EST BON » ou « DES ESSAIS SONT FAUX ». Les
sorties complètes sont gardées sur le PC de l'auteur.

### `essais/essai_x86.py` : l'essai différentiel du processeur — RÉUSSI

Les mêmes instructions exécutées trois fois : par l'interpréteur seul
(`essais/x86_portes.c`), par **toute la machine** (la vraie mémoire de
`mem.c` : sa table des pages, ses chemins rapide et lent, ses fautes), et par
le vrai processeur du PC (`essais/x86ref.c`, un programme Windows 32 bits).
Tous les registres, les drapeaux, l'état x87/MMX/SSE et la mémoire touchée sont
comparés.

- 23 essais unitaires bons (CPUID, RDTSC, le piège du noyau, les fautes de
  page, FS, un REP coupé puis repris, le code qui s'écrit lui-même, et,
  nouveau, les sélecteurs de la machine : LAR, LSL, VERR, VERW sur 0x08, 0x10,
  0x20 et sur six qui ne désignent rien, ARPL avec l'exemple de la relecture,
  AX 0x0010 et CX 0x0003 : AX 0x0013, ZF 1) ; transcendantes à 4,5 × 10^-16
  près au pire.
- 26 familles, **87 966 cas** (graine 1234) : chaque instruction entière en 8,
  16 et 32 bits, chaque forme d'adresse (ModRM, SIB, déplacements), les
  décalages et rotations par 0, 1, CL et une valeur, MUL, IMUL, DIV, IDIV, les
  chaînes avec REP et le sens DF, les bits, CMOV et SETcc, la pile, CALL, RET,
  ENTER, LEAVE, XCHG, CMPXCHG, XADD, BSWAP, le BCD, les fautes, les préfixes, le
  x87 (chargements, rangements, arithmétique, comparaisons, FIST/FISTP/FILD,
  FXCH, les quatre arrondis du mot de contrôle, environnements), MMX, SSE
  (mouvements, arithmétique, comparaisons, SHUFPS, UNPCKLPS/UNPCKHPS,
  conversions ; RCPPS et RSQRTPS à 3 × 2^-12 près) ; **3 000 suites** de 4 à
  15 morceaux enchaînés (sauts, petites boucles, pile, chaînes, divisions qui
  ne peuvent pas fauter, jusqu'à environ 200 instructions) ; et, nouvelles
  depuis la relecture : **2 000 cas d'images x87 gardées telles quelles**
  (non normalisés, pseudo-infinis, pseudo-NaN, exposant FFFF : déplacements,
  FCHS, FABS, FXAM, FTST, arithmétique, comparaisons, FCMOVcc, rangements,
  FLD m80 puis FSTP m80, FNSAVE/FRSTOR, FXSAVE/FXRSTOR, MOVQ de MMX, FSQRT,
  FRNDINT ; IE et SF comparés), **2 000 cas où le C1 de la dernière opération
  est lu plus tard** (PE déjà levé au départ, une à trois opérations, puis
  FNSTSW AX, FNSTSW m16, FNSTENV, FNSAVE, FXSAVE, ou FNOP, FNCLEX, FCMOVcc, MMX
  qui le laissent), **1 500 cas d'ARPL** (registre, mémoire, 66) **et de VERR,
  VERW, LAR, LSL** sur des sélecteurs nuls, de la LDT ou au-delà de la GDT (les
  seuls que le PC et la Xbox ne désignent ni l'un ni l'autre).
- PE et C1 sont maintenant comparés dans l'arithmétique x87 (53 et 24 bits),
  les transferts (FST, FIST, FISTP, FBSTP, FRNDINT selon RC, FLD, FXCH…), les
  comparaisons (PE) et FSQRT, FSCALE, FXTRACT, FPREM.
- **87 916 cas comparés au processeur du PC : tous justes** (les 50 autres :
  SHLD/SHRD 16 bits au-delà de 16 en mémoire, indéfinis, pas envoyés au PC) ;
  8 797 rejoués une instruction à la fois, identiques ;
  **87 966 sur 87 966 refaits par toute la machine, identiques à l'octet près**
  (pendant ces cas, la table des pages ne garde que les deux fenêtres de
  l'essai, comme le programme Windows qui n'a rien ailleurs). Avec deux autres
  graines (7 et 99) et deux fois plus de cas, les familles x87 et celle des
  sélecteurs : justes aussi.
- Ce qui n'est pas comparé, écrit au début de l'essai : les drapeaux indéfinis
  selon le manuel d'Intel (AF après AND, OR, XOR, TEST ; SF, ZF, AF, PF après
  MUL et IMUL ; tous après DIV et IDIV ; OF des décalages de plus de 1 ; CF et
  OF de ROL/ROR en 8 et 16 bits d'un tour entier ; OF, SF, AF, PF de BT* ; CF,
  OF, SF, AF, PF de BSF/BSR ; OF de DAA/DAS ; OF, SF, ZF, PF de AAA/AAS ; OF,
  AF, CF de AAM/AAD) ; du x87, les drapeaux DE, ZE, OE, UE, ES et B, IE et SF
  hors de la famille des images, PE après les transcendantes et là où le PC
  arrondit au rangement un nombre de 64 bits que l'émulateur a arrondi au
  chargement (FLD m80, FILD m64 au-delà de 2^53, les constantes), C1 là où il
  est indéfini (après FFREE, FNOP, FLDCW, FNSTCW, FNSTSW, FNCLEX) et après les
  transcendantes ; DE/OE/UE/PE de SSE ; les adresses de la dernière instruction
  x87 ; CPUID et RDTSC (le PC n'est pas un Pentium III).

### `essais/essai_xbe.py` : un programme fait comme un jeu — RÉUSSI

`essais/programmes/essai_xbe.c`, compilé par Zig pour le Pentium III
(i386 sans système), lié aux fonctions du noyau par `essais/xbe.py` : un XBE de
16 384 octets, clés de détail, 4 sections, 378 entrées du noyau importées. Mis
comme `default.xbe` sur une image XISO faite ici (avec `media/motif.bin` et
`textes/message.txt`), démarré comme un jeu :

- fin : HalReturnToFirmware(2), 360 images de la machine (6,0 s de son temps)
  en 0,03 s, 5,67 millions d'instructions, 39 appels du noyau ;
- les 13 lignes DbgPrint attendues, dont :
  `ESSAI XBE : KEQUERYPERFORMANCEFREQUENCY 733333333`,
  `ESSAI XBE : MMALLOCATECONTIGUOUSMEMORY 83EB3000, PHYSIQUE 03EB3000`,
  `ESSAI XBE : MMISADDRESSVALID NV2A 1, IMAGE 1, ZERO 0`,
  `ESSAI XBE : NTCREATEFILE MEDIA\MOTIF.BIN (1), NTREADFILE 16384 OCTETS, CRC 2520085A`
  (le CRC-32 calculé ici est le même),
  `ESSAI XBE : MESSAGE.TXT : BONJOUR DEPUIS UN FICHIER DU DISQUE, LU PAR NTREADFILE`
  (le fichier demandé en d'autres capitales),
  `ESSAI XBE : PSCREATESYSTEMTHREADEX 00000000, FIL NUMERO 8`,
  `ESSAI XBE : KEWAITFORSINGLEOBJECT (EVENEMENT) 00000000, LE FIL A FAIT 135 LIGNES`,
  `ESSAI XBE : KEWAITFORSINGLEOBJECT (FIL) 00000000, LE FIL A FAIT 240 LIGNES`,
  `ESSAI XBE : KEQUERYPERFORMANCECOUNTER +5670941 (7736 MICROSECONDES DE LA MACHINE)`,
  `XBOX FIN 0` ;
- chacune des 18 fonctions du noyau appelée (DbgPrint 13 fois,
  KeQueryPerformanceFrequency, KeQueryPerformanceCounter 2,
  MmAllocateContiguousMemory, MmGetPhysicalAddress, MmIsAddressValid 3,
  AvSetDisplayMode, NtCreateFile 2, NtReadFile 2, NtClose 3, KeInitializeEvent,
  PsCreateSystemThreadEx, ObReferenceObjectByHandle, KeSetEvent,
  KeWaitForSingleObject 2, ObfDereferenceObject, KeDelayExecutionThread,
  HalReturnToFirmware) ;
- l'écran : adresse physique 03EB3000, 640 × 480, 2 560 octets par ligne,
  format 1E (X8R8G8B8) ; **l'image : 307 200 points sur 307 200 identiques** à
  celle calculée ici (dégradé en haut par le fil principal, motif lu sur le
  disque en bas par le second fil, cadre blanc), écrite dans
  `build/xbox-image.png` ;
- les numéros importés : un XBE des 378 fonctions accepté ; 379, 0x200 et
  0x3FF refusés (XBOX_XBE_IMPORTS) ;
- `XBOX.XOA` construit par le kit : 295 352 octets, SHA-256 `c22ab4fa…`,
  aucun avertissement, aucune fonction de bibliothèque (`__udivdi3` et les
  autres) dans sa carte, 557 Kio sur 4 032 ;
- `XBOX.XOA` dans le simulateur du kit, cette image comme document :
  à 3,5 s, l'image montrée par `film_show` en 4:3 sur toute la hauteur
  (960 × 720, bandes noires sur les côtés), ramenée à 640 × 480 : écart moyen
  0,00, 100 % des points justes (le simulateur agrandit en répétant les points ;
  la puce de la console lissera) ; à la fin, l'écran montre l'image à sa taille,
  à 0 niveau près, puis la raison de l'arrêt et « B : QUITTER » ; le journal
  (21 lignes, toutes en capitales sans accent, 100 signes au plus) :

```
XBOX - EMULATEUR XBOX, PREMIERE ETAPE
XBOX : DISQUE : DOCUMENT DE 110 KO, IMAGE XISO
XBOX : XBE : TITRE 58424F58, CLES DE DETAIL, 4 SECTIONS, 378 APPELS DU NOYAU RESOLUS
XBOX : XBE : BASE 00010000, IMAGE 36 KO, ENTREE 00011000, PILE 64 KO, 5 BIBLIOTHEQUES
XBOX DBG : ESSAI XBE : DEPART
… (les 13 lignes DbgPrint du programme)
XBOX 5S : 300 IMAGES, VITESSE 99 %, 1 M INSTR/S, 37 APPELS NOYAU, 1 FILS
XBOX 5S : CALCUL D'UNE IMAGE 0,0 MS EN MOYENNE, 27,0 AU PLUS, 300 MONTREES EN 1,9 MS
XBOX DBG : XBOX FIN 0
XBOX : FIN : RETOUR AU TABLEAU DE BORD (HALRETURNTOFIRMWARE 2)
XBOX : 361 IMAGES CALCULEES, 360 MONTREES, 39 APPELS DU NOYAU
```

(« 1 M INSTR/S » : le programme attend 6 s sans rien calculer ; ces chiffres
sont ceux du simulateur sur le PC, pas de la console.)

### `essais/essai_xiso.py` : une image XISO relue exactement — RÉUSSI

Une image faite ici : 315 fichiers, 12 dossiers, 3 725 408 octets (dossiers
imbriqués sur 6 niveaux, un dossier vide, un fichier vide, un fichier de plus
de 3 Mio, 300 fichiers dans un même dossier, des noms en capitales et
minuscules, avec espaces et signes, un nom de 255 signes), en image XISO
(4 108 288 octets) et en image de disque entier (38 187 008 octets, la
partition à 0x02080000). Pour chacune :

- le système de fichiers seul (`src/xiso.c`) : le volume trouvé à la bonne
  partition ; 13 dossiers listés (327 entrées : noms, tailles, sortes, dans
  l'ordre de leur table) ; 315 fichiers lus en entier et 945 morceaux au
  hasard, octet pour octet les mêmes ; 2 205 autres écritures des chemins
  (capitales, minuscules, « / » et « \ », séparateurs en trop, « . ») donnent
  les mêmes entrées ; 12 chemins absents (un fichier pris pour un dossier,
  « .. », un nom trop long d'un signe…) pas trouvés ; 2 Mio lus dans la mémoire
  de l'invité, justes ;
- toute la machine : le programme `essais/programmes/lit_disque.c` parcourt
  le disque D: par le noyau (NtOpenFile, NtQueryDirectoryFile, NtReadFile en
  morceaux de 1 000, 4 096, 65 536 et 333 octets) et dit
  `LIT_DISQUE : 12 DOSSIERS, 315 FICHIERS, 3725408 OCTETS, SOMME 4FE6A8B9`,
  `PLUS GRAND media\grand.bin 3145851 0064A05F`, `PLUS PROFOND a\b\c\d\e\f`,
  `ERREURS 0` : exactement ce que l'essai calcule d'après les fichiers qu'il a
  mis (24,6 millions d'instructions, 1 953 appels du noyau, 0,15 s).
- 10 206 vérifications.

### `essais/essai_vitesse.py` : la vitesse de l'interpréteur — RÉUSSI

Six boucles longues (`essais/programmes/boucle.c`), chacune dans son XBE, sur
toute la machine construite en -O2 comme `XBOX.XOA`, la plus rapide de trois
fois gardée, chaque résultat vérifié contre le même calcul fait ici (mesures
du 19 décembre après la relecture ; d'une fois à l'autre, ce PC varie
d'environ 10 %) :

| Boucle | Instructions | Sur ce PC | Console (estimée, ÷ 17) |
|---|---|---|---|
| DEC ECX / JNZ, 150 millions de tours | 300 000 017 en 0,981 s | **305,9 M/s** | environ 18,0 M/s |
| CRC-32 d'1 Mio par une table, 48 fois (du C ordinaire) | 302 658 878 en 1,613 s | **187,6 M/s** | environ 11,0 M/s |
| 1 Mio de mots lus et écrits, 192 fois | 353 895 578 en 1,639 s | 215,9 M/s | environ 12,7 M/s |
| x87 en double précision | 320 000 071 en 3,943 s | 81,1 M/s | environ 4,8 M/s |
| SSE, MULPS et ADDPS sur 1 024 flottants | 13 925 998 en 0,261 s | 53,4 M/s | environ 3,1 M/s |
| un appel du noyau (KeGetCurrentIrql), 3 millions de fois | 15 000 023 en 0,172 s | 87,3 M/s (57 ns l'appel) | environ 1 µs l'appel |

Ce que cela veut dire : un Pentium III à 733 MHz fait 733 millions de cycles
par seconde (la machine compte une instruction par cycle). Sur ce PC,
l'interpréteur en fait 42 % (la boucle la plus courte) ou 26 % (le C
ordinaire). Sur la console, **estimé** en divisant par 17 (le rapport que
l'interpréteur de PS1.XOA a mesuré : 258 M/s sur ce PC, environ 15 sur la
console), ce serait **18 et 11 millions par seconde, 2,5 % et 1,5 % d'un
Pentium III** : un jeu qui occupe tout le processeur de la Xbox irait environ
**41 à 66 fois moins vite** que sur une Xbox (une image de 1/60 s en
demanderait 0,7 à 1,1 s). Le x87 et surtout SSE sont plus lents : leurs chemins
pourront être accélérés. Le x87 paie environ 7 % pour son C1 et son PE exacts
(sur la même machine, le même jour : 91 M/s sans eux, 85 avec ; les mesures de
la boucle x87 ont donné de 81 à 86 M/s). Aucune de ces vitesses n'est promise
pour la console avant d'y être mesurée.

### Les essais des parties, refaits sur la machine assemblée

| Essai | Résultat |
|---|---|
| `essai_x86.py vitesse` (le processeur seul) | 207 585 906 instructions en 0,97 s : 215 M/s sur ce PC, environ 12,6 M/s estimé pour la console ; résultat B36885F8 juste ; RÉUSSI |
| `essai_memoire.py` | 41 910 vérifications, 0 fausse ; TOUT EST BON |
| `essai_chargeurs.py` | 16 888 vérifications, 0 fausse ; TOUT EST BON |
| `essai_noyau.py` | 125 vérifications justes, 0 fausse (8 programmes, 302 lignes « OK » ; le nouveau, `noyau_revue`, essaie les cinq corrections du noyau : 26 lignes « OK »), dont, par appels directs, les fonctions non écrites (NOT_IMPLEMENTED sans rien écrire pour FscSetCacheSize, NtCreateIoCompletion, NtReadFileScatter, NtDeviceIoControlFile ; 0 pour FscGetCacheSize et IoAllocateIrp) et RtlSnprintf, RtlSprintf, RtlVsnprintf sur 2 000 à 2 102 signes ; fonctions manquantes appelées par les programmes : FscGetCacheSize (35) et NtCreateIoCompletion (191), voulues ; TOUT EST BON |
| `essai_fabriques.py` | les fabriques de XISO et de XBE ; TOUT EST BON |
| `essai_programme.py` | bonjour (8 barres sur 8, cadre juste), vitesse (164,2 M instructions en 0,78 s : 210,9 M/s), XBOX.XOA dans le simulateur (les barres sur la capture) ; TOUT EST BON |

### Le détecteur de comportements indéfinis et les `char` sans signe

Les essais ci-dessus (sauf le simulateur, qui compile lui-même) refaits sur
des bibliothèques construites avec `-fsanitize=undefined
-fsanitize-trap=undefined` (le moindre décalage trop grand, débordement signé
ou conversion hors limites arrête tout) et `-funsigned-char` (le `char` du
PowerPC est sans signe, celui du PC signé), plus 120 000 appels au hasard des
fonctions du noyau (graines 1 et 2) :
**tous justes, aucune chute**, une fois la faute de FISTP corrigée (point 3
plus haut). Refaits après la relecture (avec les nouveaux essais), avec et sans
`-funsigned-char` : « AUCUN COMPORTEMENT INDEFINI RENCONTRE », chaque essai
juste, aucune chute. Ces deux outils de l'assemblage (le détecteur et les
appels au hasard) restent sur le PC de l'auteur : ils ne sont pas publiés.

Ce que le PC ne peut pas essayer : le sens des octets du PowerPC (la machine
passe partout par `le32`/`put32` et n'a aucune conversion de pointeur ; le
programme console traite les deux sens ; mais rien n'est essayé en vrai).

## Le programme pour la console (`port/XBOX`)

`python ../../../sdk/xoa.py build XBOX` depuis `port/` (jamais
`-g`) donne `port/build/XBOX.XOA` : **295 352 octets, SHA-256
`c22ab4fa0ed6ebf6556f4c46de7671e4cd3028e612f426aad2668dd49f36ae59`**, sans
droits, services version 15 (XenonOS V1.25.0 ou plus récent ; il se sert de
XO_FILM_NOW depuis la version 19 et de `doc_read_far` depuis la 17 quand le
noyau les a), 557 Kio de code et données sur 4 032. Il prend en plus, par
`memory_take`, 64 Mio (la mémoire de la Xbox), 4 Mio (la table des pages),
deux images de 3,6 Mio pour la puce et 256 Kio pour le disque : environ
76 Mio en cinq morceaux (un morceau de 64 Mio d'un coup : prêté sur la
console le 19 décembre 2026).

Il prend l'image XISO que XenonOS lui donne (`doc_read`), ou à défaut
`ESSAI.ISO` posé à côté de lui, trouve `default.xbe`, lance la machine et
montre son image ; le bouton guide (« quitter ») ou Back + LB + RB l'arrêtent.
Au journal, en majuscules sans accents, au plus 100 signes par ligne : le
disque (sa taille et sa sorte, jamais son nom), le XBE (code de titre, clés,
sections, appels au noyau), toutes les 5 s les images, la vitesse, les
instructions par seconde, les appels au noyau, les fils ; les minuteries et
les DPC que le noyau a dû refuser, ses tables pleines (« XBOX : MINUTERIES
PLEINES (128 ARMEES AU PLUS) : n ARMEMENTS REFUSES », au plus toutes les 5 s) ;
à la fin, pourquoi la machine s'est arrêtée. Le texte des DbgPrint n'est
recopié au journal que pour
les programmes d'essai faits ici (code de titre 0x58424F58) ; pour tout autre
XBE, seulement leur nombre.

Depuis XenonOS V1.84.0, l'onglet Jeux donne à XBOX.XOA les images du dossier
`XBOX ORIGINAL` de la clé (`.iso`, `.xiso`). Sans document, il lit `ESSAI.ISO`
posé à côté de lui : une image faite ici, par exemple `build/xbe/essai_xbe.iso`
(l'image en dégradé et motif, les lignes DbgPrint au journal) ou
`build/vitesse/boucle1.iso` (la vitesse, au journal toutes les 5 s).

### Sur la console (19 décembre 2026)

Copié avec XenonOS V1.84.0 dans `APP\Emulator\XBOX Original`, avec `ESSAI.ISO`
(`essai_xbe.iso`), et lancé directement :

- les 64 Mio d'un coup sont prêtés ; l'image XISO est lue, le XBE chargé (378
  appels du noyau résolus) ;
- les lignes DbgPrint sont celles du PC, dont la somme du fichier lu sur le
  disque (2520085A) : **le sens des octets du PowerPC est juste** ; 0 faute ;
- l'image est montrée en 4:3 par `film_show`, 5,1 ms par image, 360 montrées sur
  361 ; la fin (HalReturnToFirmware) est propre ;
- une première mesure de vitesse : la préparation (5,67 millions d'instructions,
  dans une seule image de la machine) a pris au plus 360 ms, soit **au moins
  15,7 millions d'instructions par seconde**, dans la fourchette estimée. La
  mesure des longs calculs (`VITESSE.ISO` = `boucle1.iso`, dans le dossier Xbox
  de la clé) reste à faire depuis Jeux.

## Comment la machine tourne

- **Le plan des adresses.** Le programme voit 4 Go d'adresses ; la table des
  pages (un mot de 32 bits par page de 4 Ko, 4 Mo en tout) dit pour chacune si
  elle existe, si on peut l'écrire, et quelle page de la mémoire elle montre.
  Une adresse qui n'existe pas est une faute (signalée, la machine s'arrête).

  | Adresses | Ce qu'il y a |
  |---|---|
  | 0x00000000–0x0000FFFF | rien (une adresse nulle est une faute) |
  | 0x00010000– | le XBE : ses en-têtes, puis ses sections |
  | jusqu'à 0x7FFEFFFF | la mémoire que le programme demande (NtAllocateVirtualMemory) |
  | 0x80000000–0x83FFFFFF | toute la mémoire physique, vue une seconde fois (mémoire contiguë, piles, noyau) |
  | 0x80010000–0x8004FFFF | la mémoire du noyau réécrit : ses « pièges », ses variables, ses blocs |
  | 0xF0000000–0xF3FFFFFF | toute la mémoire physique, une troisième fois |
  | 0xFD000000–0xFDFFFFFF | la puce graphique NV2A (simulée au plus simple) |
  | 0xFE800000, 0xFEC00000, 0xFED00000, 0xFED08000, 0xFEF00000 | le son, la sortie AC97, l'USB, le réseau (simulés) |
  | 0xFF000000– | la mémoire flash : pas de BIOS, des zéros |

- **Les appels au noyau.** Un XBE appelle le noyau à travers une table
  d'adresses que le chargeur remplit. Ici, chaque fonction du noyau a sa petite
  adresse « piège » dans la mémoire du noyau réécrit (0x80010000 + 4 × son
  numéro), où se trouvent quatre octets qu'aucun vrai programme n'emploie
  (FE 38 et le numéro). Quand le processeur les rencontre, il appelle le noyau
  réécrit, qui lit les arguments sur la pile du programme, fait le travail,
  rend le résultat et revient au programme comme la vraie fonction. Un XBE ne
  peut importer que les 378 fonctions du noyau.
- **Les fils.** Le programme peut créer plusieurs fils (PsCreateSystemThreadEx).
  La console n'en fait tourner qu'un à la fois : le noyau réécrit passe de
  l'un à l'autre quand l'un attend, cède sa place, finit, ou a tourné 200 000
  instructions, en respectant leurs priorités. Chaque fil a ses registres, sa
  pile, ses données TLS et son bloc de processeur (le registre FS).
- **Le temps.** Une instruction compte pour un cycle du Pentium III à
  733 MHz. Quand tous les fils attendent, le temps saute jusqu'au prochain
  réveil (rien à calculer). L'écran fait 60 images par seconde de ce temps.
- **L'image.** Le programme dit où est son image (AvSetDisplayMode, ou le
  registre 0xFD600800 de la NV2A) ; XBOX.XOA la recopie dans la disposition de
  la puce de la console et la fait montrer en 4:3.

## Le banc d'essai : son mode d'emploi

Python 3, avec numpy et Pillow. Zig : celui du dépôt (`tools/zig`, ou la variable `ZIG`), trouvé
comme par `scripts/build.py`.

`essais/banc.py` construit toute la machine (`src/*.c`) en bibliothèque avec
Zig et la pilote depuis Python (comme le banc de PS1.XOA) :

```
banc.ROOT, banc.OUT (build/), banc.ZIG
banc.core(name="banc", optimise="-O2", defines=()) -> ctypes.CDLL     (build/<name>.dll)
banc.x86ref() / banc.x86ref_run(cas)   l'aide native (le processeur du PC)
banc.debug_text(lib), banc.display(lib), banc.picture(lib), banc.run_iso(lib, chemin, frames=600)
banc.iso_find(lib, chemin), banc.iso_list(lib, chemin), banc.iso_read(lib, chemin, decalage, n)
```

Les portes de la bibliothèque (nombres de 32 bits sauf mention) :

```
m_start()                      une machine neuve (64 Mo, table des pages), sans disque
m_disc(chemin) -> 1/0          un fichier image (XISO ou disque entier) comme disque
m_boot() -> XBOX_BOOT_*        default.xbe trouvé, chargé, son fil principal créé
m_run(cycles), m_frame()       xbox_run, xbox_run_frame -> l'état
m_info(n)                      0 l'état, 1 la raison de la fin, 2 son code, 3 son EIP, 4 son adresse, 5 son fil,
                               6 les images, 7 les fils vivants, 8 les appels au noyau, 9-10 les instructions,
                               11-12 les cycles, 13 le fil courant, 14 les fonctions manquantes appelées,
                               15 les minuteries refusées (table pleine), 16 les DPC refusés
m_debug(sortie, place), m_debug_total()     le texte des DbgPrint gardé
m_display(six)                 xbox_display : adresse physique, largeur, hauteur, pas, format, octets par point
m_ram(), m_get(va, sortie, n), m_put(va, données, n)
m_reg(i), m_set_reg(i, v)      fil courant : 0-7 EAX…EDI, 8 EIP, 9 EFLAGS, 10 base de FS
m_call(numero)                 kernel_call sur l'état courant (le noyau sans le processeur)
m_alloc(octets)                de la mémoire du noyau (mem_system_alloc)
m_calls(ordinal), m_missing(i), m_xbe(n), m_thread(i, n), m_pad(...)
m_iso_open(), m_iso_info(n), m_iso_find(chemin, quatre, nom), m_iso_list(chemin, curseur, quatre, nom),
m_iso_read(chemin, décalage, sortie, n), m_iso_read_guest(chemin, décalage, va, n)     le disque seul (xiso.c)
m_cases(cas, n, une_a_une)     des struct x86_case exécutées par toute la machine
```

`essais/xbe.py` (`xbe.program`, `xbe.make`, `xbe.parse`, `xbe.EXPORTS`) et
`essais/xiso.py` (`xiso.make`, `xiso.listing`) fabriquent les XBE et les images
des essais ; dans un programme d'essai, `#include "xboxkrnl.h"` donne chaque
fonction du noyau sous son nom, `depart.c` appelle `main`, écrit `XBOX FIN n`
par DbgPrint puis appelle HalReturnToFirmware(2).

Chaque partie a de plus son propre petit banc pour s'essayer seule
(`essais/x86_portes.c`, `essais/memoire_portes.c`). Les brouillons vont dans
`build/<clé>/` (jamais publiés) ; ceux de l'assemblage dans
`build/integration/`.

## Ce qui manque

- **La vitesse sur la console** : une seule mesure, sur la préparation de
  l'essai ; les longs calculs (`VITESSE.ISO`) restent à mesurer.
- **Le processeur** : l'arithmétique x87 et SSE seulement en arrondi au plus
  près (les autres arrondis du mot de contrôle et de MXCSR ne servent qu'à
  FIST, FISTP, FRNDINT, FBSTP, FST m32 et aux conversions de SSE) ; les registres
  x87 gardés en double (la précision de 64 bits est approchée, PE et C1 y sont
  ceux de 53 bits ; les valeurs débordent aux limites du double, pas du format
  de 80 bits : 1e300 × 1e300 donne l'infini et OE ici, un nombre fini sur le
  PC) ; les transcendantes ne lèvent pas PE et mettent C1 à 0 (le PC lève PE et
  dit son arrondi) ; FFREE laisse C1 (indéfini selon Intel ; ce PC le met à 0) ;
  #MF et #XM jamais levés (comptés) ; RCPPS/RSQRTPS donnent la valeur exacte,
  pas l'approximation du matériel ; les transcendantes donnent la vraie valeur,
  pas celle du π de 66 bits du x87 ; le tableau des descripteurs (GDT) de la
  vraie Xbox n'est pas lu : LAR, LSL, VERR, VERW répondent d'après les trois
  sélecteurs que la machine donne (0x08, 0x10, 0x20), un choix à confirmer avec
  un vrai jeu ; pas encore de traducteur.
- **La mémoire et les chargeurs** : les registres des puces seulement
  simulés (4 096 cellules) ; l'identité de la NV2A non vérifiée ; les
  empreintes SHA-1 des sections et les imports hors noyau non vérifiés ; les
  partitions à 0x18300000 et 0x0FD90000 jamais essayées.
- **Le noyau** : 103 fonctions sur 337 pas encore écrites (comptées et
  nommées au journal quand un programme les appelle : IRP et pilotes, files de
  complétion, APC, verrous lecture/écriture, objets nommés, cryptographie à clé
  publique, DES… ; celles qui rendent un NTSTATUS rendent STATUS_NOT_IMPLEMENTED,
  les autres 0) ; 128 minuteries armées à la fois au plus, 64 DPC en file
  (au-delà : refusés, dits au journal) ; pas d'APC, pas d'exceptions rattrapées par le jeu, **pas
  d'interruptions** (un jeu qui attend le retour d'image de Direct3D restera
  bloqué), pas de disque dur (T:, U:, Z:) ; des positions de champs (KTHREAD,
  ETHREAD, en-tête d'objet) à confirmer avec un vrai jeu ; les jeux en
  plusieurs XBE (XLaunchNewImage) finissent la machine.
- **Le programme** : les manettes sont lues mais rien ne les lit encore dans
  la machine (XInput passe par l'USB) ; une image de la machine peut prendre
  environ une seconde sur la console (le calcul n'est pas encore coupé en
  morceaux) ; les replis (film_show sans XO_FILM_SHARP, gfx_blit) jamais
  essayés, le simulateur acceptant toujours `film_show`.
- **La puce graphique, le son, l'USB, le réseau** de la Xbox ne font rien.

## Les étapes suivantes, dans l'ordre

1. **Mesurer la vraie vitesse sur la console** : `VITESSE.ISO`, déjà sur la clé,
   lancé depuis Jeux ; elle remplacera l'estimation « PC ÷ 17 ».
2. **Le traducteur x86 → PowerPC**, pour la vitesse : le code du jeu traduit
   une fois en code du Xenon, comme `rec.c` de PS1.XOA. La Xbox range les
   octets dans l'autre sens que la console : les lectures et écritures de la
   mémoire du jeu se feront avec les instructions du PowerPC qui retournent les
   octets en passant (`lwbrx`, `lhbrx`, `stwbrx`, `sthbrx`). L'essai
   différentiel (87 966 cas) servira à le vérifier cas par cas.
3. **Les interruptions** (le retour d'image que Direct3D attend,
   KeConnectInterrupt), **les APC et les exceptions** rattrapées par le jeu :
   sans elles, aucun vrai jeu ne passe son démarrage.
4. **La puce graphique NV2A dessinée par la puce de la console** (les
   services `chip_*` du noyau XenonOS) : les ordres que le jeu envoie à la NV2A,
   traduits en ordres pour la puce du Xenon ; avec le choix, **à faire
   ensemble**, entre reconnaître Direct3D et DirectSound dans le jeu (haut
   niveau) ou émuler la NV2A et le processeur de son au niveau de leurs
   registres (bas niveau, plus universel, bien plus lourd).
5. Le son, les manettes (l'USB et XInput), le disque dur de la Xbox (T:, U:,
   les sauvegardes).
6. (Fait dans XenonOS V1.84.0 : l'onglet Jeux donne les images du dossier
   `XBOX ORIGINAL` à XBOX.XOA, y compris celles de plus de 4 Go, jamais essayées.)

Sur la vitesse, honnêtement : même traduit, atteindre la vitesse d'une vraie
Xbox sera difficile. Rien n'est promis avant d'être mesuré sur la console.
