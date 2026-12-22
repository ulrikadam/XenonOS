# GC.XOA : un émulateur GameCube pour XenonOS

Écrit de zéro (GPL-2.0), comme PS1.XOA. Demande du 18 décembre 2026 :
« commence l'emulateur xbox 1gen et game cube ». Ce dossier est la GameCube ;
la Xbox d'origine est un chantier à part. Plan et quatre parties écrites en
même temps le 18 décembre ; **assemblées en une seule machine et prouvées sur
le PC le 19 décembre 2026**, puis **relues : onze constats vérifiés, dix
corrigés le même jour**, le onzième (l'heure locale) dit en attendant un
service du noyau (section « La relecture du 19 décembre »).

**Aucun IPL (le « BIOS » de la GameCube), aucun jeu n'est fourni ni
téléchargé.** La machine démarre un disque sans IPL, comme le font les
émulateurs : le petit programme que chaque disque porte pour charger son jeu
(l'« apploader ») est lancé par le processeur émulé, et ce que l'IPL laisse en
mémoire est écrit par nous. Aucun jeu n'est disponible : tout est essayé sur
le PC avec des programmes écrits ici. Le nom d'un jeu n'est jamais écrit nulle
part (documents, journal, noms de fichiers) : des nombres et des codes
seulement.

## Où on en est (19 décembre 2026)

- Les quatre parties (processeur, mémoire et appareils, démarrage, banc et
  programme) forment **une seule machine** : construite ensemble pour le PC
  (`essais/banc.py`, une bibliothèque faite par Zig) et pour la console
  (`GC.XOA`). **Tous les essais réussissent** (tableau plus bas), dont trois
  nouveaux : un `.dol` fait ici qui dessine une mire, une image de disque
  faite ici démarrée par son apploader, la vitesse.
- **GC.XOA** : 102 832 octets, SHA-256 `4c588ebd…` (en entier plus bas),
  construit par le kit sans un avertissement, rien de manquant à l'édition
  des liens, 205 Kio de mémoire sur 4 Mio. Essayé dans le **simulateur du
  kit** avec trois documents (la démonstration, la mire, le disque) : il
  démarre, dit au journal ce qu'on lui a donné, fait tourner la machine,
  montre l'image par `film_show` (chaque point vérifié) et donne le son à
  `sound_pcm` (440 Hz retrouvés). **Essayé sur la console le 19 décembre
  2026** (plus bas, « Sur la console ») : la démonstration y tourne juste.
- La vitesse, mesurée sur ce PC : **355 à 397 millions d'instructions par
  seconde** sur des entiers, 170 à 177 en virgule flottante et paires. Sur la
  console, estimée (PC / 17, le rapport de PS1.XOA) : **environ 21 à 23
  millions par seconde, soit 4 à 5 % d'une GameCube**. Une machine juste, pas
  encore rapide : c'était le but de l'étape 1.

## Ce que fait la machine (étape 1)

1. le processeur **Gekko** (un PowerPC 750CXe avec ses « paires » de nombres
   à virgule) **interprété** : toutes ses instructions, ses exceptions, la
   traduction des adresses par les BAT et la table des pages, le DMA du cache
   verrouillé, la base de temps et le décompteur ;
2. la **mémoire** : MEM1 (24 Mo), l'ARAM (16 Mo, par transferts ; son
   adresse a 26 bits comme sur la console, et au-delà des 16 Mo il n'y a
   rien : on y relit des zéros), le cache verrouillé (16 Ko à 0xE0000000), les
   registres des appareils, le tuyau d'écriture vers le processeur graphique ;
3. le **démarrage sans IPL** d'une image de disque (`.iso`/`.gcm`, par son
   apploader) et d'un programme `.dol`, l'interface vidéo laissée allumée
   comme l'IPL la laisse ;
4. l'**image** : l'interface vidéo (VI), ses temps et ses interruptions, le
   tampon d'image externe (XFB, en YUV 4:2:2) converti en couleurs ;
5. assez des autres appareils pour qu'un programme tourne sans rester bloqué :
   PI (interruptions), MI, l'interface du DSP (boîtes aux lettres, poignée de
   main de sa ROM, démarrage d'une tâche, transferts ARAM, transferts du son),
   AI, DI (le lecteur), SI (la manette standard, 4 ports), EXI (réglages,
   horloge, sortie texte ; pas de carte mémoire) ;
6. le processeur graphique (**Flipper / GX**) seulement **reçu et compté** :
   ses commandes arrivent par le tuyau d'écriture (0xCC008000), sont lues,
   rangées (registres BP, CP, XF) et comptées ; rien n'est dessiné. Quand sa
   FIFO n'est pas reliée à celle du processeur (le mode « plusieurs FIFO » du
   SDK), il lit la sienne d'après ses propres pointeurs. Ses jetons et sa fin
   de dessin répondent ; une copie vers le XFB le remplit de la couleur
   d'effacement.

## La machine et ses fichiers (`src/`)

`src/gc.h` décrit toute la machine dans une seule structure (`struct gc` :
tableaux fixes ; seuls MEM1 et l'ARAM sont des pointeurs, donnés par l'hôte)
et toutes les portes entre les parties. Le même C tourne sur la console et sur
le PC.

