# USB : détection des appareils (M4)

## Objectif

Lire la manette. La manette filaire (`045e:028e`) et le module radio interne
des manettes sans fil (`045e:0291`) sont des appareils USB « pleine vitesse »
selon `drivers/usb/usbdevs.c` de libxenon : ils passent par les contrôleurs
OHCI. M4 est la première étape : faire fonctionner ces contrôleurs et voir les
appareils branchés. **M4 n'échange encore aucune donnée avec les appareils** ;
il ne lit donc pas encore les boutons.

## Matériel, d'après libxenon `1334a0ff…`

| Contrôleur | Adresse bus | Source |
| --- | --- | --- |
| OHCI 0 | `0xea002000` | `drivers/usb/usbmain.c` |
| EHCI 0 | `0xea003000` | `drivers/usb/tinyehci/tinyehci.c` |
| OHCI 1 | `0xea004000` | `usbmain.c` |
| EHCI 1 | `0xea005000` | `tinyehci.c` |

Ces adresses s'ajoutent au préfixe physique `0x200_0000_0000`, comme les
registres vidéo. Les registres sont petit-boutistes (`read32`/`write32` de
`drivers/pci/io.h` inversent les octets). Avant de lancer un ELF, XeLL arrête
les quatre contrôleurs (`usb_shutdown`) mais laisse les ports attribués à
EHCI ; la mémoire des appareils est adressée par son adresse physique.

## Accès aux registres

Le C s'exécute en mode réel 32 bits et ne peut pas former une adresse de
64 bits. `arch/powerpc/mmio.S` passe donc brièvement en mode 64 bits pour
chaque accès (`mtmsrd`), utilise l'adresse `0x8000020000000000 | adresse`,
puis rétablit l'état précédent. Les interruptions restent masquées.

## Les trois étapes affichées à l'écran

1. **Lecture seule.** Pour chaque contrôleur : contrôle de son identité
   (révision OHCI 1.0/1.1, bloc EHCI 1.0), puis affichage de ses registres
   d'état et de l'état brut de chaque port. Un contrôleur non reconnu est
   signalé « ABSENT » et **n'est jamais écrit**.
2. **Démarrage.** Remise à zéro des EHCI : leurs ports reviennent aux OHCI.
   Remise à zéro des OHCI, puis état « opérationnel » **avec toutes les listes
   de transfert désactivées** et toutes les interruptions désactivées, et mise
   sous tension des ports. Le contrôleur n'écrit alors en mémoire que son
   numéro de trame, dans un bloc de 256 octets réservé du noyau. Le noyau
   vérifie que le compteur de trames avance.
3. **Surveillance.** Vingt fois par seconde, lecture de l'état des ports ;
   une ligne s'affiche quand un appareil est branché ou débranché, avec sa
   vitesse. Seuls les indicateurs de changement sont acquittés.

Chaque étape est publiée à l'écran avant de commencer la suivante : si le
noyau s'arrête, la dernière ligne visible indique où. Une faute du processeur
affiche le rapport d'exception de M3.

Seuls des registres volatils sont écrits : tout est effacé à l'extinction.
Aucun accès au stockage, à la NAND ou aux fusibles.

## M5 : identification et lecture de la manette

M4 a été confirmé sur la console (voir VALIDATION.md). M5 dialogue avec les
appareils, toujours sans interruption : le noyau interroge.

**Mémoire partagée.** Tout ce qu'un contrôleur lit ou écrit se trouve dans
`xo_usb_pool` (1024 octets par contrôleur) : table HCCA, descripteurs de
point d'accès (ED) et de transfert (TD), tampons. Chaque ligne de cache de
128 octets n'a qu'un seul écrivain à un instant donné, et `xo_dma_sync`
(`dcbf`) est appelé après chaque écriture du noyau et avant chaque lecture :
le processeur ne garde jamais de copie périmée. Les structures sont écrites
octet par octet en petit-boutiste.

**Identification.** À chaque branchement : remise à zéro du port, lecture
des 8 premiers octets du descripteur, attribution d'une adresse, lecture du
descripteur complet (ligne « IDENTITE vendeur:produit CLASSE ») puis de la
configuration. Les transferts de contrôle passent par la liste de contrôle,
activée seulement le temps d'un transfert, avec un délai maximal d'une
seconde. Un échec affiche une ligne « ECHEC étape : code » (`00000001` =
pas de réponse à temps, `00000104` = refus, `00000105` = appareil muet).

