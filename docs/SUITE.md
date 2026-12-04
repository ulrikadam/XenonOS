# La suite : étude et proposition (30 novembre 2026)

> Depuis M60, la fenêtre du noyau est de 3 Mo et non plus de 1 Mo
> ([MEMOIRE.md](MEMOIRE.md)).

> Depuis cette étude : M30 (police complète, image cachée) et M31 (dessin
> réparti sur les fils) sont écrits. La bascule d'image par le registre de
> la puce graphique, elle, n'est pas faite : M30 recopie l'image cachée à
> l'écran sans toucher à la puce. M32 (lecteur de disque en lecture seule)
> est écrit aussi : voir [DISQUE.md](DISQUE.md). M34 (lanceur) est écrit,
> sans le volet système du bouton guide : voir [LANCEUR.md](LANCEUR.md).
> M35 a ajouté ce volet et le repos des fils ; M36, les CD audio et le
> disque dur en lecture seule ([DISQUE-DUR.md](DISQUE-DUR.md)).

Ce document n'est pas un jalon : rien de ce qui suit n'est écrit ni essayé.
C'est une étude des sources disponibles et une proposition d'ordre, faite à
la demande de l'auteur : partie graphique, disque dur, lecteur de disque,
interface graphique, **en restant le plus léger possible**.

Chaque affirmation porte sa source. « Lu » veut dire lu dans les sources de
libxenon rangées à côté du projet (même version que dans
[BOOT.md](BOOT.md)) ; « wiki » veut dire lu sur un site public, sans
vérification ; « à vérifier » veut dire que seul un essai sur la console
tranchera.

## Où en est le noyau

| | Aujourd'hui |
| --- | --- |
| Taille de `xenon.elf` | 240 Ko, pour une fenêtre réservée de 1 Mo |
| Code du noyau | environ 8 000 lignes de C, sans bibliothèque |
| Mémoire | aucune allocation dynamique : tout est réservé à la compilation |
| Processeur | six fils actifs, répartiteur de tâches, un programme sur un autre fil (M29, essai sur console à finir) |
| Affichage | dessin par le processeur dans la mémoire d'écran laissée par XeLL |
| Stockage | clé USB en FAT32, lecture ; une seule écriture, très encadrée |

## Ce que « léger » veut dire ici

Je propose d'en faire des règles chiffrées, pour pouvoir refuser une idée
qui les dépasse :

1. **Le noyau entier reste sous 512 Ko.** Chaque jalon annonce ce qu'il
   coûte en octets.
2. **Pas d'allocation dynamique dans le noyau.** Des réserves fixes, comme
   aujourd'hui : pas de fuite, pas de fragmentation, comportement prévisible.
3. **Pas de bibliothèque tierce liée.** On lit les sources des autres, on
   écrit le strict nécessaire.
4. **Un pilote ne fait que ce qui sert.** Exemple : lire un disque demande
   trois commandes, pas les trente que la norme propose.
5. **Tout ce qui est facultatif se retire à la compilation.**
6. **On mesure** : temps de démarrage, temps d'affichage d'une image, taille.
   Un jalon qui ralentit le démarrage doit le dire.

## 1. La partie graphique

Trois niveaux, du plus léger au plus lourd.

### 1a. Affichage sans déchirure (double tampon)

Aujourd'hui un programme dessine directement dans l'image affichée : on
voit parfois le dessin en cours. Le remède classique est de dessiner dans
une seconde image cachée, puis de dire à la console d'afficher celle-là.

- Lu (`xenos/xenos.c`) : l'adresse de l'image affichée est un registre de
  la puce graphique (`D1GRPH_PRIMARY_SURFACE_ADDRESS`), entouré de deux
  écritures de verrouillage (`D1GRPH_UPDATE`). XeLL y met `0x1e000000`.
- Coût estimé : une centaine de lignes, 3,5 Mo de mémoire pour la seconde
  image en 1280×720 (hors noyau, dans la mémoire libre).
- À vérifier : que changer ce registre seul suffit, et comment attendre la
  fin du balayage de l'écran pour changer au bon moment. Je n'ai pas encore
  trouvé le registre qui le signale.

### 1b. Dessin réparti sur les fils

Depuis M27 six fils sont disponibles. Remplir un rectangle, copier une
image, effacer l'écran se découpent naturellement en bandes : une bande par
fil. C'est le seul « accélérateur » qui ne coûte presque rien, et il est
propre à XenonOS.

- Coût estimé : deux cents lignes dans `kernel/gfx.c`, rien d'autre.
- Gain espéré : jusqu'à environ 3,5 fois sur les gros dessins (mesuré en
  M27 sur un calcul ; à vérifier sur du dessin, où la mémoire compte plus).
