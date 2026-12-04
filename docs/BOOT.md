# Contrat de démarrage expérimental M1

## Base vérifiée dans les sources

Référence : libxenon `1334a0ff48c467974b84cdf5927352196cc33eab`,
`libxenon/drivers/elf/elf.c`, `elf_run.S`,
`libxenon/startup/xenon/startup_from_xell.S`, et `include/xetypes.h`.
Ces fichiers ont été lus ; la bibliothèque n'est pas liée à XenonOS.
La version embarquée dans un futur binaire XeLL peut différer.

Le chargeur utilise un conteneur ELF32, place les segments selon `p_paddr`,
puis passe en mode réel 64 bits. Le thread principal reçoit le pointeur
physique du FDT dans r3 et l'entrée physique dans r4. Les autres threads sont
dirigés vers `e_entry + 0x60`. Pour une entrée non nulle, 12 octets d'arguments
sont copiés à `e_entry + 8`. Le noyau réserve donc explicitement ces emplacements.

## Choix propres à XenonOS

| Élément | Valeur / politique |
| --- | --- |
| Conteneur | ELF32, big endian, ET_EXEC, EM_PPC |
| Code C | ABI PowerPC 32 bits, sans FP, AltiVec, libc ou petite zone de données |
| Entrée physique et virtuelle | `0x00100000` |
| Fenêtre de l'image | `[0x00100000, 0x00400000)` depuis M60 ; `[0x00100000, 0x00200000)` avant |
| Segments | Un RX pour le code et les constantes ; un RW pour données/BSS/pile |
| Secondaires | Branche à `entry + 0x60` ; depuis M27, attente d'une porte puis une pile de 8 Kio par fil ([COEURS.md](COEURS.md)) |
| Arguments | Réserve de `+8` à `+0x5f`, actuellement ignorée |
| Pile | 16 Kio, alignée sur 16 octets, incluse dans `p_memsz` |
| Accès persistants | Aucun pilote de stockage, commande NAND/eFuse ou appel firmware |
| Vidéo | Registres GPU lus en 64 bits ; dessin en RAM après validation |

Les bits R/W/X des segments sont descriptifs : sans MMU ils ne protègent pas
effectivement la mémoire. La taille de la fenêtre (1 Mio jusqu'à M59,
3 Mio depuis M60) est un choix du projet, pas une limite de la console ni
une affirmation d'une ABI officielle à cette adresse.

### Pourquoi 3 Mio sont possibles (M60)

Lu dans `elf.c` de libxenon (`elf_runFromMemory`, `elf_prepare_run`,
`elf_prepare_run_s2`) :

1. le réseau et l'USB de XeLL sont arrêtés (`shutdown_drivers`) ;
2. le chargeur se copie à `0x07F80000`, et le fichier à `0x0DFE0000` ;
   les cinq autres fils attendent dans cette copie ;
3. l'image est préparée à partir de `0x08000000` (96 Mio au plus) ;
4. toute la mémoire de l'adresse 0 à la fin de l'image est recopiée d'un
   seul coup : c'est ainsi que XeLL lance Linux, qui commence à 0.

L'ancienne place de XeLL (il est lié à partir de 0) est donc déjà écrasée
avec un noyau de 1 Mio. Aller jusqu'à `0x00400000` ne touche ni au
chargeur, ni à l'arbre matériel (`0x05FE0000`), ni aux arguments
(`0x13FC0000`). Le XeLL de la console peut différer de cette version,
mais il charge bien cette image : démarrage confirmé avec M60
([VALIDATION.md](VALIDATION.md)).

La fin de la fenêtre est une **réserve** comprise dans l'image mais
absente du fichier : XeLL la met à zéro avec la BSS, et elle rétrécit
quand le noyau grandit. Le noyau la surveille ([MEMOIRE.md](MEMOIRE.md)).

Séquence : préserver r3/r4, masquer les interruptions externes, contrôler PIR,
lire les paramètres vidéo sur le thread 0 dans une structure `.data`, retour
`rfid` vers une entrée 32 bits en mode réel, remettre la BSS à zéro, créer une
pile, appeler `kernel_main`. La structure vidéo survit à la remise à zéro.
Le code conserve l'état CPU non concerné par le masque ; il ne configure pas
HRMOR, les contrôleurs ou le GPU. Depuis M40 il met en plus, sur chaque fil,
les deux bits « calcul à virgule » et « calcul vectoriel » de l'état du
processeur, comme `startup_from_xell.S` de libxenon ; le code C du noyau
reste compilé sans ces calculs.
Cela suppose l'état privilégié réel fourni par le chargeur étudié, dont le
mappage effectif de la RAM doit encore être vérifié sur la version retenue.

`xenonos_mailbox` enregistre le passage en C, les arguments, PIR, la partie basse
du MSR, le résultat de l'autotest, les informations vidéo et un compteur. Son adresse exacte est dans
la carte de liaison et le rapport JSON. Tous les champs sont des mots de
32 bits en ordre big endian (60 octets, version 3 : ajout de `ticks` et
`ticks_fallback` pour le compteur M2). `stage=3` indique que le
dessin et le vidage des lignes de cache sont terminés, `stage=4` que les
vecteurs d'exception sont installés, `stage=0xee` qu'une exception a arrêté
le noyau ; `stage=0xfe` indique
une configuration vidéo rejetée. Le champ `selftest_error` reste déterminant
pour le résultat du test mémoire. Aucun de ces états n'a été observé sur console.

## Limites à conserver visibles

Depuis M3 le noyau installe ses propres vecteurs d'exception en RAM
(`0x100`–`0x17ff`, voir [EXCEPTIONS.md](EXCEPTIONS.md)) ; toute exception
est fatale. Pas de récupération après faute, d'interruptions, d'allocateur,
de gestion thermique, d'UART ou de protocole réseau. Un vidage explicite des
lignes de cache couvre le framebuffer ; cela ne rend pas la boîte diagnostic
accessible depuis le PC. Jusqu'à M26 les cinq threads secondaires
ne participaient pas au noyau ; M27 les fait entrer en C pour des calculs
([COEURS.md](COEURS.md)), le noyau restant sur le thread 0. Le chargement modélisé dans les tests ne constitue
pas une émulation des six threads, des privilèges ou des périphériques.

Le pilote d'affichage hérité est décrit dans [VIDEO.md](VIDEO.md).
La suite devra confirmer l'affichage et le contrat CPU sur la console.
Une simple machine PowerPC générique dans QEMU ne valide pas le SoC Xbox 360.