| Pièce | Fichier | Taille |
|---|---|---|
| La machine entière, ses nombres, ses portes | `gc.h` | 43 Ko |
| Processeur Gekko : entiers, branchements, CR, chargements et rangements (mise à jour, indexés, octets inversés, multiples, chaînes), virgule flottante (opérations fusionnées une seule fois arrondies, en simple aussi ; le mode non IEEE du FPSCR), paires et chargements quantifiés (GQR0-7), registres spéciaux, exceptions et `rfi`, BAT et table des pages, DMA du cache verrouillé, base de temps et décompteur, saut du temps sur `b .` | `gekko.c` | 91 Ko, 1 939 lignes |
| Le bus (adresses physiques), MEM1, le cache verrouillé, le tuyau d'écriture | `mem.c` | 10 Ko |
| Le temps de la machine, PI, MI | `hw.c` | 7 Ko |
| DSP (boîtes aux lettres, remplaçant de haut niveau), ARAM, son (AI DMA), AI | `hw_dsp.c` | 20 Ko |
| DI, SI, EXI | `hw_io.c` | 20 Ko |
| CP, PE, la FIFO graphique lue et comptée (celle du processeur, ou la sienne) | `hw_gx.c` | 17 Ko |
| L'interface vidéo, ses interruptions, l'image XFB → couleurs | `vi.c` | 12 Ko |
| Le démarrage : en-tête du disque, apploader lancé par le processeur, `.dol`, la mémoire basse et la VI que laisse l'IPL | `boot.c` | 29 Ko |

Les octets : la GameCube range ses mots poids fort d'abord, comme la console
et pas comme le PC. MEM1, l'ARAM et le cache verrouillé gardent les octets de
la GameCube, lus et écrits par les aides de `gc.h` (`gc_be32`,
`gc_put_be32`…).

La confiance : toute adresse, longueur, compte ou indice venu d'un programme
de la GameCube ou d'un disque est vérifié ou masqué avant usage. Aucun
programme ne peut faire lire ou écrire l'émulateur hors de ses tampons, ni le
faire tourner sans fin : chaque appel de l'apploader a un budget de
50 millions de cycles, tous ses appels ensemble 500 millions (environ 1,5 s
sur le PC, une demi-minute estimée sur la console), 4 096 lectures et 96 Mo
lus au plus ; pendant ce temps GC.XOA appelle le service de la manette toutes
les 40 ms (la console reste éveillée, la sortie de secours BACK + START + LB
+ RB marche).

### Le temps

L'horloge de la machine est le compte des cycles du processeur
(`g->cpu.cycles`, 486 millions par seconde, un cycle par instruction
interprétée). Comme pour PS1.XOA, les appareils ne sont pas avancés à chaque
instruction : chacun dit dans combien de cycles il a quelque chose à faire
(`gc_next`), le processeur tourne jusque-là, puis les appareils sont mis à
jour (`gc_sync`). Un appareil lu en chemin est mis à jour d'abord ; un
appareil qui lève une interruption pendant la course du processeur la fait
finir après l'instruction en cours (`gc_soon`). La base de temps et le
décompteur avancent d'un pas tous les 12 cycles (40,5 MHz). `gc_run_frame`
fait tourner la machine jusqu'au début de la demi-image suivante (« field ») :
59,94 par seconde en NTSC, 50 en PAL. Une boucle qui saute sur elle-même
(`b .`) fait passer le temps jusqu'au prochain événement au lieu de tourner.

### Les interruptions

Chaque appareil tient sa ligne vers le PI (`gc_pi_set`) ; le PI fait la ligne
d'interruption externe du processeur (`g->irq`), prise quand MSR[EE] le
permet, au vecteur 0x500.

### Le démarrage sans IPL

`boot.c` fait ce que l'IPL laisse : la mémoire basse (0x80000000-0x800000FF
et 0x80003000-0x800030FF : le mot magique, la taille de la mémoire, le type
de console, les horloges, le mode vidéo, l'ARAM), les BAT (0x80000000 et
0xC0000000 vers la mémoire physique), MSR, HID0, HID2, les GQR, r1, r2, r13,
et **la base de temps à la date** (ce que lit `OSGetTime`), 0x800030D8 à son
opposé (le « temps du système » de l'OS compte depuis l'allumage). Pour un
disque : l'en-tête (0x440 octets, le mot 0xC2339F3D), `bi2.bin` (copié à
0x817FE000, **le haut de l'arène juste dessous** : la table des fichiers que
pose l'apploader ne le recouvre jamais), l'apploader (lu de 0x2440, chargé à
0x81200000) appelé par le processeur émulé : son entrée, `init` (avec une
fonction d'écriture à nous), `main` tant qu'il demande des lectures du
disque, `close` qui rend l'entrée du jeu. Pour un `.dol` : ses 7 sections de
code et 11 de données en mémoire, la BSS vidée, l'entrée. Pour les deux,
l'interface vidéo comme l'IPL la laisse : allumée dans le mode écrit à
0x800000CC (NTSC, ou PAL pour un disque européen), entrelacée, aux temps de
ce mode (525 ou 625 lignes), ses deux interruptions au début de chaque
demi-image, rien de lu dans le XFB. Le `VIInit` du SDK (et `VIDEO_Init` de
libogc) qui trouve la VI éteinte la règle en NTSC 480i, puis lit le mode de
la console dans son registre : un disque européen doit la trouver allumée en
PAL.

Les « appels à l'hôte » : le mot `0x04000000 | n` (code d'opération 1, que le
Gekko n'a pas) arrête la course du processeur quand on l'autorise ; le
démarrage s'en sert pour revenir des fonctions de l'apploader, les essais pour
finir leurs programmes. Dans GC.XOA ils sont coupés : une instruction
interdite, comme sur la vraie machine.

### L'image, le son, les manettes

- L'image : `gc_vi_picture` dit où est le XFB que montre la VI (registres
  TFBL/BFBL, largeur, pas, entrelacement) et `gc_vi_row` en donne une ligne
  en couleurs (BT.601 en entiers exacts : Y 16-235), par une table des
  niveaux, sans test pour chaque point.