- Limite : inutile pour les petits dessins, où donner le travail coûte plus
  que le faire.

### 1c. La vraie accélération par la puce graphique

- Lu (`xenos/xe.c`, 2 145 lignes, plus `edram.c`, 1 472 lignes) : il faut
  une file de commandes partagée avec la puce, une longue suite de réglages
  d'initialisation, deux tables de micro-programmes à charger dans la puce
  (`ucode.c`), et des **programmes d'ombrage** compilés à l'avance par un
  outil extérieur. Sans programme d'ombrage, la puce ne dessine rien, même
  pas un rectangle.
- Coût estimé : 3 000 à 4 000 lignes à réécrire et à comprendre, des tables
  de données dont la provenance et la licence sont à éclaircir, et un outil
  de plus dans la chaîne de compilation.
- **Mon avis : pas maintenant.** C'est le chantier le plus lourd de la
  liste, à l'opposé de « léger », et rien de ce qui est prévu ensuite (une
  interface, un explorateur, une visionneuse) n'en a besoin. À reconsidérer
  le jour où l'on voudra de la 3D ou de la vidéo.

## 2. Le lecteur de disque (DVD)

- Lu (`diskio/ata.c`) : le lecteur est un appareil ATAPI ordinaire, à
  l'adresse `0xea001200`. On lui envoie des commandes de 12 octets ; lire
  un secteur de 2 048 octets est la commande standard `READ`. XeLL démarre
  depuis un CD de cette façon, sans aucune clé.
- Format des disques : ISO 9660, une norme publique, simple en lecture.
- **C'est le stockage le plus sûr à ajouter : un disque gravé ne peut pas
  être modifié.** Aucune règle de sûreté du projet n'est touchée.
- Coût estimé : 300 lignes pour ATA/ATAPI en lecture seule, 300 pour
  ISO 9660, puis le branchement dans l'explorateur de fichiers existant.
- Ce que je propose d'exclure :
  - **les disques de jeux Xbox 360** : le lecteur ne les ouvre qu'après un
    échange fondé sur la clé du lecteur, un secret de la console que les
    règles du projet interdisent de manipuler ;
  - **la commande qui écrit une clé dans le lecteur** (lu : elle existe dans
    libxenon) : c'est une modification durable d'un appareil, donc interdite.