**Manette.** Si la configuration contient une interface de manette Xbox 360
(classe FF, sous-classe 5D, protocole 01 filaire ou 81 récepteur sans fil),
l'appareil est activé et son premier point d'entrée d'interruption est placé
dans la liste périodique. Le noyau relève les paquets toutes les
millisecondes ; les quatre premiers sont affichés en hexadécimal
(« PAQUET »), puis une ligne « MANETTE : … » à chaque changement de boutons.
Gâchettes et sticks sont sur la ligne d'état. Une seule manette est suivie,
la première trouvée ; pour le récepteur sans fil, la première des quatre
places.

En M5, le noyau n'envoyait rien à la manette : pas de voyants ni de
vibrations. Depuis la V1.14.0, chaque manette allume le voyant de son joueur
(voir plus bas) ; depuis la V1.85.0, ses moteurs vibrent à la demande d'un
programme (dernière section).

## État : la manette sans fil fonctionne avec M5.1

Confirmé par photo le 29 novembre 2026 (voir VALIDATION.md). La cause exacte
de l'échec de M5 reste inconnue : M5.1 réécrit les registres de cadence après
le démarrage du contrôleur et peut activer l'accès mémoire PCI après un échec ;
l'une de ces deux mesures a suffi, sans qu'on sache laquelle.

## M5.1 : diagnostic

Sur la console, M5 a échoué : chaque appareil donne
`ECHEC DESCRIPTEUR : 00000001` (voir VALIDATION.md). M5.1 affiche donc, une
seule fois, après le premier échec :

```text
  CTL … CMD … INT …            registres HcControl, HcCommandStatus, HcInterruptStatus
  TRAME … HCCA … FAIT … COUR … trame (registre), trame (mémoire), HcDoneHead, HcControlCurrentED
  ED adresse : mots 0, 1, 2    point d'accès de contrôle (drapeaux, queue, tête)
  TD … … …                     premier mot des transferts SETUP, données, état
  CBP … TETE … FI …            pointeur de données, HccaDoneHead, HcFmInterval
```

Lecture : un premier chiffre `F` dans un mot TD signifie que le contrôleur
n'a pas touché ce transfert ; `0`, qu'il a réussi. `HCCA` doit suivre `TRAME`
si le contrôleur écrit en mémoire. `INT` avec le bit 4 (`10`) signale une
erreur irrécupérable du contrôleur. Quinze secondes après, la ligne
`PCI OHCIn ID … CMD …` donne le registre de commande PCI (bit 2 = accès
mémoire autorisé).

## M16 : voie de commande du module wifi

Pour l'étude du wifi ([WIFI.md](WIFI.md)), le pilote sait ouvrir une seconde
voie « en bloc », en plus de celle de la clé :

- La fonction de transfert en bloc ne dépend plus de la clé : elle reçoit le
  contrôleur, l'emplacement de la voie dans la réserve et ses compteurs.
- Réserve de mémoire, par contrôleur : `1792` les deux descripteurs de voie
  du module et leurs quatre descripteurs de transfert ; `1920` le message
  envoyé (64 octets) et la réponse (64 octets).
- La voie n'est ouverte qu'à la demande (entrée de menu). Si la clé est sur
  le même contrôleur, la voie du module est ajoutée **après** celles de la
  clé dans la liste, sans arrêter la liste ; sinon la liste est démarrée pour
  elle seule.
- Quand la clé est branchée ou débranchée, la liste est reconstruite et la
  voie du module est refermée ; elle est rouverte à la demande suivante
  (nouvelle activation du module, qui remet ses compteurs à zéro). Après un
  refus du module, même chose.
- Une lecture sans réponse est abandonnée proprement après deux secondes,
  comme pour la clé.

Depuis M18 un message peut dépasser 64 octets. À l'envoi, il est découpé en
paquets de 64 octets, un transfert par paquet, et se termine toujours par un
paquet incomplet (vide si sa longueur est un multiple de 64, comme le fait
Linux). À la réception, le pilote ne lit qu'un paquet à la fois ; c'est
`kernel/wifiscan.c` qui recolle les paquets, en s'appuyant sur la longueur
que la réponse annonce et en refusant toute réponse qui se contredit.