- Le son : ce que le transfert du son (AI DMA) lit dans MEM1 (32 000 ou
  48 000 trames par seconde, 16 bits stéréo) est gardé pour l'hôte
  (`gc_ai_take`) : `sound_pcm` sur la console, un WAV sur le PC. Le son des
  jeux passe par le DSP (son microcode « AX » mélange les voix) : pas encore.
- Les manettes : la manette standard (boutons, deux sticks, deux gâchettes)
  sur les 4 ports, interrogée à chaque demi-image.

## La relecture du 19 décembre : ce qui a été corrigé

Onze constats, chacun vérifié avant d'être corrigé (le manuel du 750CL pour
le processeur : la quantification des rangements de paires p. 108, les
tableaux 2-24 et 2-25 du mode non IEEE, les pages de `fmadds`, `ps_madd`,
`mtfsf`, `mtfsfi`, l'exception du décompteur) ; aucun n'a été rejeté. Les dix
premiers ont maintenant leur essai, écrit d'après le manuel ou le matériel :
l'ancien code ne pouvait pas le passer (pour la fusion en simple, l'essai
compte même les cas où deux arrondis donneraient autre chose).

| Constat | Ce qui était faux | Ce qui est fait | Essai |
|---|---|---|---|
| 1. `psq_st` et ses sœurs vers u8, u16, s8, s16 | un NaN rangé comme 0 | un NaN de signe 0 rangé comme +Inf (255, 65535, 127, 32767), de signe 1 comme -Inf (0, 0, -128, -32768), comme le dit le manuel ; le modèle de l'essai corrigé | `essai_gekko.py` : NaN des deux signes dans tous les rangements quantifiés, plus les cas du manuel écrits à la main |
| 2. `mtdec` | une écriture qui fait passer le bit 0 de DEC de 0 à 1 ne demandait rien : l'exception n'arrivait qu'environ 106 s plus tard | l'écriture demande l'exception (règle de l'architecture) : prise avant l'instruction suivante si MSR[EE] = 1, sinon dès qu'il passe à 1 | `essai_gekko.py` : `mtdec -1` avec EE (SRR0 = l'instruction suivante), sans EE puis `mtmsr`, DEC déjà négatif (rien) |
| 3. `fmadds`, `fmsubs`, `fnmadds`, `fnmsubs`, `ps_madd`, `ps_msub`, `ps_nmadd`, `ps_nmsub`, `ps_madds0`, `ps_madds1` | arrondis deux fois (en double puis en simple) : un ulp de trop quand le double tombe pile au milieu de deux simples | arrondis une seule fois en simple : là où le double tombe sur un milieu, le reste exact (transformations sans erreur) dit de quel côté aller ; le chemin rapide reste dans les registres flottants | `essai_gekko.py` : l'exemple de la relecture et 3 205 cas fabriqués sur des milieux (dont 712 où deux arrondis donnent autre chose), modèle exact en Python |
| 4. FPSCR[NI], le mode non IEEE | ignoré | un opérande dénormal pris pour zéro, un résultat dénormal avant l'arrondi rendu zéro de son signe (tableaux 2-24 et 2-25), « dénormal » selon la précision de l'instruction ; calculs, comparaisons, sélections ; jamais les copies | `essai_gekko.py` : 50 cas, chacun avec et sans NI |
| 5. `mtfsf`, `mtfsfi` | FX mis à 1 quand un bit d'exception d'un autre champ passait de 0 à 1 | FX ne change que si le champ 0 est écrit, et prend alors la valeur écrite (« FPSCR[FX] is altered only if FM[0] = 1 ») ; le modèle corrigé | `essai_gekko.py` : les cas de la relecture et 200 FPSCR au hasard |
| 6. L'ARAM au-delà de 16 Mo | l'adresse gardée sur 24 bits : 16 Mo + x retombait sur x, et le SDK (`ARInit`) aurait cru à une extension et écrasé le bas de l'ARAM | l'adresse garde 26 bits (64 Mo qui font le tour) ; au-delà des 16 Mo, rien : des zéros à la lecture, rien de gardé à l'écriture | `essai_appareils.py` : la sonde d'`ARInit` à 16 Mo, une lecture à cheval, le tour des 64 Mo |
| 7. La VI au démarrage | laissée éteinte : un disque européen se serait cru en NTSC | allumée comme l'IPL la laisse, dans le mode de 0x800000CC (voir « Le démarrage sans IPL ») | `essai_demarrage.py` : registres et durée d'une demi-image après un disque NTSC, européen, imposé PAL, imposé NTSC, et un `.dol` PAL |
| 8. La FIFO du processeur graphique non reliée | jamais lue : `GXWaitDrawDone` aurait attendu sans fin en mode « plusieurs FIFO » | quand sa lecture est permise sans lien (ou que le lien change pendant qu'il lit), le GP lit sa propre FIFO de son pointeur de lecture à son pointeur d'écriture, en faisant le tour ; un lien qui se termine laisse ses pointeurs à celui du PI | `essai_appareils.py` : deux FIFO avec un jeton et une fin de dessin, le tour de la FIFO du GP, relier et délier |
| 9. Le tour de la FIFO du PI | un paquet trop tôt (le SDK écrit fin = base + taille - 4) | le paquet de l'adresse de fin écrit, puis le tour : un anneau de toute la taille | `essai_appareils.py` : 128 paquets dans 4 Kio, l'essai du flux corrigé (fin = base + taille - 4) |
| 10. Le démarrage d'un disque sans budget total | jusqu'à 4 099 appels de 50 millions de cycles (environ 3 h sur la console), sans appeler aucun service | 500 millions de cycles en tout, 96 Mo lus au plus ; un rappel de l'hôte (`boot_wait`) après chaque tranche d'un million de cycles et chaque lecture, où GC.XOA appelle la manette toutes les 40 ms | `essai_demarrage.py` : un apploader qui ne finit jamais par petits pas (arrêté à 500 millions de cycles, 1,6 s), un qui relit 1 Mo sans fin (arrêté à 96 Mo), le rappel compté |
| 11. La date | l'heure universelle donnée pour l'horloge de la GameCube, qui tient l'heure locale | aucun service ne donne le fuseau aux programmes : dit dans « Ce qui manque encore » et dans `port/GC/main.c` ; à corriger quand le noyau le donnera (sa décision) | — |

En chemin, une mesure : avec ces corrections, `fp63` (les instructions en
double précision), plus gros, recopié par le compilateur dans la boucle de
`gc_cpu_run`, la ralentissait (boucle d'entiers à 319-331 millions
d'instructions par seconde sur le PC, contre 341-345 avant la relecture) ; il
est maintenant écrit à part (`noinline`) : 355-397, et 170-177 en virgule
flottante et paires (173-205 avant, 170-174 avec `fp63` recopié).

## L'assemblage du 19 décembre : ce qui a été réglé entre les parties

Les quatre parties se construisaient déjà ensemble et leurs essais passaient
sur la machine entière. Ce qui a été changé en les assemblant :

1. **`bi2.bin` recouvert par la table des fichiers.** Le haut de l'arène
   était la fin de MEM1 : l'apploader posait la table des fichiers dessous,
   donc sur `bi2.bin` (0x817FE000-0x817FFFFF), que l'OS des jeux lit après
   l'apploader (ses drapeaux de mise au point, la sorte de manette). Pour un
   disque, le haut de l'arène est maintenant 0x817FE000 : la table est posée
   sous `bi2.bin`, qui reste entier (`boot.c`, essais du démarrage et du
   disque mis à jour).
2. **La date.** La base de temps partait de 0 : un jeu qui lit l'heure par
   `OSGetTime` aurait vu le 1er janvier 2000. Elle part maintenant de la date
   donnée (`config.time_2000`, l'horloge de la console dans GC.XOA), et
   0x800030D8 de son opposé (`boot.c`).
3. **La reconnaissance d'un `.dol` dans GC.XOA.** `gc_dol_check` sur l'en-tête
   seul ne pouvait jamais réussir (il vérifie les sections dans le fichier) :
   un `.dol` mal nommé passait par un détour. Le mot magique du disque est
   regardé d'abord, puis le nom, puis l'en-tête (ses sections dans la taille
   du document) ; le `.dol` entier est vérifié ensuite (`port/GC/main.c`).
4. **L'image sur la console.** La conversion du XFB en couleurs (`vi.c`) passe
   par une table des niveaux au lieu de six tests par point : 0,76 → 0,46 ms
   par image 640 × 480 sur le PC (sans les instructions vectorielles, comme
   sur la console), soit environ 13 → 8 ms estimés sur la console. GC.XOA
   peut en plus partager la mise en tuiles entre lui et les trois fils d'aide
   du noyau, **s'il le mesure plus rapide** : les 16 premières images sont
   faites une fois sur deux de chaque façon, chronométrées, et la meilleure
   est gardée (une ligne du journal le dit). Dans le simulateur du kit, qui
   attend ses fils par des sommeils d'une milliseconde ou plus, « CE FIL
   SEUL » est gardé ; sur la console, le noyau attend un fil sans dormir.
5. **Le journal de GC.XOA** dit ce qu'on lui a donné : pour un `.dol`, sa
   taille, ses sections, les octets chargés, l'entrée ; pour un disque, sa
   taille, sa région, son image, l'apploader, les lectures, puis l'entrée du
   jeu, les appels de l'apploader, les Ko lus et une somme de l'identité du
   disque (jamais son nom ni son code).
6. `memcpy` et `memset` de GC.XOA copient par mots quand ils le peuvent (les
   transferts ARAM, les sections d'un `.dol`).
7. `gc.h` : les bits de SRR1 d'une faute d'instruction (protection, segment
   interdit) y sont nommés (ils étaient dans `gekko.c`) ; les portes
   `gc_cpu_fp`, `gc_cpu_load`, `gc_cpu_store`, prévues pour un processeur en
   deux fichiers et jamais écrites, sont retirées.
8. Chaque essai finit par **RÉUSSI**, ou par **ÉCHEC** et la liste de ce qui
   est faux ; `essai_gekko.py` vérifie en plus la précision promise par le 750
   pour `fres`, `ps_res`, `frsqrte` et `ps_rsqrte` (1/4096).

## Les essais sur le PC (`essais/`)

`banc.py` construit toute la machine (`src/*.c`) en bibliothèque (Zig) avec
des portes pour Python, comme pour PS1.XOA. `ppc.py` assemble des programmes
PowerPC écrits ici (paires et chargements quantifiés compris), en fait des
`.dol`, et fabrique des images de disque GameCube (en-tête, `bi2.bin`, un
apploader à nous, le `.dol`, une table des fichiers). Les plus gros programmes
d'essai sont écrits en C et compilés pour le Gekko par Zig. Les valeurs
attendues sont toujours calculées en Python, jamais d'après le C qu'on
essaie. Lancer : `python essais/<essai>.py` depuis `emulateurs/gamecube`.

Résultats du 19 décembre 2026, après la relecture (tous sur la machine entière) :

| Essai | Ce qu'il vérifie | Résultat |
|---|---|---|
| `essai_gekko.py` | Chaque instruction posée en mémoire et lancée, le résultat comparé à un modèle Python : add, addc, adde, addme, addze, subf…, neg, mullw, mulhw, mulhwu, divw, divwu (division par zéro et débordement comme le 750), CR0, XER (CA, OV, SO) ; rlwinm, rlwimi, rlwnm ; slw, srw, sraw, srawi et CA ; cntlzw, extsb, extsh ; comparaisons vers les 8 champs ; logique du CR ; les 32 formes de BO, CTR, lien ; chargements et rangements de toutes tailles (mise à jour, indexés, octets inversés, lmw/stmw, chaînes) ; virgule flottante (doubles, simples arrondis par frsp, fmadd et sa famille une seule fois arrondie, en simple aussi : 3 205 milieux fabriqués, fctiw/fctiwz, fcmpu/fcmpo, fsel, fres/frsqrte, mffs/mtfsf/mtfsfi/mtfsb, le mode non IEEE) ; les 31 instructions de paires, psq_l/st/lu/stu/lx/stx/lux/stux avec chaque type de GQR (flottant, u8, u16, s8, s16), les échelles, le bit W et les NaN des deux signes ; exceptions (décompteur, dont `mtdec` qui le fait passer sous zéro, sc, trap, rfi, interdite, privilégiée, virgule indisponible, externe) ; BAT, table des pages, cache verrouillé, base de temps ; un programme C compilé par Zig | **37 essais bons, 0 faux** (82 884 cas, 1,6 s) ; fres/ps_res/frsqrte/ps_rsqrte : 2 400 cas, plus grand écart relatif 8,4·10⁻⁸ pour 1/4096 permis ; **RÉUSSI** |
| `essai_appareils.py` | PI et ses masques, VI (temps, interruptions à la bonne demi-ligne, image YUV → couleurs au point près), DSP (ROM, tâche, démarrage du système), ARAM, son (AI DMA, 440 Hz), AI, DI, SI, EXI, GX (comptes exacts, sommets, listes, jetons, fin de dessin, copie vers le XFB), ARAM au-delà de 16 Mo (la sonde d'`ARInit`), deux FIFO graphiques, le tour des FIFO (fin = base + taille - 4), l'interruption de la VI prise par le processeur | **266 vérifications bonnes, 0 fausse** (0,5 s) ; **RÉUSSI** |
| `essai_demarrage.py` | Un disque d'essai démarré par son apploader (mémoire basse octet par octet, processeur, table des fichiers, `bi2.bin` entier), la VI laissée comme par l'IPL, régions et modes d'image (la VI dans chaque mode), 11 refus de disque, 33 vérifications d'apploaders à nous (lectures refusées, boucle sans fin arrêtée, le budget de tout le démarrage : 500 millions de cycles en 1,6 s, 96 Mo lus, le rappel de l'hôte compté, fautes), 24 essais de `.dol`, `gc_boot_call` seul | **107 essais bons** ; **RÉUSSI** |
| `essai_banc.py --simulateur` | a) l'assembleur contre celui de LLVM ; b) les instructions du Gekko d'après leurs champs ; c) l'aller-retour du désassembleur ; d) les constructeurs `.dol` et disque ; e) la démonstration (`DEMO.DOL`) sur le banc ; f) la même sur un disque ; g) GC.XOA dans le simulateur | a) 1 581 mots sur 1 581 égaux à LLVM (799 mnémoniques ; 118 inconnues de LLVM dites) ; c) 1 913 + 76 087 instructions redonnées ; e) et f) 119 demi-images, 8 barres à 2 près, le carré qui suit le manche, 440,0 Hz ; **RÉUSSI** |
| `essai_dol.py` | La mire (`programmes/mire.c`) compilée par Zig avec `-target powerpc-freestanding-eabi -mcpu=750`, un `.dol` de 3 sections et une BSS : chargement, BSS vidée, base de temps à la date ; 60 demi-images : le programme règle la VI (NTSC 480i), dessine sa mire dans son XFB, compte les demi-images par l'interruption de la VI ; l'image du PC (`build/gc-xfb.png`) comparée point par point à la mire attendue (BT.601 calculée en Python) | **24 vérifications bonnes** : barres et rampe à 1 près, damier, lignes d'un point et compteur exacts, 0 point à plus de 1 sur 307 200, barre = 4 × 59 demi-images comptées ; **RÉUSSI** |
| `essai_disque.py` | Une image de disque faite ici (en-tête au code GZZE à nous, notre apploader, le `.dol` de la mire, une table des fichiers et MIRE.BIN, une image 128 × 96 en YUV) démarrée sans IPL ; le programme trouve MIRE.BIN dans la table des fichiers, le lit par le lecteur (DI, DMA de 24 576 octets) et le dessine ; l'image (`build/gc-disque.png`) vérifiée ; le même disque sans le fichier ; un disque au mot magique faux | **29 vérifications bonnes** : 10 appels de l'apploader, 6 lectures (3 009 octets), table des fichiers à 0x817FDFC0 sous `bi2.bin`, CRC-32 du fichier lu par le programme égal, 1 lecture du DI sans erreur, toute l'image à 1 près ; disque sans fichier : bloc bleu ; mot magique faux : refusé (code 2) ; **RÉUSSI** |
| `essai_vitesse.py` | Quatre longs programmes vérifiés puis chronométrés (voir plus bas) | **RÉUSSI** |
| `construire.py --simulateur` | GC.XOA construit par le kit, puis lancé dans son simulateur avec `DEMO.DOL`, `build/gc-mire.dol` et `build/gc-disque.iso` | **17 vérifications bonnes** : 0 avertissement, 205 Kio sur 4 Mio, aucune aide de bibliothèque ; démonstration : 8 barres, 440 Hz donnés à `sound_pcm` ; mire et disque : **tout l'écran égal à la mire attendue à 1 près** ; journal juste (majuscules, 100 signes au plus) ; **RÉUSSI** |

Chaque partie garde aussi son banc privé (`essai_gekko.py seul` : 38 essais
bons ; `essai_appareils.py --prive` : 263 ; `essai_demarrage.py --seul` et
`--seul --mini` : 101 chacun, la VI n'y existant pas ; `banc/essai_seul.py`) :
tous bons le 19 décembre, après la relecture.

Les fichiers que laissent les essais dans `build/` : `gc-xfb.png`,
`gc-disque.png`, `gc-mire.dol`, `gc-disque.iso`, `DEMO.DOL`, `demo.png`,
`demo.wav`, les captures du simulateur (`simulateur_*.png`).

## La vitesse : mesurée sur le PC, estimée pour la console

`essai_vitesse.py`, chaque programme d'abord vérifié (ses résultats
recalculés en Python), puis chronométré. Huit passages le 19 décembre, après
la relecture (un passage, à 267 et 247 M/s pour les lignes 1 et 4, bien plus
lent que les sept autres, est mis à part) :

| Programme | Ce PC | Console estimée (PC / 17) | Part d'un Gekko à 486 MHz |
|---|---|---|---|
| 1. boucle d'entiers (chargement, addition, rotation, ou exclusif, rangement, comparaison, branchements), 154 millions d'instructions | 355 à 397 M instr/s | 21 à 23 M/s | 4,3 à 4,8 % |
| 2. virgule flottante et paires (psq_l, ps_madd, ps_add, ps_mul, lfs, fmadds, fadd, psq_st, stfs), 133 millions | 170 à 177 M/s | 10 M/s | 2,1 % |
| 3. programme C compilé par Zig (CRC-32, produits de matrices, nombres simples, tri), 143 millions | 311 à 366 M/s | 18 à 22 M/s | 3,8 à 4,4 % |
| 4. la boucle 1 sur toute la machine (`gc_run_frame`, la VI qui interrompt deux fois par trame) | 362 à 393 M/s | 21 à 23 M/s | 4,4 à 4,8 % |

Ce que cela veut dire : la machine compte une instruction par cycle, donc la
vitesse réelle demande 486 millions d'instructions par seconde (le vrai
Gekko en fait jusqu'à deux par cycle). Sur la console, **une demi-image d'un
jeu qui occupe tout le processeur prendrait environ 0,35 à 0,4 s (0,8 s en
virgule flottante)** : 2 à 3 images par seconde au lieu de 60. Les programmes
qui attendent l'écran (`b .`, comme notre démonstration et la mire) vont à la
vitesse réelle. Les appareils coûtent 9,2 µs par demi-image sur le PC (environ
0,16 ms estimées sur la console). Les opérations fusionnées en simple restent
dans les registres flottants sur leur chemin rapide (le processeur de la
console attend longtemps quand il relit en entier ce qu'il vient de ranger en
double) : le PC ne peut pas mesurer ce que cela coûterait autrement. L'estimation /17 vient de PS1.XOA (258 M/s
sur le PC, environ 15 sur la console) : **rien n'a été mesuré sur la
console** ; GC.XOA écrit sa vraie vitesse au journal toutes les 5 s.

## Le programme pour la console (`port/GC`)

`python essais/construire.py` refait `port/GC/sources.txt` d'après les
fichiers de `src/`, puis construit `GC.XOA` avec `sdk/xoa.py` (depuis
`port/` : `python ../../../sdk/xoa.py build GC`, jamais
`-g`) et `build/DEMO.DOL` ; avec `--simulateur`, il l'essaie dans le
simulateur du kit.

- `port/build/GC.XOA` : **102 832 octets**, SHA-256
  `4c588ebdb696ae5de0f4d2e3b9253db224dde59eab0331511c705158bd2a81d4`
  (CRC-32 D805B7E1) ; services version 19 (XenonOS V1.82.7 ou plus récent),
  sans droits, 3 tâches demandées, 205 Kio sur 4 032 (pile de 64 Kio en plus).
- Il prend le document que XenonOS lui donne (une image de disque
  `.iso`/`.gcm`, ou un `.dol`) ; sans document, il démarre `DEMO.DOL` posé à
  côté de lui. Il prend 24 + 16 Mo (MEM1, ARAM) et deux images de 1,7 Mo par
  `memory_take`. L'image passe par la puce (`film_show`, en 4:3 aussi haute
  que l'écran), le son par `sound_pcm`, la manette de la console devient celle
  de la GameCube (A, B, X, Y, START, la croix, RB = Z, LT et RT = L et R,
  les deux sticks ; joueurs 2 à 4 sur leurs manettes) ; BACK + LB + RB puis A
  pour quitter. Pendant le démarrage d'un disque, il appelle le service de la
  manette toutes les 40 ms : la console reste éveillée et la sortie de secours
  du noyau (BACK + START + LB + RB) marche.
- Son journal (simulateur, la mire) :

```
GC - EMULATEUR GAMECUBE, ETAPE 1 : PROCESSEUR INTERPRETE, SANS DESSIN GX
GC : PROGRAMME .DOL DE 2944 OCTETS, 3 SECTIONS, 2688 OCTETS CHARGES, ENTREE 80003100
GC /100 MS : IMAGE EN TUILES PAR CE FIL SEUL 49, PAR 4 FILS 1474 : CE FIL SEUL GARDE
GC 5S : 294 IMAGES, VITESSE 97 %, 9 M INSTR/S, SAUTE 98 %, GX 0, DISQUE 0 KO
GC /100 MS : CALCUL 53 MAX 399, PROC 52, PUCES 0, MONTRER 246, SON 0
```

  et pour le disque : `GC : DISQUE DE 0 MO, REGION 1, IMAGE NTSC, CHARGEUR
  992 OCTETS, 6 LECTURES` puis `GC : ENTREE DU JEU 80003100, 10 APPELS DU
  CHARGEUR, 2 KO LUS, IDENTITE DU DISQUE C0077A52`. Les chiffres de vitesse
  du simulateur sont ceux du PC, pas de la console.

### Sur la console (19 décembre 2026)

Copié avec XenonOS V1.84.0 dans `APP\Emulator\Gamecube`, avec `DEMO.DOL` ;
depuis cette version, l'onglet Jeux donne à GC.XOA les jeux du dossier
`GAMECUBE` de la clé (`.iso`, `.gcm`, `.dol` ; un `.rvz` est refusé avec son
message). Lancé directement, sans document, il a démarré `DEMO.DOL` :

- la démonstration tourne juste : 278 images montrées dans les 5 premières
  secondes (92 % de la vitesse, la mesure des deux façons de faire l'image
  comprise), 99 % des cycles sautés par l'attente ;
- l'image (640 × 480, YUV en couleurs, en tuiles) prend **11,5 ms par ce fil
  seul, 5,2 ms avec trois fils d'aide** : les fils sont gardés (le simulateur
  choisissait l'inverse, ses fils attendant par Sleep) ; avec l'envoi à la puce,
  6,5 ms par image ;
- la vitesse de l'interpréteur n'est **pas encore mesurée** : la démonstration
  ne calcule presque rien. La mire (`MIRE.DOL`) et le disque d'essai
  (`DISQUE-ESSAI.ISO`), posés dans le dossier GameCube de la clé, restent à
  lancer depuis Jeux.

## Ce qui manque encore

- **La vitesse du processeur sur la console** n'est pas encore mesurée : elle
  reste une estimation (PC / 17).
- Le **dessin** : GX est reçu et compté, rien n'est dessiné (une copie vers le
  XFB le remplit de la couleur d'effacement). Un jeu montrera donc un écran
  uni.
- Le **son des jeux** : le DSP répond à la poignée de main de sa ROM et au
  démarrage d'une tâche, mais ses microcodes (« AX » et les autres) ne
  reçoivent pas de réponse : un jeu restera muet, et certains attendront
  peut-être le DSP pour toujours. Le son lu sur le disque (AIS) non plus.
- Les **cartes mémoire** (les fentes sont vides), la **police de l'IPL** (sous
  0x200000 dans la ROM : certains jeux écrivent avec elle), le modem,
  l'adaptateur réseau, les manettes à vibreur.
- Les **formats de disque** compressés (`.ciso`, `.gcz`, `.rvz`, `.wia`) :
  seuls `.iso`/`.gcm` sont lus. Depuis le 19 décembre 2026, GC.XOA reconnaît
  ces images à leurs premiers octets et le dit (« GC : LES IMAGES
  COMPRESSEES (.RVZ, .WIA, .GCZ, .CISO) NE SE LISENT PAS ENCORE : »), au
  lieu de « ni un disque ni un .dol » ; `essais/construire.py --simulateur`
  l'essaie (partie d, une image `.rvz` et une `.gcz` faites ici).
- Le processeur, approché sur quelques points : les bits FPRF, FR, FI, OX,
  UX, XX du FPSCR ne sont pas tenus par les calculs ; `fres` et `frsqrte`
  sont plus exacts que la vraie puce (dans la précision promise) ; l'arrondi à
  25 bits du multiplicande des calculs simples n'est pas fait ; le mode
  d'arrondi n'est suivi que par `fctiw` ; les exceptions de virgule flottante
  autorisées par le FPSCR ne sont jamais levées, ni l'exception
  d'alignement ; les caches ne sont pas modélisés ; une instruction = un
  cycle. Le mode non IEEE (FPSCR[NI]) juge « dénormal » d'après la précision
  de l'instruction : le 750 garde pour chaque registre s'il tient une simple ou
  un double, pas nous. Vus dans le manuel du 750CL en relisant, pas encore
  faits : `stfs` d'une dénormale de double y range 0 (tableau 2-44 ; ici ses
  bits), et `psq_st` en type flottant d'une dénormale y range 0,0 (p. 109 ;
  ici la dénormale).
- Le démarrage : les rapports de l'apploader sont recopiés sans remplacer
  `%s`, `%d` ; la console est « retail » (3 à 0x8000002C) ; un apploader qui
  écrirait lui-même dans les vecteurs d'exception perdrait ce qu'il y a mis ;
  HTR1, BBOI et BBEI de la VI (qui ne règlent que le vrai signal) restent à 0.
- **L'heure** : la date donnée à la machine (l'horloge de l'EXI, la base de
  temps que lit `OSGetTime`) est l'heure universelle, car aucun service du
  noyau ne donne le fuseau aux programmes ; l'horloge d'une GameCube tient
  l'heure locale : en France, un jeu qui montre l'heure ou suit le jour et la
  nuit a 1 h de retard l'hiver, 2 h l'été. À corriger quand un service la
  donnera (**un changement du noyau, à faire seulement sur sa décision**).