- À vérifier : que le lecteur de ta console lit bien un CD ou DVD de
  données ordinaire sans cet échange ; comment ouvrir le tiroir (bouton du
  lecteur, sinon un message au contrôleur d'alimentation à identifier).

## 3. Le disque dur interne

- Lu : c'est un disque SATA ordinaire, à l'adresse `0xea001300`, piloté par
  le même code que le lecteur DVD (commandes `IDENTIFY` et `READ`).
- Wiki ([free60](https://free60.org/System-Software/Systems/FATX/),
  [xboxdevwiki](https://xboxdevwiki.net/FATX)) : pas de table de partitions
  sur un disque du commerce ; les zones sont à des positions fixes (cache
  système à `0x80000`, données à `0x130eb0000`), dans un format propre à la
  Xbox appelé FATX ou XTAF, cousin de la FAT, avec les nombres rangés à
  l'envers d'un PC. **Ces positions ont changé selon les versions du
  système** : à vérifier sur ton disque, en lisant les quatre lettres
  d'en-tête avant de croire quoi que ce soit.
- Coût estimé : le pilote est déjà payé par le DVD ; 400 lignes pour lire
  FATX.

**Ce point demande ta décision.** La règle actuelle du projet est : « le
disque dur interne n'est pas touché ». Ce disque contient ton profil, tes
sauvegardes et tes jeux. Je propose, si tu le veux :

1. **lecture seule, et garantie par construction** : le noyau ne contient
   tout simplement pas la commande d'écriture ATA, comme il ne contient pas
   de code d'écriture de la NAND. Un bogue ne peut alors rien abîmer ;
2. l'écriture, bien plus tard et seulement si tu la demandes, limitée à un
   dossier propre à XenonOS.

Sans disque dur dans ta console, ce chapitre tombe : je ne sais pas si la
tienne en a un.

## 4. L'interface graphique

Le plus léger qui reste agréable, à mon avis : **pas de fenêtres**. Une
console de salon se pilote à la manette, un programme à la fois en plein
écran. Je propose :

- **un lanceur** à la place du menu texte : une grille de grandes cases
  (programmes, fichiers, réglages, wifi), une icône par case, la croix pour
  bouger, A pour ouvrir ;
- **une barre d'état** : heure de fonctionnement, wifi, températures, charge
  des six fils ;
- **un volet système** par-dessus le programme en cours, appelé par le
  bouton guide : arrêter le programme, voir l'état, éteindre. Il remplace la
  combinaison de quatre boutons ;
- **une vraie police** : aujourd'hui les lettres sont toutes majuscules, 6×9
  points, sans accents. Une police complète (minuscules, accents, chiffres,
  signes) coûte environ 2 Ko de données. C'est le changement le plus
  visible pour le moins cher.

Coût estimé : 800 à 1 000 lignes, par-dessus le dessin existant. Les
programmes gardent leur interface actuelle ; quelques services s'ajoutent à
la fin (la liste n'est jamais modifiée, seulement prolongée).

Ce que je propose de ne pas faire : fenêtres superposées, souris, thèmes.
Tout cela coûte cher et n'apporte rien à la manette.

## 5. Ce qui manque en dessous

Trois choses reviendront quoi qu'on choisisse :

- **Les interruptions et une minuterie.** Sans elles le noyau ne peut pas
  arrêter de force un programme bloqué, ni en faire tourner plusieurs
  équitablement. C'est la troisième marche annoncée pour le multi-cœur.
- **Un clavier USB** (lu : le mode simple des claviers est décrit dans
  `usb/usbhid.c`). Environ 200 lignes. Taper un mot de passe wifi à la
  manette est pénible.
- **Du son échantillonné** (jouer un fichier WAV) au lieu des seules notes
  carrées. Le pilote audio existe déjà ; il manque la lecture du fichier.

## Ordre proposé

| Jalon | Contenu | Poids estimé | Risque |
| --- | --- | --- | --- |
| — | Finir l'essai M29 sur la console | 0 | faible |
| M30 | Police complète ; affichage sans déchirure | +6 Ko | faible, sauf le registre à vérifier |
| M31 | Dessin réparti sur les fils, avec mesures | +2 Ko | faible |
| M32 | Lecteur DVD en lecture seule (ATAPI + ISO 9660) dans l'explorateur | +8 Ko | moyen : matériel jamais touché |
| M33 | Disque dur en lecture seule (FATX), **si tu le décides** | +5 Ko | moyen ; aucun risque pour les données si l'écriture est absente du code |
| M34 | Lanceur graphique, barre d'état, volet système | +15 Ko | faible |
| M35 | Interruptions, minuterie, arrêt forcé d'un programme | +4 Ko | élevé : touche au cœur du noyau |
| plus tard | Plusieurs programmes ; clavier USB ; son WAV ; accélération par la puce graphique | | |

Total estimé jusqu'à M35 : environ 280 Ko, largement sous la limite de
512 Ko. Ces chiffres sont des estimations faites sans écrire le code.

Pourquoi cet ordre : d'abord ce qui se voit tout de suite et coûte peu
(M30, M31) ; ensuite le stockage le plus sûr (M32) avant celui qui demande
une décision (M33) ; l'interface (M34) arrive quand il y a quelque chose à
montrer dedans ; les interruptions (M35) en dernier, parce que c'est le
changement le plus risqué et que tout le reste marche sans.

## Ce que je ne sais pas

- Si changer le registre d'adresse de l'image suffit, et comment se caler
  sur le balayage de l'écran.
- Si le lecteur de ta console lit un disque de données sans échange de clé.
- Où sont réellement les zones de ton disque dur, s'il y en a un.
- Ce que coûte une demande d'un programme au noyau depuis M29 : si le jeu
  d'exemple est devenu plus lent, il faudra regrouper les demandes de
  dessin avant d'aller plus loin sur le graphique.

## Les décisions qui te reviennent

1. Le disque dur interne : y toucher en lecture seule, ou le laisser ?
   Ta console en a-t-elle un ?
2. L'interface : un lanceur plein écran à la manette te convient-il, ou
   veux-tu des fenêtres ?
3. L'accélération par la puce graphique : d'accord pour la remettre à plus
   tard ?
4. La limite de 512 Ko pour le noyau : est-ce le bon ordre de grandeur de
   « léger » pour toi ?

## Sources

- libxenon, lu en local : `drivers/xenos/xenos.c`, `xe.c`, `edram.c`,
  `ucode.c` ; `drivers/diskio/ata.c`, `ata.h` ; `drivers/iso9660/` ;
  `drivers/usb/usbhid.c`.
- [FATX, wiki free60](https://free60.org/System-Software/Systems/FATX/) ;
  [disque dur, wiki free60](https://free60.org/Hardware/Console/HDD/) ;
  [FATX, xboxdevwiki](https://xboxdevwiki.net/FATX) ;
  [lecture de FATX, notes d'aerosoul94](https://aerosoul94.github.io/blog/2020/02/25/fatx-reading-and-recovery.html).
- [Puce graphique Xenos, wiki free60](https://free60.org/Hardware/Console/Xenos_(GPU)).