Depuis M21 la réserve de mémoire USB fait 4096 octets par contrôleur (au
lieu de 2048), pour loger la **voie de données** du module (voie n° 2, en
bloc dans les deux sens) : `2048` ses descripteurs, `2176` un paquet envoyé
et un paquet reçu. Elle est ouverte en même temps que la voie de commande,
à sa suite dans la liste du contrôleur, si le module la propose ; les trames
y passent par paquets de 64 octets, comme les commandes.

Le module n'est reconnu que par son identifiant `045E:0765` **et** par la
présence, dans une interface `FF/FF/FF`, de la voie n° 1 en bloc dans les
deux sens (paquets de 64 octets au plus). Un appareil qui ne remplit pas ces
conditions ne reçoit rien.

## Ce qui reste

- Manette sans fil : envoyer les commandes de voyants et d'interrogation
  si les rapports n'arrivent pas spontanément.
- Plusieurs manettes, concentrateurs USB, appareils basse vitesse non essayés.
- Se servir de la manette : menu, extinction, retour au chargeur.

## Limites

- Non exécuté sur console au moment de la rédaction. Les tests PC utilisent
  un simulateur écrit d'après les spécifications OHCI et EHCI : ils vérifient
  la logique et l'ordre des écritures, pas le matériel réel.
- Le nombre de ports, leur correspondance avec les prises de la console et le
  port du module radio interne ne sont pas connus : l'écran les montrera.
- Une clé USB apparaîtra ici comme un appareil « pleine vitesse », car les
  ports sont rendus aux OHCI ; le noyau ne lit pas son contenu.

## La clé à haute vitesse (M43, à l'essai)

Chaque contrôleur USB de la console est double : une moitié ordinaire
(« OHCI », 12 Mbit/s), que le noyau utilise depuis M4 pour tout, et une
moitié rapide (« EHCI », 480 Mbit/s), que le noyau remettait à zéro au
démarrage pour que toutes les prises aillent à la moitié ordinaire. C'est
ce qui bornait la clé à environ 1 Mo par seconde.

M43 ajoute un pilote pour la moitié rapide (`kernel/ehci.c`), **utilisé
pour une seule chose, la clé, et seulement sur demande** : page
« Matériel », START. Au démarrage rien ne change.

### Ce que fait le passage (`xo_usb_storage_fast`, `kernel/usb.c`)

1. Le contrôleur rapide est regardé sans rien écrire : s'il n'est pas à
   l'arrêt et remis à zéro, comme le noyau le laisse au démarrage, rien
   n'est tenté et la clé reste où elle est.
2. La clé est lâchée par le contrôleur ordinaire, puis le contrôleur
   rapide est démarré dans l'ordre qu'utilise libxenon. Il prend alors
   **toutes** les prises de sa paire.
3. Chaque prise est remise à zéro (60 ms, puis 50 ms de repos, quatre
   essais, comme libxenon) : un appareil à haute vitesse en sort
   « activé », les autres non. Toute prise sans appareil rapide est
   rendue aussitôt au contrôleur ordinaire, qui retrouve son appareil
   comme s'il venait d'être branché.
4. L'appareil rapide est interrogé : s'il n'est pas une clé (ou si c'est
   une seconde clé), sa prise est rendue aussi.
5. La clé reçoit une adresse et sa configuration, puis les mêmes
   commandes SCSI qu'avant passent par le contrôleur rapide, avec des
   paquets de 512 octets au lieu de 64.