- La **vitesse** : 4 à 5 % d'une GameCube environ (estimé) ; le remède est le
  traducteur (étape suivante).

## Les étapes suivantes, dans l'ordre

1. **La vraie vitesse sur la console** : la mire puis le disque d'essai, lancés
   depuis Jeux ; le journal donnera la vitesse de l'interpréteur, qui remplacera
   l'estimation /17 (le montrer, lui, est mesuré : 6,5 ms par image).
2. **Le traducteur PowerPC → PowerPC** (la vitesse). La console est aussi un
   PowerPC, poids fort d'abord : la plupart des instructions du Gekko se
   traduisent presque une pour une. Restent les accès mémoire (la table des
   BAT, ou un accès direct à MEM1), le compte des cycles, les paires (le
   Xenon n'en a pas : deux nombres simples, ou ses vecteurs), les chargements
   quantifiés, et le code réécrit (`icbi` est déjà compté dans
   `g->cpu.own[0]`). Rien n'est promis avant d'être mesuré : le processeur de
   la GameCube est environ cinq fois plus rapide que celui de la Nintendo 64,
   dont le traducteur atteignait la vitesse réelle sur la console.
3. **Le dessin GX.** Les commandes déjà reçues et rangées, dessinées par la
   puce de la console par les services `chip_*` du noyau (comme N64.XOA : des
   shaders vérifiés par le noyau, l'EFB dans la mémoire de la puce, les copies
   vers le XFB et les textures), ou par le processeur sur les fils d'aide
   (plus simple, bien plus lent).
4. **Le DSP par émulation de haut niveau** de ses microcodes communs (repérés
   par la somme du code chargé, déjà gardée) : « AX » (la plupart des jeux),
   celui des jeux de Nintendo, celui des cartes mémoire, celui du câble GBA ;
   le son des disques (AIS) en plus.
5. **Les formats de disque** : `.ciso` simple ; `.gcz`, `.rvz` demandent une
   décompression écrite ici ou une bibliothèque libre, à décider avec lui.
6. Les cartes mémoire (la partie gardée par `game_store`), la reprise d'une
   partie, la police de l'IPL (une police à nous dans le même format), les
   manettes à vibreur.
7. (Fait dans XenonOS V1.84.0 : la ligne GameCube de l'onglet Jeux.)

## Les quatre parties écrites en même temps (18 décembre)

| Clé | Fichiers | Ce qu'elle a livré |
|---|---|---|
| `processeur` | `src/gekko.c`, `essais/essai_gekko.py`, `essais/gekko/` | le Gekko interprété, ses essais, sa vitesse sur le PC |
| `memoire-et-appareils` | `src/mem.c`, `src/hw.c`, `src/hw_dsp.c`, `src/hw_io.c`, `src/hw_gx.c`, `src/vi.c`, `essais/essai_appareils.py`, `essais/appareils/` | le bus, le temps, tous les appareils, l'image, le son |
| `demarrage` | `src/boot.c`, `essais/essai_demarrage.py`, `essais/demarrage/` | le démarrage sans IPL d'un disque et d'un `.dol` |
| `banc-et-programme` | `essais/banc.py`, `essais/ppc.py`, `essais/construire.py`, `essais/essai_banc.py`, `essais/programmes/`, `port/GC/` | le banc (la machine en DLL), l'assembleur, les constructeurs `.dol` et disque, l'apploader et la démonstration à nous, GC.XOA |
| assemblage (19 décembre) | `essais/mire.py`, `essais/essai_dol.py`, `essais/essai_disque.py`, `essais/essai_vitesse.py`, `essais/programmes/mire.c`, `essais/programmes/vitesse.c`, et les corrections listées plus haut | la machine d'un seul tenant, prouvée sur le PC |

Règles communes, pour les prochaines parties écrites en même temps : chaque
partie n'écrit que ses fichiers ; seul l'auteur du plan modifie `gc.h` et ce
LISEZMOI ; chaque fichier de `src/` se compile avec `gc.h` seul ; une partie
qui veut essayer seule écrit un bouche-trou privé dans son dossier d'essais
(jamais dans `src/`). Aucune commande git, aucun téléchargement, aucune clé
USB ; le dépôt du noyau est lu, et seul son `sdk/xoa.py`
est lancé.
