# Affichage

> Depuis M3, le texte est dessiné par la console décrite dans
> [EXCEPTIONS.md](EXCEPTIONS.md). Les sections « Résultat attendu » et
> « Compteur M2 » ci-dessous décrivent les anciens écrans M1 et M2 ; la
> capture des registres, la validation, la disposition des pixels et la
> publication du cache sont inchangées et toujours utilisées.

## Résultat attendu

Un fond bleu sombre avec « XENONOS », « BONJOUR ! », « NOYAU DEMARRE » et
« TEST MEMOIRE OK ». La dernière ligne devient rouge et indique ECHEC si
l'autotest échoue. Le noyau reste ensuite dans sa boucle de diagnostic.
L'image `build/apercu-simule.png` vient de l'exécution du code C sur PC,
avec conversion de l'organisation mémoire vers un PNG. Ce n'est pas une
capture de console et elle ne valide pas le contrôleur vidéo.

## Chemin matériel retenu

Le FDT de XeLL examiné ne décrit pas le framebuffer. Nous reprenons donc les
paramètres laissés par libxenon dans les registres GPU, avant de quitter le mode
réel 64 bits. Le `xenon.dts` de XeLL décrit la fenêtre PCI à `0x20080000000` ;
la fenêtre Xenos correspond à `0x200ec800000`. L'alias `0x80000200ec800000`
utilisé à l'entrée met le bit 63 pour contourner la relocation HRMOR.

Tous les accès sont des **lectures de mots 32 bits sans inversion d'octets**,
conformément à `xenos_read32` et `read32n`. La configuration du GPU n'est pas
modifiée. La capture est stockée dans `.data`, hors BSS.

| Registre, relatif à la fenêtre Xenos | Fonction |
| --- | --- |
| `0x6100`, `0x6104` | Activation et format |
| `0x6110` | Adresse de la surface principale |
| `0x6120` | Pas mémoire en pixels |
| `0x6124`, `0x6128` | Décalages de surface |
| `0x612c`, `0x6130` | Début du rectangle |
| `0x6134`, `0x6138` | Fin du rectangle |

Le pilote accepte seulement la configuration libxenon examinée : enable=1,
control=2, origine et décalages nuls, surface physique à `0x1e000000`.
Largeur 320–1920, hauteur 240–1200, pas multiple de 32, supérieur ou égal à la
largeur et au plus 2048. La hauteur est arrondie au bloc de 32 pour le calcul
de taille. L'ensemble doit rester dans la réserve RAM `[0x1e000000,0x20000000)`.
Une configuration non reconnue est refusée, sans dessin ni mode de secours
à une adresse supposée. Certains modes VGA peuvent donc être refusés.

## Pixels et cache

La surface est organisée en blocs de 32×32 avec permutation interne des bits
d'adresse. Une écriture linéaire du texte produirait une image brouillée.
Le calcul est adapté de la console libxenon avec attribution dans
[THIRD_PARTY.md](../THIRD_PARTY.md). Les couleurs sont des mots big endian
dont les octets en RAM sont B, G, R, A ; le dernier octet reste nul comme dans
la console de référence.

Après le dessin, `dcbst` parcourt toutes les lignes de cache de 128 octets
du framebuffer, puis `sync` termine les écritures. La mémoire physique est
utilisée directement ; aucun nouveau mappage MMU n'est installé.

## Compteur M2

Une cinquième ligne, « SECONDES 00000 », est redessinée à chaque seconde.
Chaque cellule de caractère est écrite en entier (fond compris) : l'ancienne
valeur est recouverte sans effacer l'écran. Le compteur revient à zéro après
99999. Le framebuffer complet est ensuite republié par `dcbst`.

Le temps vient des 32 bits bas de la base de temps du processeur, à
49 875 000 Hz selon `drivers/ppc/timebase.h` de libxenon. La logique
(`kernel/ticker.c`) est indépendante du matériel et testée sur PC, y compris
le repli de 32 bits et une lecture aberrante. Si la base de temps reste figée
pendant quatre millions de tours de boucle, la ligne devient « BOUCLES »
en orange et compte des périodes de boucle : ce n'est alors plus une durée.
Aucun registre n'est écrit et aucune interruption n'est utilisée.

## Références de code

Toutes ont été examinées au commit libxenon
`1334a0ff48c467974b84cdf5927352196cc33eab` :

- `drivers/console/console.c` : registres de géométrie, couleurs et disposition.
- `drivers/xenos/xenos.c`, `xenos.h` : initialisation et registres.
- `drivers/pci/io.h` : ordre des octets des accès GPU.
- `drivers/ppc/cache.S` : lignes de 128 octets et publication au GPU.
- `drivers/newlib/xenon_syscalls.c` : le passage ELF arrête USB/réseau,
  sans désactiver le scanout dans `shutdown_drivers`.

XeLL : `source/lv2/linux/xenon.dts` au commit
`b1bb00b51df8ec3da7aa18bafdd52b46a3306225`.

Il reste à valider sur matériel la lecture MMIO en mode réel, l'état de
translation hérité, la visibilité des écritures et l'image réellement affichée.