**À la moindre difficulté** (contrôleur qui ne démarre pas, prise qui ne
s'active pas, clé qui refuse, clé qui se tait), le contrôleur rapide est
remis à zéro : toutes ses prises reviennent au contrôleur ordinaire, qui
retrouve la clé à vitesse normale. Débrancher la clé fait de même.

### La clé partage son contrôleur avec la manette et le wifi (M43B)

Prendre un contrôleur débranche un instant tout ce qui s'y trouve. Or,
sur la console de l'utilisateur :

- les deux prises **avant** sont sur le second contrôleur, avec le module
  wifi et le récepteur des manettes, tous deux internes ;
- les trois prises **arrière** sont sur le premier ;
- la chaîne de démarrage ne démarre que si la clé est à l'avant, et sa
  clé, trop large, n'entre pas dans les prises arrière.

La clé est donc toujours sur le contrôleur partagé. M43 refusait le
passage dans ce cas ; M43B le fait, en s'y prenant ainsi :

1. la connexion wifi est fermée proprement (`xo_wifi_disconnect`) ;
2. la manette, le clavier et les tubes du wifi sont détachés du
   contrôleur ordinaire, qui oublie tout ce qu'il savait de ses prises ;
3. le passage se fait comme décrit plus haut ; les prises rendues au
   contrôleur ordinaire y réapparaissent, et il retrouve le récepteur des
   manettes et le module wifi **comme s'ils venaient d'être branchés** ;
4. deux secondes et demie plus tard, le wifi est reconnecté comme au
   démarrage, avec le réseau retenu sur la clé. Depuis la V1.58.0, au
   démarrage, l'attente s'arrête dès que les appareils notés avant le
   passage (hub, récepteur, souris) sont tous revenus, 2,5 s au plus.

La manette et le wifi s'interrompent donc quelques secondes. Si le
passage échoue, tout revient de même au contrôleur ordinaire, clé
comprise.

### Le wifi ne dépend plus de la clé (M43B)

Jusqu'à M43, retirer ou remettre la clé fermait les tubes du wifi quand
les deux étaient sur le même contrôleur : la liste des transferts était
arrêtée puis refaite pour la clé seule. Observé sur la console le
30 novembre 2026 : le wifi est tombé quand la clé a été déplacée. Depuis
M43B la liste est refaite en gardant les tubes du wifi, dans les deux
sens.

### Mesures sur la console (M43B)

Le 30 novembre 2026, clé sur une prise arrière, seule sur le premier
contrôleur : 725 Ko par seconde à vitesse normale, **13 170 Ko par
seconde** après le passage (4 Mo lus d'affilée, par commandes de 8 Ko).
Une image de 88 Ko est lue en 16 ms. Le détail est dans
[VALIDATION.md](VALIDATION.md).

Le même jour, clé déplacée à l'avant sans redémarrer : 684 Ko par seconde
avant, 13 170 après, sur le contrôleur partagé. Deux défauts sont apparus,
à corriger :

- le module wifi interne, appareil à haute vitesse lui aussi, **n'est pas
  rendu** au contrôleur ordinaire : `xo_ehci_release` doit mettre la prise
  hors service dans l'écriture qui change son propriétaire, comme
  `ehci_adquire_port` de libxenon ;
- la manette sans fil met longtemps à revenir après la remise à zéro de
  son récepteur (cause non établie).

### Rendre une prise en service (M44)

Un appareil à haute vitesse qui n'est pas la clé (le module wifi interne)
sort de la remise à zéro avec sa prise **en service**. La rendre au
contrôleur ordinaire demande de la mettre hors service dans la même
écriture, comme le fait `ehci_adquire_port` de libxenon (« change owner,
port disabled ») ; `xo_ehci_release` le fait et redemande, quatre fois au
plus, jusqu'à relire le nouveau propriétaire. M43B ne le faisait pas, et
le module était perdu jusqu'au redémarrage.

### Au démarrage (M44)

Deux secondes après le démarrage, une fois le menu affiché, la clé passe
à haute vitesse d'elle-même **si rien d'autre qu'un clavier ne partage son
contrôleur**. Sur les consoles essayées, c'est le cas d'une prise arrière.
Clé à l'avant, rien ne se fait tout seul : le journal dit `CLE RAPIDE :
PAS AU DEMARRAGE, VOISINS n`, et le passage reste à la demande
(« Matériel », START). La reconnexion wifi attend que cette décision soit
prise, parce qu'elle lit la clé.

### Le module wifi à haute vitesse (V1.41.0)

Jusqu'à V1.40.1, au passage, le module wifi interne (appareil à haute
vitesse lui aussi) était rendu au contrôleur ordinaire. Depuis V1.41.0 il
reste sur le contrôleur rapide, à côté de la clé (voir [WIFI.md](WIFI.md)) :

- au passage, chaque appareil rapide qui n'est pas la clé est remis à zéro
  et regardé : le module (`045E:0765`) est nommé 2 et ses voies cherchées
  jusqu'à 512 octets ; tout autre appareil, ou un module dont la description
  ne convient pas, est rendu comme avant ;
- `kernel/ehci.c` tient une **file qui reste** (les données du module :
  sept descripteurs de 4 Ko dont six armés, comme Linux ; la V1.41.1 en
  tenait une seconde sur les événements, retirée en V1.41.2) : sa tête liée
  pour de bon derrière la tête de la liste, ses descripteurs sur des lignes
  à eux. Le dernier est inactif : le contrôleur ne fait que le lire, et c'est
  lui qui est rempli quand une lecture est rendue, un nouveau dernier préparé
  derrière. Depuis V1.41.2 il est rempli **en deux temps** : ses pointeurs
  arrivent en mémoire pendant qu'il est encore inactif, puis son état seul
  change (un contrôleur qui lit les deux à deux moments ne peut plus prendre
  « fin de liste » avec « prêt », ce qui arrêtait la file). Le processeur
  n'écrit jamais une ligne que le contrôleur écrit. Une file que le
  contrôleur ne sert plus (sa tête dit « plus rien » alors qu'une lecture est
  armée) est retirée, réarmée et reliée, l'alternance des données gardée ;
- un transfert abandonné (pas de réponse à temps, refusé) est laissé deux
  millisecondes avant que ses structures soient relues et réécrites ;
- les transferts de la clé (une file à la fois, comme avant) sont liés
  devant cette file, et la liste lui est rendue après ;
- la clé débranchée ou refusée : seule sa prise est rendue au contrôleur
  ordinaire, le contrôleur rapide continue pour le module ; le module parti,
  le contrôleur rapide s'arrête si la clé n'y est plus.

### Les autres prises du contrôleur rapide (V1.17.0)

Vu sur la console avec V1.16.0 : **la souris ne marchait qu'après un
redémarrage**. Branchée au démarrage, elle était là quand la clé passait à
haute vitesse, et le passage la rendait au contrôleur ordinaire ; branchée
après, sur une prise du même contrôleur, personne ne la regardait. Deux
raisons possibles, lues dans la norme EHCI 1.0 (section 4.2.2) et dans
libxenon : une prise rendue revient au contrôleur rapide quand on y
débranche quelque chose, et une prise rendue vide peut rester sans
alimentation (`ehci_adquire_port` de libxenon finit par 0x1001, la prise
alimentée).

Depuis V1.17.0, tant que la clé est rapide, le noyau regarde les autres
prises de son contrôleur **quatre fois par seconde** (`fast_watch` dans
`kernel/usb.c`, `xo_ehci_watch` dans `kernel/ehci.c`, hors du petit
chargeur) : une prise sans alimentation la reçoit (son propriétaire
inchangé), et un appareil qui arrive sur une prise du contrôleur rapide
est rendu au contrôleur ordinaire de la même façon qu'au passage
(`xo_ehci_release`). La prise de la clé n'est jamais touchée. Le journal
dit une fois l'état de chaque prise (« USB RAPIDE : PRISES », quatre
nombres), puis chaque prise rendue (« USB RAPIDE : PRISE 3 RENDUE AU
CONTROLEUR ORDINAIRE »). Le simulateur de `tests/usb_sim.py` sait faire
les deux comportements (`routing`, `Ohci.dark`) ; **aucun des deux n'a été
vu sur la console** : le journal de l'essai dira lequel était en cause.

### Les transferts (`kernel/ehci.c`)

Un seul transfert à la fois, comme dans libxenon : une file est accrochée
derrière une tête qui ne bouge jamais, surveillée jusqu'à ce que son
dernier descripteur soit fait ou qu'un soit arrêté, puis décrochée ; le
noyau attend que le contrôleur ait quitté la file avant de relire quoi que
ce soit. Aucune interruption. Seize secteurs (8 Ko) par lecture, dans un
seul descripteur.

Les structures que le contrôleur lit et écrit tiennent dans une page
ajoutée à la fin de `xo_usb_pool` (qui passe à 20 Ko), une ligne de cache
par structure.

### Ce qui est mesuré

La page lit 256 Ko du début de la clé avant le passage, puis 256 Ko et
4 Mo après, et affiche les débits. Le journal donne en plus le résultat
de chaque étape et les registres du contrôleur.

## Lecture groupée de la clé (M38B)

Jusqu'à M38 chaque secteur de 512 octets demandait sa propre requête à la
clé : trois échanges, donc au moins trois millisecondes, soit 110 à
165 Ko par seconde mesurés sur la console. Depuis M38B
`xo_usb_storage_read_many` demande jusqu'à seize secteurs à la fois.

- Les 8 Ko arrivent dans une zone ajoutée à la fin de `xo_usb_pool`
  (qui passe à 16 Ko, alignée sur une page). Un descripteur de transfert
  OHCI ne peut couvrir que deux pages de mémoire : la zone en fait
  exactement deux et commence sur une page.
- `kernel/fat.c` s'en sert pour les secteurs entiers d'un fichier, y
  compris sur plusieurs morceaux du fichier quand ils se suivent sur la
  clé. Les débuts et fins de lecture qui ne tombent pas sur un secteur
  passent par l'ancien chemin.
- Les listes de dossiers, la table des morceaux et les sauvegardes ne
  changent pas : un secteur à la fois.

## Clavier USB (M37, complété en M38)

Un clavier USB ordinaire branché sur la console est reconnu (« CLAVIER
USB » dans le journal et sur la page d'informations).

- **Le pilote** (`kernel/usb.c`) ne parle que le mode simple que tout
  clavier connaît (dit « boot ») : le clavier envoie huit octets, les
  touches de modification puis jusqu'à six touches enfoncées. Le noyau en
  tire les touches *nouvellement* enfoncées. Les claviers à basse vitesse
  sont acceptés.
- **Où il s'accroche** : le clavier a son propre emplacement, qui ferme
  pour de bon la liste que le contrôleur parcourt chaque milliseconde. La
  manette s'insère avant lui. Ni l'un ni l'autre n'a jamais à être
  rebranché dans la liste quand l'autre arrive ou part, ce qui respecte la
  règle « un seul écrivain par ligne de cache ». La manette est interrogée
  au même rythme qu'avant.
- **Les dispositions** (`kernel/keymap.c`) : AZERTY France (par défaut),
  AZERTY Belgique, QWERTY États-Unis, QWERTY Royaume-Uni, QWERTZ
  Allemagne, QWERTY Espagne, QWERTY Italie. Pour chacune : lettres,
  chiffres, signes avec Majuscule et avec AltGr (ou Ctrl + Alt),
  verrouillage des majuscules pour les lettres. Sur chacune, tous les
  caractères possibles dans un mot de passe wifi peuvent être tapés.
  **F2** passe à la disposition suivante, partout ; sur les pages de
  saisie, le bouton BACK de la manette aussi, et le nom de la disposition
  est affiché. Le choix dure jusqu'à l'extinction : le noyau ne peut pas
  le garder, faute de fichier où l'écrire.
- **Les accents en deux touches** : `^` puis `e` donne `ê`, `¨` puis `i`
  donne `ï` ; de même pour l'accent aigu, l'accent grave et le tilde des
  claviers qui les ont. L'accent suivi d'une espace, ou tapé deux fois,
  donne l'accent seul.
- **La répétition** : une touche gardée enfoncée se répète après
  0,45 seconde, onze fois par seconde. Les flèches aussi ; Entrée et
  Échap, non.
- **Ce que font les touches** : flèches, Entrée et Échap valent la croix,
  A et B, partout. Sur les pages où l'on tape un texte (mot de passe wifi,
  essai du clavier), les lettres vont directement dans le texte, Entrée
  valide, la touche d'effacement efface.
- **Discrétion** : rien de ce qui est tapé n'est écrit dans le journal, et
  le dernier rapport du clavier est effacé de la mémoire dès qu'il est lu.

Limites : un seul clavier ; les lettres accentuées sont acceptées sur la
page d'essai du clavier mais refusées dans un mot de passe wifi, qui
n'admet que l'ASCII ; le signe euro n'existe pas dans le jeu de
caractères du noyau ; les dispositions sont écrites d'après la gravure
des claviers, et **seule la française a été essayée avec un vrai
clavier** ; les voyants du clavier ne s'allument pas.

## Plusieurs manettes, la souris, un hub (V1.14.0)

Demandés par l'utilisateur le 6 décembre 2026. Tout est dans le noyau
seulement (`kernel/usb.c`, hors du petit chargeur, qui ne change pas).

- **Cinq liaisons de plus par contrôleur**, au bout de son bloc de mémoire
  (`AT_PIPES`, deux lignes chacune) : chacune a son point « sauté » qui reste
  dans la liste périodique, et n'est reliée ou déliée que par lui ; chaque
  ligne n'est écrite par le noyau que lorsque sa file est vide.
- **Les manettes** : la première trouvée reste la manette 1 (celle du code
  partagé avec le chargeur). Les autres : les places 2 à 4 du récepteur sans
  fil (ses interfaces 2, 4 et 6, interrogées comme libxenon le fait), une
  autre manette filaire. Elles prennent les joueurs 2 à 4 quand elles se
  lient et allument leur voyant (`01 03 n` filaire, `00 00 08 40+n` sans
  fil, n = 2 + joueur − 1, comme `usbctrl.c`). Le journal dit « MANETTE 2
  CONNECTEE ». Le menu obéit à toutes.
- **La souris** : une souris « boot » (classe 03, 01, 02), mise dans le
  protocole simple comme le fait `usbhid.c` ; ses rapports : boutons,
  déplacement en x et en y, molette (quand elle l'envoie).
- **Un hub** sur une prise de la console : son descripteur, ses ports
  alimentés (après le délai qu'il donne), puis à chaque changement que son
  point d'interruption signale : l'état du port, sa remise à zéro, et
  l'appareil identifié comme sur une prise de la console. Derrière lui :
  manettes, clavier, souris. Un hub derrière un hub n'est pas suivi ; une
  clé USB derrière lui non plus (« BRANCHEZ-LA SUR LA CONSOLE ») : elle
  reste sur les prises, celles du chargeur et du passage à haute vitesse.
- **Limites** : un hub, une souris, un clavier ; cinq liaisons de plus par
  contrôleur (une manette 5 ou plus : « PLUS DE PLACE ») ; les appareils
  derrière le hub vont à la vitesse ordinaire.

## Ce que le contrôleur dit maintenant (V1.45.0, M177)

- **Erreurs de transmission (USB rapide).** Quand un appareil ne donne pas de
  réponse valable, le contrôleur redemande tout seul, sans limite (le noyau
  le lui demande ainsi), et rien ne le disait : un appareil qui répond mal
  ressemblait à un appareil lent. La marque que le contrôleur laisse dans le
  descripteur est maintenant lue à la fin de chaque transfert et comptée
  (`xo_ehci_flawed`) : `USB RAPIDE 5S : n TRANSFERTS AVEC ERREUR DE
  TRANSMISSION`, seulement quand il y en a. Rien d'autre ne change.
- **Prise coupée.** Un contrôleur peut couper une prise de lui-même après une
  erreur sur la ligne, l'appareil restant branché : l'appareil est alors mort
  jusqu'à ce qu'on le rebranche. C'est dit une fois : `USB RAPIDE : PRISE n
  COUPEE, CLE TOUJOURS BRANCHE` (ou `MODULE WIFI`), `USB : PRISE n DU
  CONTROLEUR n COUPEE, APPAREIL TOUJOURS BRANCHE`. La remise en route viendra
  avec le lot 4.

Registres lus seulement. La marque d'erreur est lue dans la norme EHCI, pas
observée sur la console.

## Ce qui se relève seul (V1.46.0, M178)

Rien de nouveau n'est envoyé aux appareils : tout passe par ce qu'un
branchement fait déjà (`enumerate` : la prise remise à zéro, puis l'appareil
reconnu) et par ce qui rend déjà une prise au contrôleur ordinaire.

| Ce qui arrive | Ce que fait le noyau | Limite |
| --- | --- | --- |
| Un appareil n'est pas reconnu au branchement | Nouvel essai une demi-seconde plus tard | 2 nouveaux essais |
| Un contrôleur ordinaire coupe une prise, appareil toujours là | L'appareil est retrouvé comme s'il venait d'être branché | 3 fois par branchement |
| La clé ne répond plus (2 commandes de suite) | Retrouvée au tour suivant, jamais au milieu d'une commande | 3 fois par branchement |
| La clé à haute vitesse ne répond plus, ou sa prise est coupée | Rendue au contrôleur ordinaire, qui la retrouve | |
| La prise rapide du module Wi-Fi est coupée | Le module est rendu au contrôleur ordinaire ; la clé reste rapide | |
| Le contrôleur rapide est arrêté | La clé et le module reviennent au contrôleur ordinaire | |

Une clé retrouvée est une clé « tout juste branchée » pour le reste du noyau
(nouvelle génération) : un fichier ouvert dessus ne l'est plus. Une fois
revenus à la vitesse ordinaire, la clé et le module y restent jusqu'à
l'extinction.

Les **adresses** données aux appareils (1 à 127 par contrôleur) sont
maintenant reprises quand l'appareil part (`address_take`) : avant, après 126
branchements plus rien n'était reconnu.

Sur la console (V1.46.0, le 10 décembre 2026) : rien de cassé en marche
normale, aucune reprise déclenchée à tort ; elles n'ont pas eu à servir. Que
la vraie clé et le vrai module reviennent après une seconde remise à zéro de
leur prise n'est donc toujours pas connu.

## V1.85.0 : les vibrations et les manettes d'autres marques

Sur la demande de l'utilisateur (« Manettes d'abord », 23 décembre 2026).

**Les vibrations.** Un programme fait vibrer la manette d'un joueur par le
service `pad_rumble` (version 21 des services) : le moteur de gauche (le
lourd) et celui de droite, de 0 à 255. Le noyau envoie la commande de
libxenon (`usbctrl_set_rumble`) : `00 08 00 gauche droite 00 00 00` pour une
manette filaire, `00 01 0F C0 00 gauche droite` suivi de zéros pour une
manette sans fil. Si la manette n'a pas encore pris le message précédent, la
demande est gardée et envoyée au tour suivant, même si la manette ne dit
rien. Deux sécurités : les moteurs s'arrêtent seuls une seconde après la
dernière demande, et toujours à la fin du programme. Le petit chargeur n'en
contient rien (son empreinte `dce3d08f` est inchangée).

**Les manettes d'autres marques** (`kernel/hidpad.c`). Une interface HID qui
n'est ni un clavier ni une souris de démarrage (classe 03, protocole 00) :
le noyau lit sa description (les 256 premiers octets au plus, où la manette
est décrite d'abord) d'après la norme HID 1.11 et ses tables d'usages. Il y
trouve les sticks (X, Y, et Z, Rz pour le second, ou bien Rx, Ry), la croix
(« hat switch »), jusqu'à 16 boutons et les gâchettes. Chaque message devient
l'état d'une manette Xbox 360 :

- les boutons dans l'ordre de la plupart des manettes « DirectInput » et des
  manettes PlayStation : 1 = X, 2 = A, 3 = B, 4 = Y, puis LB, RB, LT, RT,
  Select (BACK), Start, les clics des sticks et le bouton central ;
  Réglages › Émulateurs donne à chaque console ses propres touches ;
- le haut du stick est positif, comme sur la manette Xbox ;
- des gâchettes qui ne sont que des boutons (7 et 8) vont à fond quand on les
  presse.

Elle prend un numéro de joueur de 2 à 4, comme les autres manettes en plus de
la première : le menu et le joueur 1 des programmes entendent toutes les
manettes, elle sert donc aussi seule. Ses messages (jusqu'à 64 octets) vont
dans la seconde moitié de sa voie, inutilisée par elle. La manette PlayStation
3 (`054C:0268`) reçoit d'abord la demande qui la met en route
(`SET_REPORT` F4 : `42 0C 00 00`). Trois manettes de ce genre au plus. Pas de
vibrations pour elles pour l'instant. La manette Switch Pro, qui demande toute
une poignée de main, n'est pas prise en charge.

Essayé sur le PC (`tests/test_v1850.py`, `tests/test_menu.py`) avec le
simulateur USB et une manette décrite d'après la norme ; *pas encore essayé
sur la console*.
