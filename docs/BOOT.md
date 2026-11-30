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
| Fenêtre de l'image | `[0x00100000, 0x00200000)` |
| Segments | Un RX pour le code et les constantes ; un RW pour données/BSS/pile |
| Secondaires | Branche à `entry + 0x60` ; depuis M27, attente d'une porte puis une pile de 8 Kio par fil ([COEURS.md](COEURS.md)) |
| Arguments | Réserve de `+8` à `+0x5f`, actuellement ignorée |
| Pile | 16 Kio, alignée sur 16 octets, incluse dans `p_memsz` |
| Accès persistants | Aucun pilote de stockage, commande NAND/eFuse ou appel firmware |
| Vidéo | Registres GPU lus en 64 bits ; dessin en RAM après validation |

Les bits R/W/X des segments sont descriptifs : sans MMU ils ne protègent pas
effectivement la mémoire. Le choix de 1 Mio est une allocation du prototype,
pas une affirmation d'une ABI officielle à cette adresse.

Séquence : préserver r3/r4, masquer les interruptions externes, contrôler PIR,
lire les paramètres vidéo sur le thread 0 dans une structure `.data`, retour
`rfid` vers une entrée 32 bits en mode réel, remettre la BSS à zéro, créer une
pile, appeler `kernel_main`. La structure vidéo survit à la remise à zéro.
Le code conserve l'état CPU non concerné par le masque ; il ne configure pas
HRMOR, les contrôleurs ou le GPU.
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
